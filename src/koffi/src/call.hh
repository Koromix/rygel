// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#pragma once

#include "lib/native/base/base.hh"
#include "ffi.hh"
#include "util.hh"

#include <napi.h>

namespace K {

struct BackRegisters;

// I'm not sure why the alignas(8), because alignof(CallContext) is 8 without it.
// But on Windows i386, without it, the alignment may not be correct (compiler bug?).
struct alignas(8) CallContext {
    struct OutArgument {
        enum class Kind {
            Array,
            String,
            String16,
            String32,
            Object,
            Convert,
            Dispose
        };

        Kind kind;

        napi_ref ref;
        void *ptr;
        Size len;
        const TypeInfo *type;
    };

    Napi::Env env = nullptr;
    InstanceData *instance = nullptr;

    MemoryRange<uint8_t> stack = {};
    MemoryRange<uint8_t> heap;
    TransientAllocator *transient;
#if defined(K_DEBUG)
    uint8_t *new_stack;
    uint8_t *prev_heap;
#endif

    uint8_t *saved_sp;

    uint8_t *async_base;
    const OpData *async_ip;

#if defined(K_DEBUG)
    Size out_count = 0;
    OutArgument *out_args = nullptr;
#else
    Size out_count;
    OutArgument *out_args;
#endif

    CallContext() = default;
    CallContext(napi_env env, InstanceData *instance, TransientAllocator *transient)
        : env(env), instance(instance), heap({}), transient(transient) {}
#if defined(K_DEBUG)
    CallContext(napi_env env, InstanceData *instance, MemoryRange<uint8_t> stack)
        : env(env), instance(instance), stack(stack), heap({}), transient(nullptr) {}
    CallContext(napi_env env, InstanceData *instance, TransientAllocator *transient, InstanceMemory *mem)
        : env(env), instance(instance), stack(mem->stack), heap(mem->heap), transient(transient),
          new_stack(mem->stack.end), prev_heap(mem->heap.ptr) {}
    ~CallContext();
#else
    CallContext(napi_env env, InstanceData *instance, MemoryRange<uint8_t> stack)
        : env(env), instance(instance), stack(stack) {}
    CallContext(napi_env env, InstanceData *instance, TransientAllocator *transient, InstanceMemory *mem)
        : env(env), instance(instance), stack(mem->stack), heap(mem->heap), transient(transient) {}
#endif

    INLINE_UNITY napi_value RunNormal(const FunctionInfo *func, uintptr_t *argp, const OpData *first);
    INLINE_UNITY napi_value RunExtended(const FunctionInfo *func, uintptr_t *argp, const OpData *first);
    INLINE_UNITY napi_value RunCompat(const FunctionInfo *func, uintptr_t *argp, const OpData *first);

    bool PrepareAsync(const FunctionInfo *func, napi_value *args);
    void ExecuteAsync();
    napi_value EndAsync();

    OutArgument *AllocateOutputArgument();
    void RegisterDispose(const TypeInfo *type, void *ptr);
    INLINE_UNITY void PopOutputArguments();

    INLINE_UNITY void Relay(Size idx, uint8_t *base);
    void RelayAsync(Size idx, uint8_t *base);

    INLINE_UNITY napi_value CallCallback(napi_value *argp, Size count);

    INLINE_UNITY bool PushString(napi_value value, int directions, const char **out_str);
    INLINE_UNITY bool PushString16(napi_value value, int directions, const char16_t **out_str16);
    INLINE_UNITY bool PushString32(napi_value value, int directions, const char32_t **out_str32);
    INLINE_UNITY Size PushStringValue(napi_value value, const char **out_str);
    INLINE_UNITY Size PushString16Value(napi_value value, const char16_t **out_str16);
    INLINE_UNITY Size PushString32Value(napi_value value, const char32_t **out_str32);

    bool PushAggregate(napi_value value, const TypeInfo *type, uint8_t *origin);
    bool PushMembers(napi_value obj, Span<const RecordMember> members, uint8_t *origin);

    bool PushNormalArray(napi_value array, const TypeInfo *type, Size size, uint8_t *origin);
    INLINE_UNITY void PushBuffer(Span<const uint8_t> buffer, const TypeInfo *type, uint8_t *origin);
    bool PushStringArray(napi_value value, const TypeInfo *type, uint8_t *origin);

