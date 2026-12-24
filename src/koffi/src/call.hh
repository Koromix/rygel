// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#pragma once

#include "lib/native/base/base.hh"
#include "ffi.hh"
#include "util.hh"

#include <napi.h>

namespace K {

struct BackRegisters;

INLINE_UNITY void CallContext::ResetHeap(TransientAllocator *transient)
{
    this->heap = mem->heap;
    this->transient = transient;

#if defined(K_DEBUG)
    new_stack = stack.end;
    prev_heap = mem->heap.ptr;
#endif
}

INLINE_UNITY void CallContext::EnableFinalization()
{
    finalize = true;
}

template <typename T>
INLINE_UNITY T *CallContext::AllocStack(Size size)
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
INLINE_UNITY T *CallContext::AllocHeap(Size size)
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
