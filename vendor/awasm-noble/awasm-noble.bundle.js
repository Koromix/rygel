// node_modules/@awasm/noble/utils.js
var isLE = /* @__PURE__ */ (() => new Uint8Array(new Uint32Array([287454020]).buffer)[0] === 68)();
function isBytes(a) {
  return a instanceof Uint8Array || ArrayBuffer.isView(a) && a.constructor.name === "Uint8Array" && "BYTES_PER_ELEMENT" in a && a.BYTES_PER_ELEMENT === 1;
}
function anumber(n, title = "") {
  const prefix = title && `"${title}" `;
  if (typeof n !== "number")
    throw new TypeError(`${prefix}expected number, got ${typeof n}`);
  if (!Number.isSafeInteger(n) || n < 0) {
    throw new RangeError(`${prefix}expected integer >= 0, got ${n}`);
  }
}
function abytes(value, length, title = "") {
  const bytes = isBytes(value);
  const len = value?.length;
  const needsLen = length !== void 0;
  const prefix = title && `"${title}" `;
  if (!bytes)
    throw new TypeError(prefix + "expected Uint8Array, got type=" + typeof value);
  if (needsLen && len !== length)
    throw new RangeError(prefix + "expected Uint8Array of length " + length + ", got length=" + len);
  return value;
}
function u8(arr) {
  return new Uint8Array(arr.buffer, arr.byteOffset, arr.byteLength);
}
function u32(arr) {
  return new Uint32Array(arr.buffer, arr.byteOffset, Math.floor(arr.byteLength / 4));
}
function clean(...arrays) {
  for (let i = 0; i < arrays.length; i++) {
    arrays[i].fill(0);
  }
}
function createView(arr) {
  return new DataView(arr.buffer, arr.byteOffset, arr.byteLength);
}
function overlapBytes(a, b) {
  if (!a.byteLength || !b.byteLength)
    return false;
  return a.buffer === b.buffer && a.byteOffset < b.byteOffset + b.byteLength && b.byteOffset < a.byteOffset + a.byteLength;
}
function utf8ToBytes(str) {
  if (typeof str !== "string")
    throw new TypeError("string expected");
  const encoded = new TextEncoder().encode(str);
  try {
    return new Uint8Array(encoded);
  } finally {
    clean(encoded);
  }
}
function randomBytes(bytesLength = 32) {
  anumber(bytesLength);
  const cr = typeof globalThis === "object" ? globalThis.crypto : null;
  if (typeof cr?.getRandomValues !== "function")
    throw new Error("crypto.getRandomValues must be defined");
  return cr.getRandomValues(new Uint8Array(bytesLength));
}

// node_modules/@awasm/noble/_utils.js
function aobject(obj, kind) {
  if (!(typeof obj === "object" && obj !== null))
    throw new Error(`expected ${kind} to be an object`);
  return obj;
}
var assertLE = (littleEndian = isLE) => {
  if (littleEndian)
    return;
  throw new Error("big-endian platforms are unsupported");
};
assertLE();
function aoutput(out, instance) {
  abytes(out, void 0, "output");
  const min = aobject(instance, "instance").outputLen;
  anumber(min, "instance.outputLen");
  if (out.length < min) {
    throw new RangeError("digestInto() expects output buffer of length at least " + min);
  }
}
function ahash(h) {
  if (typeof h !== "function" || typeof h.create !== "function")
    throw new TypeError("Hash must created by hashes.mkHash");
  anumber(h.outputLen);
  anumber(h.blockLen);
  if (h.outputLen < 1)
    throw new Error('"outputLen" must be >= 1');
  if (h.blockLen < 1)
    throw new Error('"blockLen" must be >= 1');
}
var cleanFast = /* @__PURE__ */ (() => {
  let zero;
  return (dst, len = dst.length) => {
    abytes(dst);
    anumber(len, "len");
    if (len > dst.length)
      throw new Error(`"len" expected <= dst.length, got len=${len} dst.length=${dst.length}`);
    if (!len)
      return;
    const chunk = zero || (zero = /* @__PURE__ */ new Uint8Array(1024 * 1024));
    let off = 0;
    for (; off + chunk.length <= len; off += chunk.length)
      dst.set(chunk, off);
    if (off < len)
      dst.fill(0, off, len);
  };
})();
function copyFast(dst, dstPos, src, srcPos, len) {
  if (len <= 0)
    return;
  if (srcPos === 0 && len === src.length)
    dst.set(src, dstPos);
  else if (len <= 64)
    for (let i = 0; i < len; i++)
      dst[dstPos + i] = src[srcPos + i];
  else
    dst.set(src.subarray(srcPos, srcPos + len), dstPos);
}
function copyFast32(dst, dstPos, src, srcPos, len) {
  if (len <= 0)
    return;
  if (len <= 64)
    for (let i = 0; i < len; i++)
      dst[dstPos + i] = src[srcPos + i];
  else
    dst.set(src.subarray(srcPos, srcPos + len), dstPos);
}
function copyBytes(bytes) {
  return Uint8Array.from(abytes(bytes));
}
var oidNist = (suffix) => Uint8Array.from([6, 9, 96, 134, 72, 1, 101, 3, 4, 2, suffix]);
function checkOpts(defaults, opts) {
  aobject(defaults, "defaults");
  if (opts !== void 0) {
    if (isBytes(opts))
      throw new TypeError('"opts" expected object, got Uint8Array');
    if (opts instanceof Date)
      throw new TypeError('"opts" expected object, got Date');
    aobject(opts, "opts");
  }
  const merged = Object.assign(defaults, opts);
  return merged;
}
var progressError = "onProgress callback must not start another operation before it returns";
var progressDepth = 0;
var progressCall = (callback, progress) => {
  progressDepth++;
  try {
    callback(progress);
  } finally {
    progressDepth--;
  }
};
function mkAsync(cb_) {
  const cb = cb_;
  const genSetup = () => {
    let setupDone = false;
    let progressTotal = -1;
    let done = 0;
    let stateBytes = 0;
    let state;
    let onSave = (_state) => {
    };
    let onRestore = (_state) => {
    };
    let onNextTick = async () => {
    };
    return {
      save: () => {
        if (!stateBytes)
          return;
        if (!state)
          state = new Uint8Array(stateBytes);
        onSave(state);
      },
      restore: () => {
        if (!state)
          return;
        onRestore(state);
      },
      cleanup: () => {
        if (state)
          state.fill(0);
      },
      nextTick: () => onNextTick(),
      onEnd: () => {
        if (progressTotal < 0)
          return;
        if (done !== progressTotal)
          throw new Error(`done (${done}) < progressTotal(${progressTotal})`);
      },
      setup: (_opts) => {
        const rawOpts = _opts;
        if (setupDone)
          throw new Error("setup already called");
        setupDone = true;
        const opts = { ...rawOpts };
        if (opts.asyncTick === void 0)
          delete opts.asyncTick;
        const { asyncTick, onProgress, stateBytes: _stateBytes, save, restore, nextTick, total } = checkOpts({ asyncTick: 10 }, opts);
        anumber(asyncTick, "asyncTick");
        anumber(total, "total");
        progressTotal = total;
        for (const [k, v] of Object.entries({ onProgress, save, restore, nextTick })) {
          if (v !== void 0 && typeof v !== "function")
            throw new Error(`${k} must be a function`);
        }
        if (_stateBytes !== void 0)
          anumber(_stateBytes, "stateBytes");
        if (_stateBytes !== void 0)
          stateBytes = _stateBytes;
        if ((save !== void 0 || restore !== void 0) && !stateBytes)
          throw new Error("stateBytes must be a positive integer when save/restore is used");
        if (save !== void 0)
          onSave = save;
        if (restore !== void 0)
          onRestore = restore;
        if (nextTick !== void 0)
          onNextTick = nextTick;
        let ts = Date.now();
        const needReturn = () => {
          const diff = Date.now() - ts;
          if (diff >= 0 && diff < asyncTick)
            return false;
          ts += diff;
          return true;
        };
        const callbackPer = Math.max(Math.floor(progressTotal / 1e4), 1);
        let progress = (inc = 1) => {
          done += inc;
          return needReturn();
        };
        if (onProgress) {
          progress = (inc = 1) => {
            done += inc;
            if (onProgress && (!(done % callbackPer) || done === total))
              progressCall(onProgress, total ? done / total : 1);
            return needReturn();
          };
        }
        return progress;
      }
    };
  };
  const res = (...args) => {
    if (progressDepth)
      throw new Error(progressError);
    let setupDone = false;
    let progressTotal = -1;
    let done = 0;
    const setup = ((opts) => {
      const rawOpts = opts;
      if (setupDone)
        throw new Error("setup already called");
      setupDone = true;
      anumber(rawOpts.total, "total");
      progressTotal = rawOpts.total;
      const onProgress = rawOpts.onProgress;
      if (onProgress !== void 0 && typeof onProgress !== "function")
        throw new Error("onProgress must be a function");
      if (!onProgress) {
        return (inc = 1) => {
          done += inc;
          return false;
        };
      }
      const callbackPer = Math.max(Math.floor(progressTotal / 1e4), 1);
      return (inc = 1) => {
        done += inc;
        if (!(done % callbackPer) || done === progressTotal)
          progressCall(onProgress, progressTotal ? done / progressTotal : 1);
        return false;
      };
    });
    setup.isAsync = false;
    const g = cb(setup, ...args);
    let r = g.next();
    while (!r.done)
      r = g.next();
    if (progressTotal >= 0 && done !== progressTotal)
      throw new Error(`done (${done}) < progressTotal(${progressTotal})`);
    return r.value;
  };
  res.async = async (...args) => {
    if (progressDepth)
      throw new Error(progressError);
    const { setup, save, restore, cleanup, onEnd, nextTick } = genSetup();
    const setupMode = setup;
    setupMode.isAsync = true;
    const g = cb(setupMode, ...args);
    try {
      let r = g.next();
      while (!r.done) {
        save();
        try {
          await nextTick();
        } catch (error) {
          g.return(void 0);
          throw error;
        }
        restore();
        r = g.next();
      }
      onEnd();
      return r.value;
    } finally {
      cleanup();
    }
  };
  return res;
}

