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
#include "abi/abi.hh"

// Embedded file (through CMake, #embed is too young for now)
#include "InterpJs.h"

#include <napi.h>

namespace K {

struct RetGG {
    uint64_t r0;
    uint64_t r1;
};
struct RetGD {
    uint64_t r0;
    double d0;
};
struct RetDG {
    double d0;
    uint64_t r0;
};
struct RetDD {
    double d0;
    double d1;
};

extern "C" {
    // Each ABI backend uses a different subset of CallXX assembly functions.
    // Use weak symbols to provide a default implementation for unused ones and avoid linker errors.

#if defined(_MSC_VER) && defined(_WIN64)
    void CallUnused(const void *, uint8_t *, uint8_t **) { K_UNREACHABLE(); }

    #define WEAK_CALL(Ret, Name, ...) \
        Ret Name(const void *, uint8_t *, uint8_t ** __VA_OPT__(,) __VA_ARGS__); \
        _Pragma(K_STRINGIFY(comment(linker, K_STRINGIFY(/alternatename:Name=CallUnused))));
#elif defined(_MSC_VER)
    void CallUnused(const void *, uint8_t *, uint8_t **) { K_UNREACHABLE(); }

    #define WEAK_CALL(Ret, Name, ...) \
        Ret Name(const void *, uint8_t *, uint8_t ** __VA_OPT__(,) __VA_ARGS__); \
        _Pragma(K_STRINGIFY(comment(linker, K_STRINGIFY(/alternatename:K_CONCAT(_, Name)=_CallUnused))))
#else
    #define WEAK_CALL(Ret, Name, ...) \
        __attribute__((weak)) Ret Name(const void *, uint8_t *, uint8_t ** __VA_OPT__(,) __VA_ARGS__) { K_UNREACHABLE(); }
#endif

    WEAK_CALL(uint64_t, CallG)
    WEAK_CALL(float, CallF)
    WEAK_CALL(double, CallD)
    WEAK_CALL(RetGG, CallGG)
    WEAK_CALL(RetDD, CallDD)
    WEAK_CALL(RetGD, CallGD)
    WEAK_CALL(RetDG, CallDG)
    WEAK_CALL(void, CallHfa, uint8_t *)
    WEAK_CALL(uint64_t, CallGX)
    WEAK_CALL(float, CallFX)
    WEAK_CALL(double, CallDX)
    WEAK_CALL(RetGG, CallGGX)
    WEAK_CALL(RetDD, CallDDX)
    WEAK_CALL(RetGD, CallGDX)
    WEAK_CALL(RetDG, CallDGX)
    WEAK_CALL(void, CallHfaX, uint8_t *)

#undef WEAK_CALL
}

static inline Opcode Op2Code(void *o) { return (Opcode)(uintptr_t)o; }

static uint32_t GetTypeIndex(InstanceData *instance, const TypeInfo *type)
{
    uint32_t idx = type->type_idx;

    if (!idx--) {
        idx = instance->types.FindIndex(type);
        K_ASSERT(idx < (1u << 29));

        type->type_idx = idx + 1;
    }

    K_ASSERT(&instance->types[idx] == type);

    return idx;
}

void *Code2Op(Opcode code) { return (void *)code; }

uint32_t PackType(InstanceData *instance, const ParameterInfo &param)
{
    return PackType(instance, param.type, param.directions);
}

uint32_t PackType(InstanceData *instance, const TypeInfo *type, int directions)
{
    K_ASSERT(directions >= 0 && directions < 4);

    uint32_t packed = GetTypeIndex(instance, type);

    packed |= directions << 29;
    packed |= type->dispose ? (1u << 31) : 0;

    return packed;
}

static Napi::Value CompileFunction(const Napi::CallbackInfo &info)
{
    Napi::Env env = info.Env();

    if (info.Length() < 2) {
        ThrowError<Napi::TypeError>(env, "Expected 2 arguments, got %1", info.Length());
        return env.Null();
    }

    Napi::String parameters = info[0].ToString();
    Napi::String body = info[1].ToString();

    HeapArray<char> code;
    {
        Fmt(&code, "(function (%1) {\n", parameters.Utf8Value().c_str());
        Fmt(&code, "%1\n", body.Utf8Value().c_str());
        Fmt(&code, "})");
    }

    return env.RunScript(Napi::String::New(env, code.ptr, (size_t)code.len));
}

void InitInterp(InstanceData *instance)
{
    Napi::Env env = instance->env;

    HeapArray<char> code;
    {
        Fmt(&code, "(function (module, compile) {\n");
        code.Append(MakeSpan((const char *)InterpJs, K_SIZE(InterpJs)));
        Fmt(&code, "\nreturn module.exports;\n})");
    }

    Napi::Function load = env.RunScript(Napi::String::New(env, code.ptr, (size_t)code.len)).As<Napi::Function>();
    Napi::Object lib = load.Call({ Napi::Object::New(env), Napi::Function::New(env, CompileFunction) }).As<Napi::Object>();

    instance->wrap_call = Napi::Persistent(Napi::Function(env, lib.Get("wrapCall")));
    instance->wrap_variadic = Napi::Persistent(Napi::Function(env, lib.Get("wrapVariadic")));
}

static K_FORCE_INLINE const TypeInfo *GetType(const InstanceData *instance, uint32_t packed)
{
    uint32_t idx = packed & ((1u << 29) - 1);
    return &instance->types[idx];
}

static K_FORCE_INLINE int GetTypeDirections(uint32_t packed) { return (packed >> 29) & 3; }
static K_FORCE_INLINE bool IsTypeDisposable(uint32_t packed) {  return packed & (1u << 31); }

template <typename T>
static K_FORCE_INLINE uintptr_t ExtendInt32(T v)
{
    if constexpr (AbiQuirks.sign_extend_uint32) {
        return (uintptr_t)(int32_t)v;
    } else {
        return (uintptr_t)v;
    }
}

#if defined(MUST_TAIL)
    #define INTERP_SUFFIX Normal
    #define INTERP_TAIL NO_STACK_PROTECTOR
    #include "interp_fwd.inc.cc"

