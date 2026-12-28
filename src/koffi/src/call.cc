// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#include "lib/native/base/base.hh"
#include "ffi.hh"
#include "call.hh"
#include "interp.hh"
#include "type.hh"
#include "util.hh"
#if defined(_WIN32)
    #include "win32.hh"
#endif

#include <napi.h>

namespace K {

struct RelayContext {
    CallContext *call;

    Size idx;
    uint8_t *base;

    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
};

extern "C" napi_value SwitchAndRelay(CallContext *call, Size idx, uint8_t *sp, uint8_t *saved_sp, uint8_t **new_stack);

#if defined(_WIN32)

extern "C" void *FindTrampolineStart();
extern "C" void *FindTrampolineEnd();

static const uint8_t *TrampolineStart = (const uint8_t *)FindTrampolineStart();
static const Size TrampolineSize = ((const uint8_t *)FindTrampolineEnd() - TrampolineStart) / MaxTrampolines;

#else

extern "C" uint8_t Trampoline0;
extern "C" uint8_t TrampolineEnd;

static const uint8_t *TrampolineStart = (const uint8_t *)&Trampoline0;
static const Size TrampolineSize = ((const uint8_t *)&TrampolineEnd - TrampolineStart) / MaxTrampolines;

#endif

#if defined(K_DEBUG)
CallContext::~CallContext()
{
    K_ASSERT(!finalize);
}
#endif

void CallContext::InitMemory(InstanceMemory *mem)
{
    this->mem = mem;
    this->stack = mem->stack;
    this->heap = mem->heap;
    this->heap0 = heap.ptr;
}

napi_value CallContext::RunNormal(const FunctionInfo *func, uintptr_t *argp, const OpData *inst)
{
    DebugCall(func);

    uint8_t *base = AllocStack<uint8_t>(func->plan.stk_size);
    return RunForwardNormal(this, base, argp, inst);
}

napi_value CallContext::RunExtended(const FunctionInfo *func, uintptr_t *argp, const OpData *inst)
{
#if defined(EXTENDED_CALL_THRESHOLD)
    DebugCall(func);

    uint8_t *base = AllocStack<uint8_t>(func->plan.stk_size);
    return RunForwardExtended(this, base, argp, inst);
#else
    (void)func;
    (void)argp;
    (void)inst;

    K_UNREACHABLE();
#endif
}

napi_value CallContext::RunCompat(const FunctionInfo *func, uintptr_t *argp, const OpData *inst)
{
    DebugCall(func);

    uint8_t *base = AllocStack<uint8_t>(func->plan.stk_size);
    return RunForwardCompat(this, base, argp, inst);
}

bool CallContext::PrepareAsync(const FunctionInfo *func, napi_value *args)
{
    DebugCall(func);

    uint8_t *base = AllocStack<uint8_t>(func->plan.stk_size);
    async_base = base;

    const OpData *first = func->plan.async.ptr;
    napi_value ret = RunForwardCompat(this, base, (uintptr_t *)args, first);

    return ret == (napi_value)-1; // Should have reached Yield
}

void CallContext::ExecuteAsync()
{
    uint8_t *base = async_base;
    const OpData *next = async_ip;

    RunForwardCompat(this, async_base, nullptr, next);

    async_base = base;
    async_ip = next + 1;
}

napi_value CallContext::EndAsync()
{
    const OpData *next = async_ip;
    return RunForwardCompat(this, async_base, nullptr, next);
}

void CallContext::Relay(Size idx, uint8_t *base)
{
    TrampolineInfo *trampoline = &shared.trampolines[idx];
    const FunctionInfo *proto = trampoline->proto;

    napi_value args[MaxParameters + 1];
    args[proto->parameters.len] = (napi_value)trampoline;

    const OpData *first = proto->plan.relay.ptr;
    trampoline->state = RunRelay(this, base, args, first);
}

static K_FORCE_INLINE void ConvertBuffer(BufferConversion conversion, void *ptr, Size len, Size stride)
{
#define SWAP(CType) \
        do { \
            uint8_t *it = (uint8_t *)ptr; \
            uint8_t *end = (uint8_t *)ptr + len; \
             \
            while (it < end) { \
                *(CType *)it = ReverseBytes(*(CType *)it); \
                it += stride; \
            } \
        } while (false)

    switch (conversion) {
        case BufferConversion::None: {} break;

        case BufferConversion::Swap16: { SWAP(uint16_t); } break;
        case BufferConversion::Swap32: { SWAP(uint32_t); } break;
        case BufferConversion::Swap64: { SWAP(uint64_t); } break;

        case BufferConversion::BoxFloats: {
            K_ASSERT(stride == 8);

            len /= K_SIZE(double);

            for (Size i = 0; i < len; i++) {
                uint8_t *dest = (uint8_t *)ptr + i * 8;
                memset(dest + 4, 0xFF, 4);
            }
        } break;

        case BufferConversion::FloatToDouble: {
            K_ASSERT(stride == 8);

            len /= K_SIZE(float);

            for (Size i = len - 1; i >= 0; i--) {
                const float *src = (const float *)ptr + i;
                double *dest = (double *)ptr + i;

                *dest = *src;
            }
        } break;
    }

#undef SWAP
}

void CallContext::RegisterDispose(const TypeInfo *type, void *ptr)
{
    OutArgument *out = AllocateOutputArgument();

    out->ref = nullptr;
    out->kind = OutArgument::Kind::Dispose;
    out->ptr = ptr;
    out->len = 0;
    out->type = type;
}

CallContext::OutArgument *CallContext::AllocateOutputArgument()
{
    if (!out_args) {
        out_args = (decltype(out_args))AllocHeap(K_SIZE(*out_args));
        out_args->len = 0;
    }

    Size idx = out_args->len++;
    return &(*out_args)[idx];
}

void CallContext::Finalize()
{
    if (out_args) {
        Span<OutArgument> outs = *out_args;

        // Nested calls must be able to use their own heap, output arguments, etc.
        // The stack adjustement is a dirty trick to prevent GetTransient() from doing direct reclaim.

        K_DEFER_C(prev_stack = stack.end,
                  prev_heap0 = heap0) {
            stack.end = prev_stack;
            heap0 = prev_heap0;
        };

        stack.end -= 16;
        heap0 = heap.ptr;
        out_args = nullptr;

        if (!env.IsExceptionPending()) {
            for (const OutArgument &out: outs) {
                switch (out.kind) {
                    case OutArgument::Kind::Array: {
                        napi_value value = GetReferenceValue(env, out.ref);

                        K_ASSERT(IsArray(env, value));

                        uint32_t len = GetArrayLength(env, value);
                        DecodeElements(instance, value, (const uint8_t *)out.ptr, out.type, len);
                    } break;

                    case OutArgument::Kind::String: {
                        napi_value value = GetReferenceValue(env, out.ref);

                        K_ASSERT(IsArray(env, value));
                        K_ASSERT(GetArrayLength(env, value) == 1);

                        Size len = strnlen((const char *)out.ptr, out.len);
                        napi_value str = NewString(env, (const char *)out.ptr, len);

                        napi_set_element(env, value, 0, str);
                    } break;

                    case OutArgument::Kind::String16: {
                        napi_value value = GetReferenceValue(env, out.ref);

                        K_ASSERT(IsArray(env, value));
                        K_ASSERT(GetArrayLength(env, value) == 1);

                        Size len = NullTerminatedLength((const char16_t *)out.ptr, out.len);
                        napi_value str = NewString(env, (const char16_t *)out.ptr, len);

                        napi_set_element(env, value, 0, str);
                    } break;

                    case OutArgument::Kind::String32: {
                        napi_value value = GetReferenceValue(env, out.ref);

                        K_ASSERT(IsArray(env, value));
                        K_ASSERT(GetArrayLength(env, value) == 1);

                        Size len = NullTerminatedLength((const char32_t *)out.ptr, out.len);
                        napi_value str = NewString(env, (const char32_t *)out.ptr, len);

                        napi_set_element(env, value, 0, str);
                    } break;

                    case OutArgument::Kind::Object: {
                        napi_value value = GetReferenceValue(env, out.ref);

                        if (CheckValueTag(env, value, &UnionValueMarker)) {
                            UnionValue *u = nullptr;
                            NAPI_OK(napi_unwrap(env, value, (void **)&u));

                            u->SetRaw((const uint8_t *)out.ptr);
                        } else {
                            DecodeObject(instance, value, (const uint8_t *)out.ptr, out.type->ref.type);
                        }
                    } break;

                    case OutArgument::Kind::Convert: {
                        ConvertBuffer(out.type->ref.conversion, (uint8_t *)out.ptr, out.len, out.type->ref.stride);
                    } break;

                    case OutArgument::Kind::Dispose: {
                        out.type->dispose(instance, out.type, out.ptr);
                    } break;
                }

                node_api_delete_reference(env, out.ref);
            }
        }

        out_args = nullptr;
    }

    if (!--finalize) {
        if (cb_scope) {
            napi_close_handle_scope(env, cb_scope);
        }

        cb_scope = nullptr;
        cb_counter = 0;
    }

    K_ASSERT(finalize >= 0);
}

void CallContext::RelayAsync(Size idx, uint8_t *base)
{
    // JS/V8 is single-threaded, and runs on main_thread_id. Forward the call
    // to the JS event loop.

    RelayContext ctx = {
        .call = this,
        .idx = idx,
        .base = base
    };

    NAPI_OK(napi_call_threadsafe_function(instance->broker, &ctx, napi_tsfn_blocking));

    // Wait until it executes
    std::unique_lock<std::mutex> lock(ctx.mutex);
    while (!ctx.done) {
        ctx.cv.wait(lock);
    }
}

napi_value CallContext::CallCallback(napi_value *argp, Size count)
{
    const TrampolineInfo *trampoline = (const TrampolineInfo *)*argp;
    napi_value *args = argp - count;

    napi_value recv;
    napi_value func;
    napi_value value;

    NAPI_OK(napi_get_undefined(env, &recv));
    NAPI_OK(napi_get_reference_value(env, trampoline->func, &func));

    napi_status status = napi_call_function(env, recv, func, (size_t)count, args, &value);
    if (status == napi_pending_exception || status == napi_cannot_run_js) [[unlikely]]
        return nullptr;
    K_ASSERT(status == napi_ok);

    return value;
}

bool CallContext::PushString(napi_value value, int directions, const char **out_str)
{
    // Fast path
    if (PushStringValue(value, out_str) >= 0) [[likely]] {
        if (directions & 2) [[unlikely]] {
            ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected [string]", GetValueVariety(instance, value));
            return false;
        }

        return true;
    }

    return PushPointer(value, instance->str_type, directions, (void **)out_str);
}

bool CallContext::PushString16(napi_value value, int directions, const char16_t **out_str16)
{
    // Fast path
    if (PushString16Value(value, out_str16) >= 0) [[likely]] {
        if (directions & 2) [[unlikely]] {
            ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected [string]", GetValueVariety(instance, value));
            return false;
        }

        return true;
    }

    return PushPointer(value, instance->str16_type, directions, (void **)out_str16);
}

bool CallContext::PushString32(napi_value value, int directions, const char32_t **out_str32)
{
    // Fast path
    if (PushString32Value(value, out_str32) >= 0) [[likely]] {
        if (directions & 2) [[unlikely]] {
            ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected [string]", GetValueVariety(instance, value));
            return false;
        }

        return true;
    }

    return PushPointer(value, instance->str32_type, directions, (void **)out_str32);
}

Size CallContext::PushStringValue(napi_value value, const char **out_str)
{
    size_t len;

    size_t available = (size_t)(heap.end - heap.ptr);
    char *ptr = (char *)heap.ptr;

    // Fast path for small strings
    {
        napi_status status = napi_get_value_string_utf8(env, value, ptr, available, &len);
        if (status == napi_string_expected) [[unlikely]]
            return -1;
        K_ASSERT(status == napi_ok);

        len++;

        // UTF-8 can take up to 4 bytes for a codepoint, so truncation may
        // result in a value that is several bytes less than the buffer size.
        // So len < len - 4 should be enough, but exagerate a bit "just in case" :)
        // Avoid substraction because we're using size_t (unsigned).

        if (len + 8 < available) [[likely]] {
            heap.ptr += (Size)AlignLen(len, 16);

            *out_str = ptr;
            return (Size)len;
        }
    }

    NAPI_OK(napi_get_value_string_utf8(env, value, nullptr, 0, &len));
    len++;

    TransientAllocator *transient = GetTransient();

    Span<char> buf = transient->heap->AllocateSpan<char>((Size)len);
    NAPI_OK(napi_get_value_string_utf8(env, value, buf.ptr, len, nullptr));

    *out_str = buf.ptr;
    return (Size)len;
}

Size CallContext::PushString16Value(napi_value value, const char16_t **out_str16)
{
    size_t len = 0;
    Span<char16_t> buf;

    napi_status status = napi_get_value_string_utf16(env, value, nullptr, 0, &len);
    if (status == napi_string_expected) [[unlikely]]
        return -1;
    K_ASSERT(status == napi_ok);

    len++;

    buf.ptr = (char16_t *)heap.ptr;
    buf.len = (heap.end - heap.ptr) / 2;

    if (len <= (size_t)buf.len) [[likely]] {
        NAPI_OK(napi_get_value_string_utf16(env, value, buf.ptr, len, nullptr));

        heap.ptr += (Size)AlignLen(len * 2, 16);
    } else {
        TransientAllocator *transient = GetTransient();

        buf = transient->heap->AllocateSpan<char16_t>((Size)len);
        NAPI_OK(napi_get_value_string_utf16(env, value, buf.ptr, len, nullptr));
    }

    *out_str16 = buf.ptr;
    return (Size)len;
}

Size CallContext::PushString32Value(napi_value value, const char32_t **out_str32)
{
    static const char32_t ReplacementChar = 0x0000FFFD;

    Span<char32_t> buf;

    Span<const char16_t> buf16;
    buf16.len = PushString16Value(value, &buf16.ptr);
    if (buf16.len < 0) [[unlikely]]
        return -1;

    buf.ptr = (char32_t *)heap.ptr;
    buf.len = (heap.end - heap.ptr) / 4;

    if (buf16.len < buf.len) [[likely]] {
        heap.ptr += AlignLen(buf16.len * 4, 16);
    } else {
        TransientAllocator *transient = GetTransient();
        buf = transient->heap->AllocateSpan<char32_t>(buf16.len);
    }

    Size j = 0;
    for (Size i = 0; i < buf16.len; i++) {
        char32_t uc = buf16[i];

        if (uc >= 0xD800 && uc <= 0xDBFF) {
            if (++i < buf16.len) {
                char16_t uc2 = buf16.ptr[i];

                if (uc2 >= 0xDC00 && uc2 <= 0xDFFF) [[likely]] {
                    uc = ((uc - 0xD800) << 10) + (uc2 - 0xDC00) + 0x10000u;
                } else {
                    uc = ReplacementChar;
                }
            } else {
                uc = ReplacementChar;
            }
        } else if (uc >= 0xDC00 && uc <= 0xDFFF) [[unlikely]] {
            uc = ReplacementChar;
        }

        buf[j++] = uc;
    }

    *out_str32 = buf.ptr;
    return j;
}

static K_FORCE_INLINE napi_value GetMemberValue(napi_env env, napi_value obj, const RecordMember &member)
{
    napi_value value;

    if (member.key) {
        napi_value key;
        NAPI_OK(napi_get_reference_value(env, member.key, &key));
        NAPI_OK(napi_get_property(env, obj, key, &value));
    } else {
        NAPI_OK(napi_get_named_property(env, obj, member.name, &value));
    }

    return value;
}

bool CallContext::PushAggregate(napi_value obj, const TypeInfo *type, uint8_t *origin)
{
    K_ASSERT(IsAggregate(type));

    if (type->encode) {
        napi_value undefined;
        napi_value encode;

        NAPI_OK(napi_get_undefined(env, &undefined));
        NAPI_OK(napi_get_reference_value(env, type->encode, &encode));

        MemSet(type->scratch_mem.ptr, 0, type->size);

        napi_value args[] = { obj, NewNumber(env, 0) };

        if (napi_call_function(env, undefined, encode, K_LEN(args), args, nullptr) != napi_ok) [[unlikely]]
            return false;

        MemCpy(origin, type->scratch_mem.ptr, type->size);
        return true;
    }

    if (GetKindOf(env, obj) != napi_object) [[unlikely]] {
        ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected object", GetValueVariety(instance, obj));
        return false;
    }

    Span<const RecordMember> members = type->members;

    if (type->primitive == PrimitiveKind::Union) {
        if (CheckValueTag(env, obj, &UnionValueMarker)) {
            UnionValue *u = nullptr;
            napi_unwrap(env, obj, (void **)&u);

            const uint8_t *raw = u->GetRaw();

            if (u->GetType() != type) [[unlikely]] {
                ThrowError<Napi::TypeError>(env, "Expected union type %1, got %2", type->name, u->GetType()->name);
                return false;
            }

            // Fast path: encoded value already exists, just copy!
            if (raw) {
                memcpy(origin, raw, type->size);
                return true;
            }

            members.ptr = u->GetMember();
            members.len = 1;

            if (!members.ptr) [[unlikely]] {
                ThrowError<Napi::Error>(env, "Cannot use ambiguous empty union");
                return false;
            }
        } else {
            napi_value props = GetOwnPropertyNames(env, obj);

            if (GetArrayLength(env, props) != 1) [[unlikely]] {
                ThrowError<Napi::Error>(env, "Expected object with single property name for union");
                return false;
            }

            char name[512];
            {
                napi_value value;
                NAPI_OK(napi_get_element(env, props, 0, &value));

                if (napi_get_value_string_utf8(env, value, name, K_SIZE(name), nullptr) != napi_ok) {
                    ThrowError<Napi::Error>(env, "Expected object with single property name for union");
                    return false;
                }
            }

            const RecordMember *member = std::find_if(members.begin(), members.end(),
                                                      [&](const RecordMember &member) { return TestStr(member.name, name); });

            if (member == members.end()) [[unlikely]] {
                ThrowError<Napi::Error>(env, "Unknown member %1 in union type %2", name, type->name);
                return false;
            }

            members.ptr = member;
            members.len = 1;
        }
    }

    MemSet(origin, 0, type->size);

    return PushMembers(obj, members, origin);
}

bool CallContext::PushMembers(napi_value obj, Span<const RecordMember> members, uint8_t *origin)
{
    K_ASSERT(GetKindOf(env, obj) == napi_object);

#define PUSH_INTEGER(CType) \
        do { \
            if (!defined) \
                continue; \
             \
            CType v; \
            if (!TryNumber(env, value, &v)) [[unlikely]] { \
                ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value)); \
                return false; \
            } \
             \
            *(CType *)dest = v; \
        } while (false)