// node_modules/@awasm/noble/hashes-abstract.js
var checkParallelOutput = (opts, messages, outputLen, canXOF, minDkLen = 0) => {
  const count = messages.length;
  const raw = isBytes(opts) ? {} : opts || {};
  const length = Object.hasOwn(raw, "dkLen") ? raw.dkLen : void 0;
  const rawOut = Object.hasOwn(raw, "out") ? raw.out : void 0;
  const rawOutPos = Object.hasOwn(raw, "outPos") ? raw.outPos : void 0;
  if (length !== void 0)
    anumber(length, "opts.dkLen");
  if (rawOutPos !== void 0)
    anumber(rawOutPos, "opts.outPos");
  const dkLen = length === void 0 ? outputLen : length;
  if (dkLen < minDkLen)
    throw new RangeError(`"opts.dkLen" must be >= ${minDkLen}, got ${dkLen}`);
  if (!canXOF && dkLen > outputLen)
    throw new RangeError(`"opts.dkLen" expected <= ${outputLen}, got ${dkLen}`);
  if (Array.isArray(rawOut)) {
    if (rawOutPos !== void 0 && rawOutPos !== 0)
      throw new Error("outPos is not supported with output view arrays");
    if (rawOut.length !== count)
      throw new RangeError("output array length must match messages length");
    for (let i = 0; i < count; i++)
      abytes(rawOut[i], dkLen, "output");
    return { dkLen, out: rawOut, defer: deferParallelOutput(messages, opts, rawOut) };
  }
  if (rawOut !== void 0)
    abytes(rawOut, void 0, "output");
  const out = rawOut || new Uint8Array(dkLen * count);
  const outPos = rawOutPos === void 0 ? 0 : rawOutPos;
  if (outPos < 0 || outPos + dkLen * count > out.length)
    throw new RangeError("out/outPos too small");
  const slices = [];
  for (let i = 0; i < count; i++) {
    const pos = outPos + i * dkLen;
    slices.push(out.subarray(pos, pos + dkLen));
  }
  const defer = !!rawOut && deferParallelOutput(messages, opts, out.subarray(outPos, outPos + dkLen * count));
  return { dkLen, out: slices, defer };
};
function deferParallelOutput(messages, opts, out) {
  if (messages.length < 2)
    return false;
  const params = [];
  for (const k of ["key", "context", "salt", "personalization"]) {
    const value = Object.hasOwn(opts, k) ? opts[k] : void 0;
    if (isBytes(value))
      params.push(value);
  }
  if (!Array.isArray(out))
    return messages.some((m) => overlapBytes(m, out)) || params.some((p) => overlapBytes(p, out));
  const byBuffer = /* @__PURE__ */ new Map();
  for (const view of out) {
    const group = byBuffer.get(view.buffer);
    if (group)
      group.push(view);
    else
      byBuffer.set(view.buffer, [view]);
  }
  for (const group of byBuffer.values()) {
    if (group.length < 2)
      continue;
    group.sort((a, b) => a.byteOffset - b.byteOffset);
    for (let i = 1; i < group.length; i++)
      if (overlapBytes(group[i - 1], group[i]))
        throw new RangeError("output views overlap");
  }
  return messages.some((m) => byBuffer.has(m.buffer)) || params.some((p) => byBuffer.has(p.buffer));
}
var EMPTY_HASH_OPTS = /* @__PURE__ */ Object.freeze({});
var pbkdf2FastMap = /* @__PURE__ */ new WeakMap();
function getPbkdf2Fast(hash) {
  return pbkdf2FastMap.get(hash)?.();
}
var pbkdf2StateMap = /* @__PURE__ */ new WeakMap();
function getPbkdf2State(stream) {
  return pbkdf2StateMap.get(stream)?.();
}
var abortReason = (signal) => signal.reason !== void 0 ? signal.reason : typeof DOMException === "function" ? new DOMException("The operation was aborted.", "AbortError") : new Error("The operation was aborted.");
var checkSignal = (signal) => {
  if (signal === void 0)
    return void 0;
  if (typeof signal !== "object" || signal === null || typeof signal.aborted !== "boolean" || typeof signal.addEventListener !== "function" || typeof signal.removeEventListener !== "function") {
    throw new TypeError('"opts.signal" expected AbortSignal');
  }
  return signal;
};
var checkStreamOutput = (opts, outputLen, canXOF, minDkLen = 0) => {
  const outOpts = {};
  const dkLen = Object.hasOwn(opts, "dkLen") ? opts.dkLen : void 0;
  const out = Object.hasOwn(opts, "out") ? opts.out : void 0;
  const outPos = Object.hasOwn(opts, "outPos") ? opts.outPos : void 0;
  if (dkLen !== void 0) {
    anumber(dkLen, "opts.dkLen");
    if (dkLen < minDkLen)
      throw new RangeError(`"opts.dkLen" must be >= ${minDkLen}, got ${dkLen}`);
    if (!canXOF && dkLen > outputLen)
      throw new RangeError(`"opts.dkLen" expected <= ${outputLen}, got ${dkLen}`);
    outOpts.dkLen = dkLen;
  }
  if (outPos !== void 0) {
    anumber(outPos, "opts.outPos");
    outOpts.outPos = outPos;
  }
  if (out !== void 0) {
    abytes(out, void 0, "output");
    const len = dkLen === void 0 ? outputLen : dkLen;
    const pos = outPos === void 0 ? 0 : outPos;
    if (pos + len > out.length)
      throw new RangeError("out/outPos too small");
    outOpts.out = out;
  } else if (outPos !== void 0 && outPos > 0) {
    throw new RangeError("out/outPos too small");
  }
  return outOpts;
};
async function streamHash(create, outputLen, canXOF, input, opts, minDkLen = 0) {
  if (typeof input !== "object" || input === null)
    throw new TypeError("expected ReadableStream or AsyncIterable");
  const isReadable = typeof input.getReader === "function";
  const isAsyncIterable = !isReadable && typeof input[Symbol.asyncIterator] === "function";
  if (!isReadable && !isAsyncIterable)
    throw new TypeError("expected ReadableStream or AsyncIterable");
  const raw = opts === void 0 || isBytes(opts) ? {} : aobject(opts, "opts");
  const signal = checkSignal(Object.hasOwn(raw, "signal") ? raw.signal : void 0);
  const digestOpts = checkStreamOutput(raw, outputLen, canXOF, minDkLen);
  if (signal?.aborted)
    throw abortReason(signal);
  const h = create(opts);
  let onAbort;
  let abortPromise;
  if (signal) {
    abortPromise = new Promise((_, reject) => {
      onAbort = () => reject(abortReason(signal));
      signal.addEventListener("abort", onAbort, { once: true });
    });
    abortPromise.catch(() => {
    });
  }
  let reader;
  let iterator;
  let finished = false;
  let sourceErrored = false;
  let abortedDuringRead = false;
  let cancelReason;
  try {
    if (isReadable) {
      reader = input.getReader();
      while (true) {
        if (signal?.aborted) {
          cancelReason = abortReason(signal);
          throw cancelReason;
        }
        let res;
        try {
          const next = reader.read();
          if (abortPromise)
            next.catch(() => {
            });
          res = await (abortPromise ? Promise.race([next, abortPromise]) : next);
        } catch (err) {
          if (signal?.aborted) {
            abortedDuringRead = true;
            cancelReason = err;
          } else {
            sourceErrored = true;
          }
          throw err;
        }
        if (res.done) {
          finished = true;
          break;
        }
        if (signal?.aborted) {
          cancelReason = abortReason(signal);
          throw cancelReason;
        }
        h.update(res.value);
      }
    } else {
      iterator = input[Symbol.asyncIterator]();
      while (true) {
        if (signal?.aborted) {
          cancelReason = abortReason(signal);
          throw cancelReason;
        }
        let res;
        try {
          const next = Promise.resolve(iterator.next());
          if (abortPromise)
            next.catch(() => {
            });
          res = await (abortPromise ? Promise.race([next, abortPromise]) : next);
        } catch (err) {
          if (signal?.aborted) {
            abortedDuringRead = true;
            cancelReason = err;
          } else {
            sourceErrored = true;
          }
          throw err;
        }
        if (res.done) {
          finished = true;
          break;
        }
        if (signal?.aborted) {
          cancelReason = abortReason(signal);
          throw cancelReason;
        }
        h.update(res.value);
      }
    }
    if (signal?.aborted) {
      cancelReason = abortReason(signal);
      throw cancelReason;
    }
    return h.digest(digestOpts);
  } catch (err) {
    if (cancelReason === void 0)
      cancelReason = err;
    throw err;
  } finally {
    if (signal && onAbort)
      signal.removeEventListener("abort", onAbort);
    h.destroy();
    if (reader) {
      if (!finished && !sourceErrored) {
        try {
          await reader.cancel(cancelReason);
        } catch {
        }
      }
      try {
        reader.releaseLock();
      } catch {
      }
    } else if (iterator && !finished && !sourceErrored && typeof iterator.return === "function") {
      try {
        const ret = Promise.resolve(iterator.return());
        if (abortedDuringRead)
          ret.catch(() => {
          });
        else
          await ret;
      } catch {
      }
    }
  }
}
var K12_CHUNK_LEN = 8192;
var K12_EMPTY = /* @__PURE__ */ Uint8Array.of();
var K12_ZERO = /* @__PURE__ */ Uint8Array.of(0);
var K12_TREE = /* @__PURE__ */ Uint8Array.from([3, 0, 0, 0, 0, 0, 0, 0]);
var K12_FINAL = /* @__PURE__ */ Uint8Array.from([255, 255]);
function rightEncodeK12(n) {
  if (n === 0)
    return K12_ZERO;
  const res = [];
  for (let x = n; x > 0; x = Math.floor(x / 256))
    res.unshift(x % 256);
  res.push(res.length);
  return Uint8Array.from(res);
}
function mkKTHash(modFn, def, platform) {
  const { outputLen, blockLen: rate, canXOF = true, oid } = def;
  const minDkLen = def.minDkLen ?? 1;
  const shortMaxLen = def.shortMaxLen ?? rate - 2;
  let hashImpl;
  let hashAsyncImpl;
  let chunksImpl;
  let chunksAsyncImpl;
  let parallelImpl;
  let parallelAsyncImpl;
  let createImpl;
  let inited = false;
  function lazyInit() {
    if (inited)
      throw new Error("second lazyInit call");
    const mod = modFn();
    inited = true;
    mod.initKeccak();
    const { processLeaves, processLeaves_start, _worker_join, absorbPartial, absorbLeaf, absorbCVs, finalizeSponge, flushLeaf, squeezeBlocks, processParallelSmall, reset } = mod;
    const BUFFER = mod.segments.buffer;
    const BUF32 = new Int32Array(BUFFER.buffer, BUFFER.byteOffset, BUFFER.byteLength >>> 2);
    const STATE_CHUNKS = mod.segments.state_chunks;
    const STATE0 = STATE_CHUNKS[0];
    const LEAF = mod.segments.leaf;
    const isWasm = platform === "wasm" || platform === "wasm_threads";
    const digestShort = isWasm && typeof mod.digestShort === "function" ? mod.digestShort : void 0;
    const wipeWords32 = Math.ceil(outputLen / 8) * 2;
    const maxLeaves = Math.floor(BUFFER.length / K12_CHUNK_LEN);
    const halfLeaves = maxLeaves >> 1;
    const maxOutBlocks = Math.floor(BUFFER.length / rate);
    function checkPers(opts) {
      if (!opts || isBytes(opts))
        return K12_EMPTY;
      const p = Object.hasOwn(opts, "personalization") ? opts.personalization : void 0;
      if (p === void 0)
        return K12_EMPTY;
      abytes(p, void 0, "personalization");
      return p;
    }
    function checkOutputOpts(o = {}, bytes, defaultLen = outputLen) {
      const raw = isBytes(o) ? {} : o || {};
      const length = Object.hasOwn(raw, "dkLen") ? raw.dkLen : void 0;
      const rawOut = Object.hasOwn(raw, "out") ? raw.out : void 0;
      const rawOutPos = Object.hasOwn(raw, "outPos") ? raw.outPos : void 0;
      if (length !== void 0)
        anumber(length, "opts.dkLen");
      if (rawOutPos !== void 0)
        anumber(rawOutPos, "opts.outPos");
      if (rawOut !== void 0)
        abytes(rawOut, void 0, "output");
      if (bytes !== void 0)
        anumber(bytes, "xof.bytes");
      const dkLen = bytes !== void 0 ? bytes : length === void 0 ? defaultLen : length;
      if (bytes === void 0 && dkLen < minDkLen)
        throw new RangeError(`"opts.dkLen" must be >= ${minDkLen}, got ${dkLen}`);
      const out = rawOut || new Uint8Array(dkLen);
      const outPos = rawOutPos === void 0 ? 0 : rawOutPos;
      if (outPos < 0 || outPos + dkLen > out.length)
        throw new RangeError("out/outPos too small");
      return { dkLen, out, outPos };
    }
    function squeezeSlot(slot, out, outPos, dkLen, bufByteOff = 0, capBlocks = maxOutBlocks) {
      const bufOffU64 = bufByteOff >>> 3;
      const blocksTotal = Math.ceil(dkLen / rate);
      let produced = 0;
      let blocksLeft = blocksTotal;
      let maxWritten = 0;
      while (blocksLeft > 0) {
        const takeBlocks = blocksLeft > capBlocks ? capBlocks : blocksLeft;
        const isLast = blocksLeft === takeBlocks ? 1 : 0;
        squeezeBlocks(slot, bufOffU64, takeBlocks, isLast);
        const emitted = takeBlocks * rate;
        const need = dkLen - produced;
        const takeBytes = need < emitted ? need : emitted;
        copyFast(out, outPos + produced, BUFFER, bufByteOff, takeBytes);
        if (emitted > maxWritten)
          maxWritten = emitted;
        produced += takeBytes;
        blocksLeft -= takeBlocks;
      }
      return maxWritten;
    }
    function runContiguousLeaves(src, pos, count) {
      if (count <= 0)
        return;
      if (processLeaves_start && _worker_join && halfLeaves >= 2 && count > halfLeaves) {
        let rem2 = count;
        let curHalf = 0;
        let inFlight = 0;
        let hasPending = false;
        let pendingOff = 0;
        let pendingCnt = 0;
        try {
          while (rem2 > 0) {
            const take = rem2 > halfLeaves ? halfLeaves : rem2;
            const leafOff = curHalf * halfLeaves;
            copyFast(BUFFER, leafOff * K12_CHUNK_LEN, src, pos, take * K12_CHUNK_LEN);
            if (hasPending) {
              if (inFlight) {
                _worker_join(inFlight);
                inFlight = 0;
              }
              absorbCVs(0, pendingOff, pendingCnt);
              hasPending = false;
            }
            if (rem2 > take) {
              inFlight = processLeaves_start(0, take, 1, leafOff);
              pendingOff = leafOff;
              pendingCnt = take;
              hasPending = true;
            } else {
              processLeaves(0, take, 1, leafOff);
              absorbCVs(0, leafOff, take);
            }
            pos += take * K12_CHUNK_LEN;
            rem2 -= take;
            curHalf ^= 1;
          }
        } finally {
          if (inFlight)
            _worker_join(inFlight);
        }
        return;
      }
      let rem = count;
      while (rem > 0) {
        const take = rem > maxLeaves ? maxLeaves : rem;
        copyFast(BUFFER, 0, src, pos, take * K12_CHUNK_LEN);
        processLeaves(0, take, 1, 0);
        absorbCVs(0, 0, take);
        pos += take * K12_CHUNK_LEN;
        rem -= take;
      }
    }
    function drainPartsAsLeaves(parts) {
      let total = 0;
      for (let i = 0; i < parts.length; i++)
        total += parts[i].length;
      if (total === 0)
        return 0;
      let leavesDone = 0;
      let pIdx = 0;
      let pOff = 0;
      let rem = total;
      const capBytes = maxLeaves * K12_CHUNK_LEN;
      while (rem >= K12_CHUNK_LEN) {
        const fullLeaves = Math.min(maxLeaves, Math.floor(rem / K12_CHUNK_LEN));
        const takeBytes = Math.min(fullLeaves * K12_CHUNK_LEN, capBytes);
        let written = 0;
        while (written < takeBytes) {
          const cur = parts[pIdx];
          const avail = cur.length - pOff;
          const n = takeBytes - written < avail ? takeBytes - written : avail;
          copyFast(BUFFER, written, cur, pOff, n);
          written += n;
          pOff += n;
          if (pOff === cur.length) {
            pIdx++;
            pOff = 0;
          }
        }
        processLeaves(0, fullLeaves, 1, 0);
        absorbCVs(0, 0, fullLeaves);
        leavesDone += fullLeaves;
        rem -= takeBytes;
      }
      if (rem > 0) {
        let written = 0;
        while (written < rem) {
          const cur = parts[pIdx];
          const avail = cur.length - pOff;
          const n = rem - written < avail ? rem - written : avail;
          copyFast(BUFFER, written, cur, pOff, n);
          written += n;
          pOff += n;
          if (pOff === cur.length) {
            pIdx++;
            pOff = 0;
          }
        }
        absorbLeaf(0, rem);
        flushLeaf(0);
        leavesDone++;
      }
      return leavesDone;
    }
    function hashOne(msg, pers, out, outPos, dkLen) {
      const persEnc = rightEncodeK12(pers.length);
      const totalLen = msg.length + pers.length + persEnc.length;
      let written = BUFFER.length;
      let clearCvs = maxLeaves;
      try {
        if (totalLen <= K12_CHUNK_LEN) {
          if (msg.length)
            copyFast(BUFFER, 0, msg, 0, msg.length);
          if (pers.length)
            copyFast(BUFFER, msg.length, pers, 0, pers.length);
          BUFFER.set(persEnc, msg.length + pers.length);
          absorbPartial(0, 0, totalLen);
          finalizeSponge(0, 7);
          written = squeezeSlot(0, out, outPos, dkLen);
          clearCvs = 0;
          return;
        }
        let totalLeaves = 0;
        if (msg.length >= K12_CHUNK_LEN) {
          copyFast(BUFFER, 0, msg, 0, K12_CHUNK_LEN);
          BUFFER.set(K12_TREE, K12_CHUNK_LEN);
          absorbPartial(0, 0, K12_CHUNK_LEN + 8);
          const msgAfter = msg.length - K12_CHUNK_LEN;
          const fullMsgLeaves = Math.floor(msgAfter / K12_CHUNK_LEN);
          if (fullMsgLeaves > 0) {
            runContiguousLeaves(msg, K12_CHUNK_LEN, fullMsgLeaves);
            totalLeaves += fullMsgLeaves;
          }
          const msgTailStart = K12_CHUNK_LEN + fullMsgLeaves * K12_CHUNK_LEN;
          const tailParts = [];
          if (msgTailStart < msg.length)
            tailParts.push(msg.subarray(msgTailStart));
          if (pers.length)
            tailParts.push(pers);
          tailParts.push(persEnc);
          totalLeaves += drainPartsAsLeaves(tailParts);
        } else {
          const all = pers.length ? [msg, pers, persEnc] : [msg, persEnc];
          let pIdx = 0;
          let pOff = 0;
          let s0Written = 0;
          while (s0Written < K12_CHUNK_LEN) {
            const cur = all[pIdx];
            const avail = cur.length - pOff;
            const n = K12_CHUNK_LEN - s0Written < avail ? K12_CHUNK_LEN - s0Written : avail;
            copyFast(BUFFER, s0Written, cur, pOff, n);
            s0Written += n;
            pOff += n;
            if (pOff === cur.length) {
              pIdx++;
              pOff = 0;
            }
          }
          BUFFER.set(K12_TREE, K12_CHUNK_LEN);
          absorbPartial(0, 0, K12_CHUNK_LEN + 8);
          const tailParts = [];
          if (pIdx < all.length) {
            if (pOff < all[pIdx].length)
              tailParts.push(all[pIdx].subarray(pOff));
            for (let k = pIdx + 1; k < all.length; k++)
              tailParts.push(all[k]);
          }
          totalLeaves += drainPartsAsLeaves(tailParts);
        }
        const nEnc = rightEncodeK12(totalLeaves);
        BUFFER.set(nEnc, 0);
        BUFFER.set(K12_FINAL, nEnc.length);
        absorbPartial(0, 0, nEnc.length + 2);
        finalizeSponge(0, 6);
        written = squeezeSlot(0, out, outPos, dkLen);
        clearCvs = 0;
      } finally {
        reset(0, 1, written, clearCvs);
      }
    }
    function hashParts(parts, pers, out, outPos, dkLen) {
      const persEnc = rightEncodeK12(pers.length);
      const all = [];
      let totalLen = 0;
      for (let i = 0; i < parts.length; i++) {
        if (parts[i].length) {
          all.push(parts[i]);
          totalLen += parts[i].length;
        }
      }
      if (pers.length) {
        all.push(pers);
        totalLen += pers.length;
      }
      all.push(persEnc);
      totalLen += persEnc.length;
      let written = BUFFER.length;
      let clearCvs = maxLeaves;
      try {
        if (totalLen <= K12_CHUNK_LEN) {
          let off = 0;
          for (let i = 0; i < all.length; i++) {
            copyFast(BUFFER, off, all[i], 0, all[i].length);
            off += all[i].length;
          }
          absorbPartial(0, 0, totalLen);
          finalizeSponge(0, 7);
          written = squeezeSlot(0, out, outPos, dkLen);
          clearCvs = 0;
          return;
        }
        let pIdx = 0;
        let pOff = 0;
        let s0Written = 0;
        while (s0Written < K12_CHUNK_LEN) {
          const cur = all[pIdx];
          const avail = cur.length - pOff;
          const n = K12_CHUNK_LEN - s0Written < avail ? K12_CHUNK_LEN - s0Written : avail;
          copyFast(BUFFER, s0Written, cur, pOff, n);
          s0Written += n;
          pOff += n;
          if (pOff === cur.length) {
            pIdx++;
            pOff = 0;
          }
        }
        BUFFER.set(K12_TREE, K12_CHUNK_LEN);
        absorbPartial(0, 0, K12_CHUNK_LEN + 8);
        const tailParts = [];
        if (pIdx < all.length) {
          if (pOff < all[pIdx].length)
            tailParts.push(all[pIdx].subarray(pOff));
          for (let k = pIdx + 1; k < all.length; k++)
            tailParts.push(all[k]);
        }
        const totalLeaves = drainPartsAsLeaves(tailParts);
        const nEnc = rightEncodeK12(totalLeaves);
        BUFFER.set(nEnc, 0);
        BUFFER.set(K12_FINAL, nEnc.length);
        absorbPartial(0, 0, nEnc.length + 2);
        finalizeSponge(0, 6);
        written = squeezeSlot(0, out, outPos, dkLen);
        clearCvs = 0;
      } finally {
        reset(0, 1, written, clearCvs);
      }
    }
    class KTStream {
      canXOF;
      blockLen;
      outputLen;
      finalState;
      leafState;
      squeezeBuf;
      squeezePos;
      chunkPos;
      chunksDone;
      inTree;
      leafActive;
      personalization;
      finished;
      destroyed;
      constructor(outLen, pers) {
        this.canXOF = !!canXOF;
        this.blockLen = rate;
        this.outputLen = outLen;
        this.finalState = new Uint8Array(STATE0.length);
        this.leafState = void 0;
        this.squeezeBuf = new Uint8Array(rate);
        this.squeezePos = rate;
        this.chunkPos = 0;
        this.chunksDone = 0;
        this.inTree = false;
        this.leafActive = false;
        this.personalization = pers.length ? copyBytes(pers) : K12_EMPTY;
        this.finished = false;
        this.destroyed = false;
      }
      restore() {
        copyFast(STATE0, 0, this.finalState, 0, STATE0.length);
        if (this.leafActive && this.leafState)
          copyFast(LEAF, 0, this.leafState, 0, LEAF.length);
      }
      save() {
        copyFast(this.finalState, 0, STATE0, 0, STATE0.length);
        if (this.leafActive) {
          if (!this.leafState)
            this.leafState = new Uint8Array(LEAF.length);
          copyFast(this.leafState, 0, LEAF, 0, LEAF.length);
        } else if (this.leafState) {
          this.leafState.fill(0);
        }
      }
      absorbLoaded(data) {
        let pos = 0;
        const len = data.length;
        while (pos < len) {
          if (this.chunkPos === K12_CHUNK_LEN) {
            if (!this.inTree) {
              BUFFER.set(K12_TREE, 0);
              absorbPartial(0, 0, 8);
              this.inTree = true;
              this.chunkPos = 0;
            } else if (this.leafActive) {
              flushLeaf(0);
              this.leafActive = false;
              this.chunksDone++;
              this.chunkPos = 0;
            }
          }
          if (!this.inTree) {
            const take = Math.min(K12_CHUNK_LEN - this.chunkPos, len - pos);
            copyFast(BUFFER, 0, data, pos, take);
            absorbPartial(0, 0, take);
            this.chunkPos += take;
            pos += take;
          } else if (this.chunkPos === 0 && len - pos >= K12_CHUNK_LEN) {
            const fullLeaves = Math.floor((len - pos) / K12_CHUNK_LEN);
            runContiguousLeaves(data, pos, fullLeaves);
            this.chunksDone += fullLeaves;
            pos += fullLeaves * K12_CHUNK_LEN;
          } else {
            const take = Math.min(K12_CHUNK_LEN - this.chunkPos, len - pos);
            copyFast(BUFFER, 0, data, pos, take);
            absorbLeaf(0, take);
            this.leafActive = true;
            this.chunkPos += take;
            pos += take;
            if (this.chunkPos === K12_CHUNK_LEN) {
              flushLeaf(0);
              this.leafActive = false;
              this.chunksDone++;
              this.chunkPos = 0;
            }
          }
        }
      }
      update(msg) {
        abytes(msg);
        if (this.destroyed)
          throw new Error("Hash instance has been destroyed");
        if (this.finished)
          throw new Error("Hash#digest() has already been called");
        if (msg.length === 0)
          return this;
        let written = BUFFER.length;
        let clearCvs = maxLeaves;
        try {
          this.restore();
          this.absorbLoaded(msg);
          this.save();
          written = 0;
          clearCvs = 0;
        } finally {
          reset(0, 1, written, clearCvs);
        }
        return this;
      }
      finishLoaded() {
        if (this.finished)
          throw new Error("Hash#digest() has already been called");
        this.finished = true;
        if (this.personalization.length)
          this.absorbLoaded(this.personalization);
        this.absorbLoaded(rightEncodeK12(this.personalization.length));
        if (this.inTree) {
          if (this.leafActive) {
            flushLeaf(0);
            this.leafActive = false;
            this.chunksDone++;
          }
          const nEnc = rightEncodeK12(this.chunksDone);
          BUFFER.set(nEnc, 0);
          BUFFER.set(K12_FINAL, nEnc.length);
          absorbPartial(0, 0, nEnc.length + 2);
          finalizeSponge(0, 6);
        } else {
          finalizeSponge(0, 7);
        }
        this.squeezePos = rate;
      }
      digest(opts = {}) {
        if (this.destroyed)
          throw new Error("Hash instance has been destroyed");
        if (this.finished)
          throw new Error("Hash#digest() has already been called");
        const outChecked = checkOutputOpts(opts, void 0, this.outputLen);
        let written = BUFFER.length;
        let clearCvs = maxLeaves;
        try {
          this.restore();
          this.finishLoaded();
          written = squeezeSlot(0, outChecked.out, outChecked.outPos, outChecked.dkLen);
          clearCvs = 0;
          this.destroy();
          return outChecked.out;
        } finally {
          reset(0, 1, written, clearCvs);
        }
      }
      xof(bytes, opts = {}) {
        if (!canXOF)
          throw new Error("XOF is not possible for this instance");
        if (this.destroyed)
          throw new Error("Hash instance has been destroyed");
        const outChecked = checkOutputOpts(opts, bytes);
        let written = BUFFER.length;
        let clearCvs = maxLeaves;
        try {
          this.restore();
          if (!this.finished)
            this.finishLoaded();
          const { out, outPos } = outChecked;
          let maxW = 0;
          for (let pos = 0; pos < bytes; ) {
            if (this.squeezePos >= rate) {
              squeezeBlocks(0, 0, 1, 0);
              maxW = rate;
              copyFast(this.squeezeBuf, 0, BUFFER, 0, rate);
              this.squeezePos = 0;
            }
            const take = rate - this.squeezePos < bytes - pos ? rate - this.squeezePos : bytes - pos;
            copyFast(out, outPos + pos, this.squeezeBuf, this.squeezePos, take);
            this.squeezePos += take;
            pos += take;
          }
          this.save();
          written = maxW;
          clearCvs = 0;
          return out;
        } finally {
          reset(0, 1, written, clearCvs);
        }
      }
      digestInto(buf) {
        abytes(buf, void 0, "output");
        if (buf.length < this.outputLen)
          throw new RangeError("digestInto() expects output buffer of length at least " + this.outputLen);
        this.digest({ out: buf.subarray(0, this.outputLen), dkLen: this.outputLen });
      }
      xofInto(buf) {
        return this.xof(buf.length, { out: buf });
      }
      destroy() {
        this.destroyed = true;
        this.finalState.fill(0);
        if (this.leafState)
          this.leafState.fill(0);
        this.squeezeBuf.fill(0);
        if (this.personalization !== K12_EMPTY) {
          this.personalization.fill(0);
          this.personalization = K12_EMPTY;
        }
      }
      _cloneInto(to) {
        if (this.destroyed)
          throw new Error("Hash instance has been destroyed");
        const dst = to || new KTStream(this.outputLen, K12_EMPTY);
        if (!(dst instanceof KTStream))
          throw new Error("wrong instance");
        dst.blockLen = this.blockLen;
        dst.outputLen = this.outputLen;
        dst.canXOF = this.canXOF;
        copyFast(dst.finalState, 0, this.finalState, 0, this.finalState.length);
        if (this.leafActive && this.leafState) {
          if (!dst.leafState)
            dst.leafState = new Uint8Array(this.leafState.length);
          copyFast(dst.leafState, 0, this.leafState, 0, this.leafState.length);
        } else if (dst.leafState) {
          dst.leafState.fill(0);
        }
        copyFast(dst.squeezeBuf, 0, this.squeezeBuf, 0, rate);
        dst.squeezePos = this.squeezePos;
        dst.chunkPos = this.chunkPos;
        dst.chunksDone = this.chunksDone;
        dst.inTree = this.inTree;
        dst.leafActive = this.leafActive;
        dst.finished = this.finished;
        dst.destroyed = this.destroyed;
        if (this.personalization === K12_EMPTY) {
          if (dst.personalization !== K12_EMPTY)
            dst.personalization.fill(0);
          dst.personalization = K12_EMPTY;
        } else if (dst.personalization === K12_EMPTY || dst.personalization.length !== this.personalization.length) {
          if (dst.personalization !== K12_EMPTY)
            dst.personalization.fill(0);
          dst.personalization = copyBytes(this.personalization);
        } else {
          dst.personalization.set(this.personalization);
        }
        return dst;
      }
      clone() {
        return this._cloneInto();
      }
    }
    const hashSync = (msg, opts) => {
      abytes(msg);
      if (opts === void 0) {
        const out = new Uint8Array(outputLen);
        hashOne(msg, K12_EMPTY, out, 0, outputLen);
        return out;
      }
      const outChecked = checkOutputOpts(opts);
      const pers = checkPers(opts);
      hashOne(msg, pers, outChecked.out, outChecked.outPos, outChecked.dkLen);
      return outChecked.out;
    };
    const chunksSync = (parts, opts = {}) => {
      if (!Array.isArray(parts))
        throw new Error("expected array of messages");
      for (let i = 0; i < parts.length; i++)
        abytes(parts[i]);
      const outChecked = checkOutputOpts(opts);
      const pers = checkPers(opts);
      hashParts(parts, pers, outChecked.out, outChecked.outPos, outChecked.dkLen);
      return outChecked.out;
    };
    const halfOutBlocks = Math.floor(halfLeaves * K12_CHUNK_LEN / rate);
    function finishPrehashedMsg(msg, pers, persEnc, msgLeaves, cvOff, tmpByteOff, out, dkLen) {
      copyFast(BUFFER, tmpByteOff, msg, 0, K12_CHUNK_LEN);
      BUFFER.set(K12_TREE, tmpByteOff + K12_CHUNK_LEN);
      absorbPartial(0, tmpByteOff, K12_CHUNK_LEN + 8);
      absorbCVs(0, cvOff, msgLeaves);
      let totalLeaves = msgLeaves;
      const tailStart = K12_CHUNK_LEN + msgLeaves * K12_CHUNK_LEN;
      const tailRem = msg.length - tailStart;
      const totalTail = tailRem + pers.length + persEnc.length;
      if (totalTail <= K12_CHUNK_LEN) {
        if (tailRem)
          copyFast(BUFFER, tmpByteOff, msg, tailStart, tailRem);
        if (pers.length)
          copyFast(BUFFER, tmpByteOff + tailRem, pers, 0, pers.length);
        BUFFER.set(persEnc, tmpByteOff + tailRem + pers.length);
        absorbLeaf(tmpByteOff, totalTail);
        flushLeaf(0);
        totalLeaves++;
      } else {
        const parts = [];
        if (tailRem)
          parts.push(msg.subarray(tailStart));
        if (pers.length)
          parts.push(pers);
        parts.push(persEnc);
        let pIdx = 0;
        let pOff = 0;
        let rem = totalTail;
        while (rem > 0) {
          const take = rem < K12_CHUNK_LEN ? rem : K12_CHUNK_LEN;
          let w = 0;
          while (w < take) {
            const cur = parts[pIdx];
            const avail = cur.length - pOff;
            const n = take - w < avail ? take - w : avail;
            copyFast(BUFFER, tmpByteOff + w, cur, pOff, n);
            w += n;
            pOff += n;
            if (pOff === cur.length) {
              pIdx++;
              pOff = 0;
            }
          }
          absorbLeaf(tmpByteOff, take);
          flushLeaf(0);
          totalLeaves++;
          rem -= take;
        }
      }
      const nEnc = rightEncodeK12(totalLeaves);
      BUFFER.set(nEnc, tmpByteOff);
      BUFFER.set(K12_FINAL, tmpByteOff + nEnc.length);
      absorbPartial(0, tmpByteOff, nEnc.length + 2);
      finalizeSponge(0, 6);
      const written = squeezeSlot(0, out, 0, dkLen, tmpByteOff, halfOutBlocks);
      BUFFER.fill(0, tmpByteOff, tmpByteOff + written);
      reset(0, 1, 0, 0);
    }
    const parallelGroups = (msgs, pers, outChecked) => {
      const count = msgs.length;
      if (count === 0)
        return outChecked.out;
      const persEnc = rightEncodeK12(pers.length);
      const sTailLen = pers.length + persEnc.length;
      let i = 0;
      while (i < count) {
        const msgLen = msgs[i].length;
        const sLen = msgLen + sTailLen;
        if (sLen <= K12_CHUNK_LEN && count - i > 1) {
          const blocks = Math.floor(sLen / rate) + 1;
          const strideBytes = blocks * rate;
          const maxGroup = Math.min(STATE_CHUNKS.length, Math.floor(BUFFER.length / strideBytes), count - i);
          let groupLen = 1;
          while (groupLen < maxGroup && msgs[i + groupLen].length === msgLen)
            groupLen++;
          if (groupLen > 1) {
            let written = groupLen * strideBytes;
            try {
              for (let j = 0; j < groupLen; j++) {
                const base2 = j * strideBytes;
                const m = msgs[i + j];
                if (msgLen)
                  copyFast(BUFFER, base2, m, 0, msgLen);
                if (pers.length)
                  copyFast(BUFFER, base2 + msgLen, pers, 0, pers.length);
                BUFFER.set(persEnc, base2 + msgLen + pers.length);
                BUFFER.fill(0, base2 + sLen, base2 + strideBytes);
                BUFFER[base2 + sLen] ^= 7;
                BUFFER[base2 + strideBytes - 1] ^= 128;
              }
              processParallelSmall(0, groupLen, blocks, blocks);
              let maxW = 0;
              for (let j = 0; j < groupLen; j++) {
                const w = squeezeSlot(j, outChecked.out[i + j], 0, outChecked.dkLen);
                if (w > maxW)
                  maxW = w;
              }
              written = maxW;
            } finally {
              reset(0, groupLen, written, 0);
            }
            i += groupLen;
            continue;
          }
        }
        const msgLeaves = msgLen >= K12_CHUNK_LEN ? Math.floor((msgLen - K12_CHUNK_LEN) / K12_CHUNK_LEN) : 0;
        const perHalf = msgLeaves > 0 ? Math.floor(halfLeaves / msgLeaves) : 0;
        if (perHalf >= 2 && halfLeaves >= 2 && count - i > 1) {
          let runEnd = i + 1;
          while (runEnd < count && msgs[runEnd].length === msgLen)
            runEnd++;
          if (runEnd - i > 1) {
            let pos = i;
            let curHalf = 0;
            let inFlight = 0;
            let hasPending = false;
            let pendingStart = 0;
            let pendingG = 0;
            let pendingOff = 0;
            let cleanExit = false;
            const useSplit = !!(processLeaves_start && _worker_join);
            try {
              while (pos < runEnd) {
                const g = Math.min(perHalf, runEnd - pos);
                const leafOff = curHalf * halfLeaves;
                const totalLeaves = g * msgLeaves;
                for (let k = 0; k < g; k++) {
                  copyFast(BUFFER, (leafOff + k * msgLeaves) * K12_CHUNK_LEN, msgs[pos + k], K12_CHUNK_LEN, msgLeaves * K12_CHUNK_LEN);
                }
                if (hasPending) {
                  if (inFlight) {
                    _worker_join(inFlight);
                    inFlight = 0;
                  }
                  const prevStart = pendingStart;
                  const prevG = pendingG;
                  const prevOff = pendingOff;
                  hasPending = false;
                  if (useSplit && pos + g < runEnd) {
                    inFlight = processLeaves_start(0, totalLeaves, 1, leafOff);
                    pendingStart = pos;
                    pendingG = g;
                    pendingOff = leafOff;
                    hasPending = true;
                  }
                  const prevByteOff = prevOff * K12_CHUNK_LEN;
                  for (let k = 0; k < prevG; k++) {
                    finishPrehashedMsg(msgs[prevStart + k], pers, persEnc, msgLeaves, prevOff + k * msgLeaves, prevByteOff, outChecked.out[prevStart + k], outChecked.dkLen);
                  }
                  if (!hasPending) {
                    processLeaves(0, totalLeaves, 1, leafOff);
                    const curByteOff = leafOff * K12_CHUNK_LEN;
                    for (let k = 0; k < g; k++) {
                      finishPrehashedMsg(msgs[pos + k], pers, persEnc, msgLeaves, leafOff + k * msgLeaves, curByteOff, outChecked.out[pos + k], outChecked.dkLen);
                    }
                  }
                } else if (useSplit && pos + g < runEnd) {
                  inFlight = processLeaves_start(0, totalLeaves, 1, leafOff);
                  pendingStart = pos;
                  pendingG = g;
                  pendingOff = leafOff;
                  hasPending = true;
                } else {
                  processLeaves(0, totalLeaves, 1, leafOff);
                  const curByteOff = leafOff * K12_CHUNK_LEN;
                  for (let k = 0; k < g; k++) {
                    finishPrehashedMsg(msgs[pos + k], pers, persEnc, msgLeaves, leafOff + k * msgLeaves, curByteOff, outChecked.out[pos + k], outChecked.dkLen);
                  }
                }
                pos += g;
                curHalf ^= 1;
              }
              if (hasPending) {
                if (inFlight) {
                  _worker_join(inFlight);
                  inFlight = 0;
                }
                const prevByteOff = pendingOff * K12_CHUNK_LEN;
                for (let k = 0; k < pendingG; k++) {
                  finishPrehashedMsg(msgs[pendingStart + k], pers, persEnc, msgLeaves, pendingOff + k * msgLeaves, prevByteOff, outChecked.out[pendingStart + k], outChecked.dkLen);
                }
              }
              cleanExit = true;
            } finally {
              if (inFlight)
                _worker_join(inFlight);
              if (!cleanExit)
                reset(0, 1, BUFFER.length, maxLeaves);
            }
            i = runEnd;
            continue;
          }
        }
        hashOne(msgs[i], pers, outChecked.out[i], 0, outChecked.dkLen);
        i++;
      }
      return outChecked.out;
    };
    const parallelSync = (msgs, opts = {}) => {
      if (!Array.isArray(msgs))
        throw new Error("expected array of messages");
      const groupCap = STATE_CHUNKS.length;
      for (let i = 0; i < msgs.length; i += groupCap) {
        const groupLen = Math.min(groupCap, msgs.length - i);
        for (let j = 0; j < groupLen; j++)
          if (!isBytes(msgs[i + j]))
            throw new Error(`expected Uint8Array, got type=${typeof msgs[i + j]}`);
        for (let j = 1; j < groupLen; j++) {
          if (msgs[i + j].length !== msgs[i].length)
            throw new Error("different sizes inside chunk");
        }
      }
      const checked = checkParallelOutput(opts, msgs, outputLen, canXOF, minDkLen);
      const pers = checkPers(opts);
      if (!checked.defer)
        return parallelGroups(msgs, pers, checked);
      const tmp = checked.out.map(() => new Uint8Array(checked.dkLen));
      try {
        parallelGroups(msgs, pers, { dkLen: checked.dkLen, out: tmp });
        for (let i = 0; i < tmp.length; i++)
          checked.out[i].set(tmp[i]);
        return checked.out;
      } finally {
        for (const d of tmp)
          d.fill(0);
      }
    };
    const setupTick = (setup, total, opts) => {
      const rawSetup = setup;
      const rawOpts = opts;
      return !rawSetup.isAsync ? !rawOpts?.onProgress ? (rawSetup({ total: 0 }), (_inc) => false) : rawSetup({ total, onProgress: rawOpts.onProgress }) : rawSetup({
        total,
        asyncTick: rawOpts?.asyncTick,
        onProgress: rawOpts?.onProgress,
        nextTick: rawOpts?.nextTick
      });
    };
    const hashRun = mkAsync(function* (setup, msg, opts = {}) {
      const setupMode = setup;
      if (!setupMode.isAsync && !opts?.onProgress)
        return hashSync(msg, opts);
      const tick = setupTick(setupMode, msg.length, opts);
      const out = hashSync(msg, opts);
      if ((setupMode.isAsync || !!opts?.onProgress) && tick(msg.length))
        yield;
      return out;
    });
    const chunksRun = mkAsync(function* (setup, parts, opts = {}) {
      const setupMode = setup;
      if (!setupMode.isAsync && !opts?.onProgress)
        return chunksSync(parts, opts);
      let total = 0;
      for (const p of parts)
        total += p.length;
      const tick = setupTick(setupMode, total, opts);
      const out = chunksSync(parts, opts);
      if ((setupMode.isAsync || !!opts?.onProgress) && tick(total))
        yield;
      return out;
    });
    const parallelRun = mkAsync(function* (setup, parts, opts = {}) {
      const setupMode = setup;
      if (!setupMode.isAsync && !opts?.onProgress)
        return parallelSync(parts, opts);
      let total = 0;
      for (const p of parts)
        total += p.length;
      const tick = setupTick(setupMode, total, opts);
      const out = parallelSync(parts, opts);
      if ((setupMode.isAsync || !!opts?.onProgress) && tick(total))
        yield;
      return out;
    });
    hashImpl = digestShort ? (msg, opts) => {
      if (opts === void 0 && msg instanceof Uint8Array && msg.length <= shortMaxLen) {
        const len = msg.length;
        if (len)
          BUFFER.set(msg, 0);
        digestShort(len);
        const out = new Uint8Array(outputLen);
        for (let i = 0; i < outputLen; i++)
          out[i] = BUFFER[i];
        for (let i = 0; i < wipeWords32; i++)
          BUF32[i] = 0;
        return out;
      }
      return hashSync(msg, opts);
    } : (msg, opts) => hashSync(msg, opts);
    hashAsyncImpl = async (msg, opts) => hashRun.async(msg, opts || {});
    chunksImpl = (parts, opts = {}) => chunksSync(parts, opts);
    chunksAsyncImpl = async (parts, opts) => chunksRun.async(parts, opts || {});
    parallelImpl = (parts, opts = {}) => parallelSync(parts, opts);
    parallelAsyncImpl = async (parts, opts) => parallelRun.async(parts, opts || {});
    createImpl = (opts = {}) => {
      const raw = isBytes(opts) ? {} : opts || {};
      const length = Object.hasOwn(raw, "dkLen") ? raw.dkLen : void 0;
      if (length !== void 0) {
        anumber(length, "opts.dkLen");
        if (length < minDkLen)
          throw new RangeError(`"opts.dkLen" must be >= ${minDkLen}, got ${length}`);
      }
      const pers = checkPers(raw);
      return new KTStream(length === void 0 ? outputLen : length, pers);
    };
  }
  hashImpl = (msg, opts) => {
    lazyInit();
    return hashImpl(msg, opts);
  };
  hashAsyncImpl = (msg, opts) => {
    lazyInit();
    return hashAsyncImpl(msg, opts);
  };
  chunksImpl = (parts, opts) => {
    lazyInit();
    return chunksImpl(parts, opts);
  };
  chunksAsyncImpl = (parts, opts) => {
    lazyInit();
    return chunksAsyncImpl(parts, opts);
  };
  parallelImpl = (chunks, opts) => {
    lazyInit();
    return parallelImpl(chunks, opts);
  };
  parallelAsyncImpl = (chunks, opts) => {
    lazyInit();
    return parallelAsyncImpl(chunks, opts);
  };
  createImpl = (opts) => {
    lazyInit();
    return createImpl(opts);
  };
  const hash = ((msg, opts = void 0) => hashImpl(msg, opts));
  const chunksFn = (parts, opts = {}) => chunksImpl(parts, opts);
  Object.assign(chunksFn, {
    async: (parts, opts) => chunksAsyncImpl(parts, opts)
  });
  const parallel = (chunks, opts = {}) => parallelImpl(chunks, opts);
  Object.assign(parallel, {
    async: (chunks, opts) => parallelAsyncImpl(chunks, opts)
  });
  Object.assign(hash, {
    async: (msg, opts) => hashAsyncImpl(msg, opts),
    chunks: chunksFn,
    parallel,
    stream: (input, opts) => streamHash((o) => createImpl(o), outputLen, canXOF, input, opts, minDkLen),
    create: (opts = {}) => createImpl(opts),
    getPlatform: () => platform,
    canXOF: !!canXOF,
    outputLen,
    blockLen: rate,
    oid
  });
  return Object.freeze(hash);
}
function mkHash(modFn, def_, platform) {
  if (def_.kt)
    return mkKTHash(modFn, def_, platform);
  const def = def_;
  const { outputLen, blockLen, suffix = 0, init, canXOF, oid, minDkLen = 0 } = def;
  const outBlockLen = def.outputBlockLen ? def.outputBlockLen : def.outputLen;
  let hashImpl;
  let hashAsyncImpl;
  let chunksImpl;
  let chunksAsyncImpl;
  let parallelImpl;
  let parallelAsyncImpl;
  let createImpl;
  let pbkdf2ChunkImpl;
  let inited = false;
  function lazyInit() {
    if (inited)
      throw new Error("second lazyInit call");
    const mod = modFn();
    inited = true;
    const { processBlocks, processBlocks_start, _worker_join, processOutBlocks, padding, reset } = mod;
    const BUFFER = mod.segments.buffer;
    const BUF32 = new Int32Array(BUFFER.buffer, BUFFER.byteOffset, BUFFER.byteLength >>> 2);
    const digest = BUFFER.subarray(0, outputLen);
    const isWasm = platform === "wasm" || platform === "wasm_threads";
    const shortMaxLen = def.shortMaxLen || 0;
    const digestShort = isWasm && shortMaxLen && typeof mod.digestShort === "function" ? mod.digestShort : void 0;
    const outWords64 = Math.ceil(outputLen / 8);
    const wipeWords32 = outWords64 * 2;
    const STATE = mod.segments.state_chunks[0];
    const STATE_CHUNKS = mod.segments.state_chunks;
    const maxBlocks = Math.floor(BUFFER.length / blockLen);
    const chunks = maxBlocks - 2;
    const maxOutBlocks = Math.floor(BUFFER.length / outBlockLen);
    const outputBlocks = Math.ceil(outputLen / outBlockLen);
    if (typeof mod.pbkdf2Chunk === "function" && (blockLen === 64 && outputLen === 32 || isWasm && blockLen === 128 && outputLen === 64)) {
      const state0 = mod.segments["state.state_chunks"][0];
      const stateOff = state0.byteOffset - STATE.byteOffset;
      const pbkdf2Fn = mod.pbkdf2Chunk;
      const uBuf = BUFFER.subarray(0, outputLen);
      const tBuf = BUFFER.subarray(outputLen, 2 * outputLen);
      const opadBuf = BUFFER.subarray(blockLen, blockLen + outputLen);
      pbkdf2ChunkImpl = (ipadExport, opadExport, u, t, iters) => {
        state0.set(ipadExport.subarray(stateOff, stateOff + outputLen));
        opadBuf.set(opadExport.subarray(stateOff, stateOff + outputLen));
        uBuf.set(u);
        tBuf.set(t);
        try {
          pbkdf2Fn(iters);
          u.set(uBuf);
          t.set(tBuf);
        } finally {
          reset(0, 1, blockLen + outputLen, outBlockLen, maxOutBlocks);
        }
      };
    }
    const parallelChunks = Math.min(
      STATE_CHUNKS.length,
      Math.floor(BUFFER.length / (blockLen * 3)),
      // At least 3 input blocks (for padding).
      maxOutBlocks
    );
    if (parallelChunks < 1)
      throw new Error("wrong chunks");
    function initialize(max, opts, last = false) {
      try {
        return init?.(0, max, mod, hash, opts, last);
      } catch (error) {
        reset(0, 1, BUFFER.length, outBlockLen, maxOutBlocks);
        throw error;
      }
    }
    function initHash(opts, last = false) {
      const rawOpts = opts;
      const length = Object.hasOwn(rawOpts, "dkLen") ? rawOpts.dkLen : void 0;
      let blocks = 0;
      let streamOutputLen = outputLen;
      let curSuffix = suffix;
      if (length !== void 0) {
        anumber(length, "opts.dkLen");
        streamOutputLen = length;
        if (streamOutputLen < minDkLen)
          throw new RangeError(`"opts.dkLen" must be >= ${minDkLen}, got ${streamOutputLen}`);
        if (!canXOF && streamOutputLen > outputLen)
          throw new RangeError(`"opts.dkLen" expected <= ${outputLen}, got ${streamOutputLen}`);
      }
      if (init) {
        const i = initialize(maxBlocks, rawOpts, last);
        if (i && i.blocks !== void 0)
          blocks = i.blocks;
        if (i && i.outputLen !== void 0)
          streamOutputLen = i.outputLen;
        if (i && i.suffix !== void 0)
          curSuffix = i.suffix;
      }
      return { blocks, outputLen: streamOutputLen, suffix: curSuffix };
    }
    function processMessage(msg, blocks, curSuffix = suffix) {
      if (blocks > 0) {
        if (msg.length === 0) {
          const padBlocks = padding(0, blocks * blockLen, maxBlocks, 0, blockLen, curSuffix);
          processBlocks(0, 1, blocks + padBlocks, maxBlocks, blockLen, 1, 0, padBlocks, 0);
          return;
        }
        processBlocks(0, 1, blocks, maxBlocks, blockLen, 0, 0, 0, 0);
      }
      let pos = 0;
      do {
        const take = Math.min(msg.length - pos, chunks * blockLen);
        copyFast(BUFFER, 0, msg, pos, take);
        const isLast = pos + take == msg.length;
        let blocks2 = Math.ceil(take / blockLen);
        const left = blocks2 * blockLen - take;
        let padBlocks = 0;
        if (isLast) {
          padBlocks = padding(0, take, maxBlocks, left, blockLen, curSuffix);
          blocks2 += padBlocks;
        }
        processBlocks(0, 1, blocks2, maxBlocks, blockLen, isLast ? 1 : 0, left, padBlocks, 0);
        pos += take;
      } while (pos < msg.length);
    }
    function processMessages(parts, blocks, curSuffix = suffix) {
      const cap = chunks * blockLen | 0;
      let totalLen = 0;
      for (let k = 0; k < parts.length; k++)
        totalLen += parts[k].length;
      if (blocks > 0) {
        if (totalLen === 0) {
          const padBlocks = padding(0, blocks * blockLen, maxBlocks, 0, blockLen, curSuffix);
          processBlocks(0, 1, blocks + padBlocks, maxBlocks, blockLen, 1, 0, padBlocks, 0);
          return;
        }
        processBlocks(0, 1, blocks, maxBlocks, blockLen, 0, 0, 0, 0);
      }
      let pos = 0;
      let idx = 0;
      let off = 0;
      do {
        const take = Math.min(totalLen - pos, cap) | 0;
        let written = 0;
        while (written < take) {
          const cur = parts[idx];
          const rem = cur.length - off;
          const n = take - written < rem ? take - written : rem;
          copyFast(BUFFER, written, cur, off, n);
          written += n;
          off += n;
          if (off === cur.length) {
            idx++;
            off = 0;
          }
        }
        const isLast = pos + take === totalLen;
        let blocks2 = Math.ceil(take / blockLen) | 0;
        const left = blocks2 * blockLen - take | 0;
        let padBlocks = 0;
        if (isLast) {
          padBlocks = padding(0, take, maxBlocks, left, blockLen, curSuffix) | 0;
          blocks2 = blocks2 + padBlocks | 0;
        }
        processBlocks(0, 1, blocks2, maxBlocks, blockLen, isLast ? 1 : 0, left, padBlocks, 0);
        pos += take;
      } while (pos < totalLen);
      return;
    }
    function processMessageParallel(msg, chunkPos, chunkLen, blocks, maxBlocks2, curSuffix = suffix) {
      const chunks2 = maxBlocks2 - 2;
      if (chunks2 < 1)
        throw new Error("wrong chunks");
      const totalLen = msg[chunkPos].length;
      if (blocks > 0) {
        if (totalLen === 0) {
          const padBlocks = padding(0, blocks * blockLen, maxBlocks2, 0, blockLen, curSuffix);
          for (let j = 1; j < chunkLen; j++) {
            const pb2 = padding(j, blocks * blockLen, maxBlocks2, 0, blockLen, curSuffix);
            if (pb2 !== padBlocks)
              throw new Error("different padding across batch");
          }
          processBlocks(0, chunkLen, blocks + padBlocks, maxBlocks2, blockLen, 1, 0, padBlocks, 0);
          return;
        }
        processBlocks(0, chunkLen, blocks, maxBlocks2, blockLen, 0, 0, 0, 0);
      }
      const halfMax = maxBlocks2 >> 1;
      const halfChunks = halfMax - 2;
      const halfBytes = halfChunks * blockLen;
      if (processBlocks_start && _worker_join && chunkLen > 1 && halfChunks >= 1 && totalLen > halfBytes) {
        let pos2 = 0;
        let inFlight = 0;
        let curHalf = 0;
        try {
          while (pos2 < totalLen) {
            const rem = totalLen - pos2;
            if (rem > halfBytes) {
              const bufBlockOff = curHalf * halfMax;
              const bufByteOff = bufBlockOff * blockLen;
              for (let i = 0; i < chunkLen; i++) {
                copyFast(BUFFER, i * maxBlocks2 * blockLen + bufByteOff, msg[chunkPos + i], pos2, halfBytes);
              }
              if (inFlight) {
                _worker_join(inFlight);
                inFlight = 0;
              }
              inFlight = processBlocks_start(0, chunkLen, halfChunks, maxBlocks2, blockLen, 0, 0, 0, bufBlockOff);
              pos2 += halfBytes;
              curHalf ^= 1;
            } else {
              if (curHalf === 1 && inFlight) {
                _worker_join(inFlight);
                inFlight = 0;
              }
              const take = rem;
              for (let i = 0; i < chunkLen; i++) {
                copyFast(BUFFER, i * maxBlocks2 * blockLen, msg[chunkPos + i], pos2, take);
              }
              if (inFlight) {
                _worker_join(inFlight);
                inFlight = 0;
              }
              let blocks2 = Math.ceil(take / blockLen);
              const left = blocks2 * blockLen - take;
              const padBlocks = padding(0, take, maxBlocks2, left, blockLen, curSuffix);
              for (let j = 1; j < chunkLen; j++) {
                const pb2 = padding(j, take, maxBlocks2, left, blockLen, curSuffix);
                if (pb2 !== padBlocks)
                  throw new Error("parallel batch: different padding");
              }
              blocks2 += padBlocks;
              processBlocks(0, chunkLen, blocks2, maxBlocks2, blockLen, 1, left, padBlocks, 0);
              pos2 += take;
            }
          }
        } finally {
          if (inFlight)
            _worker_join(inFlight);
        }
        return;
      }
      let pos = 0;
      do {
        const take = Math.min(totalLen - pos, chunks2 * blockLen);
        for (let i = 0; i < chunkLen; i++) {
          copyFast(BUFFER, i * maxBlocks2 * blockLen, msg[chunkPos + i], pos, take);
        }
        const isLast = pos + take == totalLen;
        let blocks2 = Math.ceil(take / blockLen);
        const left = blocks2 * blockLen - take;
        let padBlocks = 0;
        if (isLast) {
          padBlocks = padding(0, take, maxBlocks2, left, blockLen, curSuffix);
          for (let j = 1; j < chunkLen; j++) {
            const pb2 = padding(j, take, maxBlocks2, left, blockLen, curSuffix);
            if (pb2 !== padBlocks)
              throw new Error("parallel batch: different padding");
          }
          blocks2 += padBlocks;
        }
        processBlocks(0, chunkLen, blocks2, maxBlocks2, blockLen, isLast ? 1 : 0, left, padBlocks, 0);
        pos += take;
      } while (pos < totalLen);
      return;
    }
    function checkOutputOpts(o = {}, bytes, defaultLen = outputLen) {
      const raw = o;
      const length = Object.hasOwn(raw, "dkLen") ? raw.dkLen : void 0;
      const rawOut = Object.hasOwn(raw, "out") ? raw.out : void 0;
      const rawOutPos = Object.hasOwn(raw, "outPos") ? raw.outPos : void 0;
      if (length !== void 0)
        anumber(length, "opts.dkLen");
      if (rawOutPos !== void 0)
        anumber(rawOutPos, "opts.outPos");
      if (rawOut !== void 0)
        abytes(rawOut, void 0, "output");
      if (bytes !== void 0)
        anumber(bytes, "xof.bytes");
      const dkLen = bytes !== void 0 ? bytes : length === void 0 ? defaultLen : length;
      if (bytes === void 0 && dkLen < minDkLen)
        throw new RangeError(`"opts.dkLen" must be >= ${minDkLen}, got ${dkLen}`);
      if (!canXOF && dkLen > outputLen)
        throw new RangeError(`"opts.dkLen" expected <= ${outputLen}, got ${dkLen}`);
      const out = rawOut || new Uint8Array(dkLen);
      const outPos = rawOutPos === void 0 ? 0 : rawOutPos;
      if (outPos < 0 || outPos + dkLen > out.length)
        throw new RangeError("out/outPos too small");
      return { dkLen, out, outPos };
    }
    function processOutput(o = {}, checked = checkOutputOpts(o)) {
      const { dkLen, out, outPos } = checked;
      const batch = Math.min(chunks, maxOutBlocks);
      const blocksTotal = Math.ceil(dkLen / outBlockLen);
      let produced = 0, blocksLeft = blocksTotal;
      let maxWritten = 0;
      while (blocksLeft > 0) {
        const takeBlocks = blocksLeft > batch ? batch : blocksLeft;
        const isLast = blocksLeft === takeBlocks ? 1 : 0;
        processOutBlocks(0, 1, takeBlocks, maxOutBlocks, outBlockLen, isLast);
        const emitted = takeBlocks * outBlockLen;
        const need = dkLen - produced;
        const takeBytes = need < emitted ? need : emitted;
        copyFast(out, outPos + produced, takeBytes === outputLen ? digest : BUFFER, 0, takeBytes);
        maxWritten = Math.max(maxWritten, takeBytes, takeBlocks * outBlockLen);
        produced += takeBytes;
        blocksLeft -= takeBlocks;
      }
      return { maxWritten, out };
    }
    function processOutputParallel(chunkLen, maxOutBlocks2, checked, outOffset) {
      const chunks2 = maxOutBlocks2;
      const { dkLen, out } = checked;
      let maxWritten = 0;
      const batch = chunks2;
      const blocksTotal = Math.ceil(dkLen / outBlockLen);
      let produced = 0, blocksLeft = blocksTotal;
      while (blocksLeft > 0) {
        const takeBlocks = blocksLeft > batch ? batch : blocksLeft;
        const isLast = blocksLeft === takeBlocks ? 1 : 0;
        processOutBlocks(0, chunkLen, takeBlocks, maxOutBlocks2, outBlockLen, isLast);
        const emitted = takeBlocks * outBlockLen;
        const need = dkLen - produced;
        const takeBytes = need < emitted ? need : emitted;
        for (let i = 0; i < chunkLen; i++) {
          copyFast(out[outOffset + i], produced, BUFFER, i * outBlockLen * maxOutBlocks2, takeBytes);
          maxWritten = Math.max(maxWritten, takeBytes, emitted);
        }
        produced += takeBytes;
        blocksLeft -= takeBlocks;
      }
      return { out, maxWritten };
    }
    class StreamHash {
      canXOF;
      blockLen;
      outputLen;
      buf;
      pos;
      suffix;
      state;
      finished;
      destroyed;
      constructor(opts) {
        if (opts.streamBufLen % blockLen || opts.streamBufLen < blockLen)
          throw new Error("wrong streamBufLen");
        this.finished = false;
        this.destroyed = false;
        this.buf = new Uint8Array(opts.streamBufLen);
        this.pos = 0;
        this.suffix = opts.suffix !== void 0 ? opts.suffix : suffix;
        if (opts.blocks !== void 0) {
          if (opts.blocks * blockLen > this.buf.length)
            throw new Error("too much blocks");
          copyFast(this.buf, 0, BUFFER, 0, opts.blocks * blockLen);
          this.pos = opts.blocks * blockLen;
        }
        this.canXOF = !!canXOF;
        this.blockLen = blockLen;
        this.outputLen = opts.outputLen;
        this.state = copyBytes(STATE);
        reset(0, 1, (opts.blocks || 0) * blockLen, outBlockLen, maxOutBlocks);
        pbkdf2StateMap.set(this, () => this.extractState());
      }
      restoreState() {
        copyFast(STATE, 0, this.state, 0, STATE.length);
      }
      saveState() {
        this.state = copyBytes(STATE);
      }
      update(msg) {
        abytes(msg);
        if (this.destroyed)
          throw new Error("Hash instance has been destroyed");
        if (this.finished)
          throw new Error("Hash#digest() has already been called");
        let msgPos = 0;
        let blocks = Math.ceil((this.pos + msg.length) / blockLen) - 1;
        if (blocks > 0) {
          this.restoreState();
          let takeBlocks = Math.min(chunks, blocks);
          const msgFirstLen = takeBlocks * blockLen - this.pos;
          copyFast(BUFFER, 0, this.buf, 0, this.pos);
          copyFast(BUFFER, this.pos, msg, msgPos, msgFirstLen);
          this.pos = 0;
          msgPos += msgFirstLen;
          processBlocks(0, 1, takeBlocks, maxBlocks, blockLen, 0, 0, 0, 0);
          blocks -= takeBlocks;
          for (; msgPos < msg.length && blocks; ) {
            const takeBlocks2 = Math.min(chunks, blocks);
            copyFast(BUFFER, 0, msg, msgPos, takeBlocks2 * blockLen);
            processBlocks(0, 1, takeBlocks2, maxBlocks, blockLen, 0, 0, 0, 0);
            blocks -= takeBlocks2;
            msgPos += takeBlocks2 * blockLen;
          }
          this.saveState();
          reset(0, 1, 0, outBlockLen, maxOutBlocks);
        }
        const leftover = msg.length - msgPos;
        if (leftover) {
          copyFast(this.buf, this.pos, msg, msgPos, leftover);
          this.pos += leftover;
        }
        return this;
      }
      finish() {
        if (this.finished)
          throw new Error("Hash#digest() has already been called");
        this.restoreState();
        this.finished = true;
        const isLast = true;
        let take = this.pos;
        let blocks = Math.ceil(take / blockLen);
        copyFast(BUFFER, 0, this.buf, 0, this.pos);
        const left = blocks * blockLen - take;
        let padBlocks = 0;
        if (isLast) {
          padBlocks = padding(0, take, maxBlocks, left, blockLen, this.suffix);
          blocks += padBlocks;
        }
        processBlocks(0, 1, blocks, maxBlocks, blockLen, 1, left, padBlocks, 0);
        this.pos = outBlockLen;
        return blocks * blockLen;
      }
      digest(opts = {}) {
        if (this.destroyed)
          throw new Error("Hash instance has been destroyed");
        const outChecked = checkOutputOpts(opts, void 0, this.outputLen);
        if (def.lengthInInit && outChecked.dkLen !== this.outputLen)
          throw new RangeError("Set dkLen in create() for this hash");
        this.finish();
        const { out: res, maxWritten } = processOutput(opts, outChecked);
        this.destroy();
        reset(0, 1, maxWritten, outBlockLen, maxOutBlocks);
        return res;
      }
      /**
       * Resets internal state. Makes Hash instance unusable.
       * Reset is impossible for keyed hashes if key is consumed into state. If digest is not consumed
       * by user, they will need to manually call `destroy()` when zeroing is necessary.
       */
      destroy() {
        this.destroyed = true;
        this.state.fill(0);
        this.buf.fill(0);
      }
      xof(bytes, opts = {}) {
        if (!canXOF)
          throw new Error("XOF is not possible for this instance");
        if (this.destroyed)
          throw new Error("Hash instance has been destroyed");
        const outChecked = checkOutputOpts(opts, bytes);
        if (!this.finished) {
          this.finish();
          this.saveState();
        }
        this.restoreState();
        const { out, outPos } = outChecked;
        let maxWritten = 0;
        for (let pos = 0; pos < bytes; ) {
          if (this.pos >= outBlockLen) {
            processOutBlocks(0, 1, 1, maxOutBlocks, outBlockLen, 0);
            maxWritten = outBlockLen;
            copyFast(this.buf, 0, BUFFER, 0, outBlockLen);
            this.pos = 0;
          }
          const take = outBlockLen - this.pos < bytes - pos ? outBlockLen - this.pos : bytes - pos;
          copyFast(out, outPos + pos, this.buf, this.pos, take);
          this.pos += take;
          pos += take;
        }
        this.saveState();
        reset(0, 1, maxWritten, outBlockLen, maxOutBlocks);
        return out;
      }
      // old api
      digestInto(buf) {
        abytes(buf, void 0, "output");
        if (buf.length < this.outputLen)
          throw new RangeError("digestInto() expects output buffer of length at least " + this.outputLen);
        this.digest({ out: buf.subarray(0, this.outputLen), dkLen: this.outputLen });
      }
      xofInto(buf) {
        return this.xof(buf.length, { out: buf });
      }
      /**
       * Clones hash instance. Unsafe: doesn't check whether `to` is valid. Can be used as `clone()`
       * when no options are passed.
       * Reasons to use `_cloneInto` instead of clone: 1) performance 2) reuse instance => all internal
       * buffers are overwritten => causes buffer overwrite which is used for digest in some cases.
       * There are no guarantees for clean-up because it's impossible in JS.
       */
      _cloneInto(to) {
        if (this.destroyed)
          throw new Error("Hash instance has been destroyed");
        const dst = to || new this.constructor({ streamBufLen: this.buf.length });
        if (!(dst instanceof StreamHash))
          throw new Error("wrong instance");
        if (dst.buf.length !== this.buf.length)
          throw new Error("wrong buffer length");
        dst.blockLen = this.blockLen;
        dst.outputLen = this.outputLen;
        dst.canXOF = this.canXOF;
        const buffered = this.finished ? outBlockLen : this.pos;
        if (buffered)
          copyFast(dst.buf, 0, this.buf, 0, buffered);
        dst.pos = this.pos | 0;
        dst.suffix = this.suffix;
        dst.state = copyBytes(this.state);
        dst.finished = !!this.finished;
        dst.destroyed = !!this.destroyed;
        return dst;
      }
      // Safe version that clones internal state
      clone() {
        return this._cloneInto();
      }
      extractState() {
        if (this.destroyed)
          throw new Error("Hash instance has been destroyed");
        if (this.finished)
          throw new Error("Hash#digest() has already been called");
        if (this.pos === blockLen) {
          this.restoreState();
          copyFast(BUFFER, 0, this.buf, 0, blockLen);
          processBlocks(0, 1, 1, maxBlocks, blockLen, 0, 0, 0, 0);
          this.saveState();
          this.pos = 0;
          this.buf.fill(0);
          reset(0, 1, 0, outBlockLen, maxOutBlocks);
        }
        return copyBytes(this.state);
      }
    }
    const hashSync = (msg, opts) => {
      abytes(msg);
      if (opts === void 0 && outputBlocks <= Math.min(chunks, maxOutBlocks)) {
        const out = new Uint8Array(outputLen);
        let written2 = BUFFER.length;
        try {
          const blocks = init?.(0, maxBlocks, mod, hash, EMPTY_HASH_OPTS, true)?.blocks ?? 0;
          const length = blocks * blockLen + msg.length;
          if (mod.digest && length <= chunks * blockLen) {
            BUFFER.set(msg, blocks * blockLen);
            mod.digest(length, maxBlocks, blockLen, suffix, outputBlocks, maxOutBlocks, outBlockLen);
          } else {
            processMessage(msg, blocks);
            if (outputBlocks)
              processOutBlocks(0, 1, outputBlocks, maxOutBlocks, outBlockLen, 1);
          }
          out.set(digest);
          written2 = outputBlocks * outBlockLen;
          return out;
        } finally {
          reset(0, 1, written2, outBlockLen, maxOutBlocks);
        }
      }
      if (opts === void 0)
        opts = {};
      const outChecked = checkOutputOpts(opts);
      let written = BUFFER.length;
      try {
        const { blocks, suffix: curSuffix } = initHash(opts, true);
        processMessage(msg, blocks, curSuffix);
        const { out: res, maxWritten } = processOutput(opts, outChecked);
        written = maxWritten;
        return res;
      } finally {
        reset(0, 1, written, outBlockLen, maxOutBlocks);
      }
    };
    const chunksSync = (parts, opts = {}) => {
      if (!Array.isArray(parts))
        throw new Error("expected array of messages");
      for (const p of parts)
        abytes(p);
      const outChecked = checkOutputOpts(opts);
      let written = BUFFER.length;
      try {
        const { blocks, suffix: curSuffix } = initHash(opts, true);
        processMessages(parts, blocks, curSuffix);
        const { out: res, maxWritten } = processOutput(opts, outChecked);
        written = maxWritten;
        return res;
      } finally {
        reset(0, 1, written, outBlockLen, maxOutBlocks);
      }
    };
    const parallelSync = (chunks2, opts = {}) => {
      if (!Array.isArray(chunks2))
        throw new Error("expected array of messages");
      for (let i = 0; i < chunks2.length; i += parallelChunks) {
        const groupLen = Math.min(parallelChunks, chunks2.length - i);
        for (let j = 0; j < groupLen; j++)
          if (!isBytes(chunks2[i + j]))
            throw new Error(`expected Uint8Array, got type=${typeof chunks2[i + j]}`);
        for (let j = 1; j < groupLen; j++) {
          if (chunks2[i + j].length !== chunks2[i].length)
            throw new Error("different sizes inside chunk");
        }
      }
      const checked = checkParallelOutput(opts, chunks2, outputLen, canXOF, minDkLen);
      if (!checked.defer)
        return parallelGroups(chunks2, opts, checked);
      const tmp = checked.out.map(() => new Uint8Array(checked.dkLen));
      try {
        parallelGroups(chunks2, opts, { dkLen: checked.dkLen, out: tmp });
        for (let i = 0; i < tmp.length; i++)
          checked.out[i].set(tmp[i]);
        return checked.out;
      } finally {
        for (const digest2 of tmp)
          digest2.fill(0);
      }
    };
    const parallelGroups = (chunks2, opts, outChecked) => {
      for (let i = 0; i < chunks2.length; i += parallelChunks) {
        const groupLen = Math.min(parallelChunks, chunks2.length - i);
        const msgLen = chunks2[i].length;
        if (def.treeParallel && platform === "wasm_threads" && groupLen > 1 && (groupLen <= 8 && msgLen >= 65536 || groupLen <= 16 && msgLen >= 262144 || groupLen <= 24 && msgLen >= 2 * 1024 * 1024)) {
          for (let j = 0; j < groupLen; j++) {
            const laneOut = { dkLen: outChecked.dkLen, out: outChecked.out[i + j], outPos: 0 };
            let written2 = BUFFER.length;
            try {
              reset(0, 1, 0, outBlockLen, maxOutBlocks);
              const initRes = init ? initialize(maxBlocks, opts, true) : void 0;
              const blocks = initRes && initRes.blocks !== void 0 ? initRes.blocks : 0;
              const curSuffix = initRes && initRes.suffix !== void 0 ? initRes.suffix : suffix;
              processMessage(chunks2[i + j], blocks, curSuffix);
              const { maxWritten } = processOutput(opts, laneOut);
              written2 = maxWritten;
            } finally {
              reset(0, 1, written2, outBlockLen, maxOutBlocks);
            }
          }
          continue;
        }
        const groupMaxBlocks = Math.floor(BUFFER.length / (blockLen * groupLen));
        const groupMaxOutBlocks = Math.floor(BUFFER.length / (outBlockLen * groupLen));
        let written = groupMaxBlocks * blockLen;
        try {
          let blocks = 0;
          let curSuffix = suffix;
          if (init) {
            reset(0, groupLen, 0, outBlockLen, groupMaxOutBlocks);
            const i2 = initialize(groupMaxBlocks, opts, true);
            if (i2 && i2.blocks !== void 0)
              blocks = i2.blocks;
            if (i2 && i2.suffix !== void 0)
              curSuffix = i2.suffix;
            for (let j = 1; j < groupLen; j++) {
              copyFast(STATE_CHUNKS[j], 0, STATE_CHUNKS[0], 0, STATE_CHUNKS[0].length);
              copyFast(BUFFER, j * groupMaxBlocks * blockLen, BUFFER, 0, blocks * blockLen);
            }
          }
          processMessageParallel(chunks2, i, groupLen, blocks, groupMaxBlocks, curSuffix);
          const { maxWritten } = processOutputParallel(groupLen, groupMaxOutBlocks, outChecked, i);
          written = maxWritten;
        } finally {
          reset(0, groupLen, written, outBlockLen, groupMaxOutBlocks);
        }
      }
      return outChecked.out;
    };
    const setupTick = (setup, total, opts) => {
      const rawSetup = setup;
      const rawOpts = opts;
      return !rawSetup.isAsync ? !rawOpts?.onProgress ? (rawSetup({ total: 0 }), (_inc) => false) : rawSetup({ total, onProgress: rawOpts.onProgress }) : rawSetup({
        total,
        asyncTick: rawOpts?.asyncTick,
        onProgress: rawOpts?.onProgress,
        nextTick: rawOpts?.nextTick
      });
    };
    const hashRun = mkAsync(function* (setup, msg, opts = {}) {
      const setupMode = setup;
      if (!setupMode.isAsync && !opts?.onProgress)
        return hashSync(msg, opts);
      const tick = setupTick(setupMode, msg.length, opts);
      const out = hashSync(msg, opts);
      if ((setupMode.isAsync || !!opts?.onProgress) && tick(msg.length))
        yield;
      return out;
    });
    const chunksRun = mkAsync(function* (setup, parts, opts = {}) {
      const setupMode = setup;
      if (!setupMode.isAsync && !opts?.onProgress)
        return chunksSync(parts, opts);
      let total = 0;
      for (const p of parts)
        total += p.length;
      const tick = setupTick(setupMode, total, opts);
      const out = chunksSync(parts, opts);
      if ((setupMode.isAsync || !!opts?.onProgress) && tick(total))
        yield;
      return out;
    });
    const parallelRun = mkAsync(function* (setup, parts, opts = {}) {
      const setupMode = setup;
      if (!setupMode.isAsync && !opts?.onProgress)
        return parallelSync(parts, opts);
      let total = 0;
      for (const p of parts)
        total += p.length;
      const tick = setupTick(setupMode, total, opts);
      const out = parallelSync(parts, opts);
      if ((setupMode.isAsync || !!opts?.onProgress) && tick(total))
        yield;
      return out;
    });
    hashImpl = digestShort ? (msg, opts) => {
      if (opts === void 0 && msg instanceof Uint8Array) {
        const len = msg.length;
        if (len <= shortMaxLen) {
          if (len)
            BUFFER.set(msg, 0);
          digestShort(len, blockLen, suffix, outWords64);
          const out = new Uint8Array(outputLen);
          for (let i = 0; i < outputLen; i++)
            out[i] = BUFFER[i];
          for (let i = 0; i < wipeWords32; i++)
            BUF32[i] = 0;
          return out;
        }
      }
      return hashSync(msg, opts);
    } : (msg, opts) => hashSync(msg, opts);
    hashAsyncImpl = async (msg, opts) => {
      const rawOpts = opts || {};
      return hashRun.async(msg, rawOpts);
    };
    chunksImpl = (parts, opts = {}) => chunksSync(parts, opts);
    chunksAsyncImpl = async (parts, opts) => {
      const rawOpts = opts || {};
      return chunksRun.async(parts, rawOpts);
    };
    parallelImpl = (parts, opts = {}) => parallelSync(parts, opts);
    parallelAsyncImpl = async (parts, opts) => {
      const rawOpts = opts || {};
      return parallelRun.async(parts, rawOpts);
    };
    createImpl = (opts = {}) => {
      const rawOpts = opts;
      reset(0, 1, 0, outBlockLen, maxOutBlocks);
      const { blocks, outputLen: outputLen2, suffix: curSuffix } = initHash(rawOpts);
      return new StreamHash({
        ...rawOpts,
        streamBufLen: blockLen,
        blocks,
        outputLen: outputLen2,
        suffix: curSuffix
      });
    };
  }
  hashImpl = (msg, opts) => {
    lazyInit();
    return hashImpl(msg, opts);
  };
  hashAsyncImpl = (msg, opts) => {
    lazyInit();
    return hashAsyncImpl(msg, opts);
  };
  chunksImpl = (parts, opts) => {
    lazyInit();
    return chunksImpl(parts, opts);
  };
  chunksAsyncImpl = (parts, opts) => {
    lazyInit();
    return chunksAsyncImpl(parts, opts);
  };
  parallelImpl = (chunks, opts) => {
    lazyInit();
    return parallelImpl(chunks, opts);
  };
  parallelAsyncImpl = (chunks, opts) => {
    lazyInit();
    return parallelAsyncImpl(chunks, opts);
  };
  createImpl = (opts) => {
    lazyInit();
    return createImpl(opts);
  };
  const hash = ((msg, opts = void 0) => hashImpl(msg, opts));
  const chunksFn = (parts, opts = {}) => chunksImpl(parts, opts);
  Object.assign(chunksFn, {
    async: (parts, opts) => chunksAsyncImpl(parts, opts)
  });
  const parallel = (chunks, opts = {}) => parallelImpl(chunks, opts);
  Object.assign(parallel, {
    async: (chunks, opts) => parallelAsyncImpl(chunks, opts)
  });
  Object.assign(hash, {
    async: (msg, opts) => hashAsyncImpl(msg, opts),
    chunks: chunksFn,
    parallel,
    stream: (input, opts) => streamHash((o) => createImpl(o), outputLen, canXOF, input, opts, minDkLen),
    create: (opts = {}) => createImpl(opts),
    getPlatform: () => platform,
    canXOF: !!canXOF,
    outputLen,
    blockLen,
    oid
  });
  pbkdf2FastMap.set(hash, () => {
    if (!inited)
      lazyInit();
    return pbkdf2ChunkImpl;
  });
  return Object.freeze(hash);
}

