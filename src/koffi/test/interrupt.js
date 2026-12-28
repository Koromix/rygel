#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

const koffi = require('..');
const assert = require('node:assert');
const path = require('node:path');
const { cnoke } = require('./package.json');

const TEST_DURATION = 5000;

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
    let lib_filename = path.join(__dirname, cnoke.output, 'interrupt' + koffi.extension);
    let lib = koffi.load(lib_filename);

    const StartInterrupt = lib.func('bool StartInterrupt()');
    const StopInterrupt = lib.func('void StopInterrupt()');
    const GetInterruptCount = lib.func('int GetInterruptCount()');
    const EchoInterrupt = lib.func('int EchoInterrupt(size_t a, size_t b, size_t c)');

    assert.equal(StartInterrupt(), true);

    let calls = 0;
    let wrong = 0;

    try {
        let end = Date.now() + TEST_DURATION;

        do {
            for (let i = 0; i < 10000 && wrong == 0; i++) {
                if (!EchoInterrupt(1, 2, 3))
                    wrong++;
                calls++;
            }
        } while (Date.now() < end && wrong == 0);
    } finally {
        StopInterrupt();
    }

    let signals = GetInterruptCount();

    assert.ok(signals > 0, 'No signal was delivered');
    assert.equal(wrong, 0, `${wrong} of ${calls} calls got wrong arguments (${signals} signals)`);
}