#define PUSH_INTEGER_SWAP(CType) \
        do { \
            if (!defined) \
                continue; \
             \
            CType v; \
            if (!TryNumber(env, value, &v)) [[unlikely]] { \
                ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value)); \
                return false; \
            } \
             \
            *(CType *)dest = ReverseBytes(v); \
        } while (false)

    for (Size i = 0; i < members.len; i++) {
        const RecordMember &member = members[i];
        napi_value value = GetMemberValue(env, obj, member);

        napi_valuetype kind = GetKindOf(env, value);
        bool defined = (kind != napi_undefined);

        if (member.countedby >= 0 && defined) {
            const char *countedby = members[member.countedby].name;

            if (!CheckDynamicLength(obj, member.type->ref.type->size, countedby, value)) [[unlikely]]
                return false;
        }

        uint8_t *dest = origin + member.offset;

        switch (member.type->primitive) {
            case PrimitiveKind::Void: { K_UNREACHABLE(); } break;

            case PrimitiveKind::Bool: {
                if (!defined)
                    continue;

                bool b;
                napi_status status = napi_get_value_bool(env, value, &b);

                if (status != napi_ok) [[unlikely]] {
                    ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected boolean", GetValueVariety(instance, value));
                    return false;
                }

                *(bool *)dest = b;
            } break;
            case PrimitiveKind::Int8: { PUSH_INTEGER(int8_t); } break;
            case PrimitiveKind::UInt8: { PUSH_INTEGER(uint8_t); } break;
            case PrimitiveKind::Int16: { PUSH_INTEGER(int16_t); } break;
            case PrimitiveKind::Int16S: { PUSH_INTEGER_SWAP(int16_t); } break;
            case PrimitiveKind::UInt16: { PUSH_INTEGER(uint16_t); } break;
            case PrimitiveKind::UInt16S: { PUSH_INTEGER_SWAP(uint16_t); } break;
            case PrimitiveKind::Int32: { PUSH_INTEGER(int32_t); } break;
            case PrimitiveKind::Int32S: { PUSH_INTEGER_SWAP(int32_t); } break;
            case PrimitiveKind::UInt32: { PUSH_INTEGER(uint32_t); } break;
            case PrimitiveKind::UInt32S: { PUSH_INTEGER_SWAP(uint32_t); } break;
            case PrimitiveKind::Int64: { PUSH_INTEGER(int64_t); } break;
            case PrimitiveKind::Int64S: { PUSH_INTEGER_SWAP(int64_t); } break;
            case PrimitiveKind::UInt64: { PUSH_INTEGER(uint64_t); } break;
            case PrimitiveKind::UInt64S: { PUSH_INTEGER_SWAP(uint64_t); } break;
            case PrimitiveKind::String: {
                if (!defined)
                    continue;

                const char *str;
                if (!PushString(value, 1, &str)) [[unlikely]]
                    return false;

                *(const char **)dest = str;
            } break;
            case PrimitiveKind::String16: {
                if (!defined)
                    continue;

                const char16_t *str16;
                if (!PushString16(value, 1, &str16)) [[unlikely]]
                    return false;

                *(const char16_t **)dest = str16;
            } break;
            case PrimitiveKind::String32: {
                if (!defined)
                    continue;

                const char32_t *str32;
                if (!PushString32(value, 1, &str32)) [[unlikely]]
                    return false;

                *(const char32_t **)dest = str32;
            } break;
            case PrimitiveKind::Pointer: {
                if (!defined)
                    continue;

                void *ptr;
                if (!PushPointer(value, member.type, 1, &ptr)) [[unlikely]]
                    return false;

                *(void **)dest = ptr;
            } break;
            case PrimitiveKind::Record: {
                if (!defined)
                    continue;

                if (!PushAggregate(value, member.type, dest)) [[unlikely]]
                    return false;
            } break;
            case PrimitiveKind::Union: {
                if (!defined)
                    continue;

                if (!PushAggregate(value, member.type, dest)) [[unlikely]]
                    return false;
            } break;
            case PrimitiveKind::Array: {
                if (!defined)
                    continue;

                if (IsArray(env, value)) {
                    if (!PushNormalArray(value, member.type, member.type->size, dest))
                        return false;
                } else if (Span<uint8_t> buffer = {}; TryBuffer(env, value, &buffer)) {
                    PushBuffer(buffer, member.type, dest);
                } else if (kind == napi_string) {
                    if (!PushStringArray(value, member.type, dest))
                        return false;
                } else {
                    ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected array", GetValueVariety(instance, value));
                    return false;
                }
            } break;
            case PrimitiveKind::Float32: {
                if (!defined)
                    continue;

                float f;
                if (!TryNumber(env, value, &f)) [[unlikely]] {
                    ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value));
                    return false;
                }

                memcpy(dest, &f, 4);
            } break;
            case PrimitiveKind::Float32Boxed: {
                if (!defined) {
                    memset(dest + 4, 0xFF, 4);
                    continue;
                }

                float f;
                if (!TryNumber(env, value, &f)) [[unlikely]] {
                    ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value));
                    return false;
                }

                memcpy(dest, &f, 4);
                memset(dest + 4, 0xFF, 4);
            } break;
            case PrimitiveKind::Float64: {
                if (!defined)
                    continue;

                double d;
                if (!TryNumber(env, value, &d)) [[unlikely]] {
                    ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value));
                    return false;
                }

                memcpy(dest, &d, 8);
            } break;
            case PrimitiveKind::Float64Rounded: {
                if (!defined)
                    continue;

                double d;
                if (!TryNumber(env, value, &d)) [[unlikely]] {
                    ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value));
                    return false;
                }

                d = (double)(float)d;
                memcpy(dest, &d, 8);
            } break;
            case PrimitiveKind::Callback: {
                if (!defined)
                    continue;

                void *ptr;
                if (!PushCallback(value, member.type, &ptr))
                    return false;

                *(void **)dest = ptr;
            } break;

            case PrimitiveKind::Prototype: { K_UNREACHABLE(); } break;
        }
    }