// node_modules/@awasm/noble/constants.js
var SHA256_IV = /* @__PURE__ */ new Uint32Array([
  1779033703,
  3144134277,
  1013904242,
  2773480762,
  1359893119,
  2600822924,
  528734635,
  1541459225
]);
var SHA256_IV_U8 = /* @__PURE__ */ u8(SHA256_IV);
var B2B_IV = /* @__PURE__ */ Uint32Array.from([
  4089235720,
  1779033703,
  2227873595,
  3144134277,
  4271175723,
  1013904242,
  1595750129,
  2773480762,
  2917565137,
  1359893119,
  725511199,
  2600822924,
  4215389547,
  528734635,
  327033209,
  1541459225
]);
var B2B_IV_U8 = /* @__PURE__ */ u8(B2B_IV);
var B3_Flags = {
  CHUNK_START: 1,
  CHUNK_END: 2,
  PARENT: 4,
  ROOT: 8,
  KEYED_HASH: 16,
  DERIVE_KEY_CONTEXT: 32,
  DERIVE_KEY_MATERIAL: 64
};
var B3_IV = /* @__PURE__ */ SHA256_IV.slice();
var B3_IV_U8 = /* @__PURE__ */ u8(B3_IV);
var encodeStr = (str) => Uint8Array.from(str.split(""), (c) => c.charCodeAt(0));
var ARX_SIGMA16 = /* @__PURE__ */ encodeStr("expand 16-byte k");
var ARX_SIGMA32 = /* @__PURE__ */ encodeStr("expand 32-byte k");

