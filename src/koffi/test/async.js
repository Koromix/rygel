#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

const koffi = require('..');
const assert = require('node:assert');
const path = require('node:path');
const util = require('node:util');
const { promisify } = require('node:util');
const { cnoke } = require('./package.json');

const PackedBFG = koffi.pack('PackedBFG', {
    a: 'int8_t',
    b: 'int64_t',
    c: 'char',
    d: 'str',
    e: 'short',
    inner: koffi.pack({
        f: 'float',
        g: 'double'
    })
});

const CharCallback = koffi.proto('int CharCallback(int idx, char c)');
const BinaryIntFunc = koffi.proto('int BinaryIntFunc(int a, int b)');

const Float2 = koffi.struct('Float2', {
    a: 'float',
    b: 'float'
});

main();

async function main() {
    try {
        await test();
        console.log('Success!');
    } catch (err) {
        console.error(err);
        process.exit(1);
    }
}

async function test() {
    let promises = [];

    if (global.gc != null)
        console.log('Heap usage before tests:', formatMib(process.memoryUsage().heapUsed));

    // Run a bunch of stuff, inside block so most function references disappear after and become GC-eligible
    const Trigger = await stress(promises);

    if (global.gc != null) {
        for (let i = 0; i < 3; i++) {
            global.gc();
            await new Promise(resolve => setTimeout(resolve, 0));
        }
    }

    Trigger();

    if (global.gc != null) {
        for (let i = 0; i < 3; i++) {
            global.gc();
            await new Promise(resolve => setTimeout(resolve, 0));
        }
    }

    await Promise.all(promises);

    if (global.gc != null)
        console.log('Heap usage after tests:', formatMib(process.memoryUsage().heapUsed));
}