#undef PUSH_INTEGER_SWAP
#undef PUSH_INTEGER

    return true;
}

bool CallContext::PushNormalArray(napi_value array, const TypeInfo *type, Size size, uint8_t *origin)
{
    K_ASSERT(IsArray(env, array));

    const TypeInfo *ref = type->ref.type;
    int32_t stride = type->ref.stride;

    // We can't rely on type->size because type might be a pointer
    Size len = (Size)GetArrayLength(env, array);
    Size available = len * stride;

    if (available > size) {
        len = size / stride;

        if (stride != ref->size) {
            MemSet(origin, 0, size);
        }
    } else if (stride == ref->size) {
        MemSet(origin + available, 0, size - available);
    } else {
        MemSet(origin, 0, size);
    }

    Size offset = 0;

#define PUSH_ARRAY(SetCode) \
        do { \
            for (Size i = 0; i < len; i++) { \
                napi_value value; \
                NAPI_OK(napi_get_element(env, array, (uint32_t)i, &value)); \
                 \
                uint8_t *dest = origin + offset; \
                SetCode \
                offset += stride; \
            } \
        } while (false)
#define PUSH_INTEGERS(CType) \
        PUSH_ARRAY({ \
            CType v; \
             \
            if (!TryNumber(env, value, &v)) [[unlikely]] { \
                ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value)); \
                return false; \
            } \
             \
            *(CType *)dest = v; \
        })
#define PUSH_INTEGERS_SWAP(CType) \
        PUSH_ARRAY({ \
            CType v; \
             \
            if (!TryNumber(env, value, &v)) [[unlikely]] { \
                ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value)); \
                return false; \
            } \
             \
            *(CType *)dest = ReverseBytes(v); \
        })

    switch (ref->primitive) {
        case PrimitiveKind::Void: {
            ThrowError<Napi::TypeError>(env, "Ambigous parameter type %1, use koffi.as(value, type)", type->name); \
            return false;
        } break;

        case PrimitiveKind::Bool: {
            PUSH_ARRAY({
                bool b;
                napi_status status = napi_get_value_bool(env, value, &b);

                if (status != napi_ok) [[unlikely]] {
                    ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected boolean", GetValueVariety(instance, value));
                    return false;
                }

                *(bool *)dest = b;
            });
        } break;
        case PrimitiveKind::Int8: { PUSH_INTEGERS(int8_t); } break;
        case PrimitiveKind::UInt8: { PUSH_INTEGERS(uint8_t); } break;
        case PrimitiveKind::Int16: { PUSH_INTEGERS(int16_t); } break;
        case PrimitiveKind::Int16S: { PUSH_INTEGERS_SWAP(int16_t); } break;
        case PrimitiveKind::UInt16: { PUSH_INTEGERS(uint16_t); } break;
        case PrimitiveKind::UInt16S: { PUSH_INTEGERS_SWAP(uint16_t); } break;
        case PrimitiveKind::Int32: { PUSH_INTEGERS(int32_t); } break;
        case PrimitiveKind::Int32S: { PUSH_INTEGERS_SWAP(int32_t); } break;
        case PrimitiveKind::UInt32: { PUSH_INTEGERS(uint32_t); } break;
        case PrimitiveKind::UInt32S: { PUSH_INTEGERS_SWAP(uint32_t); } break;
        case PrimitiveKind::Int64: { PUSH_INTEGERS(int64_t); } break;
        case PrimitiveKind::Int64S: { PUSH_INTEGERS_SWAP(int64_t); } break;
        case PrimitiveKind::UInt64: { PUSH_INTEGERS(uint64_t); } break;
        case PrimitiveKind::UInt64S: { PUSH_INTEGERS_SWAP(uint64_t); } break;
        case PrimitiveKind::String: {
            PUSH_ARRAY({
                const char *str;
                if (!PushString(value, 1, &str)) [[unlikely]]
                    return false;

                *(const char **)dest = str;
            });
        } break;
        case PrimitiveKind::String16: {
            PUSH_ARRAY({
                const char16_t *str16;
                if (!PushString16(value, 1, &str16)) [[unlikely]]
                    return false;

                *(const char16_t **)dest = str16;
            });
        } break;
        case PrimitiveKind::String32: {
            PUSH_ARRAY({
                const char32_t *str32;
                if (!PushString32(value, 1, &str32)) [[unlikely]]
                    return false;

                *(const char32_t **)dest = str32;
            });
        } break;
        case PrimitiveKind::Pointer: {
            PUSH_ARRAY({
                void *ptr;
                if (!PushPointer(value, ref, 1, &ptr)) [[unlikely]]
                    return false;

                *(const void **)dest = ptr;
            });
        } break;
        case PrimitiveKind::Record:
        case PrimitiveKind::Union: {
            PUSH_ARRAY({
                if (!PushAggregate(value, ref, dest)) [[unlikely]]
                    return false;
            });
        } break;
        case PrimitiveKind::Array: {
            for (Size i = 0; i < len; i++) {
                napi_value value;
                NAPI_OK(napi_get_element(env, array, (uint32_t)i, &value));

                uint8_t *dest = origin + offset;

                if (IsArray(env, value)) {
                    if (!PushNormalArray(value, ref, (Size)ref->size, dest))
                        return false;
                } else if (Span<uint8_t> buffer = {}; TryBuffer(env, value, &buffer)) {
                    PushBuffer(buffer, ref, dest);
                } else if (GetKindOf(env, value) == napi_string) {
                    if (!PushStringArray(value, ref, dest))
                        return false;
                } else {
                    ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected array", GetValueVariety(instance, value));
                    return false;
                }

                offset += stride;
            }
        } break;
        case PrimitiveKind::Float32: {
            PUSH_ARRAY({
                float f;
                if (!TryNumber(env, value, &f)) [[unlikely]] {
                    ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value));
                    return false;
                }

                memcpy(dest, &f, 4);
            });
        } break;
        case PrimitiveKind::Float32Boxed: {
            K_ASSERT(stride == 8);

            PUSH_ARRAY({
                float f;
                if (!TryNumber(env, value, &f)) [[unlikely]] {
                    ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value));
                    return false;
                }

                memcpy(dest, &f, 4);
                memset(dest + 4, 0xFF, 4);
            });

            for (Size offset = available + 4; offset < size; offset += 8) {
                MemSet(origin + offset, 0xFF, 4);
            }
        } break;
        case PrimitiveKind::Float64: {
            PUSH_ARRAY({
                double d;
                if (!TryNumber(env, value, &d)) [[unlikely]] {
                    ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value));
                    return false;
                }

                memcpy(dest, &d, 8);
            });
        } break;
        case PrimitiveKind::Float64Rounded: {
            PUSH_ARRAY({
                double d;
                if (!TryNumber(env, value, &d)) [[unlikely]] {
                    ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value));
                    return false;
                }

                d = (double)(float)d;
                memcpy(dest, &d, 8);
            });
        } break;
        case PrimitiveKind::Callback: {
            PUSH_ARRAY({
                void *ptr;
                if (!PushCallback(value, ref, &ptr))
                    return false;

                *(const void **)dest = ptr;
            });
        } break;

        case PrimitiveKind::Prototype: { K_UNREACHABLE(); } break;
    }

#undef PUSH_INTEGERS_SWAP
#undef PUSH_INTEGERS
#undef PUSH_ARRAY

    return true;
}

void CallContext::PushBuffer(Span<const uint8_t> buffer, const TypeInfo *type, uint8_t *origin)
{
    buffer.len = std::min(buffer.len, (Size)type->size);

    const TypeInfo *ref = type->ref.type;
    int32_t stride = type->ref.stride;

    // Go fast if possible brrrrrrr :)
    if (stride == ref->size) {
        MemCpy(origin, buffer.ptr, buffer.len);
        MemSet(origin + buffer.len, 0, (Size)type->size - buffer.len);

        ConvertBuffer(type->ref.conversion, origin, type->size, stride);
    } else {
        Size len = buffer.len / ref->size;

        for (Size i = 0; i < len; i++) {
            const uint8_t *src = buffer.ptr + i * ref->size;
            uint8_t *dest = origin + i * stride;

            memcpy(dest, src, ref->size);
        }

        ConvertBuffer(type->ref.conversion, origin, type->size, stride);
    }
}

bool CallContext::PushStringArray(napi_value value, const TypeInfo *type, uint8_t *origin)
{
    K_ASSERT(GetKindOf(env, value) == napi_string);
    K_ASSERT(type->primitive == PrimitiveKind::Array);
    K_ASSERT(type->ref.stride == type->ref.type->size);

    size_t encoded = 0;

    switch (type->ref.type->primitive) {
        case PrimitiveKind::Int8: { NAPI_OK(napi_get_value_string_utf8(env, value, (char *)origin, type->size, &encoded)); } break;
        case PrimitiveKind::Int16: {
            NAPI_OK(napi_get_value_string_utf16(env, value, (char16_t *)origin, type->size / 2, &encoded));
            encoded *= 2;
        } break;

        default: {
            ThrowError<Napi::TypeError>(env, "Strings cannot be converted to %1 array", type->ref.type->name);
            return false;
        } break;
    }

    MemSet(origin + encoded, 0, type->size - encoded);

    return true;
}