    INLINE_UNITY bool PushPointer(napi_value value, const TypeInfo *type, int directions, void **out_ptr);
    bool PushPointerFallback(napi_value value, napi_valuetype kind, const TypeInfo *type, int directions, void **out_ptr);
    INLINE_UNITY bool PushCallback(napi_value value, const TypeInfo *type, void **out_ptr);
    Size PushIndirectString(napi_value array, const TypeInfo *ref, void **out_ptr);

    void *ReserveTrampoline(const FunctionInfo *proto, Napi::Function func);

    template <typename T>
    T *AllocStack(Size size);
    template <typename T = uint8_t>
    T *AllocHeap(Size size);

    TransientAllocator *GetTransient();

    bool CheckDynamicLength(napi_value obj, Size element, const char *countedby, napi_value value);

#if defined(K_DEBUG)
    void FillMemory(void *ptr, Size len);

    void DebugCall(const FunctionInfo *func);
    void DebugForward();
#else
    K_FORCE_INLINE void FillMemory(void *, Size) {}

    K_FORCE_INLINE void DebugCall(const FunctionInfo *) {}
    K_FORCE_INLINE void DebugForward() {}
#endif
};

template <typename T>
inline T *CallContext::AllocStack(Size size)
{
    K_ASSERT(AlignDown(stack.end, 16) == stack.end);

    uint8_t *ptr = stack.end - size;
    FillMemory(ptr, stack.end - ptr);

#if defined(K_DEBUG)
    new_stack = ptr;
#endif

    return (T *)ptr;
}

template <typename T>
inline T *CallContext::AllocHeap(Size size)
{
    K_ASSERT(AlignUp(heap.ptr, 16) == heap.ptr);

    uint8_t *ptr = heap.ptr;
    uint8_t *end = AlignUp(ptr + size, 16);

    if (end <= heap.end) [[likely]] {
        FillMemory(ptr, size);

        heap.ptr = end;

        return ptr;
    } else {
        TransientAllocator *transient = GetTransient();

        ptr = (uint8_t *)transient->heap->Allocate(size);
        K_ASSERT(ptr == AlignUp(ptr, 16));

        FillMemory(ptr, size);

        return ptr;
    }
}

class AsyncCall {
    CallContext call = {};
    bool resident = false;

    TransientAllocator transient;
    InstanceMemory mem;

    napi_async_work work = nullptr;
    napi_ref callback = nullptr;
    const FunctionInfo *func = nullptr;

    int last_errno = 0;
#if defined(_WIN32)
    void *last_error = nullptr;
#endif

public:
    AsyncCall() = default;
    ~AsyncCall() { K_ASSERT(!IsReady()); }

    void Init(InstanceData *instance, bool resident);
    void Release();

    bool IsReady() const { return call.instance; }
    bool IsResident() const { return resident; }

    void Queue(const FunctionInfo *func, napi_value *args, napi_value callback);

private:
    void Execute();
    void Complete();
    void Fail(napi_value err, napi_value func);

    void Rearm();

    static void HandleExecute(napi_env env, void *udata);
    static void HandleComplete(napi_env env, napi_status status, void *udata);
};

CallMode DetectCallMode(Napi::Env env);

napi_value DescribeFunction(InstanceData *instance, const FunctionInfo *func);

napi_value CreateSyncWrapper(Napi::Env env, const FunctionInfo *func, bool wrap, bool extended);
napi_value CreateSpecializeWrapper(Napi::Env env, const FunctionInfo *func);
napi_value CreateAsyncWrapper(Napi::Env env, const FunctionInfo *func, bool wrap);

// This function can mutate the array of arguments
napi_value CallPointer(Napi::Env env, const FunctionInfo *proto, Span<napi_value> args, void *native);

bool InitAsyncBroker(InstanceData *instance);

void *GetTrampolinePointer(Size idx);
Size GetTrampolineIndex(void *ptr);

bool Encode(InstanceData *instance, uint8_t *ptr, napi_value value, const TypeInfo *type);

}
