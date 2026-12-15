// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#pragma once

#include "lib/native/base/base.hh"

#include <napi.h>

namespace K {

#if defined(__GNUC__) || defined(__clang__)
    #if  __has_attribute(musttail) && __has_attribute(preserve_none)
        #if defined(__x86_64__)
            #define MUST_TAIL __attribute__((musttail))
            #define PRESERVE_NONE __attribute__((preserve_none))
            #define EXTENDED_CALL_THRESHOLD 1
        #else
            #define MUST_TAIL __attribute__((musttail))
            #define PRESERVE_NONE __attribute__((preserve_none))
            #define EXTENDED_CALL_THRESHOLD 3
        #endif
    #endif

    #define NO_STACK_PROTECTOR __attribute__((no_stack_protector))
#endif

struct InstanceData;
struct FunctionInfo;
struct TypeInfo;
struct ParameterInfo;
struct CallContext;
struct TrampolineInfo;
enum class CallMode;

struct OpData {
    void *o;
    union {
        struct {
            union {
                int32_t a;
                struct {
                    union {
                        int16_t a1;
                        struct {
                            uint8_t a1l;
                            uint8_t a1h;
                        };
                    };
                    int16_t a2;
                };
            };
            union {
                uint32_t b;
                struct {
                    int16_t b1;
                    int16_t b2;
                };
            };
        };
        struct {
#if K_SIZE_MAX == INT64_MAX
            uint64_t p : 56;
            uint64_t x : 8;
#else
            uintptr_t p;
            uint8_t x;
#endif
        };
        void *ptr;
    };
};
static_assert(K_SIZE(OpData) == K_SIZE(void *) + 8);

enum class Opcode {
    #define INSTRUCTION(Inst) Inst,
    #include "instructions.inc"
};
static const char *const OpcodeNames[] = {
    #define INSTRUCTION(Inst) K_STRINGIFY(Inst),
    #include "instructions.inc"
};

void *Code2Op(Opcode code);
uint32_t PackType(InstanceData *instance, const ParameterInfo &param);
uint32_t PackType(InstanceData *instance, const TypeInfo *type, int directions = 0);

void InitInterp(InstanceData *instance);

enum class PrepareFlag {
    Compat = 1 << 0,
    Raw = 1 << 1,
    Variadic = 1 << 2
};

napi_value PrepareExecution(InstanceData *instance, FunctionInfo *func, unsigned int flags);

bool IsExtendedCall(const FunctionInfo *func);

void *PatchSyncNative(FunctionInfo *func, void *native);
void *PatchAsyncNative(FunctionInfo *func, void *native);

#if defined(MUST_TAIL)

typedef napi_value ForwardFuncNormal(CallContext *call, uint8_t *base, uintptr_t *argp, const OpData *op);
typedef napi_value ForwardFuncCompat(CallContext *call, uint8_t *base, uintptr_t *argp, const OpData *op);
typedef int RelayFunc(CallContext *call, uint8_t *base, napi_value *argp, const OpData *op);

static K_FORCE_INLINE napi_value RunForwardNormal(CallContext *call, uint8_t *base, uintptr_t *argp, const OpData *op)
{
    return ((ForwardFuncNormal *)op->o)(call, base, argp, op);
}
static K_FORCE_INLINE napi_value RunForwardCompat(CallContext *call, uint8_t *base, uintptr_t *argp, const OpData *op)
{
    return ((ForwardFuncCompat *)op->o)(call, base, argp, op);
}

static K_FORCE_INLINE int RunRelay(CallContext *call, uint8_t *base, napi_value *argp, const OpData *op)
{
    return ((RelayFunc *)op->o)(call, base, argp, op);
}

#if defined(EXTENDED_CALL_THRESHOLD)

PRESERVE_NONE typedef napi_value ForwardFuncExtended(CallContext *call, uint8_t *base, uintptr_t *argp, const OpData *op);

static K_FORCE_INLINE napi_value RunForwardExtended(CallContext *call, uint8_t *base, uintptr_t *argp, const OpData *op)
{
    return ((ForwardFuncExtended *)op->o)(call, base, argp, op);
}

#endif

#else

napi_value RunForwardNormal(CallContext *call, uint8_t *base, uintptr_t *argp, const OpData *op);
napi_value RunForwardCompat(CallContext *call, uint8_t *base, uintptr_t *argp, const OpData *op);

int RunRelay(CallContext *call, uint8_t *base, napi_value *argp, const OpData *op);

#endif

}