bool CallContext::PushPointer(napi_value value, const TypeInfo *type, int directions, void **out_ptr)
{
    // In the past we were naively using napi_typeof() and a switch to "reduce" branching,
    // but it did not match the common types very well (so there was still various if tests),
    // and it turns out that napi_typeof() is made of successive type tests anyway so it
    // just made things worse. Oh, well.

    void *ptr = nullptr;
    Size len = 0;

    if (TryPointer(env, value, &ptr, &len)) {
        if (type->ref.conversion == BufferConversion::None) [[likely]] {
            *out_ptr = ptr;
            return true;
        }

        if (len >= 0) {
            if (directions & 2) {
                if (directions & 1) {
                    ConvertBuffer(type->ref.conversion, ptr, len, type->ref.stride);
                }

                OutArgument *out = AllocateOutputArgument();

                out->ref = nullptr;
                out->kind = OutArgument::Kind::Convert;
                out->ptr = ptr;
                out->len = len;
                out->type = type;
            } else if (directions & 1) { // In
                void *copy = AllocHeap(len);

                MemCpy(copy, ptr, len);
                ConvertBuffer(type->ref.conversion, copy, len, type->ref.stride);

                ptr = copy;
            }
        }

        *out_ptr = ptr;
        return true;
    }

    // When TryPointer fails, it stuffs the napi_valuetype (kind) in out_len to help
    napi_valuetype kind = (napi_valuetype)len;

    return PushPointerFallback(value, kind, type, directions, out_ptr);
}

bool CallContext::PushPointerFallback(napi_value value, napi_valuetype kind, const TypeInfo *type, int directions, void **out_ptr)
{
    const TypeInfo *ref = type->ref.type;

    if (kind == napi_external && CheckValueTag(env, value, &CastMarker)) {
        Napi::External<ValueCast> external = Napi::External<ValueCast>(env, value);
        ValueCast *cast = external.Data();

        napi_get_reference_value(env, cast->ref, &value);
        type = cast->type;

        return PushPointer(value, type, directions, out_ptr);
    }

    void *ptr = nullptr;

    if (kind == napi_string) {
        K_ASSERT(type->primitive == PrimitiveKind::Pointer);

        if (directions & 2) [[unlikely]]
            goto unexpected;

        switch (ref->primitive) {
            case PrimitiveKind::Void: {
                if (ref != instance->void_type) [[unlikely]]
                    goto unexpected;

                PushStringValue(value, (const char **)out_ptr);
                return true;
            } break;

            case PrimitiveKind::Int8: {
                PushStringValue(value, (const char **)out_ptr);
                return true;
            } break;
            case PrimitiveKind::Int16: {
                PushString16Value(value, (const char16_t **)out_ptr);
                return true;
            } break;
            case PrimitiveKind::Int32: {
                PushString32Value(value, (const char32_t **)out_ptr);
                return true;
            } break;

            default: goto unexpected;
        }

        K_UNREACHABLE();
    } else if (IsArray(env, value)) {
        Size len = PushIndirectString(value, ref, &ptr);

        OutArgument::Kind out_kind;
        Size out_len = 0;

        if (len >= 0) {
            if (!ref->size && ref != instance->void_type) [[unlikely]] {
                ThrowError<Napi::TypeError>(env, "Cannot pass [string] value to %1", type->name);
                return false;
            }

            switch (ref->size) {
                default: { out_kind = OutArgument::Kind::String; } break;
                case 2: { out_kind = OutArgument::Kind::String16; } break;
                case 4: { out_kind = OutArgument::Kind::String32; } break;
            }
            out_len = len;
        } else {
            Size size = (Size)GetArrayLength(env, value) * ref->size;

            if (!ref->size) [[unlikely]] {
                ThrowError<Napi::TypeError>(env, "Cannot pass %1 value to %2, use koffi.as()",
                                            ref != instance->void_type ? "opaque" : "ambiguous", type->name);
                return false;
            }

            ptr = AllocHeap(size);

            if (directions & 1) {
                if (!PushNormalArray(value, type, size, (uint8_t *)ptr))
                    return false;
            } else {
                MemSet(ptr, 0, size);
            }

            out_kind = OutArgument::Kind::Array;
        }

        if (directions & 2) {
            OutArgument *out = AllocateOutputArgument();

            NAPI_OK(napi_create_reference(env, value, 1, &out->ref));
            out->kind = out_kind;
            out->ptr = ptr;
            out->len = out_len;
            out->type = type;
        }

        *out_ptr = ptr;
        return true;
    } else if (IsAggregate(ref)) [[likely]] {
        ptr = (void *)AllocHeap(ref->size);

        if (ref->primitive == PrimitiveKind::Union &&
                (directions & 2) && !CheckValueTag(env, value, &UnionValueMarker)) [[unlikely]] {
            ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected union value", GetValueVariety(instance, value));
            return false;
        }

        if (directions & 1) {
            if (!PushAggregate(value, ref, (uint8_t *)ptr)) [[unlikely]]
                return false;
        } else {
            if (kind != napi_object) [[unlikely]]
                return false;

            MemSet(ptr, 0, ref->size);
        }

        if (directions & 2) {
            OutArgument *out = AllocateOutputArgument();

            NAPI_OK(napi_create_reference(env, value, 1, &out->ref));
            out->kind = OutArgument::Kind::Object;
            out->ptr = ptr;
            out->len = 0;
            out->type = type;
        }

        *out_ptr = ptr;
        return true;
    } else if (kind == napi_function) {
        if (type->primitive != PrimitiveKind::Callback) [[unlikely]] {
            ThrowError<Napi::TypeError>(env, "Cannot pass function to type %1", type->name);
            return false;
        }

        Napi::Function func = Napi::Function(env, value);

        ptr = ReserveTrampoline(type->proto, func);
        if (!ptr) [[unlikely]]
            return false;

        *out_ptr = (void *)ptr;
        return true;
    }

unexpected:
    ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected %2", GetValueVariety(instance, value), type->name);
    return false;
}

bool CallContext::PushCallback(napi_value value, const TypeInfo *type, void **out_ptr)
{
    void *ptr = nullptr;

restart:
    int ret = TryPointerFast(env, value, &ptr);

    if (!ret) {
        *out_ptr = ptr;
        return true;
    }

    // When TryPointerFast fails, it stuffs the napi_valuetype (kind) in the return value
    napi_valuetype kind = (napi_valuetype)ret;

    if (kind == napi_function) {
        Napi::Function func = Napi::Function(env, value);

        ptr = ReserveTrampoline(type->proto, func);
        if (!ptr) [[unlikely]]
            return false;

        *out_ptr = ptr;
        return true;
    } else if (kind == napi_external && CheckValueTag(env, value, &CastMarker)) {
        Napi::External<ValueCast> external = Napi::External<ValueCast>(env, value);
        ValueCast *cast = external.Data();

        NAPI_OK(napi_get_reference_value(env, cast->ref, &value));
        type = cast->type;

        goto restart;
    }

    ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected %2", GetValueVariety(instance, value), type->name);
    return false;
}

Size CallContext::PushIndirectString(napi_value array, const TypeInfo *ref, void **out_ptr)
{
    if (GetArrayLength(env, array) != 1)
        return -1;

    napi_value value;
    NAPI_OK(napi_get_element(env, array, 0, &value));

    if (ref == instance->void_type) {
        return PushStringValue(value, (const char **)out_ptr);
    } else if (ref->primitive == PrimitiveKind::Int8) {
        return PushStringValue(value, (const char **)out_ptr);
    } else if (ref->primitive == PrimitiveKind::Int16) {
        return PushString16Value(value, (const char16_t **)out_ptr);
    } else if (ref->primitive == PrimitiveKind::Int32) {
        return PushString32Value(value, (const char32_t **)out_ptr);
    } else {
        return -1;
    }
}

void *CallContext::ReserveTrampoline(const FunctionInfo *proto, Napi::Function func)
{
    if (!InitAsyncBroker(instance)) [[unlikely]]
        return nullptr;

    TransientAllocator *transient = GetTransient();

    int16_t idx;
    {
        std::lock_guard<std::mutex> lock(shared.mutex);

        if (!shared.available.len) [[unlikely]] {
            ThrowError<Napi::Error>(env, "Too many callbacks are in use (max = %1)", MaxTrampolines);
            return nullptr;
        }
        if (!transient->trampolines.Available()) [[unlikely]] {
            ThrowError<Napi::Error>(env, "This call uses too many temporary callbacks (max = %1)", K_LEN(transient->trampolines.data));
            return nullptr;
        }

        idx = shared.available.data[--shared.available.len];
        transient->trampolines.Append(idx);
    }

    TrampolineInfo *trampoline = &shared.trampolines[idx];

    trampoline->state = 1;
    trampoline->env = env;
    trampoline->instance = instance;
    trampoline->stack = instance->sync_memory.stack;
    trampoline->proto = proto;
    NAPI_OK(napi_create_reference(env, func, 1, &trampoline->func));

    return GetTrampolinePointer(idx);
}

TransientAllocator *CallContext::GetTransient()
{
    if (!transient) {
        transient = &instance->sync_transient;

        if (instance->pending_reclaim) {
            // The pending release has not run yet, which means the Node event loop has not run yet.
            // If this is the first call (we're not inside a callback), release early. And keep the
            // pending finalizer for the allocations we're about to make.

            if (stack.end == instance->sync_memory.stack.end) {
                transient->Reclaim();
            }
        } else {
            // Without node_api_post_finalizer, we can't defer allocator release (not this way anyway)... but:
            //  - It's probably an old barely supported Node version.
            //  - This memory will be released eventually, either when a new call occurs (see above) or
            //    when Koffi is unloaded and InstanceData gets destroyed.
            // No real leak either way. So it's fine.

            if (node_api_post_finalizer) [[likely]] {
                node_api_post_finalizer((napi_env)env, [](napi_env, void *data, void *) {
                    InstanceData *instance = (InstanceData *)data;

                    instance->sync_transient.Reclaim();
                    instance->pending_reclaim = false;
                }, instance, nullptr);
            }

            instance->pending_reclaim = true;
        }
    }

    return transient;
}

void *CallContext::AllocSlow(Size size)
{
    TransientAllocator *transient = GetTransient();

    void *ptr = transient->heap->Allocate(size);
    K_ASSERT(ptr == AlignUp(ptr, 16));

    return ptr;
}

bool CallContext::CheckDynamicLength(napi_value obj, Size element, const char *countedby, napi_value value)
{
    int64_t expected = -1;
    int64_t size = -1;

    // Get expected size
    {
        napi_value by;
        napi_status status = napi_get_named_property(env, obj, countedby, &by);

        if (status != napi_ok || !TryNumber(env, by, &expected)) [[unlikely]] {
            ThrowError<Napi::Error>(env, "Unexpected %1 value for dynamic length, expected number", GetValueVariety(instance, by));
            return false;
        }

        // If we get anywhere near overflow there are other problems to worry about.
        // So let's not worry about that.
        expected *= element;
    }

    // Get actual size
    if (uint32_t len = 0; napi_get_array_length(env, value, &len) == napi_ok) {
        size = (int64_t)len * element;
    } else if (size_t len = 0; node_api_get_buffer_info(env, value, nullptr, &len) == napi_ok) {
        size = (int64_t)len;
    } else if (size_t len = 0; napi_get_arraybuffer_info(env, value, nullptr, &len) == napi_ok) {
        size = (int64_t)len;
    } else if (!IsNullOrUndefined(env, value)) {
        size = element;
    } else {
        size = 0;
    }

    if (size != expected) {
        ThrowError<Napi::Error>(env, "Mismatched dynamic length between '%1' and actual array", countedby);
        return false;
    }

    return true;
}