// node_modules/@awasm/noble/hmac.js
var HMAC = class {
  oHash;
  iHash;
  blockLen;
  outputLen;
  canXOF = false;
  finished = false;
  destroyed = false;
  constructor(hash, key) {
    ahash(hash);
    abytes(key, void 0, "key");
    this.iHash = hash.create();
    if (typeof this.iHash.update !== "function")
      throw new Error("expected Hash instance");
    this.blockLen = this.iHash.blockLen;
    this.outputLen = this.iHash.outputLen;
    const blockLen = this.blockLen;
    const pad = new Uint8Array(blockLen);
    pad.set(key.length > blockLen ? hash.create().update(key).digest() : key);
    for (let i = 0; i < pad.length; i++)
      pad[i] ^= 54;
    this.iHash.update(pad);
    this.oHash = hash.create();
    for (let i = 0; i < pad.length; i++)
      pad[i] ^= 54 ^ 92;
    this.oHash.update(pad);
    clean(pad);
  }
  update(buf) {
    this.iHash.update(buf);
    return this;
  }
  digestInto(out) {
    aoutput(out, this);
    this.finished = true;
    const buf = out.subarray(0, this.outputLen);
    this.iHash.digestInto(buf);
    this.oHash.update(buf);
    this.oHash.digestInto(buf);
    this.destroy();
  }
  digest() {
    const out = new Uint8Array(this.oHash.outputLen);
    this.digestInto(out);
    return out;
  }
  _cloneInto(to) {
    to ||= Object.create(Object.getPrototypeOf(this), {});
    const { oHash, iHash, finished, destroyed, blockLen, outputLen } = this;
    to = to;
    to.finished = finished;
    to.destroyed = destroyed;
    to.blockLen = blockLen;
    to.outputLen = outputLen;
    to.oHash = oHash._cloneInto(Object.hasOwn(to, "oHash") ? to.oHash : void 0);
    to.iHash = iHash._cloneInto(Object.hasOwn(to, "iHash") ? to.iHash : void 0);
    return to;
  }
  clone() {
    return this._cloneInto();
  }
  destroy() {
    this.destroyed = true;
    this.oHash.destroy();
    this.iHash.destroy();
  }
};
var hmac = /* @__PURE__ */ (() => {
  const fn = ((hash, key, message) => new HMAC(hash, key).update(message).digest());
  fn.create = (hash, key) => new HMAC(hash, key);
  return fn;
})();

