// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#pragma once

#include "lib/native/base/base.hh"
#include "config.hh"

#include <napi.h>

namespace K {

struct InstanceData;
struct InstanceMemory;
struct FunctionInfo;
struct TypeInfo;
struct RecordMember;
struct ParameterInfo;
struct TransientAllocator;
struct OpData;

template <typename T>
struct MemoryRange {
    // Ugly but CallContext::heap must always allocate at least this one
    T *ptr = nullptr; 
    T *end;
};

struct InstanceMemory {
    MemoryRange<uint8_t> stack = {};
    MemoryRange<uint8_t> heap = {};

    Span<uint8_t> mappings[2] = {};

    ~InstanceMemory() { Release(); }

    void Allocate(Size stack_size, Size heap_size);
    void Release();

    bool IsAllocated() const { return stack.ptr; }
};

struct TransientAllocator {
    InstanceData *instance = nullptr;

    NoDestroy<HeapChain> heap;
    LocalArray<int16_t, 64> trampolines;

    TransientAllocator() = default;
    TransientAllocator(InstanceData *instance) : instance(instance) {}

#if defined(K_DEBUG)
    ~TransientAllocator()
    {
        K_ASSERT(!heap->IsUsed());
        K_ASSERT(!trampolines.len);
    }
#endif

    void Reclaim();
};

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

    InstanceMemory *mem = nullptr;
    MemoryRange<uint8_t> stack = {};
    MemoryRange<uint8_t> heap = {};
    uint8_t *heap0 = nullptr;
    TransientAllocator *transient = nullptr;

#if defined(K_DEBUG)
    uint8_t *new_stack;
    uint8_t *prev_heap;
#endif

    uint8_t *saved_sp;

    uint8_t *async_base;
    const OpData *async_ip;

    int finalize = 0;

    // We need a slot for return dispose
    LocalArray<OutArgument, MaxParameters + 1> *out_args = nullptr;

    napi_handle_scope cb_scope = nullptr;
    int cb_counter = 0;

    CallContext() = default;
    CallContext(napi_env env, InstanceData *instance) : env(env), instance(instance) {}
    CallContext(napi_env env, InstanceData *instance, TransientAllocator *transient)
        : env(env), instance(instance), transient(transient) {}
#if defined(K_DEBUG)
    CallContext(napi_env env, InstanceData *instance, InstanceMemory *mem, TransientAllocator *transient)
        : env(env), instance(instance), mem(mem), stack(mem->stack), heap(mem->heap), heap0(mem->heap.ptr), transient(transient),
          new_stack(mem->stack.end), prev_heap(mem->heap.ptr) {}
    ~CallContext();
#else
    CallContext(napi_env env, InstanceData *instance, InstanceMemory *mem, TransientAllocator *transient)
        : env(env), instance(instance), mem(mem), stack(mem->stack), heap(mem->heap), heap0(mem->heap.ptr), transient(transient) {}
#endif

    void InitMemory(InstanceMemory *mem);
    void ResetHeap(TransientAllocator *transient);
    void EnableFinalization();

    INLINE_UNITY napi_value RunNormal(const FunctionInfo *func, uintptr_t *argp, const OpData *first);
    INLINE_UNITY napi_value RunExtended(const FunctionInfo *func, uintptr_t *argp, const OpData *first);
    INLINE_UNITY napi_value RunCompat(const FunctionInfo *func, uintptr_t *argp, const OpData *first);

    bool PrepareAsync(const FunctionInfo *func, napi_value *args);
    void ExecuteAsync();
    napi_value EndAsync();

    OutArgument *AllocateOutputArgument();
    void RegisterDispose(const TypeInfo *type, void *ptr);
    INLINE_UNITY void Finalize();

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
    void *AllocSlow(Size size);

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

K_FORCE_INLINE void CallContext::ResetHeap(TransientAllocator *transient)
{
    this->heap.ptr = heap0;
    this->transient = transient;

#if defined(K_DEBUG)
    new_stack = stack.end;
    prev_heap = heap0;
#endif
}

K_FORCE_INLINE void CallContext::EnableFinalization()
{
    finalize++;
}

template <typename T>
K_FORCE_INLINE T *CallContext::AllocStack(Size size)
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
K_FORCE_INLINE T *CallContext::AllocHeap(Size size)
{
    K_ASSERT(AlignUp(heap.ptr, 16) == heap.ptr);

    uint8_t *ptr = heap.ptr;
    uint8_t *end = AlignUp(ptr + size, 16);

    if (end <= heap.end) [[likely]] {
        FillMemory(ptr, size);

        heap.ptr = end;

        return ptr;
    } else {
        ptr = (T *)AllocSlow(size);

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

enum class CallMode {
    Napi,
    Sequential,
    Node22,
    Node26
};
static const char *const CallModeNames[] = {
    "Napi",
    "Sequential",
    "Node22",
    "Node26",
};

CallMode DetectCallMode(Napi::Env env);

napi_value DescribeFunction(InstanceData *instance, const FunctionInfo *func);

napi_value CreateSyncWrapper(Napi::Env env, const FunctionInfo *func, bool wrap, bool extended, bool heap);
napi_value CreateSpecializeWrapper(Napi::Env env, const FunctionInfo *func);
napi_value CreateAsyncWrapper(Napi::Env env, const FunctionInfo *func, bool wrap);

// This function can mutate the array of arguments
napi_value CallPointer(Napi::Env env, const FunctionInfo *proto, Span<napi_value> args, void *native);

bool InitAsyncBroker(InstanceData *instance);

void *GetTrampolinePointer(Size idx);
Size GetTrampolineIndex(void *ptr);

bool Encode(InstanceData *instance, uint8_t *ptr, napi_value value, const TypeInfo *type);

}
