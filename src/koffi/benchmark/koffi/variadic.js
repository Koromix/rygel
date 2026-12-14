#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

const koffi = require('../..');
const { Bench } = require('tinybench');

main();

async function main() {
    try {
        await run();
    } catch (err) {
        console.error(err);
        process.exit(1);
    }
}

async function run() {
    const bench = new Bench({ name: 'simple benchmark', time: 250 });

    const lib = koffi.load('libc.so.6');
    const sprintf = lib.func('int sprintf(char *out, const char *fmt, ...)');

    bench.add('single signature', () => {
        let buf = Buffer.allocUnsafe(256);

        sprintf(buf, 'hello %d %s', 'int', 1, 'str', '---');
        sprintf(buf, '--- %d foo %s', 'int', 42, 'str', 'bar');
    });

    bench.add('two signatures', () => {
        let buf = Buffer.allocUnsafe(256);

        sprintf(buf, 'hello %d %s', 'int', 1, 'str', '---');
        sprintf(buf, 'foo %g bar!', 'double', 42);
    });

    await bench.run();

    console.table(bench.table());
}