#if defined(K_DEBUG)

void CallContext::FillMemory(void *ptr, Size len)
{
    static bool randomize = GetDebugFlag("RANDOMIZE_MEMORY");

    if (randomize) {
        FillRandomSafe(ptr, len);
    } else {
        MemSet(ptr, 0, len);
    }
}

static bool IsDebugCallsEnabled()
{
    static bool debug = GetDebugFlag("DEBUG_CALLS");
    return debug;
}

void CallContext::DebugCall(const FunctionInfo *func)
{
    if (!IsDebugCallsEnabled())
        return;

    PrintLn(StdErr, "%!..+---- %1 (%2) ----%!0", func->name, CallConventionNames[(int)func->convention]);

    if (func->parameters.len) {
        PrintLn(StdErr, "Parameters:");
        for (Size i = 0; i < func->parameters.len; i++) {
            const ParameterInfo &param = func->parameters[i];
            PrintLn(StdErr, "  %1 = %2 (%3)", i, param.type->name, FmtMemSize(param.type->size));
        }
    }

    PrintLn(StdErr, "Return: %1 (%2)", func->ret->name, FmtMemSize(func->ret->size));
}

void CallContext::DebugForward()
{
    if (!IsDebugCallsEnabled())
        return;

    Span<const uint8_t> stack = MakeSpan(new_stack, this->stack.end);
    Span<const uint8_t> heap = MakeSpan(prev_heap, this->heap.ptr);

    DumpMemory("Stack", stack);
    DumpMemory("Heap", heap);
}

#endif

#if defined(__GNUC__)
    #define TRANSLATE_FUNC __attribute__((no_stack_protector))
#else
    #define TRANSLATE_FUNC
#endif

struct CallInfoNode26 {
    struct NodeCallbackBundle {
        napi_env env;
        void *data;
    };
    struct NodeCallbackInfo {
        const uintptr_t *v8;
        const NodeCallbackBundle *bundle;
    };

    void *data;
    Size count;
    void *slots;

    static bool Probe(napi_callback_info cbinfo, void *data, Size count, napi_value arg0)
    {
        const NodeCallbackInfo *info = (const NodeCallbackInfo *)cbinfo;

        if (data != info->bundle->data)
            return false;
        if (count != (Size)info->v8[0])
            return false;
        if (arg0 != (napi_value)(info->v8 + FirstArgSlot()))
            return false;

        return true;
    }

    template <bool HasArguments, bool Count>
    static CallInfoNode26 From(napi_env, napi_callback_info cbinfo)
    {
        const NodeCallbackInfo *info = (const NodeCallbackInfo *)cbinfo;

        if constexpr(HasArguments && Count) {
            return { .data = info->bundle->data, .count = (Size)info->v8[0], .slots = (void *)(info->v8 + FirstArgSlot()) };
        } else if constexpr(HasArguments) {
            return { .data = info->bundle->data, .slots = (void *)(info->v8 + FirstArgSlot()) };
        } else {
            return { .data = info->bundle->data };
        }
    }

    static Size FirstArgSlot()
    {
#if defined(__powerpc64__) || defined(__PPC64__)
        return 11;
#else
        return 10;
#endif
    }
};

struct CallInfoNode22 {
    struct V8CallbackInfo {
        uintptr_t *implicit;
        uintptr_t *values;
        uint32_t length;
    };
    struct NodeCallbackBundle {
        napi_env env;
        void *data;
    };
    struct NodeCallbackInfo {
        const V8CallbackInfo *v8;
        const NodeCallbackBundle *bundle;
    };

    void *data;
    Size count;
    void *slots;

    static bool Probe(napi_callback_info cbinfo, void *data, Size count, napi_value arg0)
    {
        const NodeCallbackInfo *info = (const NodeCallbackInfo *)cbinfo;

        if (data != info->bundle->data)
            return false;
        if (count != (Size)info->v8->length)
            return false;
        if (arg0 != (napi_value)info->v8->values)
            return false;

        return true;
    }

    template <bool HasArguments, bool Count>
    static CallInfoNode22 From(napi_env, napi_callback_info cbinfo)
    {
        const NodeCallbackInfo *info = (const NodeCallbackInfo *)cbinfo;

        if constexpr(HasArguments && Count) {
            return { .data = info->bundle->data, .count = (Size)info->v8->length, .slots = info->v8->values };
        } else if constexpr(HasArguments) {
            return { .data = info->bundle->data, .slots = info->v8->values };
        } else {
            return { .data = info->bundle->data };
        }
    }
};

struct CallInfoSequential {
    void *data;
    Size count;
    void *slots;

    template <bool HasArguments, bool>
    static CallInfoSequential From(napi_env env, napi_callback_info cbinfo)
    {
        void *data;

        if constexpr(HasArguments) {
            napi_value arg0;
            size_t count = 1;

            NAPI_OK(napi_get_cb_info(env, cbinfo, &count, &arg0, nullptr, &data));

            return { .data = data, .count = (Size)count, .slots = (void *)arg0 };
        } else {
            NAPI_OK(napi_get_cb_info(env, cbinfo, nullptr, nullptr, nullptr, &data));

            return { .data = data, .slots = nullptr };
        }
    }
};

template <typename C, Size N, bool Wrapped, bool Extended>
TRANSLATE_FUNC static napi_value TranslateSimpleCall(napi_env env, napi_callback_info cbinfo)
{
    static_assert(N <= MaxDirectCallSize);
    static_assert(MaxParameters >= N);

    constexpr bool HasArguments = N > 0;
    const auto info = C::template From<HasArguments, !Wrapped>(env, cbinfo);
    const FunctionInfo *func = (const FunctionInfo *)info.data;

    if (!Wrapped && info.count < N) [[unlikely]] {
        ThrowError<Napi::TypeError>(env, "Expected %1 arguments, got %2", N, info.count);
        return nullptr;
    }

    InstanceData *instance = func->instance;
    CallContext *call = &instance->sync_call;

    if constexpr(Extended) {
        return call->RunExtended(func, (uintptr_t *)info.slots, func->small_sync);
    } else {
        return call->RunNormal(func, (uintptr_t *)info.slots, func->small_sync);
    }
}

template <typename C, Size N, bool Wrapped, bool Extended>
TRANSLATE_FUNC static napi_value TranslateDirectCall(napi_env env, napi_callback_info cbinfo)
{
    static_assert(N <= MaxDirectCallSize);
    static_assert(MaxParameters >= N);

    constexpr bool HasArguments = N > 0;
    const auto info = C::template From<HasArguments, !Wrapped>(env, cbinfo);
    const FunctionInfo *func = (const FunctionInfo *)info.data;

    if (!Wrapped && HasArguments && info.count < N) [[unlikely]] {
        ThrowError<Napi::TypeError>(env, "Expected %1 arguments, got %2", N, info.count);
        return nullptr;
    }

    InstanceData *instance = func->instance;
    CallContext *call = &instance->sync_call;

    call->ResetHeap(nullptr);

    if constexpr(Extended) {
        return call->RunExtended(func, (uintptr_t *)info.slots, func->small_sync);
    } else {
        return call->RunNormal(func, (uintptr_t *)info.slots, func->small_sync);
    }
}

template <typename C, Size N, bool Wrapped, bool Extended>
TRANSLATE_FUNC static napi_value TranslateFinalizedCall(napi_env env, napi_callback_info cbinfo)
{
    static_assert(N <= MaxDirectCallSize);
    static_assert(MaxParameters >= N);

    constexpr bool HasArguments = N > 0;
    const auto info = C::template From<HasArguments, !Wrapped>(env, cbinfo);
    const FunctionInfo *func = (const FunctionInfo *)info.data;

    if (!Wrapped && HasArguments && info.count < N) [[unlikely]] {
        ThrowError<Napi::TypeError>(env, "Expected %1 arguments, got %2", N, info.count);
        return nullptr;
    }

    InstanceData *instance = func->instance;
    CallContext *call = &instance->sync_call;

    call->ResetHeap(nullptr);
    call->EnableFinalization();

    if constexpr(Extended) {
        napi_value ret = call->RunExtended(func, (uintptr_t *)info.slots, func->small_sync);
        call->Finalize();

        return ret;
    } else {
        napi_value ret = call->RunNormal(func, (uintptr_t *)info.slots, func->small_sync);
        call->Finalize();

        return ret;
    }
}

template <typename C, Size N, bool Wrapped, bool Extended>
TRANSLATE_FUNC static napi_value TranslateFixedCall(napi_env env, napi_callback_info cbinfo)
{
    static_assert(MaxParameters >= N);

    constexpr bool HasArguments = N > 0;
    const auto info = C::template From<HasArguments, !Wrapped>(env, cbinfo);
    const FunctionInfo *func = (const FunctionInfo *)info.data;

    if (!Wrapped && HasArguments && info.count < N) [[unlikely]] {
        ThrowError<Napi::TypeError>(env, "Expected %1 arguments, got %2", N, info.count);
        return nullptr;
    }

    InstanceData *instance = func->instance;
    CallContext *call = &instance->sync_call;

    call->ResetHeap(nullptr);
    call->EnableFinalization();

    if constexpr(Extended) {
        napi_value ret = call->RunExtended(func, (uintptr_t *)info.slots, func->plan.sync.ptr);
        call->Finalize();

        return ret;
    } else {
        napi_value ret = call->RunNormal(func, (uintptr_t *)info.slots, func->plan.sync.ptr);
        call->Finalize();

        return ret;
    }
}

template <bool Extended>
TRANSLATE_FUNC static K_FORCE_INLINE napi_value RunNormalCall(const FunctionInfo *func, napi_value argp)
{
    InstanceData *instance = func->instance;
    CallContext *call = &instance->sync_call;

    call->ResetHeap(nullptr);
    call->EnableFinalization();

    if constexpr(Extended) {
        napi_value ret = call->RunExtended(func, (uintptr_t *)argp, func->plan.sync.ptr);
        call->Finalize();

        return ret;
    } else {
        napi_value ret = call->RunNormal(func, (uintptr_t *)argp, func->plan.sync.ptr);
        call->Finalize();

        return ret;
    }
}

template <bool Wrapped, bool Extended>
TRANSLATE_FUNC static napi_value TranslateNormalCall(napi_env env, napi_callback_info info)
{
    napi_value arg;
    size_t count = 1;
    const FunctionInfo *func;

    NAPI_OK(napi_get_cb_info(env, info, &count, &arg, nullptr, (void **)&func));

    if (!Wrapped && count < (size_t)func->required_parameters) [[unlikely]] {
        ThrowError<Napi::TypeError>(env, "Expected %1 arguments, got %2", func->required_parameters, count);
        return nullptr;
    }

    return RunNormalCall<Extended>(func, arg);
}