    #if defined(EXTENDED_CALL_THRESHOLD)
        #define INTERP_SUFFIX Extended
        #define INTERP_TAIL PRESERVE_NONE NO_STACK_PROTECTOR
        #include "interp_fwd.inc.cc"
    #endif

    #define INTERP_SUFFIX Compat
    #define INTERP_TAIL NO_STACK_PROTECTOR
    #define INTERP_COMPAT
    #include "interp_fwd.inc.cc"

    #define INTERP_SUFFIX
    #define INTERP_TAIL NO_STACK_PROTECTOR
    #include "interp_relay.inc.cc"
#else
    #define INTERP_SUFFIX Normal
    #include "interp_fwd.inc.cc"

    #define INTERP_SUFFIX Compat
    #define INTERP_COMPAT
    #include "interp_fwd.inc.cc"

    #define INTERP_SUFFIX
    #include "interp_relay.inc.cc"
#endif

static napi_value CreateNullArray(Napi::Env env, Size parameters)
{
    Napi::Array array = Napi::Array::New(env, (size_t)parameters);
    Napi::Value null = env.Null();

    for (Size i = 0; i < parameters; i++) {
        array.Set((uint32_t)i, null);
    }

    return array;
}

static void SetFunctionArity(Napi::Env env, napi_value func, Size arity)
{
    napi_property_descriptor desc = { .utf8name = "length", .value = NewNumber(env, (int)arity), .attributes = napi_configurable };
    NAPI_OK(napi_define_properties(env, func, 1, &desc));
}

static bool MayAllocate(const FunctionInfo *func)
{
    for (const OpData &op: func->plan.sync) {
        switch (Op2Code(op.o)) {
            case Opcode::PushBool:
            case Opcode::PushInt8:
            case Opcode::PushUInt8:
            case Opcode::PushInt16:
            case Opcode::PushInt16S:
            case Opcode::PushUInt16:
            case Opcode::PushUInt16S:
            case Opcode::PushInt32:
            case Opcode::PushInt32S:
            case Opcode::PushUInt32:
            case Opcode::PushUInt32S:
            case Opcode::PushInt64:
            case Opcode::PushInt64S:
            case Opcode::PushUInt64:
            case Opcode::PushUInt64S: {} break;

            case Opcode::PushString:
            case Opcode::PushString16:
            case Opcode::PushString32:
            case Opcode::PushPointer: return true;

            case Opcode::PushFloat32:
            case Opcode::PushFloat32Boxed:
            case Opcode::PushFloat64:
            case Opcode::PushFloat64Rounded: {} break;

            case Opcode::PushCallback:
            case Opcode::PushAggregateReg:
            case Opcode::PushAggregatePair:
            case Opcode::PushAggregateSplit:
            case Opcode::PushAggregateMem:
            case Opcode::PushStringFast:
            case Opcode::PushPointerFast: return true;

            case Opcode::PushBufferReg:
            case Opcode::PushBufferReg8:
            case Opcode::PushBufferReg16:
            case Opcode::PushBufferReg32:
            case Opcode::PushBufferPair:
            case Opcode::PushBufferSplit: {} break;

            case Opcode::PushBufferMem: return true;

            case Opcode::ConfigRelay:
            case Opcode::RunVoid:
            case Opcode::RunBool:
            case Opcode::RunInt8:
            case Opcode::RunUInt8:
            case Opcode::RunInt16:
            case Opcode::RunInt16S:
            case Opcode::RunUInt16:
            case Opcode::RunUInt16S:
            case Opcode::RunInt32:
            case Opcode::RunInt32S:
            case Opcode::RunUInt32:
            case Opcode::RunUInt32S:
            case Opcode::RunInt64:
            case Opcode::RunInt64S:
            case Opcode::RunUInt64:
            case Opcode::RunUInt64S:
            case Opcode::RunString:
            case Opcode::RunString16:
            case Opcode::RunString32:
            case Opcode::RunPointer:
            case Opcode::RunFloat32:
            case Opcode::RunFloat32Boxed:
            case Opcode::RunFloat64:
            case Opcode::RunFloat64Rounded:
            case Opcode::RunCallback:
            case Opcode::RunAggregateG:
            case Opcode::RunAggregateF:
            case Opcode::RunAggregateD:
            case Opcode::RunAggregateGG:
            case Opcode::RunAggregateDD:
            case Opcode::RunAggregateGD:
            case Opcode::RunAggregateDG:
            case Opcode::RunAggregateHfa: {} break;
            case Opcode::RunAggregateMem: return true;

            case Opcode::RunFloat32Reg:
            case Opcode::RunFloat64Reg:
            case Opcode::RunVoidX:
            case Opcode::RunBoolX:
            case Opcode::RunInt8X:
            case Opcode::RunUInt8X:
            case Opcode::RunInt16X:
            case Opcode::RunInt16SX:
            case Opcode::RunUInt16X:
            case Opcode::RunUInt16SX:
            case Opcode::RunInt32X:
            case Opcode::RunInt32SX:
            case Opcode::RunUInt32X:
            case Opcode::RunUInt32SX:
            case Opcode::RunInt64X:
            case Opcode::RunInt64SX:
            case Opcode::RunUInt64X:
            case Opcode::RunUInt64SX:
            case Opcode::RunStringX:
            case Opcode::RunString16X:
            case Opcode::RunString32X:
            case Opcode::RunPointerX:
            case Opcode::RunFloat32X:
            case Opcode::RunFloat32BoxedX:
            case Opcode::RunFloat64X:
            case Opcode::RunFloat64RoundedX:
            case Opcode::RunCallbackX:
            case Opcode::RunAggregateGX:
            case Opcode::RunAggregateFX:
            case Opcode::RunAggregateDX:
            case Opcode::RunAggregateGGX:
            case Opcode::RunAggregateDDX:
            case Opcode::RunAggregateGDX:
            case Opcode::RunAggregateDGX:
            case Opcode::RunAggregateHfaX: {} break;
            case Opcode::RunAggregateMemX: return true;

            case Opcode::Int8ToInt8:
            case Opcode::UInt8ToUInt8:
            case Opcode::Int16ToInt16:
            case Opcode::UInt16ToUInt16:
            case Opcode::Int32ToInt32:
            case Opcode::UInt32ToUInt32:
            case Opcode::Int64ToInt64:
            case Opcode::UInt64ToUInt64:
            case Opcode::Float32ToFloat32:
            case Opcode::Float64ToFloat64:
            case Opcode::Int64ToFloat64:
            case Opcode::Float64ToInt64:
            case Opcode::Int32ToFloat32:
            case Opcode::Float32ToInt32:
            case Opcode::Int64ToFloat32:
            case Opcode::Float32ToInt64:
            case Opcode::Int32ToFloat64:
            case Opcode::Float64ToInt32: {} break;
            case Opcode::StringToInt32: return true;
            case Opcode::Int32ToString: {} break;
            case Opcode::PointerToInt32: return true;
            case Opcode::Int32ToPointer: {} break;

            case Opcode::RunBufferG:
            case Opcode::RunBufferF:
            case Opcode::RunBufferD:
            case Opcode::RunBufferGG:
            case Opcode::RunBufferDD:
            case Opcode::RunBufferGD:
            case Opcode::RunBufferDG:
            case Opcode::RunBufferHfa: {} break;
            case Opcode::RunBufferMem: return true;

            case Opcode::RunBufferGX:
            case Opcode::RunBufferFX:
            case Opcode::RunBufferDX:
            case Opcode::RunBufferGGX:
            case Opcode::RunBufferDDX:
            case Opcode::RunBufferGDX:
            case Opcode::RunBufferDGX:
            case Opcode::RunBufferHfaX: {} break;
            case Opcode::RunBufferMemX: return true;

            case Opcode::PushVoid:
            case Opcode::PushRecord:
            case Opcode::PushUnion:
            case Opcode::PushArray:
            case Opcode::PushPrototype:
            case Opcode::RunRecord:
            case Opcode::RunUnion:
            case Opcode::RunArray:
            case Opcode::RunPrototype:
            case Opcode::RunRecordX:
            case Opcode::RunUnionX:
            case Opcode::RunArrayX:
            case Opcode::RunPrototypeX:
            case Opcode::Yield:
            case Opcode::CallG:
            case Opcode::CallF:
            case Opcode::CallD:
            case Opcode::CallGG:
            case Opcode::CallDD:
            case Opcode::CallGD:
            case Opcode::CallDG:
            case Opcode::CallHfa:
            case Opcode::CallMem:
            case Opcode::CallGX:
            case Opcode::CallFX:
            case Opcode::CallDX:
            case Opcode::CallGGX:
            case Opcode::CallDDX:
            case Opcode::CallGDX:
            case Opcode::CallDGX:
            case Opcode::CallHfaX:
            case Opcode::CallMemX:
            case Opcode::ReturnVoid:
            case Opcode::ReturnBool:
            case Opcode::ReturnInt8:
            case Opcode::ReturnUInt8:
            case Opcode::ReturnInt16:
            case Opcode::ReturnInt16S:
            case Opcode::ReturnUInt16:
            case Opcode::ReturnUInt16S:
            case Opcode::ReturnInt32:
            case Opcode::ReturnInt32S:
            case Opcode::ReturnUInt32:
            case Opcode::ReturnUInt32S:
            case Opcode::ReturnInt64:
            case Opcode::ReturnInt64S:
            case Opcode::ReturnUInt64:
            case Opcode::ReturnUInt64S:
            case Opcode::ReturnString:
            case Opcode::ReturnString16:
            case Opcode::ReturnString32:
            case Opcode::ReturnPointer:
            case Opcode::ReturnRecord:
            case Opcode::ReturnUnion:
            case Opcode::ReturnArray:
            case Opcode::ReturnFloat32:
            case Opcode::ReturnFloat32Boxed:
            case Opcode::ReturnFloat64:
            case Opcode::ReturnFloat64Rounded:
            case Opcode::ReturnCallback:
            case Opcode::ReturnPrototype:
            case Opcode::ReturnAggregateReg:
            case Opcode::ReturnAggregateMem:
            case Opcode::ReturnBufferReg:
            case Opcode::ReturnBufferMem: { K_UNREACHABLE(); } break;
        }
    }

    return false;
}

napi_value PrepareExecution(InstanceData *instance, FunctionInfo *func, unsigned int flags)
{
    K_ASSERT(!func->plan.sync.len);
    K_ASSERT(!func->plan.async.len);
    K_ASSERT(!func->plan.relay.len);

    if (!func->lib && func->convention != CallConvention::Cdecl &&
                      func->convention != CallConvention::Stdcall) {
        ThrowError<Napi::Error>(instance->env, "Only Cdecl and Stdcall callbacks are supported");
        return nullptr;
    }

    Napi::Env env = instance->env;

    bool compat = flags & (int)PrepareFlag::Compat;
    bool raw = flags & (int)PrepareFlag::Raw;
    bool variadic = (flags & (int)PrepareFlag::Variadic);

    napi_value encodes = nullptr;
    napi_value offsets = nullptr;
    napi_value decode = nullptr;
    bool extended = false;
    bool heap = false;

    if (!variadic) {
        func->plan.stk_size = AnalyseFunction(instance, func, &func->plan.sync, &func->decorated_name);

        K_ASSERT(func->plan.sync.len);
        K_ASSERT(func->plan.stk_size);

        // Use optimized instructions (when possible)
        for (OpData &op: func->plan.sync) {
            K_ASSERT(Op2Code(op.o) != Opcode::PushStringFast);
            K_ASSERT(Op2Code(op.o) != Opcode::PushPointerFast);

            if (Op2Code(op.o) == Opcode::PushString && GetTypeDirections(op.b) == 1) {
                op.o = Code2Op(Opcode::PushStringFast);
            }
            if (Op2Code(op.o) == Opcode::PushPointer && GetType(instance, op.b)->ref.conversion == BufferConversion::None) {
                op.o = Code2Op(Opcode::PushPointerFast);
            }
        }

        func->plan.relay = func->plan.sync;

        // Optimize struct conversions
        if (!raw) {
            HashMap<const void *, Size> used;

#define DECODE(A, B, Set) \
                do { \
                    if (Op2Code(op.o) == Opcode::A) { \
                        const TypeInfo *type = GetType(instance, op.b); \
                         \
                        if (type->primitive == PrimitiveKind::Record && type->decode) { \
                            op.o = Code2Op(Opcode::B); \
                            Set; \
                             \
                            NAPI_OK(napi_get_reference_value(env, type->decode, &decode)); \
                        } \
                    } \
                } while (false)

            // Return value
            // There are complex issues that arise with disposable types in output parameters, even if they
            // are inside the type (e.g. a record member, pointer reference, etc). Disable this optimization
            // if any output parameter exists, it's larger than needed but simple.
            if (!func->output_parameters) {
                OpData &op = func->plan.sync[func->plan.sync.len - 1];

                DECODE(RunAggregateG, RunBufferG, { op.p = (uintptr_t)type->scratch_mem.ptr; op.x = (uint8_t)type->size; });
                DECODE(RunAggregateF, RunBufferF, { op.p = (uintptr_t)type->scratch_mem.ptr; op.x = (uint8_t)type->size; });
                DECODE(RunAggregateD, RunBufferD, { op.p = (uintptr_t)type->scratch_mem.ptr; op.x = (uint8_t)type->size; });
                DECODE(RunAggregateGG, RunBufferGG, { op.p = (uintptr_t)type->scratch_mem.ptr; op.x = (uint8_t)type->size; });
                DECODE(RunAggregateDD, RunBufferDD, { op.p = (uintptr_t)type->scratch_mem.ptr; op.x = (uint8_t)type->size; });
                DECODE(RunAggregateGD, RunBufferGD, { op.p = (uintptr_t)type->scratch_mem.ptr; op.x = (uint8_t)type->size; });
                DECODE(RunAggregateDG, RunBufferDG, { op.p = (uintptr_t)type->scratch_mem.ptr; op.x = (uint8_t)type->size; });
                DECODE(RunAggregateHfa, RunBufferHfa, { op.p = (uintptr_t)type->scratch_mem.ptr; op.x = (uint8_t)type->size; });
                DECODE(RunAggregateMem, RunBufferMem, {});
                DECODE(RunAggregateGX, RunBufferGX, { op.p = (uintptr_t)type->scratch_mem.ptr; op.x = (uint8_t)type->size; });
                DECODE(RunAggregateFX, RunBufferFX, { op.p = (uintptr_t)type->scratch_mem.ptr; op.x = (uint8_t)type->size; });
                DECODE(RunAggregateDX, RunBufferDX, { op.p = (uintptr_t)type->scratch_mem.ptr; op.x = (uint8_t)type->size; });
                DECODE(RunAggregateGGX, RunBufferGGX, { op.p = (uintptr_t)type->scratch_mem.ptr; op.x = (uint8_t)type->size; });
                DECODE(RunAggregateDDX, RunBufferDDX, { op.p = (uintptr_t)type->scratch_mem.ptr; op.x = (uint8_t)type->size; });
                DECODE(RunAggregateGDX, RunBufferGDX, { op.p = (uintptr_t)type->scratch_mem.ptr; op.x = (uint8_t)type->size; });
                DECODE(RunAggregateDGX, RunBufferDGX, { op.p = (uintptr_t)type->scratch_mem.ptr; op.x = (uint8_t)type->size; });
                DECODE(RunAggregateHfaX, RunBufferHfaX, { op.p = (uintptr_t)type->scratch_mem.ptr; op.x = (uint8_t)type->size; });
                DECODE(RunAggregateMemX, RunBufferMemX, {});
            }

#undef DECODE

#define ENCODE(A, Replace) \
                do { \
                    if (Op2Code(op.o) == Opcode::A) { \
                        const TypeInfo *type = GetType(instance, op.b); \
                         \
                        if (type->primitive == PrimitiveKind::Record && type->encode) { \
                            Size *ptr = used.InsertOrGet(type, type->size); \
                            if (*ptr > type->scratch_mem.len - type->size) \
                                break; \
                            int16_t offset = (int16_t)*ptr; \
                            uint32_t idx = type->scratch_idx + (uint32_t)offset; \
                             \
                            Replace \
                             \
                            *ptr += type->size; \
                             \
                            if (!encodes) { \
                                encodes = CreateNullArray(env, func->parameters.len); \
                                offsets = CreateNullArray(env, func->parameters.len); \
                            } \
                             \
                            napi_value encode; \
                            NAPI_OK(napi_get_reference_value(env, type->encode, &encode)); \
                            NAPI_OK(napi_set_element(env, encodes, i, encode)); \
                            NAPI_OK(napi_set_element(env, offsets, i, NewNumber(env, offset))); \
                        } \
                    } \
                } while (false)

            // Struct parameters
            for (Size i = 0; i < func->plan.sync.len - 1; i++) {
                OpData &op = func->plan.sync[i];

                ENCODE(PushAggregateReg, {
                    if (op.a > INT16_MAX)
                        continue;

                    if (op.a <= UINT8_MAX && type->size <= 8) {
                        op.o = Code2Op(Opcode::PushBufferReg8);
                        op.x = (uint8_t)op.a;
                        op.p = (uintptr_t)type->scratch_mem.ptr + offset;
                    } else if (op.a <= UINT8_MAX && type->size <= 16) {
                        op.o = Code2Op(Opcode::PushBufferReg16);
                        op.x = (uint8_t)op.a;
                        op.p = (uintptr_t)type->scratch_mem.ptr + offset;
                    } else if (op.a <= UINT8_MAX && type->size <= 32) {
                        op.o = Code2Op(Opcode::PushBufferReg32);
                        op.x = (uint8_t)op.a;
                        op.p = (uintptr_t)type->scratch_mem.ptr + offset;
                    } else {
                        op.o = Code2Op(Opcode::PushBufferReg);
                        op.a1 = (int16_t)op.a;
                        op.a2 = (int16_t)type->size;
                        op.b = idx;
                    }
                });
                ENCODE(PushAggregatePair, {
                    if (op.a1 > UINT8_MAX || op.a2 > UINT8_MAX)
                        continue;

                    op.o = Code2Op(Opcode::PushBufferPair);
                    op.a1l = (uint8_t)op.a1;
                    op.a1h = (uint8_t)op.a2;
                    op.a2 = (int16_t)type->size;
                    op.b = idx;
                });
                ENCODE(PushAggregateSplit, {
                    if (offset != type->size)
                        continue;

                    (void)idx;
                    op.o = Code2Op(Opcode::PushBufferSplit);
                });
                ENCODE(PushAggregateMem, {
                    if (op.a > INT16_MAX)
                        continue;

                    op.o = Code2Op(Opcode::PushBufferMem);
                    op.a1 = (int16_t)op.a;
                    op.a2 = (int16_t)type->size;
                    op.b = idx;
                });
            }

#undef ENCODE
        }

        // Create async plan
        for (OpData &op: func->plan.sync) {
            static_assert((int)Opcode::PushVoid == 0);

            switch (Op2Code(op.o)) {
                case Opcode::PushVoid: {} break;

                case Opcode::PushBool:
                case Opcode::PushInt8:
                case Opcode::PushUInt8:
                case Opcode::PushInt16:
                case Opcode::PushInt16S:
                case Opcode::PushUInt16:
                case Opcode::PushUInt16S:
                case Opcode::PushInt32:
                case Opcode::PushInt32S:
                case Opcode::PushUInt32:
                case Opcode::PushUInt32S:
                case Opcode::PushInt64:
                case Opcode::PushInt64S:
                case Opcode::PushUInt64:
                case Opcode::PushUInt64S:
                case Opcode::PushString:
                case Opcode::PushString16:
                case Opcode::PushString32:
                case Opcode::PushPointer:
                case Opcode::PushRecord:
                case Opcode::PushUnion:
                case Opcode::PushArray:
                case Opcode::PushFloat32:
                case Opcode::PushFloat32Boxed:
                case Opcode::PushFloat64:
                case Opcode::PushFloat64Rounded:
                case Opcode::PushCallback:
                case Opcode::PushPrototype:
                case Opcode::PushAggregateReg:
                case Opcode::PushAggregatePair:
                case Opcode::PushAggregateSplit:
                case Opcode::PushAggregateMem:
                case Opcode::PushStringFast:
                case Opcode::PushPointerFast:
                case Opcode::PushBufferReg:
                case Opcode::PushBufferReg8:
                case Opcode::PushBufferReg16:
                case Opcode::PushBufferReg32:
                case Opcode::PushBufferPair:
                case Opcode::PushBufferSplit:
                case Opcode::PushBufferMem: { func->plan.async.Append(op); } break;

                case Opcode::ConfigRelay: {} break;

                case Opcode::RunVoid:
                case Opcode::RunBool:
                case Opcode::RunInt8:
                case Opcode::RunUInt8:
                case Opcode::RunInt16:
                case Opcode::RunInt16S:
                case Opcode::RunUInt16:
                case Opcode::RunUInt16S:
                case Opcode::RunInt32:
                case Opcode::RunInt32S:
                case Opcode::RunUInt32:
                case Opcode::RunUInt32S:
                case Opcode::RunInt64:
                case Opcode::RunInt64S:
                case Opcode::RunUInt64:
                case Opcode::RunUInt64S:
                case Opcode::RunString:
                case Opcode::RunString16:
                case Opcode::RunString32:
                case Opcode::RunPointer:
                case Opcode::RunCallback: {
                    int delta = (int)Opcode::ReturnVoid - (int)Opcode::RunVoid;
                    Opcode ret = (Opcode)((intptr_t)op.o + delta);

                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallG) });
                    func->plan.async.Append({ .o = Code2Op(ret), .b = op.b });
                } break;
                case Opcode::RunRecord:
                case Opcode::RunUnion:
                case Opcode::RunArray: { K_UNREACHABLE(); } break;
                case Opcode::RunFloat32: {
                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallF) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnFloat32), .b = op.b });
                } break;
                case Opcode::RunFloat32Boxed: {
                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallF) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnFloat32Boxed), .b = op.b });
                } break;
                case Opcode::RunFloat64: {
                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallD) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnFloat64), .b = op.b });
                } break;
                case Opcode::RunFloat64Rounded: {
                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallD) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnFloat64Rounded), .b = op.b });
                } break;
                case Opcode::RunPrototype: { K_UNREACHABLE(); } break;
                case Opcode::RunAggregateG:
                case Opcode::RunAggregateF:
                case Opcode::RunAggregateD:
                case Opcode::RunAggregateGG:
                case Opcode::RunAggregateDD:
                case Opcode::RunAggregateGD:
                case Opcode::RunAggregateDG: {
                    int delta = (int)Opcode::CallG - (int)Opcode::RunAggregateG;
                    Opcode call = (Opcode)((intptr_t)op.o + delta);

                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(call) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnAggregateReg), .b = op.b });
                } break;
                case Opcode::RunAggregateHfa: {
                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallHfa) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnAggregateReg), .b = op.b });
                } break;
                case Opcode::RunAggregateMem: {
                    const TypeInfo *type = GetType(instance, op.b);

                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallMem), .a1l = op.a1l, .b = (uint32_t)type->size });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnAggregateMem), .b = op.b });
                } break;
                case Opcode::RunFloat32Reg: {
                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallG) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnFloat32), .b = op.b });
                } break;
                case Opcode::RunFloat64Reg: {
                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallG) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnFloat64), .b = op.b });
                } break;
                case Opcode::RunVoidX:
                case Opcode::RunBoolX:
                case Opcode::RunInt8X:
                case Opcode::RunUInt8X:
                case Opcode::RunInt16X:
                case Opcode::RunInt16SX:
                case Opcode::RunUInt16X:
                case Opcode::RunUInt16SX:
                case Opcode::RunInt32X:
                case Opcode::RunInt32SX:
                case Opcode::RunUInt32X:
                case Opcode::RunUInt32SX:
                case Opcode::RunInt64X:
                case Opcode::RunInt64SX:
                case Opcode::RunUInt64X:
                case Opcode::RunUInt64SX:
                case Opcode::RunStringX:
                case Opcode::RunString16X:
                case Opcode::RunString32X:
                case Opcode::RunPointerX:
                case Opcode::RunCallbackX: {
                    int delta = (int)Opcode::ReturnVoid - (int)Opcode::RunVoidX;
                    Opcode ret = (Opcode)((intptr_t)op.o + delta);

                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallGX) });
                    func->plan.async.Append({ .o = Code2Op(ret), .b = op.b });
                } break;
                case Opcode::RunRecordX:
                case Opcode::RunUnionX:
                case Opcode::RunArrayX: { K_UNREACHABLE(); } break;
                case Opcode::RunFloat32X: {
                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallFX) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnFloat32), .b = op.b });
                } break;
                case Opcode::RunFloat32BoxedX: {
                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallFX) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnFloat32Boxed), .b = op.b });
                } break;
                case Opcode::RunFloat64X: {
                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallDX) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnFloat64), .b = op.b });
                } break;
                case Opcode::RunFloat64RoundedX: {
                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallDX) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnFloat64Rounded), .b = op.b });
                } break;
                case Opcode::RunPrototypeX: { K_UNREACHABLE(); } break;
                case Opcode::RunAggregateGX:
                case Opcode::RunAggregateFX:
                case Opcode::RunAggregateDX:
                case Opcode::RunAggregateGGX:
                case Opcode::RunAggregateDDX:
                case Opcode::RunAggregateGDX:
                case Opcode::RunAggregateDGX: {
                    int delta = (int)Opcode::CallGX - (int)Opcode::RunAggregateGX;
                    Opcode call = (Opcode)((intptr_t)op.o + delta);

                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(call) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnAggregateReg), .b = op.b });
                } break;
                case Opcode::RunAggregateHfaX: {
                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallHfaX) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnAggregateReg), .b = op.b });
                } break;
                case Opcode::RunAggregateMemX: {
                    const TypeInfo *type = GetType(instance, op.b);

                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallMemX), .a1l = op.a1l, .b = (uint32_t)type->size });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnAggregateMem), .b = op.b });
                } break;

                case Opcode::RunBufferG:
                case Opcode::RunBufferF:
                case Opcode::RunBufferD:
                case Opcode::RunBufferGG:
                case Opcode::RunBufferDD:
                case Opcode::RunBufferGD:
                case Opcode::RunBufferDG: {
                    int delta = (int)Opcode::CallG - (int)Opcode::RunBufferG;
                    Opcode call = (Opcode)((intptr_t)op.o + delta);

                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(call) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnBufferReg), .p = op.p, .x = op.x });
                } break;
                case Opcode::RunBufferHfa: {
                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallHfa) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnBufferReg), .p = op.p, .x = op.x });
                } break;
                case Opcode::RunBufferMem: {
                    const TypeInfo *type = GetType(instance, op.b);

                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallMem), .a1l = op.a1l, .b = (uint32_t)type->size });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnBufferMem), .p = (uintptr_t)type->scratch_mem.ptr, .x = (uint8_t)type->size });
                } break;
                case Opcode::RunBufferGX:
                case Opcode::RunBufferFX:
                case Opcode::RunBufferDX:
                case Opcode::RunBufferGGX:
                case Opcode::RunBufferDDX:
                case Opcode::RunBufferGDX:
                case Opcode::RunBufferDGX: {
                    int delta = (int)Opcode::CallGX - (int)Opcode::RunBufferGX;
                    Opcode call = (Opcode)((intptr_t)op.o + delta);

                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(call) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnBufferReg), .p = op.p, .x = op.x });
                } break;
                case Opcode::RunBufferHfaX: {
                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallHfaX) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnBufferReg), .p = op.p, .x = op.x });
                } break;
                case Opcode::RunBufferMemX: {
                    const TypeInfo *type = GetType(instance, op.b);

                    func->plan.async.Append({ .o = Code2Op(Opcode::Yield) });
                    func->plan.async.Append({ .o = Code2Op(Opcode::CallMemX), .a1l = op.a1l, .b = (uint32_t)type->size });
                    func->plan.async.Append({ .o = Code2Op(Opcode::ReturnBufferMem), .p = (uintptr_t)type->scratch_mem.ptr, .x = (uint8_t)type->size });
                } break;

                case Opcode::Int8ToInt8:
                case Opcode::UInt8ToUInt8:
                case Opcode::Int16ToInt16:
                case Opcode::UInt16ToUInt16:
                case Opcode::Int32ToInt32:
                case Opcode::UInt32ToUInt32:
                case Opcode::Int64ToInt64:
                case Opcode::UInt64ToUInt64:
                case Opcode::Float32ToFloat32:
                case Opcode::Float64ToFloat64:
                case Opcode::StringToInt32:
                case Opcode::Int32ToString:
                case Opcode::PointerToInt32:
                case Opcode::Int32ToPointer:
                case Opcode::Int64ToFloat64:
                case Opcode::Float64ToInt64:
                case Opcode::Int32ToFloat32:
                case Opcode::Float32ToInt32:
                case Opcode::Int64ToFloat32:
                case Opcode::Float32ToInt64:
                case Opcode::Int32ToFloat64:
                case Opcode::Float64ToInt32: { K_UNREACHABLE(); } break;

                case Opcode::Yield: { K_UNREACHABLE(); } break;

                case Opcode::CallG:
                case Opcode::CallF:
                case Opcode::CallD:
                case Opcode::CallGG:
                case Opcode::CallDD:
                case Opcode::CallGD:
                case Opcode::CallDG:
                case Opcode::CallHfa:
                case Opcode::CallMem:
                case Opcode::CallGX:
                case Opcode::CallFX:
                case Opcode::CallDX:
                case Opcode::CallGGX:
                case Opcode::CallDDX:
                case Opcode::CallGDX:
                case Opcode::CallDGX:
                case Opcode::CallHfaX:
                case Opcode::CallMemX: { K_UNREACHABLE(); } break;

                case Opcode::ReturnVoid:
                case Opcode::ReturnBool:
                case Opcode::ReturnInt8:
                case Opcode::ReturnUInt8:
                case Opcode::ReturnInt16:
                case Opcode::ReturnInt16S:
                case Opcode::ReturnUInt16:
                case Opcode::ReturnUInt16S:
                case Opcode::ReturnInt32:
                case Opcode::ReturnInt32S:
                case Opcode::ReturnUInt32:
                case Opcode::ReturnUInt32S:
                case Opcode::ReturnInt64:
                case Opcode::ReturnInt64S:
                case Opcode::ReturnUInt64:
                case Opcode::ReturnUInt64S:
                case Opcode::ReturnString:
                case Opcode::ReturnString16:
                case Opcode::ReturnString32:
                case Opcode::ReturnPointer:
                case Opcode::ReturnCallback:
                case Opcode::ReturnRecord:
                case Opcode::ReturnUnion:
                case Opcode::ReturnArray:
                case Opcode::ReturnFloat32:
                case Opcode::ReturnFloat32Boxed:
                case Opcode::ReturnFloat64:
                case Opcode::ReturnFloat64Rounded:
                case Opcode::ReturnPrototype:
                case Opcode::ReturnAggregateReg:
                case Opcode::ReturnAggregateMem:
                case Opcode::ReturnBufferReg:
                case Opcode::ReturnBufferMem: { K_UNREACHABLE(); } break;
            }
        }

        // Use fused push-return instructions where relevant
        if (func->plan.sync.len >= 2) {
            OpData &a = func->plan.sync[func->plan.sync.len - 2];
            OpData &b = func->plan.sync[func->plan.sync.len - 1];

#define FUSE(A, B, Cond, C) \
                do { \
                    if (Op2Code(a.o) == Opcode::A && Op2Code(b.o) == Opcode::B && (Cond)) { \
                        a.o = Code2Op(Opcode::C); \
                        func->plan.sync.len--; \
                    } \
                } while (false)

            FUSE(PushInt8, RunInt8, true, Int8ToInt8);
            FUSE(PushUInt8, RunUInt8, true, UInt8ToUInt8);
            FUSE(PushInt16, RunInt16, true, Int16ToInt16);
            FUSE(PushUInt16, RunUInt16, true, UInt16ToUInt16);
            FUSE(PushInt32, RunInt32, true, Int32ToInt32);
            FUSE(PushUInt32, RunUInt32, true, UInt32ToUInt32);
            FUSE(PushInt64, RunInt64, true, Int64ToInt64);
            FUSE(PushUInt64, RunUInt64, true, UInt64ToUInt64);
            FUSE(PushFloat32, RunFloat32, true, Float32ToFloat32);
            FUSE(PushFloat64, RunFloat64, true, Float64ToFloat64);
            FUSE(PushInt32, RunString, !IsTypeDisposable(b.b), Int32ToString);
            FUSE(PushStringFast, RunInt32, true, StringToInt32);
            FUSE(PushInt32, RunPointer,!IsTypeDisposable(b.b), Int32ToPointer);
            FUSE(PushPointerFast, RunInt32, true, PointerToInt32);
            FUSE(PushInt64, RunFloat64, true, Int64ToFloat64);
            FUSE(PushFloat64, RunInt64, true, Float64ToInt64);
            FUSE(PushInt32, RunFloat32, true, Int32ToFloat32);
            FUSE(PushFloat32, RunInt32, true, Float32ToInt32);
            FUSE(PushInt64, RunFloat32, true, Int64ToFloat32);
            FUSE(PushFloat32, RunInt64, true, Float32ToInt64);
            FUSE(PushInt32, RunFloat64, true, Int32ToFloat64);
            FUSE(PushFloat64, RunInt32, true, Float64ToInt32);

#undef FUSE
        }

        heap = MayAllocate(func);

        // Fake instruction where we will store the native pointer
        func->plan.sync.Grow(1);
        func->plan.sync.ptr[func->plan.sync.len].o = nullptr;

        // Convert opcodes to function pointers (if needed)