async function stress(promises)
{
    const lib_filename = path.join(__dirname, cnoke.output, 'async' + koffi.extension);
    const lib = koffi.load(lib_filename);

    const ConcatenateToInt1 = lib.func('ConcatenateToInt1', 'int64_t', Array(12).fill('int8_t'));
    const MakePackedBFG = lib.func('PackedBFG __fastcall MakePackedBFG(int x, double y, _Out_ PackedBFG *p, const char *str)');
    const CallMeChar = lib.func('int CallMeChar(CharCallback *func)');
    const GetBinaryIntFunction = lib.func('BinaryIntFunc *GetBinaryIntFunction(const char *name)');
    const AddFloat2Multi = lib.func('Float2 AddFloat2Multi(Float2 a, float mult, Float2 b)');
    const PackFloat2 = lib.func('Float2 PackFloat2(float a, float b, _Out_ Float2 *out)');
    const WaitForTrigger = lib.func('void WaitForTrigger()');
    const Trigger = lib.func('void Trigger()');

    for (let i = 0; i < 100; i++) {
        await Promise.all(promises);
        promises.length = 0;

        // Issue several async calls
        for (let i = 0; i < 32; i++) {
            let p = (async () => {
                let res = await promisify(ConcatenateToInt1.async)(5, 6, 1, 2, 3, 9, 4, 4, 0, 6, 8, 7);
                assert.equal(res, 561239440687n);
            })();

            promises.push(p);
        }

        // Make a few synchronous calls while the asynchronous ones are still in the air
        assert.equal(ConcatenateToInt1(5, 6, 1, 2, 3, 9, 4, 4, 0, 6, 8, 7), 561239440687n);
        assert.equal(ConcatenateToInt1(5, 6, 1, 2, 3, 9, 4, 4, 0, 6, 8, 7), 561239440687n);
        assert.equal(ConcatenateToInt1(5, 6, 1, 2, 3, 9, 4, 4, 0, 6, 8, 7), 561239440687n);

        // Failed calls
        for (let j = 0; j < 8; j++) {
            await assert.rejects(promisify(ConcatenateToInt1.async)(5, 6, 1, 2, 'hello', 9, 4, 4, 0, 6, 8, 7), /expected number/);
            await assert.rejects(promisify(MakePackedBFG.async)(null, null, null, null), /expected number/);

            let p1 = assert.rejects(new Promise((resolve, reject) => queueMicrotask(() => promisify(ConcatenateToInt1.async)(5, 6, 1, 2, 'hello', 9, 4, 4, 0, 6, 8, 7).then(resolve, reject))), /expected number/);
            let p2 = assert.rejects(new Promise((resolve, reject) => setTimeout(() => promisify(MakePackedBFG.async)(null, null, null, null).then(resolve, reject), 0)), /expected number/);
            promises.push(p1, p2);
        }

        // Async complex call
        {
            let out = {};
            let p = (async () => {
                let res = await promisify(MakePackedBFG.async)(2, 7, out, '__Hello123456789++++foobarFOOBAR!__');

                assert.deepEqual(res, { a: 2, b: 4, c: -25, d: 'X/__Hello123456789++++foobarFOOBAR!__/X', e: 54, inner: { f: 14, g: 5 } });
                assert.deepEqual(out, res);
            })();
            promises.push(p);
        }

        // Call function pointers
        {
            test_binary('add', 4, 5, 9);
            test_binary('substract', 4, 5, -1);
            test_binary('multiply', 3, 8, 24);
            test_binary('divide', 100, 2, 50);

            function test_binary(type, a, b, expected) {
                let p = (async () => {
                    let ptr = GetBinaryIntFunction(type);
                    let func = koffi.decode(ptr, BinaryIntFunc);

                    let res = await promisify(func.async)(a, b)
                    assert.equal(res, expected);
                })();
                promises.push(p);
            }
        }

        // Test fast JS conversion paths
        {
            let f2p = {};
            let f2 = await util.promisify(PackFloat2.async)(1.5, 3.0, f2p);
            assert.deepEqual(f2, { a: 1.5, b: 3.0 });
            assert.deepEqual(f2, f2p);

            assert.deepEqual(await util.promisify(AddFloat2Multi.async)({ a: 42, b: 21 }, 2, { a: 1, b: 3 }), { a: 85, b: 45 });
            assert.deepEqual(await util.promisify(AddFloat2Multi.async)({ a: 7, b: 15 }, 3, { a: 6, b: 11 }), { a: 27, b: 56 });
            assert.deepEqual(await util.promisify(AddFloat2Multi.async)({ a: 42 }, 2, { a: 1 }), { a: 85, b: 0 });
            assert.deepEqual(await util.promisify(AddFloat2Multi.async)({ a: 7, b: 15 }, 3, { a: 6, b: 11 }), { a: 27, b: 56 });
            assert.deepEqual(await util.promisify(AddFloat2Multi.async)({ a: 42 }, 2, { a: 1 }), { a: 85, b: 0 });

            await new Promise((resolve, reject) => {
                AddFloat2Multi.async({ a: 'string', b: 21 }, 2, { a: 1, b: 3 }, (err, res) => {
                    assert.match(err.message, /expected number/);
                    resolve();
                });
            });
        }
    }

    // HFA results must stay isolated between concurrent workers and synchronous calls.
    {
        let pending = [];
        let expected = [];

        for (let i = 0; i < 32; i++) {
            let a = { a: i + 1, b: 100 + i };
            let b = { a: 1000 + i, b: 2000 + i };

            expected.push({ a: a.a * 2 + b.a, b: a.b * 2 + b.b });
            pending.push(promisify(AddFloat2Multi.async)(a, 2, b));
        }

        for (let i = 0; i < 32; i++) {
            let a = { a: 5000 + i, b: 6000 + i };
            let b = { a: 7000 + i, b: 8000 + i };

            assert.deepEqual(AddFloat2Multi(a, 3, b), { a: a.a * 3 + b.a, b: a.b * 3 + b.b });
        }

        assert.deepEqual(await Promise.all(pending), expected);
    }

    // Add blocked calls (until Trigger), we want to make sure FunctionInfo remains alive even if
    // nothing in JS references it, until call is finished.
    // Don't use promisify it seems to prevent collection while the call is running.
    for (let i = 0; i < 8; i++) {
        let p = new Promise(resolve => WaitForTrigger.async(resolve));
        promises.push(p);
    }

    return Trigger;
}

function formatMib(size) {
    return (size / 1024 / 1024).toFixed(1) + ' MiB';
}
