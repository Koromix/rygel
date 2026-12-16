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
        let encoders = encodes.map((encode, idx) => encode != null ? `$$E${idx}(a${idx}, $$O${idx});` : null).filter(encoder => encoder != null);

        let body = name => `
            return function ${name}(${parameters.join(', ')}) {
                if (arguments.length < ${parameters.length})
                    throw new $$TypeError('Expected ${parameters.length} arguments, got ' + arguments.length);

            ${asyncify ? `
                try {
                    ${encoders.join('                    \n')}
                } catch (err) {
                    cb(err, void 0);
                    return;
                }
            ` : ''}
            ${!asyncify ? encoders.join('                \n') : ''}

            ${decode == null ? `return $$func(${args.join(', ')});` : ''}
            ${decode != null && !asyncify ? `
                $$func(${args.join(', ')});
                return $$decode();
            ` : ``}
            ${decode != null && asyncify ? `
                let cb0 = cb;
                if (typeof cb == 'function')
                    cb = (err, res) => cb0(err, err ? res : $$decode());
                return $$func(${args.join(', ')});
            ` : ``}
            };
        `;

        let run = null;

        try {
            let build = compile(['$$func', ...encodes.map((_, idx) => `$$E${idx}`), ...offsets.map((_, idx) => `$$O${idx}`), '$$decode', '$$TypeError'], body(name));
            run = build(func, ...encodes, ...offsets, decode, TypeError);
        } catch {
            let build = compile(['$$func', ...encodes.map((_, idx) => `$$E${idx}`), ...offsets.map((_, idx) => `$$O${idx}`), '$$decode', '$$TypeError'], body(''));
            run = build(func, ...encodes, ...offsets, decode, TypeError);

            Object.defineProperty(run, 'name', { value: name, configurable: true });
        }

        return run;
    } else {
        let body = name => `
            return function ${name}(${parameters.join(', ')}) {
                if (arguments.length < ${parameters.length})
                    throw new $$TypeError('Expected ${parameters.length} arguments, got ' + arguments.length);

            ${!asyncify ? `
                $$func(${args.join(', ')});
                return $$decode();
            ` : ''}
            ${asyncify ? `
                let cb0 = cb;
                if (typeof cb == 'function')
                    cb = (err, res) => cb0(err, err ? res : $$decode());
                return $$func(${args.join(', ')});
            ` : ``}
            };
        `;

        let run = null;

        try {
            let build = compile(['$$func', '$$decode', '$$TypeError'], body(name));
            run = build(func, decode, TypeError);
        } catch {
            let build = compile(['$$func', '$$decode', '$$TypeError'], body(''));
            run = build(func, decode, TypeError);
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

function wrapVariadic(name, info, specialize, cache) {
    let required = info.arguments.length;
    let fixed = map(required, idx => `f${idx}`);

    let specializations = [];
    let ptr = { guarded: fallback };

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

        let spec = {
            arity: required + types.length * 2,
            types: types,
            specialized: specialized,
            guarded: null
        };
        specializations.unshift(spec);
        specializations.length = Math.min(specializations.length, cache);

        let guarded = guard(specializations);

        spec.guarded = guarded;
        ptr.guarded = guarded;

        return specialized(...args);
    }

    function guard(specializations) {
        let types = specializations[0].types;
        let parameters = [...fixed, ...map(types.length, idx => `t${idx}, a${idx}`)];
        let checks = [`arguments.length === ${required + types.length * 2}`, ...map(types.length, idx => `t${idx} === T${idx}`)];
        let args = [...fixed, ...map(types.length, idx => `a${idx}`)];

        let body = `
            let hot = specializations[0].specialized;
            let misses = 0;

            return function (${parameters.join(', ')}) {
                if (${checks.join(' && ')})
                    return hot(${args.join(', ')});

                // Try cached specializations
                {
                    let types = [];
                    let args = [];

                    for (let i = 0; i < ${fixed.length}; i++)
                        args.push(arguments[i]);
                    for (let i = ${fixed.length}; i < arguments.length; i += 2) {
                        types.push(arguments[i]);
                        args.push(arguments[i + 1]);
                    }

                    for (let i = 1; i < specializations.length; i++) {
                        let spec = specializations[i];

                        misses++;

                        if (spec.arity !== arguments.length)
                            continue;
                        if (spec.types.some((type, idx) => types[idx] !== type))
                            continue;

                        if (misses >= 12) {
                            misses = 0;
                            promote(i);
                        }

                        return spec.specialized(...args);
                    }
                }

                return fallback.apply(this, arguments);
            };
        `;

        let builder = compile(['specializations', 'fallback', 'promote', ...map(types.length, idx => `T${idx}`)], body);
        return builder(specializations, fallback, promote, ...types);
    }

    function promote(i) {
        let [spec] = specializations.splice(i, 1);
        specializations.unshift(spec);
        ptr.guarded = spec.guarded;
    }

    function map(length, func) {
        let array = new Array(length);

        for (let i = 0; i < length; i++)
            array[i] = func(i);

        return array;
    }

    let run = null;

    try {
        let build = compile(['$$ptr'], `return function ${name}(${fixed.join(', ')}, ...args) { return $$ptr.guarded(${fixed.join(', ')}, ...args); };`);
        run = build(ptr);
    } catch {
        let build = compile(['$$ptr'], `return function (${fixed.join(', ')}, ...args) { return $$ptr.guarded(${fixed.join(', ')}, ...args); };`);
        run = build(ptr);

        Object.defineProperty(run, 'name', { value: name, configurable: true });
    }

    run.info = info;

    return run;
}

module.exports = {
    wrapCall,
    wrapVariadic
};