#if defined(MUST_TAIL)
        if (compat || sync_mode == CallMode::Napi) {
            for (OpData &op: func->plan.sync) {
                op.o = (void *)ForwardDispatchCompat[(uintptr_t)op.o];
            }
        } else if (IsExtendedCall(func)) {
            for (OpData &op: func->plan.sync) {
                op.o = (void *)ForwardDispatchExtended[(uintptr_t)op.o];
            }

            extended = true;
        } else {
            for (OpData &op: func->plan.sync) {
                op.o = (void *)ForwardDispatchNormal[(uintptr_t)op.o];
            }
        }
        for (OpData &op: func->plan.async) {
            op.o = (void *)ForwardDispatchCompat[(uintptr_t)op.o];
        }
        for (OpData &op: func->plan.relay) {
            op.o = (void *)RelayDispatch[(uintptr_t)op.o];
        }
#else
        (void)compat;
#endif

        if (func->plan.sync.len < K_LEN(func->small_sync)) {
            MemCpy(func->small_sync, func->plan.sync.ptr, func->plan.sync.len * K_SIZE(OpData));
        } else {
            MemSet(func->small_sync, 0, K_SIZE(func->small_sync));
        }
    }

    napi_value obj = nullptr;

    if (variadic) {
        K_ASSERT(!encodes);
        K_ASSERT(!decode);

        napi_value meta = DescribeFunction(instance, func);
        napi_value specialize = CreateSpecializeWrapper(env, func);

        napi_value args[] = { NewString(env, func->name), meta, specialize, NewNumber(env, instance->config.variadic_cache_entries) };
        obj = instance->wrap_variadic.Call(env.Undefined(), K_LEN(args), args);

        if (!raw) {
            NAPI_OK(napi_add_finalizer(env, obj, (void *)func->Ref(), [](node_api_basic_env, void *data, void *) { ((FunctionInfo *)data)->Unref(); }, nullptr, nullptr));
            NAPI_OK(napi_set_named_property(env, obj, "info", meta));
            NAPI_OK(napi_set_named_property(env, obj, "specialize", specialize));
            NAPI_OK(napi_add_finalizer(env, specialize, (void *)func->Ref(), [](node_api_basic_env, void *data, void *) { ((FunctionInfo *)data)->Unref(); }, nullptr, nullptr));
        }
    } else if (!raw) {
        bool wrap = encodes || decode;

        obj = CreateSyncWrapper(env, func, wrap, extended, heap);

        if (wrap) {
            napi_value undefined;
            NAPI_OK(napi_get_undefined(env, &undefined));

            encodes = encodes ? encodes : undefined;
            offsets = offsets ? offsets : undefined;
            decode = decode ? decode : undefined;

            napi_value args[] = { NewString(env, func->name), obj, NewNumber(env, func->parameters.len), encodes, offsets, decode, NewBool(env, false) };
            obj = instance->wrap_call.Call(undefined, K_LEN(args), args);
        } else {
            SetFunctionArity(env, obj, func->parameters.len);
        }

        napi_value meta = DescribeFunction(instance, func);

        NAPI_OK(napi_add_finalizer(env, obj, (void *)func->Ref(), [](node_api_basic_env, void *data, void *) { ((FunctionInfo *)data)->Unref(); }, nullptr, nullptr));
        NAPI_OK(napi_set_named_property(env, obj, "info", meta));

        if (!func->variadic) {
            napi_value async = CreateAsyncWrapper(env, func, wrap);

            if (wrap) {
                napi_value undefined;
                NAPI_OK(napi_get_undefined(env, &undefined));

                napi_value args[] = { NewString(env, func->name), async, NewNumber(env, func->parameters.len), encodes, offsets, decode, NewBool(env, true) };
                async = instance->wrap_call.Call(undefined, K_LEN(args), args);
            }

            NAPI_OK(napi_set_named_property(env, obj, "async", async));
            NAPI_OK(napi_add_finalizer(env, async, (void *)func->Ref(), [](node_api_basic_env, void *data, void *) { ((FunctionInfo *)data)->Unref(); }, nullptr, nullptr));

            SetFunctionArity(env, async, func->parameters.len + 1);
        }
    } else {
        obj = CreateSyncWrapper(env, func, false, extended, heap);
    }

    return obj;
}

bool IsExtendedCall(const FunctionInfo *func)
{
#if defined(EXTENDED_CALL_THRESHOLD)
    return func->plan.sync.len >= EXTENDED_CALL_THRESHOLD;
#else
    (void)func;
    return false;
#endif
}

void *PatchSyncNative(FunctionInfo *func, void *native)
{
    Size idx = func->plan.sync.len;
    void *prev = func->plan.sync.ptr[idx].o;

    func->plan.sync.ptr[idx].o = native;
    if (func->small_sync[0].o) {
        func->small_sync[idx].o = native;
    }

    return prev;
}

void *PatchAsyncNative(FunctionInfo *func, void *native)
{
    Size idx = func->plan.async.len - 3;
    void *prev = func->plan.async.ptr[idx].ptr;

    func->plan.async.ptr[idx].ptr = native;

    return prev;
}

}