// node_modules/@awasm/noble/_kdf.js
function kdfInputToBytes(data, errorTitle = "") {
  if (typeof data === "string")
    return utf8ToBytes(data);
  return abytes(data, void 0, errorTitle);
}
function mkKDF(defOpts, cb_, platform) {
  const cb = cb_;
  const res = mkAsync((setup, password, salt, opts) => {
    password = kdfInputToBytes(password, "password");
    salt = kdfInputToBytes(salt, "salt");
    abytes(password);
    abytes(salt);
    const _opts = checkOpts({ __proto__: null, ...defOpts }, opts);
    const { dkLen, asyncTick, maxmem, onProgress, nextTick } = _opts;
    anumber(dkLen, "dkLen");
    anumber(maxmem, "maxmem");
    const _setup = ((opts2) => setup({ asyncTick, onProgress, nextTick, ...opts2 }));
    _setup.isAsync = setup.isAsync;
    return cb(_setup, password, salt, _opts);
  });
  Object.assign(res, {
    getPlatform: () => platform
  });
  return Object.freeze(res);
}
var AT = { Argon2d: 0, Argon2i: 1, Argon2id: 2 };
var abytesOrZero = (buf) => {
  if (buf === void 0)
    return Uint8Array.of();
  return kdfInputToBytes(buf);
};
var maxUint32 = /* @__PURE__ */ Math.pow(2, 32);
function isU32(num) {
  return Number.isSafeInteger(num) && num >= 0 && num < maxUint32;
}
function argon2Opts(opts) {
  const merged = {
    __proto__: null,
    version: 19,
    dkLen: 32,
    maxmem: maxUint32 - 1,
    asyncTick: 10
  };
  for (let [k, v] of Object.entries(opts))
    if (v !== void 0)
      merged[k] = v;
  const { dkLen, p, m, t, version, onProgress } = merged;
  if (!isU32(dkLen) || dkLen < 4)
    throw new Error("dkLen should be at least 4 bytes");
  if (!isU32(p) || p < 1 || p >= Math.pow(2, 24))
    throw new Error("p should be 1 <= p < 2^24");
  if (!isU32(m))
    throw new Error("m should be 0 <= m < 2^32");
  if (!isU32(t) || t < 1)
    throw new Error("t (iterations) should be 1 <= t < 2^32");
  if (onProgress !== void 0 && typeof onProgress !== "function")
    throw new Error("progressCb should be function");
  if (!isU32(m) || m < 8 * p)
    throw new Error("memory should be at least 8*p bytes");
  if (version !== 16 && version !== 19)
    throw new Error("unknown version=" + version);
  return merged;
}
var ARGON_WINDOW_BLOCKS = 12;
var ARGON_MAX_PARALLEL = 8;
var ARGON_MAX_BLOCKS = /* @__PURE__ */ (() => ARGON_WINDOW_BLOCKS * ARGON_MAX_PARALLEL)();
var ARGON2_SYNC_POINTS = 4;
function mkArgon2(type, modFn, deps, platform) {
  const { blake2b: blake2b3 } = deps;
  let mod;
  const initMod = () => {
    if (mod === void 0)
      mod = modFn();
  };
  function Hp(A, dkLen) {
    const A8 = u8(A);
    const T = new Uint32Array(1);
    const T8 = u8(T);
    T[0] = dkLen;
    if (dkLen <= 64)
      return blake2b3.chunks([T8, A8], { dkLen });
    const out = new Uint8Array(dkLen);
    let V = blake2b3.chunks([T8, A8]);
    let pos = 0;
    out.set(V.subarray(0, 32));
    pos += 32;
    for (; dkLen - pos > 64; pos += 32) {
      blake2b3(V, { out: V });
      out.set(V.subarray(0, 32), pos);
    }
    out.set(blake2b3(V, { dkLen: dkLen - pos }), pos);
    clean(V, T);
    return out;
  }
  return mkKDF(
    // Local safety cap: default `maxmem` stays near 1 GiB so callers must opt in before allocating
    // larger Argon2 matrices.
    { dkLen: 32, maxmem: 1024 ** 3 + 1024 },
    function* (setup, password, salt, opts) {
      initMod();
      const INDICES = u32(mod.segments.indices);
      const REF_INDICES = u32(mod.segments.refIndices);
      const REF_BLOCKS = u32(mod.segments.refBlocks);
      const INPUT_BLOCKS = u32(mod.segments.inputBlocks);
      if (!isU32(password.length))
        throw new Error('"password" must be less than 4 GB');
      if (!isU32(salt.length) || salt.length < 8)
        throw new Error('"salt" must be of length 8..4Gb');
      if (!Object.values(AT).includes(type))
        throw new Error("invalid type");
      let { p, dkLen, m, t, version, key, personalization, maxmem } = argon2Opts(opts);
      key = abytesOrZero(key);
      personalization = abytesOrZero(personalization);
      if (!isU32(key.length))
        throw new Error('"key" must be less than 4 GB');
      if (!isU32(personalization.length))
        throw new Error('"personalization" must be less than 4 GB');
      const h = blake2b3.create({});
      const BUF = new Uint32Array(1);
      const BUF8 = u8(BUF);
      for (let item of [p, dkLen, m, t, version, type]) {
        BUF[0] = item;
        h.update(BUF8);
      }
      for (let i of [password, salt, key, personalization]) {
        BUF[0] = i.length;
        h.update(BUF8).update(i);
      }
      const H0 = new Uint32Array(18);
      const H0_8 = u8(H0);
      h.digestInto(H0_8);
      const lanes = p;
      const mP = 4 * p * Math.floor(m / (ARGON2_SYNC_POINTS * p));
      const laneLen = Math.floor(mP / p);
      const segmentLen = Math.floor(laneLen / ARGON2_SYNC_POINTS);
      const perBlock = 256;
      const memUsed = mP * 1024;
      if (!isU32(maxmem))
        throw new Error('"maxmem" expected <2**32, got ' + maxmem);
      if (memUsed > maxmem)
        throw new Error('"maxmem" limit was hit: memUsed(mP*1024)=' + memUsed + ", maxmem=" + maxmem);
      const B = new Uint32Array(memUsed / 4);
      const B_final = new Uint32Array(perBlock);
      try {
        for (let l = 0; l < p; l++) {
          const i = perBlock * laneLen * l;
          H0[17] = l;
          H0[16] = 0;
          B.set(u32(Hp(H0, 1024)), i);
          H0[16] = 1;
          B.set(u32(Hp(H0, 1024)), i + perBlock);
        }
        clean(BUF, H0);
        const MAX_PARALLEL = Math.min(p, ARGON_MAX_PARALLEL);
        const inputBlocksChunks = [];
        const MAX_BLOCKS = Math.floor(ARGON_MAX_BLOCKS / MAX_PARALLEL);
        const stride = MAX_BLOCKS * 256;
        const MAX_BUFFER_SIZE = ARGON_WINDOW_BLOCKS;
        for (let i = 0; i < MAX_PARALLEL; i++)
          inputBlocksChunks.push(INPUT_BLOCKS.subarray(i * stride, (i + 1) * stride));
        const total = t * ARGON2_SYNC_POINTS * p * segmentLen - 2 * p;
        let progress;
        if (setup.isAsync) {
          const checkpointStride = MAX_BUFFER_SIZE * perBlock;
          const touchedBlocks = MAX_PARALLEL * MAX_BUFFER_SIZE;
          let savedInput32;
          progress = setup({
            total,
            stateBytes: MAX_PARALLEL * checkpointStride * 4,
            save: (state) => {
              if (!savedInput32)
                savedInput32 = u32(state);
              for (let i = 0; i < MAX_PARALLEL; i++)
                savedInput32.set(inputBlocksChunks[i].subarray(0, checkpointStride), i * checkpointStride);
              INDICES.subarray(0, touchedBlocks).fill(0);
              REF_INDICES.subarray(0, touchedBlocks).fill(0);
              REF_BLOCKS.subarray(0, touchedBlocks * perBlock).fill(0);
              for (let i = 0; i < MAX_PARALLEL; i++)
                inputBlocksChunks[i].subarray(0, checkpointStride).fill(0);
            },
            restore: (state) => {
              if (!savedInput32)
                savedInput32 = u32(state);
              for (let i = 0; i < MAX_PARALLEL; i++)
                inputBlocksChunks[i].subarray(0, checkpointStride).set(savedInput32.subarray(i * checkpointStride, (i + 1) * checkpointStride));
            }
          });
        } else {
          progress = setup({ total });
        }
        const address_chunks = inputBlocksChunks.map((i) => i.subarray(0, 256));
        for (let chunk = 0; chunk < MAX_PARALLEL; chunk++) {
          address_chunks[chunk][6] = mP;
          address_chunks[chunk][8] = t;
          address_chunks[chunk][10] = type;
        }
        for (let r = 0; r < t; r++) {
          const needXor = r !== 0 && version === 19;
          for (let chunk = 0; chunk < MAX_PARALLEL; chunk++)
            address_chunks[chunk][0] = r;
          for (let s = 0; s < ARGON2_SYNC_POINTS; s++) {
            for (let chunk = 0; chunk < MAX_PARALLEL; chunk++)
              address_chunks[chunk][4] = s;
            const dataIndependent = type == AT.Argon2i || type == AT.Argon2id && r === 0 && s < 2;
            const startPos = r === 0 && s === 0 ? 2 : 0;
            for (let l = 0; l < p; l += MAX_PARALLEL) {
              const LANES_LEFT = Math.min(p - l, MAX_PARALLEL);
              for (let chunk = 0; chunk < LANES_LEFT; chunk++) {
                const lane = l + chunk;
                address_chunks[chunk][2] = lane;
                address_chunks[chunk][12] = 0;
              }
              for (let chunk = 0; chunk < LANES_LEFT; chunk++) {
                const lane = l + chunk;
                const offset = lane * laneLen + s * segmentLen + startPos;
                const prev = offset % laneLen === 0 ? offset + laneLen - 1 : offset - 1;
                inputBlocksChunks[chunk].set(B.subarray(perBlock * prev, perBlock * (prev + 1)), perBlock * 3);
              }
              let cursor = 3;
              let flushStartRel = startPos;
              let addressReady = false;
              for (let batchStart = startPos; batchStart < segmentLen; ) {
                let wasmStart = cursor + 1;
                let slots = MAX_BUFFER_SIZE - wasmStart;
                const minNeeded = dataIndependent ? 1 : 1;
                if (slots < minNeeded) {
                  const flushLen = (cursor + 1 - 4) * perBlock;
                  if (flushLen > 0) {
                    for (let chunk = 0; chunk < LANES_LEFT; chunk++) {
                      const segOffset = (l + chunk) * laneLen + s * segmentLen;
                      B.set(inputBlocksChunks[chunk].subarray(4 * perBlock, (cursor + 1) * perBlock), (segOffset + flushStartRel) * perBlock);
                    }
                  }
                  for (let chunk = 0; chunk < LANES_LEFT; chunk++) {
                    inputBlocksChunks[chunk].copyWithin(3 * perBlock, cursor * perBlock, (cursor + 1) * perBlock);
                  }
                  cursor = 3;
                  wasmStart = 4;
                  flushStartRel = batchStart;
                  slots = MAX_BUFFER_SIZE - 4;
                  addressReady = false;
                }
                const remaining = segmentLen - batchStart;
                const batchSize = Math.min(remaining, dataIndependent ? slots : 1);
                const batchLen = batchSize * perBlock;
                if (needXor) {
                  for (let chunk = 0; chunk < LANES_LEFT; chunk++) {
                    const offset = (l + chunk) * laneLen + s * segmentLen + batchStart;
                    inputBlocksChunks[chunk].set(B.subarray(offset * perBlock, offset * perBlock + batchLen), wasmStart * perBlock);
                  }
                }
                if (dataIndependent || !addressReady) {
                  mod.getAddresses(0, LANES_LEFT, batchSize, laneLen, segmentLen, batchStart, lanes, cursor, flushStartRel, MAX_PARALLEL);
                  addressReady = true;
                }
                for (let chunk = 0; chunk < LANES_LEFT; chunk++) {
                  for (let k = 0; k < batchSize; k++) {
                    const currentPos = wasmStart + k;
                    if (REF_INDICES[currentPos * MAX_PARALLEL + chunk] !== currentPos)
                      continue;
                    const val = INDICES[MAX_PARALLEL * k + chunk];
                    REF_BLOCKS.set(B.subarray(perBlock * val, perBlock * (val + 1)), (currentPos * MAX_PARALLEL + chunk) * perBlock);
                  }
                }
                if (dataIndependent) {
                  mod.compress(0, LANES_LEFT, batchSize, cursor, needXor ? 1 : 0, MAX_PARALLEL);
                } else {
                  const hasNext = batchStart + 1 < segmentLen && cursor + 2 < MAX_BUFFER_SIZE ? 1 : 0;
                  mod.compressAndGetAddress(0, LANES_LEFT, laneLen, segmentLen, batchStart, lanes, cursor, flushStartRel, MAX_PARALLEL, needXor ? 1 : 0, hasNext);
                  addressReady = !!hasNext;
                }
                if (progress(LANES_LEFT * batchSize)) {
                  addressReady = false;
                  yield;
                }
                batchStart += batchSize;
                cursor += batchSize;
              }
              const finalFlushLen = (cursor + 1 - 4) * perBlock;
              if (finalFlushLen > 0) {
                for (let chunk = 0; chunk < LANES_LEFT; chunk++) {
                  const segOffset = (l + chunk) * laneLen + s * segmentLen;
                  B.set(inputBlocksChunks[chunk].subarray(4 * perBlock, (cursor + 1) * perBlock), (segOffset + flushStartRel) * perBlock);
                }
              }
            }
          }
        }
        for (let l = 0; l < p; l++)
          for (let j = 0; j < perBlock; j++)
            B_final[j] ^= B[perBlock * (laneLen * l + laneLen - 1) + j];
        return Hp(B_final, dkLen);
      } finally {
        clean(BUF, H0, B_final, B, INDICES, REF_INDICES, REF_BLOCKS, INPUT_BLOCKS);
      }
    },
    platform
  );
}
var mkArgon2d = /* @__PURE__ */ mkArgon2.bind(null, /* @__PURE__ */ (() => AT.Argon2d)());
var mkArgon2i = /* @__PURE__ */ mkArgon2.bind(null, /* @__PURE__ */ (() => AT.Argon2i)());
var mkArgon2id = /* @__PURE__ */ mkArgon2.bind(null, /* @__PURE__ */ (() => AT.Argon2id)());
function pbkdf2(hash) {
  return mkKDF({ dkLen: 32, maxmem: 1024 }, function* (setup, password, salt, _opts) {
    const opts = checkOpts({ dkLen: 32, asyncTick: 10 }, _opts);
    const { c, dkLen } = opts;
    anumber(c, "c");
    if (c < 1)
      throw new Error("iterations (c) must be >= 1");
    if (dkLen < 1)
      throw new Error('"dkLen" must be >= 1');
    if (dkLen > (2 ** 32 - 1) * hash.outputLen)
      throw new Error("derived key too long");
    const blocks = Math.ceil(dkLen / hash.outputLen);
    const total = (c - 1) * blocks;
    const progress = setup({ total });
    const isAsync = !!setup.isAsync;
    const hasProgress = opts.onProgress !== void 0;
    const DK = new Uint8Array(dkLen);
    const PRF = hmac.create(hash, password);
    const PRFSalt = PRF._cloneInto().update(salt);
    let prfW;
    const arr = new Uint8Array(4);
    const view = createView(arr);
    const u = new Uint8Array(hash.outputLen);
    const fastChunk = c > 1 ? getPbkdf2Fast(hash) : void 0;
    let iState;
    let oState;
    let tBuf;
    try {
      if (fastChunk) {
        iState = getPbkdf2State(PRF.iHash);
        oState = getPbkdf2State(PRF.oHash);
        if (iState && oState)
          tBuf = new Uint8Array(hash.outputLen);
      }
      const callbackPer = hasProgress ? Math.max(Math.floor(total / 1e4), 1) : 0;
      const maxStep = hasProgress ? callbackPer : isAsync ? 4096 : c - 1;
      for (let ti = 1, pos = 0; pos < dkLen; ti++, pos += hash.outputLen) {
        const Ti = DK.subarray(pos, pos + hash.outputLen);
        view.setInt32(0, ti, false);
        (prfW = PRFSalt._cloneInto(prfW)).update(arr).digestInto(u);
        if (fastChunk && iState && oState && tBuf) {
          tBuf.set(u);
          let rem = c - 1;
          while (rem > 0) {
            const step = rem < maxStep ? rem : maxStep;
            fastChunk(iState, oState, u, tBuf, step);
            rem -= step;
            if (progress(step))
              yield;
          }
          Ti.set(tBuf.subarray(0, Ti.length));
        } else {
          Ti.set(u.subarray(0, Ti.length));
          for (let ui = 1; ui < c; ui++) {
            PRF._cloneInto(prfW).update(u).digestInto(u);
            for (let i = 0; i < Ti.length; i++)
              Ti[i] ^= u[i];
            if (progress())
              yield;
          }
        }
      }
      return DK;
    } finally {
      if (iState)
        clean(iState);
      if (oState)
        clean(oState);
      if (tBuf)
        clean(tBuf);
      PRF.destroy();
      PRFSalt.destroy();
      if (prfW)
        prfW.destroy();
      clean(u);
    }
  });
}
var SCRYPT_BATCH = /* @__PURE__ */ (() => 10 * 1024)();
function mkScrypt(modFn, deps, platform) {
  const { sha256: sha2563 } = deps;
  let mod;
  const initMod = () => {
    if (mod === void 0)
      mod = modFn();
  };
  const _pbkdf2 = pbkdf2(sha2563);
  return mkKDF(
    // Maxmem - 1GB+1KB by default
    { dkLen: 32, maxmem: 1024 ** 3 + 1024 },
    function* (setup, password, salt, opts) {
      initMod();
      const _opts = checkOpts({}, opts);
      const { N, r, p, dkLen, maxmem } = _opts;
      anumber(N);
      anumber(r);
      anumber(p);
      if (r < 1)
        throw new Error('"r" expected integer >= 1');
      const blockSize = 128 * r;
      const blockSize32 = blockSize / 4;
      const pow32 = Math.pow(2, 32);
      if (N <= 1 || N >= pow32 || (N & N - 1) !== 0) {
        throw new Error("Scrypt: N must be larger than 1, a power of 2, and less than 2^32");
      }
      if (p < 1 || p > (pow32 - 1) * 32 / blockSize) {
        throw new Error('"p" expected integer 1..((2^32 - 1) * 32) / (128 * r)');
      }
      if (dkLen < 1 || dkLen > (pow32 - 1) * 32) {
        throw new Error("Scrypt: dkLen should be positive integer less than or equal to (2^32 - 1) * 32");
      }
      const maxP = Math.min(p, Math.floor(SCRYPT_BATCH / (2 * r)));
      if (maxP < 1)
        throw new Error("Scrypt: r is too large");
      const memUsed = blockSize * (N * maxP);
      if (memUsed > maxmem) {
        throw new Error('Scrypt: "maxmem" limit was hit: memUsed(128*r*N*maxP)=' + memUsed + ", maxmem=" + maxmem);
      }
      const pass = copyBytes(password);
      let B;
      let V;
      const output = u32(mod.segments.output);
      const x32 = u32(mod.segments.xorInput);
      try {
        B = _pbkdf2(pass, salt, { c: 1, dkLen: blockSize * p });
        const B32 = u32(B);
        V = u32(new Uint8Array(blockSize * N * maxP));
        const curState = output.subarray(0, maxP * blockSize32);
        let savedState32;
        const progress = setup({
          total: 2 * N * p,
          stateBytes: curState.byteLength,
          save: (state) => {
            if (!savedState32)
              savedState32 = u32(state);
            savedState32.set(curState);
            mod.segments.output.fill(0);
            mod.segments.xorInput.fill(0);
          },
          restore: (state) => {
            if (!savedState32)
              savedState32 = u32(state);
            curState.set(savedState32);
          }
        });
        for (let pIdx = 0; pIdx < p; pIdx += maxP) {
          const takeP = Math.min(maxP, p - pIdx);
          const parBlockSize = blockSize32 * takeP;
          const MAX_BATCH = Math.floor(2 * SCRYPT_BATCH / (2 * r * takeP)) - 1;
          if (!MAX_BATCH)
            throw new Error("scrypt empty batch");
          const i32 = output.subarray(0, parBlockSize);
          const o32 = output.subarray(parBlockSize);
          const curB = B32.subarray(pIdx * blockSize32, pIdx * blockSize32 + parBlockSize);
          V.set(curB);
          i32.set(curB);
          for (let i = 0; i < N - 1; ) {
            const count = Math.min(MAX_BATCH, N - 1 - i);
            mod.blockMix(0, takeP, r * count, count, r, takeP, 0);
            copyFast32(V, (i + 1) * parBlockSize, o32, 0, count * parBlockSize);
            i += count;
            if (progress(takeP * count))
              yield;
          }
          mod.blockMix(0, takeP, r, 1, r, takeP, 0);
          copyFast32(i32, 0, o32, 0, parBlockSize);
          if (progress(takeP))
            yield;
          const needTick = !!setup.isAsync || opts.onProgress !== void 0;
          const nMask = N - 1;
          if (takeP === 1 && !needTick) {
            const jOff = blockSize32 - 16;
            for (let i = 0; i < N; i++) {
              const vIdx = (i32[jOff] & nMask) * blockSize32;
              copyFast32(x32, 0, V, vIdx, blockSize32);
              mod.blockMix(0, 1, r, 1, r, 1, 1);
            }
            progress(N);
          } else {
            for (let i = 0; i < N; i++) {
              for (let k = 0; k < takeP; k++) {
                const laneOffset = k * blockSize32;
                const j = i32[laneOffset + blockSize32 - 16] & nMask;
                const vIdx = (j * takeP + k) * blockSize32;
                copyFast32(x32, laneOffset, V, vIdx, blockSize32);
              }
              mod.blockMix(0, takeP, r, 1, r, takeP, 1);
              if (progress(takeP))
                yield;
            }
          }
          copyFast32(B32, pIdx * blockSize32, i32, 0, parBlockSize);
        }
        return _pbkdf2(pass, B, { c: 1, dkLen });
      } finally {
        if (B)
          clean(B);
        if (V)
          clean(V);
        clean(output, x32, pass);
      }
    },
    platform
  );
}

// node_modules/@awasm/noble/hashes.js
var B2B_IV_DEFAULT_U8 = /* @__PURE__ */ (() => {
  const iv = B2B_IV.slice();
  iv[0] ^= 16842816;
  return u8(iv);
})();
var sha256 = /* @__PURE__ */ Object.freeze({
  blockLen: 64,
  outputLen: 32,
  shortMaxLen: 55,
  oid: /* @__PURE__ */ oidNist(1),
  init: (batchPos, _maxBlocks, mod) => {
    mod.segments["state.state_chunks"][batchPos].set(SHA256_IV_U8);
  }
});
function blake2Init(batchPos, outputLen, maxBlocks, blockLen, mod, opts) {
  const length = Object.hasOwn(opts, "dkLen") ? opts.dkLen : void 0;
  if (length !== void 0)
    anumber(length, "opts.dkLen");
  const dkLen = length === void 0 ? outputLen : length;
  let keyLength = 0;
  let blocks = 0;
  if (dkLen <= 0 || dkLen > outputLen)
    throw new Error("outputLen bigger than keyLen");
  const key = Object.hasOwn(opts, "key") ? opts.key : void 0;
  const salt = Object.hasOwn(opts, "salt") ? opts.salt : void 0;
  const personalization = Object.hasOwn(opts, "personalization") ? opts.personalization : void 0;
  if (key !== void 0) {
    abytes(key, void 0, "key");
    if (key.length < 1 || key.length > outputLen)
      throw new Error('"key" expected to be undefined or of length=1..' + outputLen);
    const keyPos = batchPos * maxBlocks * blockLen;
    mod.segments.buffer.fill(0, keyPos, keyPos + blockLen);
    mod.segments.buffer.set(key, keyPos);
    keyLength = key.length;
    blocks = 1;
  }
  const salt_chunk = mod.segments["init.salt_chunks"][batchPos];
  const pers_chunk = mod.segments["init.personalization_chunks"][batchPos];
  if (salt !== void 0) {
    abytes(salt, salt_chunk.length, "salt");
    salt_chunk.set(salt);
  }
  if (personalization !== void 0) {
    abytes(personalization, pers_chunk.length, "personalization");
    pers_chunk.set(personalization);
  }
  mod.initBlake2(batchPos, 1, 1, dkLen, keyLength);
  return { blocks, outputLen: dkLen };
}
var blake2b = /* @__PURE__ */ Object.freeze({
  lengthInInit: true,
  blockLen: 128,
  // RFC 7693 §4: the default named surface here is BLAKE2b-512 (nn = 64);
  // shorter digests come from opts.dkLen, and OID support is optional so oid stays unset.
  outputLen: 64,
  shortMaxLen: 128,
  suffix: 0,
  init: (batchPos, maxBlocks, mod, _, opts = EMPTY_HASH_OPTS) => {
    if (opts === EMPTY_HASH_OPTS) {
      mod.segments["state.state_chunks"][batchPos].set(B2B_IV_DEFAULT_U8);
      return;
    }
    mod.segments["state.state_chunks"][batchPos].set(B2B_IV_U8);
    return blake2Init(batchPos, 64, maxBlocks, 128, mod, opts);
  }
});
var base = /* @__PURE__ */ Object.freeze({
  blockLen: 64,
  // BLAKE3's default hash is the 32-byte root chaining value, but XOF output repeats
  // the full 64-byte ROOT compression blocks, so outputBlockLen stays 64 while outputLen is 32.
  outputBlockLen: 64,
  outputLen: 32,
  shortMaxLen: 64,
  chunks: /* @__PURE__ */ (() => 10 * 1024 * 16)(),
  treeParallel: true,
  canXOF: true,
  init(batchPos, _maxBlocks, mod, hash, opts = EMPTY_HASH_OPTS, last = false) {
    if (opts === EMPTY_HASH_OPTS) {
      const mode2 = +last;
      mod.segments["state.flags_chunks"][batchPos][0] = mode2;
      if (!mode2) {
        mod.segments["state.iv_chunks"][batchPos].set(B3_IV_U8);
        mod.segments["state.state_chunks"][batchPos].set(B3_IV_U8);
      }
      return;
    }
    const key = Object.hasOwn(opts, "key") ? opts.key : void 0;
    const context = Object.hasOwn(opts, "context") ? opts.context : void 0;
    const _keyContext = Object.hasOwn(opts, "_keyContext") ? opts._keyContext : void 0;
    const length = Object.hasOwn(opts, "dkLen") ? opts.dkLen : void 0;
    if (length !== void 0)
      anumber(length, "opts.dkLen");
    let flags = 0 >>> 0;
    let IV = B3_IV_U8;
    if (key !== void 0) {
      abytes(key, 32, "key");
      if (context !== void 0 || _keyContext !== void 0)
        throw new Error('Only "key" or "context" can be specified at same time');
      IV = key;
      flags = B3_Flags.KEYED_HASH;
    } else if (_keyContext !== void 0) {
      if (context !== void 0 || key !== void 0)
        throw new Error('Only "key" or "context" can be specified at same time');
      flags = B3_Flags.DERIVE_KEY_CONTEXT;
    } else if (context !== void 0) {
      abytes(context, void 0, "context");
      if (_keyContext !== void 0 || key !== void 0)
        throw new Error('Only "key" or "context" can be specified at same time');
      if (_keyContext !== void 0 && typeof _keyContext !== "boolean")
        throw new Error("wrong type for _keyContext");
      const derive = hash;
      IV = derive(context, { dkLen: 32, _keyContext: true });
      flags = B3_Flags.DERIVE_KEY_MATERIAL;
    }
    const mode = +(last && flags === 0 && (length === void 0 || length === 32));
    mod.segments["state.flags_chunks"][batchPos][0] = mode;
    if (!mode) {
      mod.segments["state.iv_chunks"][batchPos].set(IV);
      mod.segments["state.state_chunks"][batchPos].set(IV);
    }
    if (!mode)
      u32(mod.segments["state.flags_chunks"][batchPos])[0] = flags;
  }
});
var blake3 = /* @__PURE__ */ Object.freeze({
  ...base,
  init(pos, max, mod, hash, opts = {}, last = false) {
    if (last && (!Object.hasOwn(opts, "key") || opts.key === void 0) && (!Object.hasOwn(opts, "context") || opts.context === void 0) && (!Object.hasOwn(opts, "_keyContext") || opts._keyContext === void 0) && (!Object.hasOwn(opts, "dkLen") || opts.dkLen === void 0 || opts.dkLen === 32)) {
      mod.segments["state.flags_chunks"][pos][0] = 1;
      return;
    }
    return base.init(pos, max, mod, hash, opts, last);
  }
});
var scrypt = mkScrypt;
var argon2d = mkArgon2d;
var argon2i = mkArgon2i;
var argon2id = mkArgon2id;

// node_modules/@awasm/noble/targets/wasm/sha256.js
function init_module(_imports = {}, pool) {
  const _importsEmbed = { env: {} };
  _imports = { ..._importsEmbed, ..._imports };
  for (const k in _importsEmbed)
    _imports[k] = { ..._importsEmbed[k], ..._imports[k] || {} };
  ;
  if (!_imports.env._memory)
    _imports.env._memory = new WebAssembly.Memory({ initial: 161, maximum: 161, shared: false });
  const code = Uint8Array.from(atob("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"), (char) => char.charCodeAt(0));
  const module = new WebAssembly.Module(code);
  const instance = new WebAssembly.Instance(module, _imports);
  ;
  const _exports = instance.exports;
  const buffer = _exports.memory ? _exports.memory.buffer : new ArrayBuffer(0);
  const memoryExport = new Uint8Array(buffer, 0, 10486208);
  const segments = Object.freeze({
    constants: new Uint8Array(memoryExport.buffer, 0, 256),
    constants_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 0, 256)]),
    state: new Uint8Array(memoryExport.buffer, 256, 192),
    state_chunks: Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, 256 + i * 48, 48))),
    "state.counter_chunks": Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, 256 + i * 48, 8))),
    "state.state_chunks": Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, 272 + i * 48, 32))),
    buffer: new Uint8Array(memoryExport.buffer, 448, 10485760),
    buffer_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 448, 10485760)])
  });
  return Object.freeze({ ..._exports, memory: memoryExport, segments });
}
var _cache;
function sha2(_imports = {}, pool) {
  if (_cache)
    return _cache;
  return _cache = init_module(_imports, pool);
}

