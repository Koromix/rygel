// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

function wrapCall(name, func, count, encodes, offsets, decode, asyncify) {
    let parameters = map(count, idx => `a${idx}`);
    let args = parameters.filter((_, idx) => encodes?.[idx] == null);

    if (asyncify) {
        parameters.push('cb');
        args.unshift('cb');
    }

    if (encodes != null) {
        let body = name => `
            return function ${name}(${parameters.join(', ')}) {
                if (arguments.length < ${parameters.length})
                    throw new TypeError('Expected ${parameters.length} arguments, got ' + arguments.length);

${encodes.map((encode, idx) => encode != null ? `                E${idx}(a${idx}, O${idx});` : '').join('\n')}

            ${decode == null ? `return func(${args.join(', ')});` : ''}
            ${decode != null && !asyncify ? `
                func(${args.join(', ')});
                return decode();
            ` : ``}
            ${decode != null && asyncify ? `
                let cb0 = cb;
                cb = (err, res) => cb0(err, err ? res : decode());
                return func(${args.join(', ')});
            ` : ``}
            };
        `;

        let run = null;

        try {
            let build = new Function(['func', ...encodes.map((_, idx) => `E${idx}`), ...offsets.map((_, idx) => `O${idx}`), 'decode'], body(name));
            run = build(func, ...encodes, ...offsets, decode);
        } catch {
            let build = new Function(['func', ...encodes.map((_, idx) => `E${idx}`), ...offsets.map((_, idx) => `O${idx}`), 'decode'], body(''));
            run = build(func, ...encodes, ...offsets, decode);
        }

        Object.defineProperty(run, 'name', { value: name, configurable: true });

        return run;
    } else {
        let body = name => `
            return function ${name}(${parameters.join(', ')}) {
                if (arguments.length < ${parameters.length})
                    throw new TypeError('Expected ${parameters.length} arguments, got ' + arguments.length);

            ${!asyncify ? `
                func(${args.join(', ')});
                return decode();
            ` : ''}
            ${asyncify ? `
                let cb0 = cb;
                cb = (err, res) => cb0(err, err ? res : decode());
                return func(${args.join(', ')});
            ` : ``}
            };
        `;

        let run = null;

        try {
            let build = new Function(['func', 'decode'], body(name));
            run = build(func, decode);
        } catch {
            let build = new Function(['func', 'decode'], body(''));
            run = build(func, decode);
        }

        Object.defineProperty(run, 'name', { value: name, configurable: true });

        return run;
    }

    function map(length, func) {
        let array = new Array(length);

        for (let i = 0; i < length; i++)
            array[i] = func(i);

        return array;
    }
}

function wrapVariadic(name, info, specialize) {
    let required = info.arguments.length;
    let fixed = map(required, idx => `f${idx}`);

    let cache_types = [Symbol()];
    let cache_func = fallback;

    function fallback(...args) {
        let count = args.length;

        if ((count - required) % 2)
            throw new Error("Missing value argument for variadic call");

        let types = [];

        for (let i = required, j = required; i < count; i += 2, j++) {
            types.push(args[i]);
            args[j] = args[i + 1];
        }

        let specialized = specialize(...types);
        let guarded = guard(specialized, types);

        cache_func = guarded;

        return specialized(...args);
    }

    function guard(specialized, types) {
        let parameters = [...fixed, ...map(types.length, idx => `t${idx}, a${idx}`)];
        let checks = [`arguments.length === ${required + types.length * 2}`, ...map(types.length, idx => `t${idx} === T${idx}`)];
        let args = [...fixed, ...map(types.length, idx => `a${idx}`)];

        let body = `
            return function (${parameters.join(', ')}) {
                if (${checks.join(' && ')})
                    return specialized(${args.join(', ')});
                return fallback.apply(this, arguments);
            };
        `;

        let builder = new Function(['specialized', 'fallback', ...map(types.length, idx => `T${idx}`)], body);
        return builder(specialized, fallback, ...types);
    }

    function map(length, func) {
        let array = new Array(length);

        for (let i = 0; i < length; i++)
            array[i] = func(i);

        return array;
    }

    let run = null;

    try {
        run = eval(`(function ${name}(${fixed.join(', ')}, ...args) { return cache_func(${fixed.join(', ')}, ...args); })`);
    } catch {
        run = eval(`(function (${fixed.join(', ')}, ...args) { return cache_func(${fixed.join(', ')}, ...args); })`);
        Object.defineProperty(run, 'name', { value: name, configurable: true });
    }

    run.info = info;

    return run;
}

module.exports = {
    wrapCall,
    wrapVariadic
};
