#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

const koffi = require('..');
const crypto = require('node:crypto');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { cnoke } = require('./package.json');

const Color = koffi.struct('Color', {
    r: 'uchar',
    g: 'uchar',
    b: 'uchar',
    a: 'uchar'
});

const Image = koffi.struct('Image', {
    data: koffi.pointer('void'),
    width: 'int',
    height: 'int',
    mipmaps: 'int',
    format: 'int'
});

const GlyphInfo = koffi.struct('GlyphInfo', {
    value: 'int',
    offsetX: 'int',
    offsetY: 'int',
    advanceX: 'int',
    image: Image
});

const Vector2 = koffi.struct('Vector2', {
    x: 'float',
    y: 'float'
});

const Rectangle = koffi.struct('Rectangle', {
    x: 'float',
    y: 'float',
    width: 'float',
    height: 'float'
});

const Texture = koffi.struct('Texture', {
    id: 'unsigned  int', // Extra space is on purpose, leave it!
    width: 'int',
    height: 'int',
    mipmaps: 'int',
    format: 'int'
});

const Font = koffi.struct('Font', {
    baseSize: 'int',
    glyphCount: 'int',
    glyphPadding: 'int',
    texture: Texture,
    recs: koffi.pointer(Rectangle),
    glyphs: koffi.pointer(GlyphInfo)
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
    let lib_filename = path.join(__dirname, cnoke.output, 'raylib' + koffi.extension);
    let lib = koffi.load(lib_filename);

    const InitWindow = lib.func('InitWindow', 'void', ['int', 'int', 'str']);
    const SetTraceLogLevel = lib.func('SetTraceLogLevel', 'void', ['int']);
    const GenImageColor = lib.func('GenImageColor', Image, ['int', 'int', Color]);
    const GetFontDefault = lib.func('GetFontDefault', Font, []);
    const MeasureTextEx = lib.func('MeasureTextEx', Vector2, [Font, 'str', 'float', 'float']);
    const ImageDrawTextEx = lib.func('ImageDrawTextEx', 'void', [koffi.pointer(Image), Font, 'str', Vector2, 'float', 'float', Color]);
    const ExportImage = lib.func('ExportImage', 'bool', [Image, 'str']);
    const DrawTextEx = lib.func('DrawTextEx', 'void', [Font, 'str', Vector2, 'float', 'float', Color]);
    const BeginDrawing = lib.func('BeginDrawing', 'void', []);
    const EndDrawing = lib.func('EndDrawing', 'void', []);
    const ClearBackground = lib.func('ClearBackground', 'void', [Color]);
    const LoadTextureFromImage = lib.func('LoadTextureFromImage', 'Texture', [Image]);
    const DrawTexture = lib.func('DrawTexture', 'void', [Texture, 'int', 'int', Color]);
    const WindowShouldClose = lib.func('WindowShouldClose', 'bool', []);
    const PollInputEvents = lib.func('PollInputEvents', 'void', []);
    const GetCollisionRec = lib.func('GetCollisionRec', Rectangle, [Rectangle, Rectangle]);
    const ImageDrawRectangleRec = lib.func('ImageDrawRectangleRec', 'void', [koffi.pointer(Image), Rectangle, Color]);

    // We need to call InitWindow before using anything else (such as fonts)
    SetTraceLogLevel(4); // Warnings
    InitWindow(800, 600, "Raylib Test");

    let img = GenImageColor(800, 600, { r: 0, g: 0, b: 0, a: 255 });
    let font = GetFontDefault();

    for (let i = 0; i < 3600; i++) {
        let text = 'Hello World!';
        let text_width = MeasureTextEx(font, text, 10, 1).x;

        let angle = (i * 7) * Math.PI / 180;
        let color = {
            r: 127.5 + 127.5 * Math.sin(angle),
            g: 127.5 + 127.5 * Math.sin(angle + Math.PI / 2),
            b: 127.5 + 127.5 * Math.sin(angle + Math.PI),
            a: 255
        };
        let pos = {
            x: (img.width / 2 - text_width / 2) + i * 0.1 * Math.cos(angle - Math.PI / 2),
            y: (img.height / 2 - 16) + i * 0.1 * Math.sin(angle - Math.PI / 2)
        };

        ImageDrawTextEx(img, font, text, pos, 10, 1, color);
    }

    // Test calls that accept one struct type multiple times
    {
        let overlap = GetCollisionRec({ x: 100, y: 100, width: 200, height: 200 }, { x: 200, y: 200, width: 200, height: 200 });

        if (overlap.width != 100 || overlap.height != 100)
            throw new Error('GetCollisionRec returned an unexpected result');

        ImageDrawRectangleRec(img, overlap, { r: 255, g: 0, b: 0, a: 255 });
    }

    // In theory we could directly checksum the image data, but we can't do it easily right now
    // until koffi gives us something to transform a pointer to a buffer.
    let tmp_dir = fs.mkdtempSync(path.join(os.tmpdir(), 'raylib'));

    try {
        ExportImage(img, tmp_dir + '/hello.png');

        let sha256 = await new Promise((resolve, reject) => {
            try {
                let reader = fs.createReadStream(tmp_dir + '/hello.png');
                let sha = crypto.createHash('sha256');

                reader.on('error', reject);
                reader.on('data', buf => sha.update(buf));
                reader.on('end', () => {
                    let hash = sha.digest('hex');
                    resolve(hash);
                });
            } catch (err) {
                reject(err);
            }
        });
        let expected = '746b4c5872942d0632eef8b69c2da50b876ee7f0d379b7ce40bfa0cb450b621f';

        console.log('Computed checksum: ' + sha256);
        console.log('Expected: ' + expected);
        console.log('');

        if (sha256 != expected)
            throw new Error('Image mismatch');
    } finally {
        fs.rmSync(tmp_dir, { recursive: true });
    }
}