// node_modules/@awasm/noble/targets/wasm/blake2b.js
function init_module2(_imports = {}, pool) {
  const _importsEmbed = { env: {} };
  _imports = { ..._importsEmbed, ..._imports };
  for (const k in _importsEmbed)
    _imports[k] = { ..._importsEmbed[k], ..._imports[k] || {} };
  ;
  if (!_imports.env._memory)
    _imports.env._memory = new WebAssembly.Memory({ initial: 321, maximum: 321, shared: false });
  const code = Uint8Array.from(atob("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"), (char) => char.charCodeAt(0));
  const module = new WebAssembly.Module(code);
  const instance = new WebAssembly.Instance(module, _imports);
  ;
  const _exports = instance.exports;
  const buffer = _exports.memory ? _exports.memory.buffer : new ArrayBuffer(0);
  const memoryExport = new Uint8Array(buffer, 0, 20972608);
  const segments = Object.freeze({
    constants: new Uint8Array(memoryExport.buffer, 0, 640),
    constants_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 0, 640)]),
    init: new Uint8Array(memoryExport.buffer, 640, 128),
    init_chunks: Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, 640 + i * 32, 32))),
    "init.salt_chunks": Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, 640 + i * 32, 16))),
    "init.personalization_chunks": Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, 656 + i * 32, 16))),
    state: new Uint8Array(memoryExport.buffer, 768, 320),
    state_chunks: Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, 768 + i * 80, 80))),
    "state.counter_chunks": Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, 768 + i * 80, 8))),
    "state.state_chunks": Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, 784 + i * 80, 64))),
    buffer: new Uint8Array(memoryExport.buffer, 1088, 20971520),
    buffer_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 1088, 20971520)])
  });
  return Object.freeze({ ..._exports, memory: memoryExport, segments });
}
var _cache2;
function blake2(_imports = {}, pool) {
  if (_cache2)
    return _cache2;
  return _cache2 = init_module2(_imports, pool);
}

// node_modules/@awasm/noble/targets/wasm/blake3.js
function init_module3(_imports = {}, pool) {
  const _importsEmbed = { env: {} };
  _imports = { ..._importsEmbed, ..._imports };
  for (const k in _importsEmbed)
    _imports[k] = { ..._importsEmbed[k], ..._imports[k] || {} };
  ;
  if (!_imports.env._memory)
    _imports.env._memory = new WebAssembly.Memory({ initial: 241, maximum: 241, shared: false });
  const code = Uint8Array.from(atob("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"), (char) => char.charCodeAt(0));
  const module = new WebAssembly.Module(code);
  const instance = new WebAssembly.Instance(module, _imports);
  ;
  const _exports = instance.exports;
  const buffer = _exports.memory ? _exports.memory.buffer : new ArrayBuffer(0);
  const memoryExport = new Uint8Array(buffer, 0, 15737216);
  const segments = Object.freeze({
    state: new Uint8Array(memoryExport.buffer, 0, 8576),
    state_chunks: Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, i * 2144, 2144))),
    "state.chunksDone_chunks": Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, i * 2144, 8))),
    "state.chunkOut_chunks": Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, 8 + i * 2144, 8))),
    "state.flags_chunks": Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, 16 + i * 2144, 4))),
    "state.chunkPos_chunks": Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, 20 + i * 2144, 4))),
    "state.stackPos_chunks": Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, 24 + i * 2144, 4))),
    "state.lastBlockRem_chunks": Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, 28 + i * 2144, 4))),
    "state.iv_chunks": Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, 32 + i * 2144, 32))),
    "state.state_chunks": Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, 64 + i * 2144, 32))),
    "state.stack_chunks": Object.freeze(Array.from({ length: 4 }, (_, i) => new Uint8Array(memoryExport.buffer, 96 + i * 2144, 2048))),
    buffer: new Uint8Array(memoryExport.buffer, 8576, 10485760),
    buffer_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 8576, 10485760)]),
    stackBuffer: new Uint8Array(memoryExport.buffer, 10494336, 5242880),
    stackBuffer_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 10494336, 5242880)])
  });
  return Object.freeze({ ..._exports, memory: memoryExport, segments });
}
var _cache3;
function blake32(_imports = {}, pool) {
  if (_cache3)
    return _cache3;
  return _cache3 = init_module3(_imports, pool);
}

// node_modules/@awasm/noble/ciphers-abstract.js
var getOutput = (len, out, exact = false) => {
  if (out === void 0)
    return new Uint8Array(len);
  abytes(out, void 0, "output");
  if (exact && out.length !== len)
    throw new Error('"output" expected Uint8Array of length ' + len + ", got: " + out.length);
  if (out.length < len)
    throw new Error("output is too small");
  return out;
};
var equalBytes = (a, b) => {
  if (a.length !== b.length)
    return false;
  let diff = 0;
  for (let i = 0; i < a.length; i++)
    diff |= a[i] ^ b[i];
  return diff === 0;
};
var mkCipher = (modFn, def_, platform) => {
  const def = def_;
  let mod;
  let BUFFER;
  let STATE;
  let maxBlocks = 0;
  const { blockLen, tagLength, tagLeft, padding, noStream } = def;
  const multiPass = def.multiPass || 0;
  const multiPassResult = def.multiPassResult;
  const multiPassOut = def.multiPassOut;
  const hasTag = !!tagLength;
  const lengthError = (dir) => def.lengthError || (dir === "encrypt" ? def.lengthErrorEnc : def.lengthErrorDec);
  const padError = () => def.padError || def.lengthError || "invalid padding";
  const emptyError = () => def.emptyError || def.padError || def.lengthError || "invalid padding";
  const passResult = (dir) => {
    if (multiPassResult && typeof multiPassResult === "object")
      return !!multiPassResult[dir];
    return !!multiPassResult;
  };
  const lazyInit = () => {
    if (mod)
      return;
    mod = modFn();
    const bufAny = mod.segments.buffer;
    BUFFER = bufAny instanceof Uint8Array ? bufAny : new Uint8Array(bufAny.buffer, bufAny.byteOffset, bufAny.byteLength);
    STATE = mod.segments.state;
    maxBlocks = Math.floor(BUFFER.length / blockLen);
    if (maxBlocks < 1)
      throw new Error("blockLen is too large for buffer");
  };
  const reset = (maxWritten) => {
    if (!mod)
      throw new Error("missing module");
    mod.reset(maxWritten);
  };
  const runBlocks = (dir, blocks, isLast, left, round) => {
    if (!mod)
      throw new Error("missing module");
    if (dir === "encrypt")
      mod.encryptBlocks(blocks, isLast, left, round);
    else
      mod.decryptBlocks(blocks, isLast, left, round);
  };
  const getTag = () => {
    if (!def.getTag)
      throw new Error("missing getTag");
    return def.getTag(mod);
  };
  const initCipher = (dir, key, args) => {
    if (!mod)
      throw new Error("missing module");
    const res = def.init(mod, dir, key, ...args);
    if (!padding || !res || typeof res !== "object")
      return false;
    return !!res.disablePadding;
  };
  const process = (dir, data, output, key, args) => {
    if (def.validate)
      def.validate(key, ...args);
    if (dir === "encrypt")
      def.lengthLimitEnc?.(data.length);
    else
      def.lengthLimitDec?.(data.length);
    const payloadLen = data.length - (dir === "decrypt" ? tagLength || 0 : 0);
    if (def.counterLimit && payloadLen > def.counterLimit(args))
      throw new Error(def.counterError || "counter overflow");
    let overlapCopy;
    const cleanInput = () => {
      if (!overlapCopy)
        return;
      cleanFast(overlapCopy);
      overlapCopy = void 0;
    };
    if (output && overlapBytes(data, output)) {
      if (def.noOverlap)
        throw new Error("input and output cannot overlap");
      overlapCopy = copyBytes(data);
      data = overlapCopy;
    }
    const disablePadding = initCipher(dir, key, args);
    try {
      if (padding && hasTag)
        throw new Error("padding with tag is not supported");
      const tagLen = tagLength || 0;
      let msg = data;
      let passedTag;
      if (hasTag && dir === "decrypt") {
        if (data.length < tagLen)
          throw new Error(lengthError("decrypt") || "invalid data length");
        if (tagLeft) {
          passedTag = data.subarray(0, tagLen);
          msg = data.subarray(tagLen);
        } else {
          passedTag = data.subarray(data.length - tagLen);
          msg = data.subarray(0, data.length - tagLen);
        }
      }
      if (!mod)
        throw new Error("missing module");
      const m = mod;
      if (multiPass && def.dataOffset)
        throw new Error("multiPass with dataOffset is not supported");
      if (multiPass) {
        if (padding && dir === "decrypt" && !disablePadding && msg.length % blockLen !== 0)
          throw new Error(lengthError("decrypt") || "invalid data length");
        if (padding && dir === "decrypt" && !disablePadding && msg.length === 0)
          throw new Error(emptyError());
        if (padding && disablePadding && msg.length % blockLen !== 0)
          throw new Error(lengthError(dir) || "invalid data length");
        const rem2 = msg.length % blockLen;
        const pad2 = padding && dir === "encrypt" && !disablePadding ? rem2 === 0 ? blockLen : blockLen - rem2 : 0;
        const cipherOutLen2 = msg.length + pad2;
        const tagPrefix2 = dir === "encrypt" && tagLeft ? tagLen : 0;
        const tagSuffix2 = dir === "encrypt" && hasTag && !tagLeft ? tagLen : 0;
        const outLen2 = tagPrefix2 + cipherOutLen2 + tagSuffix2;
        const out2 = getOutput(outLen2 || 0, output, !!def.exactOutput);
        if (hasTag && dir === "decrypt") {
          if (!passedTag)
            throw new Error(def.tagError || "invalid tag");
          const tagSeg = m.segments?.["state.tag"];
          if (tagSeg)
            tagSeg.set(passedTag);
        }
        const useResult = passResult(dir);
        const outRound = multiPassOut && typeof multiPassOut === "object" && multiPassOut[dir] !== void 0 ? multiPassOut[dir] : multiPass - 1;
        const workOwned = useResult && multiPass > 1;
        const work = workOwned ? new Uint8Array(cipherOutLen2) : out2.subarray(tagPrefix2, tagPrefix2 + cipherOutLen2);
        const work2Owned = useResult ? multiPass > 2 : true;
        const work2 = work2Owned ? new Uint8Array(cipherOutLen2) : useResult && multiPass > 1 ? work : new Uint8Array(cipherOutLen2);
        const runPass = (input, output2, round, applyPadding, applyVerify) => {
          let pos2 = 0;
          let outPos3 = 0;
          let maxWritten3 = 0;
          let lastBytes2 = 0;
          let processed2 = false;
          while (pos2 < input.length) {
            const remaining = input.length - pos2;
            const isLast = remaining <= maxBlocks * blockLen ? 1 : 0;
            const blocks = isLast ? Math.ceil(remaining / blockLen) : maxBlocks > 1 && remaining - maxBlocks * blockLen < blockLen ? maxBlocks - 1 : maxBlocks;
            const take = remaining < blocks * blockLen ? remaining : blocks * blockLen;
            const left = blocks * blockLen - take;
            if (take)
              copyFast(BUFFER, 0, input, pos2, take);
            if (left)
              BUFFER.fill(0, take, take + left);
            let padBlocks = 0;
            if (isLast && applyPadding) {
              if (!m.addPadding)
                throw new Error("missing padding");
              padBlocks = m.addPadding(take, left, blockLen);
            }
            const padApplied = applyPadding;
            const totalBlocks = blocks + padBlocks;
            runBlocks(dir, totalBlocks, isLast, padApplied ? 0 : left, round);
            const bytes = padApplied ? totalBlocks * blockLen : padBlocks ? totalBlocks * blockLen : take;
            if (bytes) {
              copyFast(output2, outPos3, BUFFER, 0, bytes);
              maxWritten3 = Math.max(maxWritten3, totalBlocks * blockLen);
              outPos3 += bytes;
            }
            if (isLast)
              lastBytes2 = bytes;
            pos2 += take;
            processed2 = processed2 || totalBlocks > 0 || isLast === 1;
            if (isLast)
              break;
          }
          if (!processed2)
            runBlocks(dir, 0, 1, 0, round);
          if (applyVerify) {
            if (!m.verifyPadding)
              throw new Error("missing padding");
            const pad3 = m.verifyPadding(lastBytes2, blockLen);
            if (pad3 > blockLen || pad3 === 0) {
              if (outPos3)
                cleanFast(output2, outPos3);
              throw new Error(padError());
            }
            return [outPos3 - pad3, maxWritten3];
          }
          return [outPos3, maxWritten3];
        };
        let cur = msg;
        let outPos2 = 0;
        let outTouched2 = 0;
        let maxWritten2 = 0;
        try {
          for (let round = 0; round < multiPass; round++) {
            const hasPadding = !!padding;
            const applyPadding = hasPadding && dir === "encrypt" && !disablePadding && round === 0;
            const applyVerify = hasPadding && dir === "decrypt" && !disablePadding && round === multiPass - 1;
            const writeOut = round === outRound;
            const target = writeOut ? out2.subarray(tagPrefix2) : useResult ? round % 2 === 0 ? work : work2 : work2;
            const res = runPass(cur, target, round, applyPadding, applyVerify);
            outPos2 = res[0];
            maxWritten2 = Math.max(maxWritten2, res[1]);
            if (writeOut)
              outTouched2 = Math.max(outTouched2, tagPrefix2 + res[0]);
            if (round !== multiPass - 1 && useResult)
              cur = target;
          }
          if (hasTag) {
            const tag = getTag();
            if (dir === "encrypt") {
              if (tagLeft)
                copyFast(out2, 0, tag, 0, tagLen);
              else
                copyFast(out2, tagPrefix2 + cipherOutLen2, tag, 0, tagLen);
            } else if (!equalBytes(tag, passedTag)) {
              if (outTouched2)
                cleanFast(out2, outTouched2);
              throw new Error(def.tagError || "invalid tag");
            }
          }
          cleanInput();
          const finalLen = tagPrefix2 + outPos2 + tagSuffix2;
          return finalLen === out2.length ? out2 : out2.subarray(0, finalLen);
        } finally {
          if (work2Owned && work2 !== work)
            cleanFast(work2);
          if (workOwned)
            cleanFast(work);
          reset(maxWritten2);
        }
      }
      if (padding && dir === "decrypt" && !disablePadding && msg.length % blockLen !== 0)
        throw new Error(lengthError("decrypt") || "invalid data length");
      if (padding && dir === "decrypt" && !disablePadding && msg.length === 0)
        throw new Error(emptyError());
      if (padding && disablePadding && msg.length % blockLen !== 0)
        throw new Error(lengthError(dir) || "invalid data length");
      const rem = msg.length % blockLen;
      const pad = padding && dir === "encrypt" && !disablePadding ? rem === 0 ? blockLen : blockLen - rem : 0;
      const cipherOutLen = msg.length + pad;
      const tagPrefix = dir === "encrypt" && tagLeft ? tagLen : 0;
      const tagSuffix = dir === "encrypt" && hasTag && !tagLeft ? tagLen : 0;
      const outLen = tagPrefix + cipherOutLen + tagSuffix;
      const out = getOutput(outLen || 0, output, !!def.exactOutput);
      let pos = 0;
      let outPos = 0;
      let outTouched = 0;
      let maxWritten = 0;
      let lastBytes = 0;
      let processed = false;
      const dataOffset = def.dataOffset || 0;
      let offsetUsed = false;
      const nextOffset = () => {
        if (!offsetUsed && dataOffset) {
          offsetUsed = true;
          return dataOffset;
        }
        return 0;
      };
      try {
        const startBlocks = dir === "encrypt" ? m.encryptBlocksStart : m.decryptBlocksStart;
        const joinBlocks = dir === "encrypt" ? m.encryptBlocksJoin : m.decryptBlocksJoin;
        const halfBlocks = Math.min(maxBlocks >> 1, Math.floor(2.5 * 1024 * 1024 / blockLen)) & ~3;
        const halfBytes = halfBlocks * blockLen;
        if (typeof m._worker_join === "function" && startBlocks && joinBlocks && !dataOffset && halfBlocks >= 64 && msg.length > halfBytes) {
          const needPadFinal = !!(padding && !disablePadding);
          const pipeLimit = needPadFinal ? Math.floor((msg.length - halfBytes) / blockLen) * blockLen : msg.length;
          let hasPending = false;
          let pendingMask = 0;
          let pendingBlocks = 0;
          let pendingBufOff = 0;
          let pendingBytes = 0;
          let pendingIsLast = 0;
          let pendingLeft = 0;
          let curHalf = 0;
          try {
            while (pos < pipeLimit) {
              const remaining = pipeLimit - pos;
              const take = remaining < halfBytes ? remaining : halfBytes;
              const isLast = !needPadFinal && pos + take === msg.length ? 1 : 0;
              const blocks = Math.ceil(take / blockLen);
              const left = blocks * blockLen - take;
              const bufBlockOff = curHalf * halfBlocks;
              const bufByteOff = bufBlockOff * blockLen;
              copyFast(BUFFER, bufByteOff, msg, pos, take);
              let prevBytes = 0;
              let prevByteOff = 0;
              if (hasPending) {
                joinBlocks(pendingMask, pendingBufOff, pendingBlocks, pendingIsLast, pendingLeft);
                hasPending = false;
                pendingMask = 0;
                prevBytes = pendingBytes;
                prevByteOff = pendingBufOff * blockLen;
              }
              pendingMask = startBlocks(bufBlockOff, blocks);
              hasPending = true;
              pendingBlocks = blocks;
              pendingBufOff = bufBlockOff;
              pendingBytes = take;
              pendingIsLast = isLast;
              pendingLeft = left;
              maxWritten = Math.max(maxWritten, bufByteOff + blocks * blockLen);
              if (prevBytes) {
                copyFast(out, tagPrefix + outPos, BUFFER, prevByteOff, prevBytes);
                outTouched = Math.max(outTouched, tagPrefix + outPos + prevBytes);
                outPos += prevBytes;
              }
              pos += take;
              curHalf ^= 1;
              processed = true;
            }
            if (hasPending) {
              joinBlocks(pendingMask, pendingBufOff, pendingBlocks, pendingIsLast, pendingLeft);
              hasPending = false;
              pendingMask = 0;
              copyFast(out, tagPrefix + outPos, BUFFER, pendingBufOff * blockLen, pendingBytes);
              outTouched = Math.max(outTouched, tagPrefix + outPos + pendingBytes);
              outPos += pendingBytes;
              if (pendingIsLast)
                lastBytes = pendingBytes;
            }
          } finally {
            if (hasPending && pendingMask)
              m._worker_join(pendingMask);
          }
        }
        while (pos < msg.length) {
          const remaining = msg.length - pos;
          const off = nextOffset();
          let maxHere = off ? 1 : maxBlocks;
          let capacity = off ? blockLen - off : maxHere * blockLen;
          if (!off && padding && dir === "encrypt" && !disablePadding && maxHere === maxBlocks && maxBlocks > 1 && remaining === capacity) {
            maxHere -= 1;
            capacity = maxHere * blockLen;
          }
          const isLast = remaining <= capacity ? 1 : 0;
          const blocks = isLast ? Math.ceil(remaining / blockLen) : maxHere;
          const blockBytes = off ? blockLen - off : blocks * blockLen;
          const take = remaining < blockBytes ? remaining : blockBytes;
          const leftPad = off ? blockLen - off - take : 0;
          const left = off ? blockLen - take : blocks * blockLen - take;
          if (off)
            BUFFER.fill(0, 0, off);
          if (take)
            copyFast(BUFFER, off, msg, pos, take);
          if (leftPad)
            BUFFER.fill(0, off + take, off + take + leftPad);
          let padBlocks = 0;
          if (isLast && padding && dir === "encrypt" && !disablePadding) {
            if (!m.addPadding)
              throw new Error("missing padding");
            padBlocks = m.addPadding(take, left, blockLen);
          }
          const padApplied = padding && dir === "encrypt" && !disablePadding;
          const totalBlocks = blocks + padBlocks;
          runBlocks(dir, totalBlocks, isLast, padApplied ? 0 : left, -1);
          const bytes = padApplied ? totalBlocks * blockLen : padBlocks ? totalBlocks * blockLen : take;
          if (bytes) {
            copyFast(out, tagPrefix + outPos, BUFFER, off, bytes);
            maxWritten = Math.max(maxWritten, off + totalBlocks * blockLen);
            outTouched = Math.max(outTouched, tagPrefix + outPos + bytes);
            outPos += bytes;
          }
          if (isLast)
            lastBytes = bytes;
          pos += take;
          processed = processed || totalBlocks > 0 || isLast === 1;
          if (isLast)
            break;
        }
        if (!processed) {
          if (padding && dir === "encrypt" && !disablePadding) {
            if (!m.addPadding)
              throw new Error("missing padding");
            const padBlocks = m.addPadding(0, 0, blockLen);
            runBlocks(dir, padBlocks, 1, 0, -1);
            const bytes = padBlocks * blockLen;
            if (bytes) {
              copyFast(out, tagPrefix + outPos, BUFFER, 0, bytes);
              maxWritten = Math.max(maxWritten, bytes);
              outTouched = Math.max(outTouched, tagPrefix + outPos + bytes);
              outPos += bytes;
            }
          } else {
            runBlocks(dir, 0, 1, 0, -1);
          }
        }
        if (padding && dir === "decrypt" && !disablePadding) {
          if (!m.verifyPadding)
            throw new Error("missing padding");
          const pad2 = m.verifyPadding(lastBytes, blockLen);
          if (pad2 > blockLen || pad2 === 0) {
            if (outTouched)
              cleanFast(out, outTouched);
            throw new Error(padError());
          }
          outPos -= pad2;
        }
        if (hasTag) {
          const tag = getTag();
          if (dir === "encrypt") {
            if (tagLeft)
              copyFast(out, 0, tag, 0, tagLen);
            else
              copyFast(out, tagPrefix + cipherOutLen, tag, 0, tagLen);
          } else if (!equalBytes(tag, passedTag)) {
            if (outTouched)
              cleanFast(out, outTouched);
            throw new Error(def.tagError || "invalid tag");
          }
        }
        cleanInput();
        const finalLen = tagPrefix + outPos + tagSuffix;
        return finalLen === out.length ? out : out.subarray(0, finalLen);
      } finally {
        reset(maxWritten);
      }
    } catch (e) {
      cleanInput();
      reset(0);
      throw e;
    }
  };
  class StreamCipher {
    buf;
    pos;
    state;
    finished;
    destroyed;
    dir;
    remaining;
    disablePadding;
    offsetUsed;
    constructor(dir, key, args = []) {
      this.finished = false;
      this.destroyed = false;
      this.offsetUsed = false;
      this.buf = new Uint8Array(blockLen * 2);
      this.pos = 0;
      if (dir instanceof StreamCipher) {
        this.dir = dir.dir;
        this.remaining = dir.remaining;
        this.disablePadding = dir.disablePadding;
        this.state = copyBytes(dir.state);
        return;
      }
      if (!mod || !key)
        throw new Error("missing module or key");
      def.validate?.(key, ...args);
      this.dir = dir;
      this.remaining = def.counterLimit?.(args) ?? Infinity;
      this.disablePadding = initCipher(dir, key, args);
      this.state = copyBytes(STATE);
      mod.reset(0);
    }
    _restoreState() {
      copyFast(STATE, 0, this.state, 0, STATE.length);
    }
    _saveState() {
      copyFast(this.state, 0, STATE, 0, STATE.length);
    }
    update(data, output) {
      abytes(data);
      if (this.destroyed)
        throw new Error("Cipher instance has been destroyed");
      if (this.finished)
        throw new Error("Cipher#finish() has already been called");
      if (data.length > this.remaining)
        throw new Error(def.counterError || "counter overflow");
      const holdLast = padding && !this.disablePadding && this.dir === "decrypt" ? blockLen : 0;
      let off = this.offsetUsed ? 0 : def.dataOffset || 0;
      const total = this.pos + data.length;
      const blocks = Math.floor((total + off - holdLast) / blockLen);
      const outLen = Math.max(0, blocks * blockLen - off);
      const out = getOutput(outLen, output, !!def.exactOutput && output?.length !== total);
      const overlaps = !!(output && overlapBytes(data, out));
      if (overlaps && def.noOverlap)
        throw new Error("input and output cannot overlap");
      const copy = overlaps && out.byteOffset + this.pos > data.byteOffset ? copyBytes(data) : void 0;
      if (copy)
        data = copy;
      let msgPos = 0;
      let maxWritten = 0;
      try {
        if (outLen)
          this._restoreState();
        for (let outPos = 0; outPos < outLen; ) {
          const take = off ? blockLen - off : Math.min(maxBlocks * blockLen, outLen - outPos);
          const buffered = Math.min(take, this.pos);
          if (off)
            BUFFER.fill(0, 0, off);
          copyFast(BUFFER, off, this.buf, 0, buffered);
          copyFast(BUFFER, off + buffered, data, msgPos, take - buffered);
          msgPos += take - buffered;
          this.pos -= buffered;
          if (this.pos)
            this.buf.copyWithin(0, buffered, buffered + this.pos);
          maxWritten = Math.max(maxWritten, off + take);
          runBlocks(this.dir, (off + take) / blockLen, 0, off, -1);
          copyFast(out, outPos, BUFFER, off, take);
          outPos += take;
          if (off)
            this.offsetUsed = true;
          off = 0;
        }
        const leftover = data.length - msgPos;
        copyFast(this.buf, this.pos, data, msgPos, leftover);
        this.pos += leftover;
        this.remaining -= data.length;
        if (outLen)
          this._saveState();
        return out.subarray(0, outLen);
      } finally {
        if (copy)
          cleanFast(copy);
        if (outLen)
          reset(maxWritten);
      }
    }
    finish(tag) {
      if (this.destroyed)
        throw new Error("Cipher instance has been destroyed");
      if (this.finished)
        throw new Error("Cipher#finish() has already been called");
      this.finished = true;
      if (padding && (this.disablePadding || this.dir === "decrypt") && this.pos % blockLen)
        throw new Error(lengthError(this.dir) || "invalid data length");
      this._restoreState();
      if (!mod)
        throw new Error("missing module");
      const m = mod;
      const off = this.pos && !this.offsetUsed ? def.dataOffset || 0 : 0;
      let blocks = this.pos ? 1 : 0;
      let left = blocks * blockLen - this.pos;
      let tagOut;
      try {
        if (this.pos) {
          if (left)
            BUFFER.fill(0, 0, blockLen);
          copyFast(BUFFER, off, this.buf, 0, this.pos);
        }
        if (padding && !this.disablePadding && this.dir === "encrypt") {
          if (!m.addPadding)
            throw new Error("missing padding");
          blocks += m.addPadding(this.pos, left, blockLen);
          left = 0;
        }
        runBlocks(this.dir, blocks, 1, left, -1);
        let outLen = blocks * blockLen - left;
        if (padding && !this.disablePadding && this.dir === "decrypt") {
          if (!m.verifyPadding)
            throw new Error("missing padding");
          if (!outLen)
            throw new Error(emptyError());
          const pad = m.verifyPadding(outLen, blockLen);
          if (pad < 1 || pad > blockLen)
            throw new Error(padError());
          outLen -= pad;
        }
        const data = copyBytes(BUFFER.subarray(off, off + outLen));
        if (hasTag) {
          const computed = getTag();
          if (this.dir === "encrypt")
            tagOut = copyBytes(computed.subarray(0, tagLength));
          else if (!tag || !equalBytes(computed, tag)) {
            data.fill(0);
            throw new Error(def.tagError || "invalid tag");
          }
        }
        return { data, tag: tagOut };
      } finally {
        reset(Math.max(blocks * blockLen, tagLength || 0));
      }
    }
    destroy() {
      this.destroyed = true;
      cleanFast(this.state);
      cleanFast(this.buf);
    }
    _cloneInto(to) {
      if (this.destroyed)
        throw new Error("Cipher instance has been destroyed");
      const dst = to || new StreamCipher(this);
      if (!(dst instanceof StreamCipher))
        throw new Error("wrong instance");
      if (dst.buf.length !== this.buf.length)
        throw new Error("wrong buffer length");
      if (this.pos)
        copyFast(dst.buf, 0, this.buf, 0, this.pos);
      dst.pos = this.pos;
      if (to) {
        if (dst.state.length !== this.state.length)
          throw new Error("wrong state length");
        copyFast(dst.state, 0, this.state, 0, this.state.length);
        dst.dir = this.dir;
        dst.remaining = this.remaining;
        dst.disablePadding = this.disablePadding;
      }
      dst.offsetUsed = this.offsetUsed;
      dst.finished = !!this.finished;
      dst.destroyed = !!this.destroyed;
      return dst;
    }
    clone() {
      return this._cloneInto();
    }
  }
  const cipherFactory = ((key, ...args) => {
    lazyInit();
    abytes(key);
    if (def.nonceLength !== void 0) {
      const nonce = args[0];
      abytes(nonce, def.varSizeNonce ? void 0 : def.nonceLength, "nonce");
    }
    const aadStart = def.nonceLength !== void 0 ? 1 : 0;
    if (!def.withAAD) {
      for (let i = aadStart; i < args.length; i++)
        if (isBytes(args[i]))
          throw new Error("AAD not supported");
    }
    if (def.withAAD && def.nonceLength !== void 0 && args.length > aadStart + 1)
      throw new TypeError("AAD expected as a single argument");
    if (def.withAAD && args[aadStart] !== void 0)
      abytes(args[aadStart], void 0, "AAD");
    if (def.validate)
      def.validate(key, ...args);
    let used = false;
    const make = (dir) => {
      const fn = (data, output) => {
        abytes(data);
        if (output !== void 0 && def.noOutput)
          throw new Error("cipher output not supported");
        if (dir === "encrypt") {
          if (used)
            throw new Error("cannot encrypt() twice with same key + nonce");
          used = true;
        }
        return process(dir, data, output, key, args);
      };
      let run;
      Object.assign(fn, {
        async: (data, output, opts) => (run || (run = mkAsync(function* (setup, data2, output2, opts2) {
          const setupMode = setup;
          if (!setupMode.isAsync && !opts2?.onProgress)
            return fn(data2, output2);
          const tick = !setupMode.isAsync ? !opts2?.onProgress ? (setupMode({ total: 0 }), (_inc) => false) : setupMode({ total: data2.length, onProgress: opts2.onProgress }) : setupMode({
            total: data2.length,
            asyncTick: opts2?.asyncTick,
            onProgress: opts2?.onProgress,
            nextTick: opts2?.nextTick,
            stateBytes: STATE.length,
            save: (state) => state.set(STATE),
            restore: (state) => STATE.set(state)
          });
          const out = fn(data2, output2);
          if ((setupMode.isAsync || !!opts2?.onProgress) && tick(data2.length))
            yield;
          return out;
        }))).async(data, output, opts),
        create: () => {
          if (noStream)
            throw new Error("streaming is not supported");
          return new StreamCipher(dir, key, args);
        }
      });
      return fn;
    };
    return { encrypt: make("encrypt"), decrypt: make("decrypt") };
  });
  Object.assign(cipherFactory, {
    blockSize: def.blockLen,
    blockLen: def.blockLen,
    nonceLength: def.nonceLength,
    tagLength: def.tagLength,
    varSizeNonce: def.varSizeNonce,
    getPlatform: () => platform
  });
  if (def.withAAD)
    cipherFactory.withAAD = true;
  return Object.freeze(cipherFactory);
};