TRANSLATE_FUNC static K_FORCE_INLINE napi_value RunCompatCall(const FunctionInfo *func, napi_value *args)
{
    InstanceData *instance = func->instance;
    CallContext *call = &instance->sync_call;

    call->ResetHeap(nullptr);
    call->EnableFinalization();

    napi_value ret = call->RunCompat(func, (uintptr_t *)args, func->plan.sync.ptr);
    call->Finalize();

    return ret;
}

template <bool Wrapped>
TRANSLATE_FUNC static napi_value TranslateCompatCall(napi_env env, napi_callback_info info)
{
    static_assert(MaxParameters >= 8);

    napi_value args[MaxParameters];
    size_t count = 8;
    const FunctionInfo *func;

    NAPI_OK(napi_get_cb_info(env, info, &count, args, nullptr, (void **)&func));

    if (count > 8) {
        count = std::min(count, (size_t)MaxParameters);

        size_t copy = count;
        NAPI_OK(napi_get_cb_info(env, info, &copy, args, nullptr, nullptr));
    }
    if (!Wrapped && count < (size_t)func->required_parameters) [[unlikely]] {
        ThrowError<Napi::TypeError>(env, "Expected %1 arguments, got %2", func->required_parameters, count);
        return nullptr;
    }

    return RunCompatCall(func, args);
}

template <bool Wrapped>
static TRANSLATE_FUNC napi_value TranslateDebugAsyncCall(napi_env env, napi_callback_info info)
{
    static_assert(MaxParameters >= 8);

    napi_value args[MaxParameters];
    size_t count = 8;
    const FunctionInfo *func;

    NAPI_OK(napi_get_cb_info(env, info, &count, args, nullptr, (void **)&func));

    if (count > 8) {
        count = std::min(count, (size_t)MaxParameters);

        size_t copy = count;
        NAPI_OK(napi_get_cb_info(env, info, &copy, args, nullptr, nullptr));
    }
    if (!Wrapped && count < (size_t)func->required_parameters) [[unlikely]] {
        ThrowError<Napi::TypeError>(env, "Expected %1 arguments, got %2", func->required_parameters, count);
        return nullptr;
    }

    InstanceData *instance = func->instance;
    CallContext *call = &instance->sync_call;

    call->ResetHeap(nullptr);
    call->EnableFinalization();

    // The async call code partly works differently, with Yield and Return instructions which do not
    // get used for normal sync calls. To exercise them, we also run the sync tests using async
    // instructions, by setting DEBUG_ASYNC=1.

    napi_value ret = nullptr;
    if (call->PrepareAsync(func, args)) {
        call->ExecuteAsync();
        ret = call->EndAsync();
    }
    call->Finalize();

    return ret;
}

#undef TRANSLATE_FUNC

void AsyncCall::Init(InstanceData *instance, bool resident)
{
    K_ASSERT(!call.instance);
    K_ASSERT(!callback);
    K_ASSERT(!work);

    transient.instance = instance;
    mem.Allocate(instance->config.async_stack_size, instance->config.async_heap_size);

    call.env = instance->env;
    call.instance = instance;
    call.InitMemory(&mem);

    this->resident = resident;
}

void AsyncCall::Release()
{
    K_ASSERT(!func);

    if (!call.instance)
        return;

    transient.Reclaim();
    mem.Release();

    call.instance = nullptr;
    call.env = nullptr;
}

void AsyncCall::Queue(const FunctionInfo *func, napi_value* args, napi_value callback)
{
    K_ASSERT(!this->callback);
    K_ASSERT(!work);
    K_ASSERT(!this->func);

    call.ResetHeap(&transient);
    call.EnableFinalization();

    if (!call.PrepareAsync(func, args)) [[unlikely]] {
        Napi::Error err = call.env.GetAndClearPendingException();
        Fail(err.Value(), callback);

        return;
    }

    NAPI_OK(napi_create_reference(call.env, callback, 1, &this->callback));

    napi_value name;
    NAPI_OK(napi_create_string_utf8(call.env, func->name, NAPI_AUTO_LENGTH, &name));
    NAPI_OK(napi_create_async_work(call.env, nullptr, name, &AsyncCall::HandleExecute, &AsyncCall::HandleComplete, this, &work));

    // Go!
    this->func = func->Ref();
    NAPI_OK(napi_queue_async_work(call.env, work));
}

void AsyncCall::Execute()
{
    K_ASSERT(func);

    call.ExecuteAsync();

    last_errno = errno;

#if defined(_WIN32)
    TEB *teb = GetTEB();
    last_error = teb->EnvironmentPointer;
#endif
}

void AsyncCall::Complete()
{
    K_ASSERT(this->func);

    napi_value ret = call.EndAsync();
    call.Finalize();

    napi_value undefined = GetUndefined(call.env);
    napi_value args[] = { GetNull(call.env), ret ? ret : undefined };

    napi_value func;
    NAPI_OK(napi_get_reference_value(call.env, callback, &func));

#if defined(_WIN32)
    TEB *teb = GetTEB();

    K_DEFER_C(prev_errno = errno,
              prev_error = teb->EnvironmentPointer) {
        errno = prev_errno;
        teb->EnvironmentPointer = prev_error;
    };
    errno = last_errno;
    teb->EnvironmentPointer = last_error;
#else
    K_DEFER_C(prev_errno = errno) { errno = prev_errno; };
    errno = last_errno;
#endif

    napi_call_function(call.env, undefined, func, K_LEN(args), args, nullptr);

    Rearm();
    ReleaseAsyncCall(call.instance, this);
}

void AsyncCall::Fail(napi_value err, napi_value func)
{
    call.Finalize();

    napi_value undefined;
    NAPI_OK(napi_get_undefined(call.env, &undefined));

    napi_value args[] = { err, undefined };
    napi_call_function(call.env, undefined, func, K_LEN(args), args, nullptr);

    Rearm();
    ReleaseAsyncCall(call.instance, this);
}

void AsyncCall::Rearm()
{
    if (func) [[likely]] {
        func->Unref();
        func = nullptr;

        node_api_delete_reference(call.env, callback);
        napi_delete_async_work(call.env, work);
        callback = nullptr;
        work = nullptr;
    }

    transient.Reclaim();
}

void AsyncCall::HandleExecute(napi_env, void *udata)
{
    AsyncCall *async = (AsyncCall *)udata;
    async->Execute();
}

void AsyncCall::HandleComplete(napi_env, napi_status status, void *udata)
{
    AsyncCall *async = (AsyncCall *)udata;

    K_ASSERT(status == napi_ok);
    async->Complete();
}

template <bool Wrapped>
static napi_value TranslateAsyncCall(napi_env env, napi_callback_info info)
{
    static_assert(MaxParameters >= 8);

    napi_value args[MaxParameters + 1];
    size_t count = 8;
    const FunctionInfo *func;

    NAPI_OK(napi_get_cb_info(env, info, &count, args, nullptr, (void **)&func));

    if (count > 8) {
        count = std::min(count, (size_t)MaxParameters + 1);

        size_t copy = count;
        NAPI_OK(napi_get_cb_info(env, info, &copy, args, nullptr, nullptr));
    }
    if (!Wrapped && count <= (size_t)func->required_parameters) {
        ThrowError<Napi::TypeError>(env, "Expected %1 arguments, got %2", func->required_parameters + 1, count);
        return nullptr;
    }

    InstanceData *instance = func->instance;
    napi_value callback = args[Wrapped ? 0 : func->required_parameters];

    if (GetKindOf(env, callback) != napi_function) {
        ThrowError<Napi::TypeError>(env, "Expected callback function as last argument, got %1", GetValueVariety(instance, callback));
        return nullptr;
    }

    AsyncCall *async = AllocateAsyncCall(instance);

    if (!async) [[unlikely]] {
        ThrowError<Napi::Error>(env, "Too many asynchronous calls are running");
        return nullptr;
    }

    async->Queue(func, args + Wrapped, callback);

    return nullptr;
}

napi_value DescribeFunction(InstanceData *instance, const FunctionInfo *func)
{
    Napi::Env env = instance->env;

    static const char *const DirectionNames[] = {
        nullptr,
        "Input",
        "Output",
        "Input/Output"
    };

    Napi::Object meta = Napi::Object::New(env);

    napi_value arguments;
    NAPI_OK(napi_create_array_with_length(env, (size_t)func->parameters.len, &arguments));

    meta.Set("name", NewString(env, func->name));
    meta.Set("variadic", NewBool(env, func->variadic));
    meta.Set("arguments", arguments);
    meta.Set("result", WrapType(instance, func->ret));

    for (Size i = 0; i < func->parameters.len; i++) {
        const ParameterInfo &param = func->parameters[i];
        Napi::Object obj = Napi::Object::New(env);

        obj.Set("type", WrapType(instance, param.type));
        obj.Set("direction", NewString(env, DirectionNames[param.directions]));
        obj.Set("variadic", NewBool(env, param.variadic));

        NAPI_OK(napi_set_element(env, arguments, (uint32_t)i, obj));
    }

    meta.Freeze();

    return meta;
}

static bool IsDebugAsyncEnabled()
{
    static bool debug = GetDebugFlag("DEBUG_ASYNC");
    return debug;
}

static bool DetectDeno(Napi::Env env)
{
    Napi::Value ret = env.RunScript("typeof Deno != 'undefined'");
    Napi::Boolean b = ret.ToBoolean();

    return b.Value();
}

static bool DetectBun(Napi::Env env)
{
    Napi::Value ret = env.RunScript("typeof process !== 'undefined' && process.isBun");
    Napi::Boolean b = ret.ToBoolean();

    return b.Value();
}

static bool HasSupportedCallbackInfoLayout(const napi_node_version &version)
{
    if (TestStr(version.release, "node")) {
        if (version.major >= 24 && version.major < 28)
            return true;
        if (version.major == 22 && version.minor >= 13)
            return true;
    }

    return false;
}

static napi_value ProbeCallInfo(napi_env env, napi_callback_info cbinfo)
{
    napi_value args[3];
    size_t count = 3;
    void *data = nullptr;

    NAPI_OK(napi_get_cb_info(env, cbinfo, &count, args, nullptr, &data));
    K_ASSERT(count == 3);

    if (int32_t i = 0; napi_get_value_int32(env, args[0], &i) != napi_ok || i != 12)
        return nullptr;
    if (int32_t i = 0; napi_get_value_int32(env, args[1], &i) != napi_ok || i != 1)
        return nullptr;
    if (int32_t i = 0; napi_get_value_int32(env, args[2], &i) != napi_ok || i != 96)
        return nullptr;

    CallMode *mode = (CallMode *)data;

    // Sequential?
    if ((uintptr_t)args[0] + K_SIZE(void *) != (uintptr_t)args[1] ||
            (uintptr_t)args[1] + K_SIZE(void *) != (uintptr_t)args[2])
        return nullptr;
    *mode = CallMode::Sequential;

    const napi_node_version *version = nullptr;
    NAPI_OK(napi_get_node_version(env, &version));

    // Direct access?
    if (HasSupportedCallbackInfoLayout(*version)) {
        if (CallInfoNode26::Probe(cbinfo, data, count, args[0])) {
            *mode = CallMode::Node26;
        } else if (CallInfoNode22::Probe(cbinfo, data, count, args[0])) {
            *mode = CallMode::Node22;
        }
    }

    return nullptr;
}