// node_modules/@awasm/noble/ciphers.js
var setCounterBytes = (c, counter) => {
  const v = counter >>> 0;
  c[0] = v & 255;
  c[1] = v >>> 8 & 255;
  c[2] = v >>> 16 & 255;
  c[3] = v >>> 24 & 255;
  c[4] = 0;
  c[5] = 0;
  c[6] = 0;
  c[7] = 0;
};
var own = (obj, key) => obj && Object.hasOwn(obj, key) ? obj[key] : void 0;
var initArx = (mod, key, nonce, opts, cfg) => {
  const { allowShortKeys, extendNonce, counterLength, counterRight } = cfg;
  const counter = own(opts, "counter") ?? 0;
  let k = key;
  let sigma = key.length === 16 ? ARX_SIGMA16 : ARX_SIGMA32;
  if (key.length === 16 && allowShortKeys) {
    const kk = new Uint8Array(32);
    kk.set(key);
    kk.set(key, 16);
    k = kk;
    sigma = ARX_SIGMA16;
  }
  let n = nonce;
  if (extendNonce) {
    if (!mod.derive)
      throw new Error("arx: extendNonce requires derive");
    mod.segments["state.sigma"].set(sigma);
    mod.segments["state.key"].set(k);
    mod.segments["derive.nonce"].set(nonce.subarray(0, 16));
    mod.derive();
    k = mod.segments["derive.out"];
    n = nonce.subarray(16);
  }
  const nonceNcLen = 16 - counterLength;
  if (nonceNcLen !== 12) {
    const nc = new Uint8Array(12);
    const off = counterRight ? 0 : 12 - n.length;
    nc.set(n, off);
    n = nc;
  }
  mod.segments["state.sigma"].set(sigma);
  mod.segments["state.key"].set(k);
  const nonceBytes = mod.segments["state.nonce"].length;
  mod.segments["state.nonce"].set(n.length === nonceBytes ? n : n.subarray(0, nonceBytes));
  setCounterBytes(mod.segments["state.counter"], counter);
};
var validateArx = (key, nonce, opts, cfg) => {
  const { allowShortKeys, extendNonce, counterLength } = cfg;
  abytes(key, void 0, "key");
  abytes(nonce, void 0, "nonce");
  const value = own(opts, "counter");
  const counter = value === void 0 ? 0 : value;
  anumber(counter, "counter");
  if (counter < 0 || counter >= 2 ** 32 - 1)
    throw new Error("arx: counter overflow");
  if (key.length === 32) {
  } else if (key.length === 16 && allowShortKeys) {
  } else {
    abytes(key, 32, "arx key");
    throw new Error("invalid key size");
  }
  let n = nonce;
  if (extendNonce) {
    if (nonce.length !== 24)
      throw new Error("arx: extended nonce must be 24 bytes");
    n = nonce.subarray(16);
  }
  const nonceNcLen = 16 - counterLength;
  if (nonceNcLen !== n.length)
    throw new Error(`arx: nonce must be ${nonceNcLen} or 16 bytes`);
};
var arxAeadBase = (cfg, tagLeft = false, withAAD = true) => ({
  blockLen: 64,
  tagLength: 16,
  ...withAAD ? { withAAD: true } : {},
  tagLeft,
  tagError: "invalid tag",
  validate: (key, nonce, aad) => {
    validateArx(key, nonce, void 0, cfg);
    if (withAAD && aad !== void 0)
      abytes(aad, void 0, "AAD");
  },
  init: (mod, dir, key, nonce, aad) => {
    const iv = nonce;
    const aadBytes = withAAD ? aad : void 0;
    initArx(mod, key, iv, void 0, cfg);
    const aadLen = aadBytes ? aadBytes.length : 0;
    const aadLo = aadLen >>> 0;
    const aadHi = Math.floor(aadLen / 4294967296) >>> 0;
    if (dir === "encrypt")
      mod.encryptInit(aadLo, aadHi);
    else
      mod.decryptInit(aadLo, aadHi);
    if (aadBytes && aadBytes.length)
      aadBlocks(mod, aadBytes);
  },
  getTag: (mod) => {
    mod.tagFinish();
    return mod.segments["state.poly.tag"];
  }
});
var chachaPolyLimit = {
  counterLimit: () => 4294967294 * 64,
  counterError: "arx: counter overflow"
};
var chacha20poly1305 = /* @__PURE__ */ (() => Object.freeze({
  ...chachaPolyLimit,
  .../* @__PURE__ */ arxAeadBase({
    allowShortKeys: false,
    counterLength: 4,
    counterRight: false
  }),
  nonceLength: 12
}))();
var xchacha20poly1305 = /* @__PURE__ */ (() => Object.freeze({
  ...chachaPolyLimit,
  .../* @__PURE__ */ arxAeadBase({
    allowShortKeys: false,
    counterLength: 8,
    counterRight: false,
    extendNonce: true
  }),
  nonceLength: 24
}))();
var xsalsa20poly1305 = /* @__PURE__ */ (() => Object.freeze({
  .../* @__PURE__ */ arxAeadBase({ allowShortKeys: true, counterLength: 8, counterRight: true, extendNonce: true }, true, false),
  dataOffset: 32,
  nonceLength: 24
}))();
var streamBlocks = (mod, data, blockLen, run) => {
  const buffer = mod.segments.buffer;
  const maxBlocks = Math.floor(buffer.length / blockLen);
  let pos = 0;
  while (pos < data.length) {
    const remaining = data.length - pos;
    const blocks = Math.min(maxBlocks, Math.ceil(remaining / blockLen));
    const take = Math.min(remaining, blocks * blockLen);
    const left = blocks * blockLen - take;
    if (take)
      buffer.set(data.subarray(pos, pos + take), 0);
    if (left)
      buffer.fill(0, take, take + left);
    run(blocks, remaining <= maxBlocks * blockLen ? 1 : 0, left);
    buffer.fill(0, 0, blocks * blockLen);
    pos += take;
  }
};
var aadBlocks = (mod, data) => {
  streamBlocks(mod, data, 16, (blocks, isLast, left) => {
    mod.aadBlocks(blocks, isLast, left);
  });
};

// node_modules/@awasm/noble/targets/wasm/chacha_poly1305.js
function init_module4(_imports = {}, pool) {
  const _importsEmbed = { env: {} };
  _imports = { ..._importsEmbed, ..._imports };
  for (const k in _importsEmbed)
    _imports[k] = { ..._importsEmbed[k], ..._imports[k] || {} };
  ;
  if (!_imports.env._memory)
    _imports.env._memory = new WebAssembly.Memory({ initial: 161, maximum: 161, shared: false });
  const code = Uint8Array.from(atob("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AogGIQdBACgCkAYhCEEAKAKYBiEJQQAoAqAGIQpBACAGIAcgCCAJIAohBiEHIQghCSEKIQsCQANAIAtBAWohDCAEIAtBAnQiDWpBBHRBsAdqIg4oAgAhMyAOQQRqIg4oAgAhNCAOQQRqIg4oAgAhNSAOQQRqKAIAIQ4gDSAEQQFqakEEdEGwB2oiNigCACE3IDZBBGoiNigCACE4IDZBBGoiNigCACE5IDZBBGooAgAhNiANIARBAmpqQQR0QbAHaiI6KAIAITsgOkEEaiI6KAIAITwgOkEEaiI6KAIAIT0gOkEEaigCACE6IA0gBEEDampBBHRBsAdqIg0oAgAhPiANQQRqIg0oAgAhPyANQQRqIg0oAgAhQCANQQRqKAIAIQ0gCiAzQf///x9xaq0hQSA3Qf///x9xrSFCIDtB////H3GtIUMgPkH///8fca0hRCAJIDNBGnYgNEEGdHJB////H3FqrSFFIDdBGnYgOEEGdHJB////H3GtIUYgO0EadiA8QQZ0ckH///8fca0hRyA+QRp2ID9BBnRyQf///x9xrSFIIAggNEEUdiA1QQx0ckH///8fcWqtIUkgOEEUdiA5QQx0ckH///8fca0hSiA8QRR2ID1BDHRyQf///x9xrSFLID9BFHYgQEEMdHJB////H3GtIUwgByA1QQ52IA5BEnRyQf///x9xaq0hTSA5QQ52IDZBEnRyQf///x9xrSFOID1BDnYgOkESdHJB////H3GtIU8gQEEOdiANQRJ0ckH///8fca0hUCAGIA5BCHZBgICACHJB////H3FqrSFRIDZBCHZBgICACHJB////H3GtIVIgOkEIdkGAgIAIckH///8fca0hUyANQQh2QYCAgAhyQf///x9xrSFUIEEgD34gRSAXfnwgSSAVfnwgTSATfnwgUSARfnwgQiAYfiBGICB+fCBKIB5+fCBOIBx+fCBSIBp+fHwgQyAhfiBHICl+fCBLICd+fCBPICV+fCBTICN+fCBEICp+IEggMn58IEwgMH58IFAgLn58IFQgLH58fHwhVSBBIBB+IEUgD358IEkgF358IE0gFX58IFEgE358IEIgGX4gRiAYfnwgSiAgfnwgTiAefnwgUiAcfnx8IEMgIn4gRyAhfnwgSyApfnwgTyAnfnwgUyAlfnwgRCArfiBIICp+fCBMIDJ+fCBQIDB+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D358IBsgF358IBwgFX58IR8gGCAUfiAZIBJ+fCAaIBB+fCAbIA9+fCAcIBd+fCEgIBggFn4gGSAUfnwgGiASfnwgGyAQfnwgHCAPfnwhGCAdQv///x+DIBhCGohCBX58IhlC////H4MgGEL///8fgyAgQhqIfCIYQhqIQgV+fCIaQv///x+DpyEMIB5C////H4MgHUIaiHwiG0L///8fgyAZQhqIfCAaQhqIfKchDSAfQv///x+DIB5CGoh8IhlC////H4MgG0IaiHynIQ4gIEL///8fgyAfQhqIfCIaQv///x+DIBlCGoh8pyEzIBhC////H4MgGkIaiHynITQgCyAMIA0gDiAzIDQhBSEGIQchCCEJIQogCyABSQ0ACwtBACAJrTcDgAZBACAIrTcDiAZBACAHrTcDkAZBACAGrTcDmAZBACAFrTcDoAYLCwvJAwIOfwF+QQAoAoAGIQBBACgCiAYhAUEAKAKQBiECQQAoApgGIQNBACgCoAYhBCAAIAQgAyACIAFBGnZqIgBBGnZqIgJBGnZqIgNBGnZBBWxqIgRB////H3EhBSABQf///x9xIARBGnZqIgFB////H3EhBCAAQf///x9xIAFBGnZqIgBB////H3EhASACQf///x9xIABBGnZqIgBB////H3EhAiAEIANB////H3EgAEEadmoiACACIAEgBCAFQQVqIgNBGnZqIgRBGnZqIgZBGnZqIgdBGnZqQYCAgCBrIghBH3ZBAWsiCUF/cyIKcSAJIARB////H3FxciEEIAEgCnEgCSAGQf///x9xcXIhAUEAKALQBiEGQQAoAtgGIQtBACgC4AYhDEEAKALoBiENQQAgBEEadCAFIApxciAJIANB////H3Fxcq0gBq18Ig6nNgKQB0EAIARBBnYgAUEUdHKtIAutfCAOQiCIfCIOpzYClAdBACABQQx2IAIgCnEgCSAHQf///x9xcXIiAUEOdHKtIAytfCAOQiCIfCIOpzYCmAdBACABQRJ2IAAgCnEgCCAJcXJBCHRyrSANrXwgDkIgiHynNgKcBwvOAgEJf0EAKAJgIQBBACgCZCEBQQAoAmghAkEAKAJsIQNBACgCcCEEQQAoAnQhBUEAKAJ4IQZBACgCfCEHIABB/////wBxIQAgAUH8////AHEhASACQfz///8AcSECIANB/P///wBxIQNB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"), (char) => char.charCodeAt(0));
  const module = new WebAssembly.Module(code);
  const instance = new WebAssembly.Instance(module, _imports);
  ;
  const _exports = instance.exports;
  const buffer = _exports.memory ? _exports.memory.buffer : new ArrayBuffer(0);
  const memoryExport = new Uint8Array(buffer, 0, 10491872);
  const segments = Object.freeze({
    state: new Uint8Array(memoryExport.buffer, 0, 932),
    state_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 0, 932)]),
    "state.counter": new Uint8Array(memoryExport.buffer, 0, 8),
    "state.counter_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 0, 8)]),
    "state.sigma": new Uint8Array(memoryExport.buffer, 16, 16),
    "state.sigma_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 16, 16)]),
    "state.key": new Uint8Array(memoryExport.buffer, 32, 32),
    "state.key_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 32, 32)]),
    "state.nonce": new Uint8Array(memoryExport.buffer, 64, 12),
    "state.nonce_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 64, 12)]),
    "state.aadLen": new Uint8Array(memoryExport.buffer, 80, 8),
    "state.aadLen_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 80, 8)]),
    "state.dataLen": new Uint8Array(memoryExport.buffer, 88, 8),
    "state.dataLen_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 88, 8)]),
    "state.poly": new Uint8Array(memoryExport.buffer, 96, 836),
    "state.poly_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 96, 836)]),
    "state.poly.key": new Uint8Array(memoryExport.buffer, 96, 32),
    "state.poly.key_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 96, 32)]),
    "state.poly.r": new Uint8Array(memoryExport.buffer, 128, 320),
    "state.poly.r_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 128, 320)]),
    "state.poly.r5": new Uint8Array(memoryExport.buffer, 448, 320),
    "state.poly.r5_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 448, 320)]),
    "state.poly.h": new Uint8Array(memoryExport.buffer, 768, 80),
    "state.poly.h_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 768, 80)]),
    "state.poly.pad": new Uint8Array(memoryExport.buffer, 848, 64),
    "state.poly.pad_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 848, 64)]),
    "state.poly.tag": new Uint8Array(memoryExport.buffer, 912, 16),
    "state.poly.tag_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 912, 16)]),
    "state.poly.hasPow": new Uint8Array(memoryExport.buffer, 928, 4),
    "state.poly.hasPow_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 928, 4)]),
    buffer: new Uint8Array(memoryExport.buffer, 944, 10485760),
    buffer_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 944, 10485760)]),
    derive: new Uint8Array(memoryExport.buffer, 10486704, 48),
    derive_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 10486704, 48)]),
    "derive.nonce": new Uint8Array(memoryExport.buffer, 10486704, 16),
    "derive.nonce_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 10486704, 16)]),
    "derive.out": new Uint8Array(memoryExport.buffer, 10486720, 32),
    "derive.out_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 10486720, 32)]),
    polyPartials: new Uint8Array(memoryExport.buffer, 10486752, 5120),
    polyPartials_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 10486752, 5120)])
  });
  return Object.freeze({ ..._exports, memory: memoryExport, segments });
}
var _cache4;
function arx(_imports = {}, pool) {
  if (_cache4)
    return _cache4;
  return _cache4 = init_module4(_imports, pool);
}

// node_modules/@awasm/noble/targets/wasm/salsa_poly1305.js
function init_module5(_imports = {}, pool) {
  const _importsEmbed = { env: {} };
  _imports = { ..._importsEmbed, ..._imports };
  for (const k in _importsEmbed)
    _imports[k] = { ..._importsEmbed[k], ..._imports[k] || {} };
  ;
  if (!_imports.env._memory)
    _imports.env._memory = new WebAssembly.Memory({ initial: 161, maximum: 161, shared: false });
  const code = Uint8Array.from(atob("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akENd3MiHiAZIAkgESAVIBkgCWpBB3dzIh8gGWpBCXdzIiAgH2pBDXdzIiEgIGpBEndzIiIgFiAGIA5qQQd3cyIjakEHd3MhJCATIBcgByAPIBNqQQd3cyIlIA9qQQl3cyImICVqQQ13cyInIBQgHiAdakESd3MiHiAfakEHd3MhKCAOIBIgIyAGakEJd3MiKSAjakENd3MiKiAPICcgJmpBEndzIicgHGpBB3dzISsgISAGICogKWpBEndzIiEgJWpBB3dzISogJiAkICJqQQl3cyEmICkgKCAeakEJd3MhKSAgICsgJ2pBCXdzISAgHSAqICFqQQl3cyEdICMgJiAkakENd3MhIyAfICkgKGpBDXdzIR8gHCAgICtqQQ13cyEcICUgHSAqakENd3MhJSAiICMgJmpBEndzISIgHiAfIClqQRJ3cyEeICcgHCAgakESd3MhJyAhICUgHWpBEndzISEgIiAkICYgIyAfIB4gKCApICAgHCAnICsgKiAdICUgISEGIQchCCEJIQ4hDyEQIREhEiETIRQhFSEWIRchGCEZCyAbQQFqIhwhGyAcQQpJDQALCyAbIRoLIAwgGWpB/////wBxIQYgAiAYakH8////AHEhAiADIBdqQfz///8AcSEDIAQgFmpB/P///wBxIQRBACAGQf///x9xIgetNwOAA0EAIAdBBWytNwPABUEAIAZBGnYgAkEGdHJB////H3EiBq03A4gDQQAgBkEFbK03A8gFQQAgAkEUdiADQQx0ckH///8fcSICrTcDkANBACACQQVsrTcD0AVBACADQQ52IARBEnRyQf///x9xIgKtNwOYA0EAIAJBBWytNwPYBUEAIARBCHZB////H3EiAq03A6ADQQAgAkEFbK03A+AFQQAgBSAVaq03A+AGQQAgDSAUaq03A+gGQQAgCiATaq03A/AGQQAgCyASaq03A/gGQQBBADYCsAdBkAZBAEHQAPwLAEGgB0EAQRD8CwBBAEEBNgIQQQBCADcDAEEAIAGtQiCGIACthDcDYEEAQgA3A2gL0CUEC38kfg5/GH4gAEEEdiEEIAEgAiADQQBHcUEAR2tBAnYhBQJAAkAgBUUNAEEAKAKwByEGAkAgBg0AQQAoAoADIQZBACgCiAMhB0EAKAKQAyEIQQAoApgDIQlBACgCoAMhCkEAKALIBSELQQAoAtAFIQxBACgC2AUhDUEAKALgBSEOIAatIQ8gB60hECAOrSERIAitIRIgDa0hEyAJrSEUIAytIRUgCq0hFiALrSEXIA8gD34gECARfnwgEiATfnwgFCAVfnwgFiAXfnwiGEL///8fgyEZIA8gEH4hGiAYQhqIIBlCGoh8IBogGnwgEiARfnwgFCATfnwgFiAVfnx8IhhC////H4MhGiAPIBJ+IRsgGEIaiCAaQhqIfCAbIBAgEH58IBt8IBQgEX58IBYgE358fCIYQv///x+DIRsgDyAUfiEcIBAgEn4hHSAYQhqIIBtCGoh8IBwgHXwgHXwgHHwgFiARfnx8IhhC////H4MhHCAPIBZ+IR0gECAUfiEeIBhCGoggHEIaiHwgHSAefCASIBJ+fCAefCAdfHwiGEL///8fgyEdIBlC////H4MgGEIaiCAdQhqIfEIFfnwhGEEAIBhC////H4OnIgatIhk3A7ACQQAgBkEFbK03A/AEQQAgGkL///8fgyAYQhqIfKciBq0iGDcDuAJBACAGQQVsrTcD+ARBACAbQv///x+DpyIGrSIaNwPAAkEAIAZBBWytNwOABUEAIBxC////H4OnIgatIhs3A8gCQQAgBkEFbK03A4gFQQAgHUL///8fg6ciBq0iHDcD0AJBACAGQQVsrTcDkAUgGSAPfiAYIBF+fCAaIBN+fCAbIBV+fCAcIBd+fCIdQv///x+DIR4gHUIaiCAeQhqIfCAZIBB+IBggD358IBogEX58IBsgE358IBwgFX58fCIdQv///x+DIR8gHUIaiCAfQhqIfCAZIBJ+IBggEH58IBogD358IBsgEX58IBwgE358fCIdQv///x+DISAgHUIaiCAgQhqIfCAZIBR+IBggEn58IBogEH58IBsgD358IBwgEX58fCIdQv///x+DISEgHUIaiCAhQhqIfCAZIBZ+IBggFH58IBogEn58IBsgEH58IBwgD358fCIYQv///x+DIRkgHkL///8fgyAYQhqIIBlCGoh8QgV+fCEYQQAgGEL///8fg6ciBq0iGjcD4AFBACAGQQVsrTcDoARBACAfQv///x+DIBhCGoh8pyIGrSIYNwPoAUEAIAZBBWytNwOoBEEAICBC////H4OnIgatIhs3A/ABQQAgBkEFbK03A7AEQQAgIUL///8fg6ciBq0iHDcD+AFBACAGQQVsrTcDuARBACAZQv///x+DpyIGrSIZNwOAAkEAIAZBBWytNwPABCAaIA9+IBggEX58IBsgE358IBwgFX58IBkgF358IhdC////H4MhHSAXQhqIIB1CGoh8IBogEH4gGCAPfnwgGyARfnwgHCATfnwgGSAVfnx8IhVC////H4MhFyAVQhqIIBdCGoh8IBogEn4gGCAQfnwgGyAPfnwgHCARfnwgGSATfnx8IhNC////H4MhFSATQhqIIBVCGoh8IBogFH4gGCASfnwgGyAQfnwgHCAPfnwgGSARfnx8IhFC////H4MhEyARQhqIIBNCGoh8IBogFn4gGCAUfnwgGyASfnwgHCAQfnwgGSAPfnx8Ig9C////H4MhECAdQv///x+DIA9CGoggEEIaiHxCBX58IQ9BACAPQv///x+DpyIGrTcDkAFBACAGQQVsrTcD0ANBACAXQv///x+DIA9CGoh8pyIGrTcDmAFBACAGQQVsrTcD2ANBACAVQv///x+DpyIGrTcDoAFBACAGQQVsrTcD4ANBACATQv///x+DpyIGrTcDqAFBACAGQQVsrTcD6ANBACAQQv///x+DpyIGrTcDsAFBACAGQQVsrTcD8ANBAEEBNgKwBwtBACkDkAEhD0EAKQOYASEQQQApA9gDIRFBACkDoAEhEkEAKQPgAyETQQApA6gBIRRBACkD6AMhFUEAKQOwASEWQQApA/ADIRdBACkD4AEhGEEAKQPoASEZQQApA6gEIRpBACkD8AEhG0EAKQOwBCEcQQApA/gBIR1BACkDuAQhHkEAKQOAAiEfQQApA8AEISBBACkDsAIhIUEAKQO4AiEiQQApA/gEISNBACkDwAIhJEEAKQOABSElQQApA8gCISZBACkDiAUhJ0EAKQPQAiEoQQApA5AFISlBACkDgAMhKkEAKQOIAyErQQApA8gFISxBACkDkAMhLUEAKQPQBSEuQQApA5gDIS9BACkD2AUhMEEAKQOgAyExQQApA+AFITJBACgCkAYhBkEAKAKYBiEHQQAoAqAGIQhBACgCqAYhCUEAKAKwBiEKQQAgBiAHIAggCSAKIQYhByEIIQkhCiELAkADQCALQQFqIQwgBCALQQJ0Ig1qQQR0QcAHaiIOKAIAITMgDkEEaiIOKAIAITQgDkEEaiIOKAIAITUgDkEEaigCACEOIA0gBEEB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fCAbIBV+fCAcIBN+fCEeIBggEn4gGSAQfnwgGiAPfnwgGyAXfnwgHCAVfnwhHyAYIBR+IBkgEn58IBogEH58IBsgD358IBwgF358ISAgGCAWfiAZIBR+fCAaIBJ+fCAbIBB+fCAcIA9+fCEYIB1C////H4MgGEIaiEIFfnwiGUL///8fgyAYQv///x+DICBCGoh8IhhCGohCBX58IhpC////H4OnIQ4gHkL///8fgyAdQhqIfCIbQv///x+DIBlCGoh8IBpCGoh8pyEzIB9C////H4MgHkIaiHwiGUL///8fgyAbQhqIfKchNCAgQv///x+DIB9CGoh8IhpC////H4MgGUIaiHynITUgGEL///8fgyAaQhqIfKchNiANIA4gMyA0IDUgNiEHIQghCSEKIQshDCANIAZJDQALC0EAIAutNwOQBkEAIAqtNwOYBkEAIAmtNwOgBkEAIAitNwOoBkEAIAetNwOwBgsLDAELAkAgAUUNAEEAKQOAAyEPQQApA4gDIRBBACkDyAUhEUEAKQOQAyESQQApA9AFIRNBACkDmAMhFEEAKQPYBSEVQQApA6ADIRZBACkD4AUhF0EAKAKQBiEFQQAoApgGIQZBACgCoAYhB0EAKAKoBiEIQQAoArAGIQlBACAFIAYgByAIIAkhBSEGIQchCCEJIQoCQANAIApBAWohCyAEIApqQQR0QcAHaiIMKAIAIQ0gDEEEaiIMKAIAIQ4gDEEEaiIMKAIAITMgDEEEaigCACEMIAkgDUH///8fcWqtIRggCCANQRp2IA5BBnRyQf///x9xaq0hGSAHIA5BFHYgM0EMdHJB////H3FqrSEaIAYgM0EOdiAMQRJ0ckH///8fcWqtIRsgBSAMQQh2QQBBgICACCALIAFGIANBAEcgAnFxG3JB////H3FqrSEcIBggD34gGSAXfnwgGiAVfnwgGyATfnwgHCARfnwhHSAYIBB+IBkgD358IBogF358IBsgFX58IBwgE358IR4gGCASfiAZIBB+fCAaIA9+fCAbIBd+fCAcIBV+fCEfIBggFH4gGSASfnwgGiAQfnwgGyAPfnwgHCAXfnwhICAYIBZ+IBkgFH58IBogEn58IBsgEH58IBwgD358IRggHUL///8fgyAYQhqIQgV+fCIZQv///x+DIBhC////H4MgIEIaiHwiGEIaiEIFfnwiGkL///8fg6chDCAeQv///x+DIB1CGoh8IhtC////H4MgGUIaiHwgGkIaiHynIQ0gH0L///8fgyAeQhqIfCIZQv///x+DIBtCGoh8pyEOICBC////H4MgH0IaiHwiGkL///8fgyAZQhqIfKchMyAYQv///x+DIBpCGoh8pyE0IAsgDCANIA4gMyA0IQUhBiEHIQghCSEKIAsgAUkNAAsLQQAgCa03A5AGQQAgCK03A5gGQQAgB603A6AGQQAgBq03A6gGQQAgBa03A7AGCwsLyQMCDn8BfkEAKAKQBiEAQQAoApgGIQFBACgCoAYhAkEAKAKoBiEDQQAoArAGIQQgACAEIAMgAiABQRp2aiIAQRp2aiICQRp2aiIDQRp2QQVsaiIEQf///x9xIQUgAUH///8fcSAEQRp2aiIBQf///x9xIQQgAEH///8fcSABQRp2aiIAQf///x9xIQEgAkH///8fcSAAQRp2aiIAQf///x9xIQIgBCADQf///x9xIABBGnZqIgAgAiABIAQgBUEFaiIDQRp2aiIEQRp2aiIGQRp2aiIHQRp2akGAgIAgayIIQR92QQFrIglBf3MiCnEgCSAEQf///x9xcXIhBCABIApxIAkgBkH///8fcXFyIQFBACgC4AYhBkEAKALoBiELQQAoAvAGIQxBACgC+AYhDUEAIARBGnQgBSAKcXIgCSADQf///x9xcXKtIAatfCIOpzYCoAdBACAEQQZ2IAFBFHRyrSALrXwgDkIgiHwiDqc2AqQHQQAgAUEMdiACIApxIAkgB0H///8fcXFyIgFBDnRyrSAMrXwgDkIgiHwiDqc2AqgHQQAgAUESdiAAIApxIAggCXFyQQh0cq0gDa18IA5CIIh8pzYCrAcL0gIBCX9BACgCcCEAQQAoAnQhAUEAKAJ4IQJBACgCfCEDQQAoAoABIQRBACgChAEhBUEAKAKIASEGQQAoAowBIQcgAEH/////AHEhACABQfz///8AcSEBIAJB/P///wBxIQIgA0H8////AHEhA0EAIABB////H3EiCK03A4ADQQAgCEEFbK03A8AFQQAgAEEadiABQQZ0ckH///8fcSIArTcDiANBACAAQQVsrTcDyAVBACABQRR2IAJBDHRyQf///x9xIgCtNwOQA0EAIABBBWytNwPQBUEAIAJBDnYgA0ESdHJB////H3Ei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"), (char) => char.charCodeAt(0));
  const module = new WebAssembly.Module(code);
  const instance = new WebAssembly.Instance(module, _imports);
  ;
  const _exports = instance.exports;
  const buffer = _exports.memory ? _exports.memory.buffer : new ArrayBuffer(0);
  const memoryExport = new Uint8Array(buffer, 0, 10491888);
  const segments = Object.freeze({
    state: new Uint8Array(memoryExport.buffer, 0, 948),
    state_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 0, 948)]),
    "state.counter": new Uint8Array(memoryExport.buffer, 0, 8),
    "state.counter_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 0, 8)]),
    "state.shiftSet": new Uint8Array(memoryExport.buffer, 16, 4),
    "state.shiftSet_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 16, 4)]),
    "state.sigma": new Uint8Array(memoryExport.buffer, 32, 16),
    "state.sigma_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 32, 16)]),
    "state.key": new Uint8Array(memoryExport.buffer, 48, 32),
    "state.key_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 48, 32)]),
    "state.nonce": new Uint8Array(memoryExport.buffer, 80, 8),
    "state.nonce_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 80, 8)]),
    "state.aadLen": new Uint8Array(memoryExport.buffer, 96, 8),
    "state.aadLen_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 96, 8)]),
    "state.dataLen": new Uint8Array(memoryExport.buffer, 104, 8),
    "state.dataLen_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 104, 8)]),
    "state.poly": new Uint8Array(memoryExport.buffer, 112, 836),
    "state.poly_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 112, 836)]),
    "state.poly.key": new Uint8Array(memoryExport.buffer, 112, 32),
    "state.poly.key_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 112, 32)]),
    "state.poly.r": new Uint8Array(memoryExport.buffer, 144, 320),
    "state.poly.r_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 144, 320)]),
    "state.poly.r5": new Uint8Array(memoryExport.buffer, 464, 320),
    "state.poly.r5_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 464, 320)]),
    "state.poly.h": new Uint8Array(memoryExport.buffer, 784, 80),
    "state.poly.h_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 784, 80)]),
    "state.poly.pad": new Uint8Array(memoryExport.buffer, 864, 64),
    "state.poly.pad_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 864, 64)]),
    "state.poly.tag": new Uint8Array(memoryExport.buffer, 928, 16),
    "state.poly.tag_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 928, 16)]),
    "state.poly.hasPow": new Uint8Array(memoryExport.buffer, 944, 4),
    "state.poly.hasPow_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 944, 4)]),
    buffer: new Uint8Array(memoryExport.buffer, 960, 10485760),
    buffer_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 960, 10485760)]),
    derive: new Uint8Array(memoryExport.buffer, 10486720, 48),
    derive_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 10486720, 48)]),
    "derive.nonce": new Uint8Array(memoryExport.buffer, 10486720, 16),
    "derive.nonce_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 10486720, 16)]),
    "derive.out": new Uint8Array(memoryExport.buffer, 10486736, 32),
    "derive.out_chunks": Object.freeze([new Uint8Array(memoryExport.buffer, 10486736, 32)]),
    polyPartials: new Uint8Array(memoryExport.buffer, 10486768, 5120),
    polyPartials_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 10486768, 5120)])
  });
  return Object.freeze({ ..._exports, memory: memoryExport, segments });
}
var _cache5;
function arx2(_imports = {}, pool) {
  if (_cache5)
    return _cache5;
  return _cache5 = init_module5(_imports, pool);
}

// node_modules/@awasm/noble/targets/wasm/scrypt.js
function init_module6(_imports = {}, pool) {
  const _importsEmbed = { env: {} };
  _imports = { ..._importsEmbed, ..._imports };
  for (const k in _importsEmbed)
    _imports[k] = { ..._importsEmbed[k], ..._imports[k] || {} };
  ;
  if (!_imports.env._memory)
    _imports.env._memory = new WebAssembly.Memory({ initial: 30, maximum: 30, shared: false });
  const code = Uint8Array.from(atob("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"), (char) => char.charCodeAt(0));
  const module = new WebAssembly.Module(code);
  const instance = new WebAssembly.Instance(module, _imports);
  ;
  const _exports = instance.exports;
  const buffer = _exports.memory ? _exports.memory.buffer : new ArrayBuffer(0);
  const memoryExport = new Uint8Array(buffer, 0, 1966080);
  const segments = Object.freeze({
    xorInput: new Uint8Array(memoryExport.buffer, 0, 655360),
    xorInput_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 0, 655360)]),
    output: new Uint8Array(memoryExport.buffer, 655360, 1310720),
    output_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 655360, 1310720)])
  });
  return Object.freeze({ ..._exports, memory: memoryExport, segments });
}
var _cache6;
function scrypt2(_imports = {}, pool) {
  if (_cache6)
    return _cache6;
  return _cache6 = init_module6(_imports, pool);
}

// node_modules/@awasm/noble/targets/wasm/argon2.js
function init_module7(_imports = {}, pool) {
  const _importsEmbed = { env: {} };
  _imports = { ..._importsEmbed, ..._imports };
  for (const k in _importsEmbed)
    _imports[k] = { ..._importsEmbed[k], ..._imports[k] || {} };
  ;
  if (!_imports.env._memory)
    _imports.env._memory = new WebAssembly.Memory({ initial: 4, maximum: 4, shared: false });
  const code = Uint8Array.from(atob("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AAEhMCApICogK0GAEGpqav0MAAAAAAAAAAAAAAAAAAAAAP1XAwAAITEgKSAqICtBgBhqamogMf1XAwABITEgKSAUQQVqQQN0IiogK2pq/QwAAAAAAAAAAAAAAAAAAAAA/VcDAAAhMiApICogK0GACGpqaiAy/VcDAAEhMiApICogK0GAEGpqav0MAAAAAAAAAAAAAAAAAAAAAP1XAwAAITMgKSAqICtBgBhqamogM/1XAwABITMgKSAUQQZqQQN0IiogK2pq/QwAAAAAAAAAAAAAAAAAAAAA/VcDAAAhNCApICogK0GACGpqaiA0/VcDAAEhNCApICogK0GAEGpqav0MAAAAAAAAAAAAAAAAAAAAAP1XAwAAITUgKSAqICtBgBhqamogNf1XAwABITUgKSAUQQdqQQN0IiogK2pq/QwAAAAAAAAAAAAAAAAAAAAA/VcDAAAhNiApICogK0GACGpqaiA2/VcDAAEhNiApICogK0GAEGpqav0MAAAAAAAAAAAAAAAAAAAAAP1XAwAAITcgKSAqICtBgBhqamogN/1XAwABITcgKSAUQQhqQQN0IiogK2pq/QwAAAAAAAAAAAAAAAAAAAAA/VcDAAAhOCApICogK0GACGpqaiA4/VcDAAEhOCApICogK0GAEGpqav0MAAAAAAAAAAAAAAAAAAAAAP1XAwAAITkgKSAqICtBgBhqamogOf1XAwABITkgKSAUQQlqQQN0IiogK2pq/QwAAAAAAAAAAAAAAAAAAAAA/VcDAAAhOiApICogK0GACGpqaiA6/VcDAAEhOiApICogK0GAEGpqav0MAAAAAAAAAAAAAAAAAAAAAP1XAwAAITsgKSAqICtBgBhqamogO/1XAwABITsgKSAUQQpqQQN0IiogK2pq/QwAAAAAAAAAAAAAAAAAAAAA/VcDAAAhPCApICogK0GACGpqaiA8/VcDAAEhPCApICogK0GAEGpqav0MAAAAAAAAAAAAAAAAAAAAAP1XAwAAIT0gKSAqICtBgBhqamogPf1XAwABIT0gKSAUQQtqQQN0IiogK2pq/QwAAAAAAAAAAAAAAAAAAAAA/VcDAAAhPiApICogK0GACGpqaiA+/VcDAAEhPiApICogK0GAEGpqav0MAAAAAAAAAAAAAAAAAAAAAP1XAwAAIT8gKSAqICtBgBhqamogP/1XAwAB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IDNBAf3LASAzQT/9zQH9UCEzIDRBAf3LASA0QT/9zQH9UCE0IDVBAf3LASA1QT/9zQH9UCE1IDZBAf3LASA2QT/9zQH9UCE2IDdBAf3LASA3QT/9zQH9UCE3IBVBAf3LASAVQT/9zQH9UCEVIBZBAf3LASAWQT/9zQH9UCEWAkACQCAPDQAgECAFbEEKdCIUIBdBA3QiKWogCUEKdCIqaiBI/VsDAAAgFCApICpBgAhqamogSP1bAwABIBQgKSAqQYAQampqIEv9WwMAACAUICkgKkGAGGpqaiBL/VsDAAEgFCAaQQN0IikgKmpqIBj9WwMAACAUICkgKkGACGpqaiAY/VsDAAEgFCApICpBgBBqamogGf1bAwAAIBQgKSAqQYAYampqIBn9WwMAASAUIBtBA3QiKSAqamogLP1bAwAAIBQgKSAqQYAIampqICz9WwMAASAUICkgKkGAEGpqaiAt/VsDAAAgFCApICpBgBhqamogLf1bAwABIBQgHEEDdCIpICpqaiAu/VsDAAAgFCApICpBgAhqamogLv1bAwABIBQgKSAqQYAQampqIC/9WwMAACAUICkgKkGAGGpqaiAv/VsDAAEgFCAdQQN0IikgKmpqIBX9WwMAACAUICkgKkGACGpqaiAV/VsDAAEgFCApICpBgBBqamogFv1bAwAAIBQgKSAqQYAYampqIBb9WwMAASAUIB5BA3QiKSAqamogMv1bAwAAIBQgKSAqQYAIampqIDL9WwMAASAUICkgKkGAEGpqaiAz/VsDAAAgFCApICpBgBhqamogM/1bAwABIBQgH0EDdCIpICpqaiA0/VsDAAAgFCApICpBgAhqamogNP1bAwABIBQgKSAqQYAQampqIDX9WwMAACAUICkgKkGAGGpqaiA1/VsDAAEgFCAgQQN0IikgKmpqIDb9WwMAACAUICkgKkGACGpqaiA2/VsDAAEgFCApICpBgBBqamogN/1bAwAAIBQgKSAqQYAYampqIDf9WwMAASAUICFBA3QiKSAqamogPP1bAwAAIBQgKSAqQYAIampqIDz9WwMAASAUICkgKkGAEGpqaiA9/VsDAAAgFCApICpBgBhqamogPf1bAwABIBQgIkEDdCIpICpqaiA6/VsDAAAgFCApICpBgAhqamogOv1bAwABIBQgKSAqQYAQampqIDv9WwMAACAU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"), (char) => char.charCodeAt(0));
  const module = new WebAssembly.Module(code);
  const instance = new WebAssembly.Instance(module, _imports);
  ;
  const _exports = instance.exports;
  const buffer = _exports.memory ? _exports.memory.buffer : new ArrayBuffer(0);
  const memoryExport = new Uint8Array(buffer, 0, 197376);
  const segments = Object.freeze({
    refBlocks: new Uint8Array(memoryExport.buffer, 0, 98304),
    refBlocks_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 0, 98304)]),
    inputBlocks: new Uint8Array(memoryExport.buffer, 98304, 98304),
    inputBlocks_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 98304, 98304)]),
    indices: new Uint8Array(memoryExport.buffer, 196608, 384),
    indices_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 196608, 384)]),
    refIndices: new Uint8Array(memoryExport.buffer, 196992, 384),
    refIndices_chunks: Object.freeze([new Uint8Array(memoryExport.buffer, 196992, 384)])
  });
  return Object.freeze({ ..._exports, memory: memoryExport, segments });
}
var _cache7;
function argon(_imports = {}, pool) {
  if (_cache7)
    return _cache7;
  return _cache7 = init_module7(_imports, pool);
}

// node_modules/@awasm/noble/targets/wasm/index.js
var sha2562 = /* @__PURE__ */ mkHash(sha2, sha256, "wasm");
var blake2b2 = /* @__PURE__ */ mkHash(blake2, blake2b, "wasm");
var blake33 = /* @__PURE__ */ mkHash(blake32, blake3, "wasm");
var chacha20poly13052 = /* @__PURE__ */ mkCipher(arx, chacha20poly1305, "wasm");
var xchacha20poly13052 = /* @__PURE__ */ mkCipher(arx, xchacha20poly1305, "wasm");
var xsalsa20poly13052 = /* @__PURE__ */ mkCipher(arx2, xsalsa20poly1305, "wasm");
var scrypt3 = /* @__PURE__ */ scrypt(scrypt2, { sha256: sha2562 }, "wasm");
var argon2d2 = /* @__PURE__ */ argon2d(argon, { blake2b: blake2b2 }, "wasm");
var argon2i2 = /* @__PURE__ */ argon2i(argon, { blake2b: blake2b2 }, "wasm");
var argon2id2 = /* @__PURE__ */ argon2id(argon, { blake2b: blake2b2 }, "wasm");

// node_modules/@awasm/noble/hkdf.js
function extract(hash, ikm, salt) {
  ahash(hash);
  if (salt === void 0)
    salt = new Uint8Array(hash.outputLen);
  return hmac(hash, salt, ikm);
}
var HKDF_COUNTER = /* @__PURE__ */ Uint8Array.of(0);
var EMPTY_BUFFER = /* @__PURE__ */ Uint8Array.of();
function expand(hash, prk, info, length = 32) {
  ahash(hash);
  anumber(length, "length");
  abytes(prk, void 0, "prk");
  const olen = hash.outputLen;
  if (prk.length < olen)
    throw new Error('"prk" must be at least HashLen octets');
  if (length > 255 * olen)
    throw new Error("Length must be <= 255*HashLen");
  const blocks = Math.ceil(length / olen);
  if (info === void 0)
    info = EMPTY_BUFFER;
  else
    abytes(info, void 0, "info");
  const okm = new Uint8Array(blocks * olen);
  const HMAC2 = hmac.create(hash, prk);
  const HMACTmp = HMAC2._cloneInto();
  const T = new Uint8Array(hash.outputLen);
  for (let counter = 0; counter < blocks; counter++) {
    HKDF_COUNTER[0] = counter + 1;
    HMACTmp.update(counter === 0 ? EMPTY_BUFFER : T).update(info).update(HKDF_COUNTER).digestInto(T);
    okm.set(T, olen * counter);
    HMAC2._cloneInto(HMACTmp);
  }
  HMAC2.destroy();
  HMACTmp.destroy();
  clean(T, HKDF_COUNTER);
  return okm.slice(0, length);
}
var hkdf = (hash, ikm, salt, info, length) => {
  anumber(length, "length");
  return expand(hash, extract(hash, ikm, salt), info, length);
};
export {
  argon2d2 as argon2d,
  argon2i2 as argon2i,
  argon2id2 as argon2id,
  blake33 as blake3,
  chacha20poly13052 as chacha20poly1305,
  hkdf,
  hmac,
  randomBytes,
  scrypt3 as scrypt,
  sha2562 as sha256,
  xchacha20poly13052 as xchacha20poly1305,
  xsalsa20poly13052 as xsalsa20poly1305
};