CallMode DetectCallMode(Napi::Env env)
{
    static_assert(sizeof(napi_value) == sizeof(uintptr_t));

    if (K_SIZE(void *) != 8)
        return CallMode::Napi;
    if (DetectBun(env))
        return CallMode::Napi;
    if (DetectDeno(env))
        return CallMode::Napi;

    CallMode mode = CallMode::Napi;

    // The detection function needs to run from inside a JS-to-C call
    {
        napi_value undefined;
        napi_value args[3];
        napi_value probe;

        NAPI_OK(napi_get_undefined(env, &undefined));
        NAPI_OK(napi_create_int32(env, 12, &args[0]));
        NAPI_OK(napi_create_int32(env, 1, &args[1]));
        NAPI_OK(napi_create_int32(env, 96, &args[2]));
        NAPI_OK(napi_create_function(env, "probe", NAPI_AUTO_LENGTH, ProbeCallInfo, &mode, &probe));

        napi_value dummy;

        // If it fails, mode will be left as-is... unless something went very wrong, in which case we're screwed!
        napi_call_function(env, undefined, probe, K_LEN(args), args, &dummy);

        NAPI_OK(napi_get_and_clear_last_exception(env, &dummy));
    }

    return mode;
}

static napi_value SpecializeVariadicFunction(napi_env env, const FunctionInfo *func,
                                             Span<napi_value> args, unsigned int flags, FunctionInfo *out_variadic)
{
    K_ASSERT(func->variadic);

    InstanceData *instance = func->instance;

    memcpy((void *)out_variadic, func, K_SIZE(*func));
    memset((void *)&out_variadic->parameters, 0, K_SIZE(out_variadic->parameters));
    out_variadic->refcount = 1;
    out_variadic->parameters = func->parameters;
    out_variadic->lib = func->lib ? func->lib->Ref() : nullptr;

    for (napi_value arg: args) {
        ParameterInfo param = {};

        param.type = ResolveType(instance, arg, true, &param.directions);

        if (!param.type) [[unlikely]]
            return nullptr;
        if (!CanPassType(param.type, param.directions)) [[unlikely]] {
            ThrowError<Napi::TypeError>(env, "Type %1 cannot be used as a parameter", param.type->name);
            return nullptr;
        }
        if (out_variadic->parameters.len >= MaxParameters) [[unlikely]] {
            ThrowError<Napi::TypeError>(env, "Functions cannot have more than %1 parameters", MaxParameters);
            return nullptr;
        }

        // Float to double promotion; integer rules are handled by ABI code
        if (param.type->primitive == PrimitiveKind::Float32) {
            param.type = instance->float64rounded_type;
        }

        param.variadic = true;

        out_variadic->parameters.Append(param);

        out_variadic->required_parameters++;
        out_variadic->output_parameters += !!(param.directions & 2);
    }

    napi_value wrapper = PrepareExecution(instance, out_variadic, flags);

    PatchSyncNative(out_variadic, func->native);
    PatchAsyncNative(out_variadic, func->native);

    // Function is not really variadic now that we have specialized it, but the
    // ABI code (called by PrepareExecution) needs to think it is to follow proper conventions.
    out_variadic->variadic = false;

    return wrapper;
}

static napi_value SpecializeVariadicFunction(napi_env env, napi_callback_info info)
{
    napi_value args[MaxParameters];
    size_t count = 8;
    const FunctionInfo *func;

    NAPI_OK(napi_get_cb_info(env, info, &count, args, nullptr, (void **)&func));

    if (count > 8) {
        count = std::min(count, (size_t)MaxParameters);

        size_t copy = count;
        NAPI_OK(napi_get_cb_info(env, info, &copy, args, nullptr, nullptr));
    }

    FunctionInfo *variadic = new FunctionInfo();
    K_DEFER { variadic->Unref(); };

    return SpecializeVariadicFunction(env, func, MakeSpan(args, (Size)count), 0, variadic);
}

template <typename C, bool Wrapped, bool Extended>
static napi_value SelectFastSyncWrapper(Napi::Env env, const FunctionInfo *func, bool heap)
{
    napi_value wrapper = nullptr;

    if (func->parameters.len <= MaxDirectCallSize && func->small_sync[0].o) {
        static_assert(MaxDirectCallSize == 12);

        if (func->output_parameters || func->ret->dispose) {
            switch (func->parameters.len) {
                case 1: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFinalizedCall<C, 1, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 2: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFinalizedCall<C, 2, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 3: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFinalizedCall<C, 3, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 4: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFinalizedCall<C, 4, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 5: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFinalizedCall<C, 5, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 6: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFinalizedCall<C, 6, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 7: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFinalizedCall<C, 7, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 8: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFinalizedCall<C, 8, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 9: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFinalizedCall<C, 9, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 10: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFinalizedCall<C, 10, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 11: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFinalizedCall<C, 11, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 12: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFinalizedCall<C, 12, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            }
        } else if (heap) {
            switch (func->parameters.len) {
                case 0: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateDirectCall<C, 0, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 1: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateDirectCall<C, 1, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 2: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateDirectCall<C, 2, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 3: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateDirectCall<C, 3, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 4: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateDirectCall<C, 4, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 5: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateDirectCall<C, 5, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 6: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateDirectCall<C, 6, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 7: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateDirectCall<C, 7, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 8: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateDirectCall<C, 8, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 9: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateDirectCall<C, 9, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 10: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateDirectCall<C, 10, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 11: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateDirectCall<C, 11, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 12: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateDirectCall<C, 12, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            }
        } else {
            switch (func->parameters.len) {
                case 0: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateSimpleCall<C, 0, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 1: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateSimpleCall<C, 1, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 2: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateSimpleCall<C, 2, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 3: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateSimpleCall<C, 3, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 4: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateSimpleCall<C, 4, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 5: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateSimpleCall<C, 5, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 6: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateSimpleCall<C, 6, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 7: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateSimpleCall<C, 7, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 8: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateSimpleCall<C, 8, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 9: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateSimpleCall<C, 9, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 10: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateSimpleCall<C, 10, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 11: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateSimpleCall<C, 11, Wrapped, Extended>, (void *)func, &wrapper)); } break;
                case 12: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateSimpleCall<C, 12, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            }
        }
    } else {
        static_assert(MaxParameters >= 32);

        switch (func->parameters.len) {
            case 13: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 13, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 14: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 14, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 15: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 15, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 16: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 16, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 17: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 17, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 18: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 18, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 19: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 19, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 20: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 20, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 21: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 21, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 22: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 22, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 23: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 23, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 24: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 24, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 25: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 25, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 26: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 26, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 27: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 27, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 28: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 28, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 29: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 29, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 30: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 30, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 31: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 31, Wrapped, Extended>, (void *)func, &wrapper)); } break;
            case 32: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateFixedCall<C, 32, Wrapped, Extended>, (void *)func, &wrapper)); } break;
        }
    }

    return wrapper;
}

template <bool Wrapped, bool Extended>
static napi_value CreateSyncWrapper(Napi::Env env, const FunctionInfo *func, bool heap)
{
    napi_value sync = nullptr;

    if (IsDebugAsyncEnabled()) {
        NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateDebugAsyncCall<Wrapped>, (void *)func, &sync));
    } else {
        switch (sync_mode) {
            case CallMode::Node26: { sync = SelectFastSyncWrapper<CallInfoNode26, Wrapped, Extended>(env, func, heap); } break;
            case CallMode::Node22: { sync = SelectFastSyncWrapper<CallInfoNode22, Wrapped, Extended>(env, func, heap); } break;
            case CallMode::Sequential: { sync = SelectFastSyncWrapper<CallInfoSequential, Wrapped, Extended>(env, func, heap); } break;
            case CallMode::Napi: { NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateCompatCall<Wrapped>, (void *)func, &sync)); } break;
        }

        if (!sync) {
            K_ASSERT(sync_mode != CallMode::Napi);

            NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, TranslateNormalCall<Wrapped, Extended>, (void *)func, &sync));
            K_ASSERT(sync);
        }
    }

    return sync;
}

napi_value CreateSyncWrapper(Napi::Env env, const FunctionInfo *func, bool wrap, bool extended, bool heap)
{
    if (wrap && extended) {
        return CreateSyncWrapper<true, true>(env, func, heap);
    } else if (wrap) {
        return CreateSyncWrapper<true, false>(env, func, heap);
    } else if (extended) {
        return CreateSyncWrapper<false, true>(env, func, heap);
    } else {
        return CreateSyncWrapper<false, false>(env, func, heap);
    }
}

napi_value CreateSpecializeWrapper(Napi::Env env, const FunctionInfo *func)
{
    K_ASSERT(func->variadic);

    napi_value specialize;
    NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, SpecializeVariadicFunction, (void *)func, &specialize));

    return specialize;
}

napi_value CreateAsyncWrapper(Napi::Env env, const FunctionInfo *func, bool wrap)
{
    K_ASSERT(!func->variadic);

    napi_value async;
    NAPI_OK(napi_create_function(env, func->name, NAPI_AUTO_LENGTH, wrap ? TranslateAsyncCall<true> : TranslateAsyncCall<false>, (void *)func, &async));

    return async;
}

static void PerformAsyncRelay(napi_env, napi_value, void *, void *udata)
{
    RelayContext *ctx = (RelayContext *)udata;
    CallContext *call = ctx->call;

    call->Relay(ctx->idx, ctx->base);
    call->transient->Reclaim();

    // We're done!
    std::lock_guard<std::mutex> lock(ctx->mutex);
    ctx->done = true;
    ctx->cv.notify_one();
}

bool InitAsyncBroker(InstanceData *instance)
{
    if (!instance->broker) {
        Napi::Env env = instance->env;

        if (napi_create_threadsafe_function(env, nullptr, nullptr,
                                            NewString(env, "Koffi Async Callback Broker"),
                                            0, 1, nullptr, nullptr, nullptr,
                                            PerformAsyncRelay, &instance->broker) != napi_ok) {
            LogError("Failed to create async callback broker");
            return false;
        }

        NAPI_OK(napi_unref_threadsafe_function(env, instance->broker));
    }

    return true;
}

void *GetTrampolinePointer(Size idx)
{
    return (void *)(TrampolineStart + TrampolineSize * idx);
}

Size GetTrampolineIndex(void *ptr)
{
    return ((uint8_t *)ptr - TrampolineStart) / TrampolineSize;
}

napi_value CallPointer(Napi::Env env, const FunctionInfo *proto, Span<napi_value> args, void *native)
{
    if (args.len < proto->required_parameters) [[unlikely]] {
        ThrowError<Napi::TypeError>(env, "Expected %1 arguments or more, got %2", proto->required_parameters, args.len);
        return nullptr;
    }

    if (proto->variadic) {
        FunctionInfo variadic;

        if ((args.len - proto->required_parameters) % 2) {
            ThrowError<Napi::Error>(env, "Missing value argument for variadic call");
            return nullptr;
        }

        // Create temporary on-stack specialized function
        {
            napi_value types[MaxParameters];
            Size extra = 0;

            for (Size i = proto->required_parameters, j = i; i < args.len; i += 2) {
                types[extra++] = args[i];
                args[j++] = args[i + 1];
            }

            unsigned int flags = (int)PrepareFlag::Compat | (int)PrepareFlag::Raw;

            if (!SpecializeVariadicFunction(env, proto, MakeSpan(types, extra), flags, &variadic))
                return nullptr;
        }

        PatchSyncNative(&variadic, native);

        return RunCompatCall(&variadic, args.ptr);
    } else {
        void *prev = PatchSyncNative((FunctionInfo *)proto, native);
        K_DEFER { PatchSyncNative((FunctionInfo *)proto, prev); };

        bool compat = (sync_mode == CallMode::Napi);

        if (compat) {
            return RunCompatCall(proto, args.ptr);
#if defined(EXTENDED_CALL_THRESHOLD)
        } else if (IsExtendedCall(proto)) {
            return RunNormalCall<true>(proto, args.len ? args[0] : nullptr);
#endif
        } else {
            return RunNormalCall<false>(proto, args.len ? args[0] : nullptr);
        }
    }
}

static K_FORCE_INLINE bool CheckTrampolineStatus(TrampolineInfo *trampoline)
{
    if (trampoline->state == 1) [[likely]]
        return true;

    Napi::Env env = trampoline->env;

    if (!trampoline->state) {
        ThrowError<Napi::Error>(env, "Cannot use non-registered callback beyond FFI call");
        trampoline->state = -1;
    }

    // We use trampoline->state < 0 as a signal than an exception has occured, because we want
    // to avoid calling IsExceptionPending() in the happy path. But trampolines get reused, so
    // there might not be an exception anymore!
    if (!env.IsExceptionPending()) {
        trampoline->state = 1;
        return true;
    }

    return false;
}

extern "C" void RelayCallback(Size idx, uint8_t *sp)
{
    TrampolineInfo *trampoline = &shared.trampolines[idx];
    InstanceData *instance = trampoline->instance;

    // Fast path: main thread and we are running a native call through Koffi.
    // But this means we are running on the custom Koffi stack, which could trip up
    // Node and V8, so we need to switch back to the normal/main stack.
    if (sp >= trampoline->stack.ptr && sp <= trampoline->stack.end) [[likely]] {
        CallContext *call = &instance->sync_call;

        K_DEFER_C(prev_stack = call->stack.end,
                  prev_heap = call->heap.ptr,
                  prev_heap0 = call->heap0,
                  prev_sp = call->saved_sp,
                  prev_out = call->out_args) {
            call->stack.end = prev_stack;
            call->heap.ptr = prev_heap;
            call->heap0 = prev_heap0;
            call->saved_sp = prev_sp;
            call->out_args = prev_out;
        };

        call->heap0 = call->heap.ptr;
        call->out_args = nullptr;

#if defined(_WIN32)
        TEB *teb = GetTEB();

        K_DEFER_C(base = teb->StackBase,
                  limit = teb->StackLimit,
                  dealloc = teb->DeallocationStack) {
            teb->StackBase = base;
            teb->StackLimit = limit;
            teb->DeallocationStack = dealloc;
        };

        teb->StackBase = instance->real_stack.end;
        teb->StackLimit = instance->real_stack.ptr;
        teb->DeallocationStack = instance->real_stack.ptr;
#endif

        SwitchAndRelay(call, idx, sp, call->saved_sp, &call->stack.end);
        return;
    }

    if (!CheckTrampolineStatus(trampoline))
        return;

    // Otherwise, we need to allocate memory to perform the callback.
    // Since the necessary machinery live in CallContext, just use a temporary instance.
    // In some cases we would reuse the existing call, but it is rare so let's ignore
    // this for simplicity.

    Napi::Env env = trampoline->env;

    TransientAllocator transient(instance);
    CallContext call(env, instance, &transient);

    if (std::this_thread::get_id() == instance->main_thread_id) {
        napi_handle_scope scope;
        NAPI_OK(napi_open_handle_scope(env, &scope));
        K_DEFER { napi_close_handle_scope(env, scope); };

        call.Relay(idx, sp);
        transient.Reclaim();
    } else {
        call.RelayAsync(idx, sp);
    }
}

extern "C" void RelayDirect(CallContext *call, Size idx, uint8_t *sp)
{
    TrampolineInfo *trampoline = &shared.trampolines[idx];
    InstanceData *instance = trampoline->instance;

    if (!CheckTrampolineStatus(trampoline))
        return;

    // Relay the call
    if (call->finalize) {
        Napi::Env env = instance->env;

        if (!call->cb_counter--) {
            if (call->cb_scope) {
                napi_close_handle_scope(env, call->cb_scope);
            }
            napi_open_handle_scope(env, &call->cb_scope);

            call->cb_counter = CallbackScopeBatchSize;
        }

        // Nested calls might have callbacks themselves, let them have their own scope and counter
        K_DEFER_C(prev_scope = call->cb_scope,
                  prev_counter = call->cb_counter,
                  prev_finalize = call->finalize) {
            call->cb_scope = prev_scope;
            call->cb_counter = prev_counter;
            call->finalize = prev_finalize;
        };
        call->cb_scope = nullptr;
        call->cb_counter = 0;
        call->finalize = 0;

        call->Relay(idx, sp);
    } else {
        napi_handle_scope scope;
        NAPI_OK(napi_open_handle_scope(call->env, &scope));
        K_DEFER { napi_close_handle_scope(call->env, scope); };

        call->Relay(idx, sp);
    }
}

bool Encode(InstanceData *instance, uint8_t *origin, napi_value value, const TypeInfo *type)
{
    Napi::Env env = instance->env;

    TransientAllocator transient(instance);
    K_DEFER { transient.Reclaim(); };

    CallContext call(env, instance, &transient);

#define PUSH_INTEGER(CType) \
        do { \
            CType v; \
            if (!TryNumber(env, value, &v)) [[unlikely]] { \
                ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value)); \
                return false; \
            } \
             \
            *(CType *)origin = v; \
        } while (false)
#define PUSH_INTEGER_SWAP(CType) \
        do { \
            CType v; \
            if (!TryNumber(env, value, &v)) [[unlikely]] { \
                ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value)); \
                return false; \
            } \
             \
            *(CType *)origin = ReverseBytes(v); \
        } while (false)

    switch (type->primitive) {
        case PrimitiveKind::Void: { K_UNREACHABLE(); } break;

        case PrimitiveKind::Bool: {
            bool b;
            napi_status status = napi_get_value_bool(env, value, &b);

            if (status != napi_ok) [[unlikely]] {
                ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected boolean", GetValueVariety(instance, value));
                return false;
            }

            *(bool *)origin = b;
        } break;
        case PrimitiveKind::Int8: { PUSH_INTEGER(int8_t); } break;
        case PrimitiveKind::UInt8: { PUSH_INTEGER(uint8_t); } break;
        case PrimitiveKind::Int16: { PUSH_INTEGER(int16_t); } break;
        case PrimitiveKind::Int16S: { PUSH_INTEGER_SWAP(int16_t); } break;
        case PrimitiveKind::UInt16: { PUSH_INTEGER(uint16_t); } break;
        case PrimitiveKind::UInt16S: { PUSH_INTEGER_SWAP(uint16_t); } break;
        case PrimitiveKind::Int32: { PUSH_INTEGER(int32_t); } break;
        case PrimitiveKind::Int32S: { PUSH_INTEGER_SWAP(int32_t); } break;
        case PrimitiveKind::UInt32: { PUSH_INTEGER(uint32_t); } break;
        case PrimitiveKind::UInt32S: { PUSH_INTEGER_SWAP(uint32_t); } break;
        case PrimitiveKind::Int64: { PUSH_INTEGER(int64_t); } break;
        case PrimitiveKind::Int64S: { PUSH_INTEGER_SWAP(int64_t); } break;
        case PrimitiveKind::UInt64: { PUSH_INTEGER(uint64_t); } break;
        case PrimitiveKind::UInt64S: { PUSH_INTEGER_SWAP(uint64_t); } break;
        case PrimitiveKind::String: {
            const char *str;
            if (!call.PushString(value, 1, &str)) [[unlikely]]
                return false;
            *(const char **)origin = str;
        } break;
        case PrimitiveKind::String16: {
            const char16_t *str16;
            if (!call.PushString16(value, 1, &str16)) [[unlikely]]
                return false;
            *(const char16_t **)origin = str16;
        } break;
        case PrimitiveKind::String32: {
            const char32_t *str32;
            if (!call.PushString32(value, 1, &str32)) [[unlikely]]
                return false;
            *(const char32_t **)origin = str32;
        } break;
        case PrimitiveKind::Pointer: {
            void *ptr;
            if (!call.PushPointer(value, type, 1, &ptr)) [[unlikely]]
                return false;
            *(void **)origin = ptr;
        } break;
        case PrimitiveKind::Record:
        case PrimitiveKind::Union: {
            if (!call.PushAggregate(value, type, origin)) [[unlikely]]
                return false;
        } break;
        case PrimitiveKind::Array: {
            if (IsArray(env, value)) {
                if (!call.PushNormalArray(value, type, type->size, origin))
                    return false;
            } else if (Span<uint8_t> buffer = {}; TryBuffer(env, value, &buffer)) {
                call.PushBuffer(buffer, type, origin);
            } else if (GetKindOf(env, value) == napi_string) {
                if (!call.PushStringArray(value, type, origin))
                    return false;
            } else {
                ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected array", GetValueVariety(instance, value));
                return false;
            }
        } break;
        case PrimitiveKind::Float32: {
            float f;
            if (!TryNumber(env, value, &f)) [[unlikely]] {
                ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value));
                return false;
            }

            memcpy(origin, &f, 4);
        } break;
        case PrimitiveKind::Float32Boxed: {
            float f;
            if (!TryNumber(env, value, &f)) [[unlikely]] {
                ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value));
                return false;
            }

            memcpy(origin, &f, 4);
            memset(origin + 4, 0xFF, 4);
        } break;
        case PrimitiveKind::Float64: {
            double d;
            if (!TryNumber(env, value, &d)) [[unlikely]] {
                ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value));
                return false;
            }

            memcpy(origin, &d, 8);
        } break;
        case PrimitiveKind::Float64Rounded: {
            double d;
            if (!TryNumber(env, value, &d)) [[unlikely]] {
                ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected number", GetValueVariety(instance, value));
                return false;
            }

            d = (double)(float)d;
            memcpy(origin, &d, 8);
        } break;
        case PrimitiveKind::Callback: {
            void *ptr;
            if (!TryPointer(env, value, &ptr)) [[unlikely]] {
                if (GetKindOf(env, value) == napi_function) {
                    ThrowError<Napi::Error>(env, "Cannot encode non-registered callback");
                } else {
                    ThrowError<Napi::TypeError>(env, "Unexpected %1 value, expected %2", GetValueVariety(instance, value), type->name);
                }
                return false;
            }

            *(void **)origin = ptr;
        } break;

        case PrimitiveKind::Prototype: { K_UNREACHABLE(); } break;
    }

#undef PUSH_INTEGER_SWAP
#undef PUSH_INTEGER

    // Keep memory around if any was allocated
    if (transient.heap->IsUsed()) {
        HeapChain *copy = instance->encode_map.FindValue(origin, nullptr);

        if (!copy) {
            copy = instance->encode_allocators.AppendDefault();
            instance->encode_map.Set(origin, copy);
        }

        std::swap(*transient.heap, *copy);
    }

    return true;
}

}
