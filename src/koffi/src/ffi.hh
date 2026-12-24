// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#pragma once

#include "lib/native/base/base.hh"
#include "config.hh"
#include "call.hh"
#include "interp.hh"

#include <napi.h>

namespace K {

enum class PrimitiveKind {
    #define PRIMITIVE(Name) Name,
    #include "primitives.inc"
};
static const char *const PrimitiveKindNames[] = {
    #define PRIMITIVE(Name) K_STRINGIFY(Name),
    #include "primitives.inc"
};

struct InstanceData;
struct TypeInfo;
struct RecordMember;
struct FunctionInfo;
struct CallContext;
class AsyncCall;
class BufferArena;

typedef void DisposeFunc (InstanceData *instance, const TypeInfo *type, const void *ptr);

enum class BufferConversion: int8_t {
    None,
    Swap16,
    Swap32,
    Swap64,
    BoxFloats,
    FloatToDouble
};

enum class ArrayHint: int16_t {
    Array,
    Int8Array,
    Uint8Array,
    Int16Array,
    Uint16Array,
    Int32Array,
    Uint32Array,
    BigInt64Array,
    BigUint64Array,
    Float32Array,
    Float64Array,
    Buffer,
    String8,
    String16,
    String32,
};
static_assert((int)ArrayHint::Array == 0);

struct RecordMember {
    const char *name;
    const TypeInfo *type;
    int32_t offset;
    Size countedby;

    napi_ref key = nullptr;

#if defined(K_DEBUG)
    ~RecordMember() { K_ASSERT(!key); }
#endif
};

struct TypeInfo {
    K_DELETE_COPY(TypeInfo)

    InstanceData *instance = nullptr;
    const char *name = nullptr;

    alignas(8) PrimitiveKind primitive = PrimitiveKind::Void;
    int32_t size = 0;
    int16_t align = 0;
    ArrayHint hint = ArrayHint::Array;

    DisposeFunc *dispose = nullptr;
    napi_ref dispose_ref = nullptr;

    HeapArray<RecordMember> members; // Record or Union
    struct {
        const TypeInfo *type = nullptr; // Pointer or array
        int32_t stride; // Array only
        BufferConversion conversion; // Array or pointer
    } ref;
    const FunctionInfo *proto = nullptr; // Callback only
    const char *countedby = nullptr; // Pointer or array

    // Fast type encoding/decoding (only small records at the moment)
    mutable napi_ref decode = nullptr;
    mutable napi_ref encode = nullptr;
    mutable Span<uint8_t> scratch_mem = {};
    mutable uint32_t scratch_idx = 0;

    mutable napi_ref construct = nullptr; // Union only
    mutable napi_ref defn = nullptr;

    mutable uint32_t type_idx = 0;
    mutable const TypeInfo *reshaped = nullptr;

    TypeInfo() = default;
    ~TypeInfo();

    TypeInfo(TypeInfo &&other) = default;
    TypeInfo &operator=(TypeInfo &&other) = default;

    static void *operator new(size_t, void *p) { return p; }
    static void *operator new(size_t size, Size extra) { return ::operator new(size + (size_t)extra); }
    static void operator delete(void *p) noexcept { ::operator delete(p); }

    K_HASHTABLE_HANDLER(TypeInfo, name);
};

struct LibraryHolder {
    K_DELETE_COPY(LibraryHolder)

    void *module = nullptr; // HMODULE on Windows
    mutable int refcount = 1;

    LibraryHolder(void *module) : module(module) {}
    ~LibraryHolder() { Unload(); }

    void Unload();

    const LibraryHolder *Ref() const
    {
        refcount++;
        return this;
    }

    void Unref() const
    {
        if (--refcount)
            return;
        delete this;
    }
};

class LibraryHandle: public Napi::ObjectWrap<LibraryHandle> {
    LibraryHolder *lib = nullptr;

public:
    static Napi::Function InitClass(InstanceData *instance);

    LibraryHandle(const Napi::CallbackInfo &info);

    void Finalize(Napi::BasicEnv env) override;

private:
    Napi::Value Func(const Napi::CallbackInfo &info);
    Napi::Value Symbol(const Napi::CallbackInfo &info);
    Napi::Value Unload(const Napi::CallbackInfo &info);
};

enum class CallConvention {
    Cdecl,
    Stdcall,
    Fastcall,
    Thiscall
};
static const char *const CallConventionNames[] = {
    "Cdecl",
    "Stdcall",
    "Fastcall",
    "Thiscall"
};

struct ParameterInfo {
    const TypeInfo *type;
    int directions;
    bool variadic;
};

// Also used for callbacks, even though many members are not used in this case
struct FunctionInfo {
    mutable int refcount = 1;

    const LibraryHolder *lib = nullptr;
    napi_env env;
    InstanceData *instance;

    // Reduce dependent pointer chasing during call preparation with instance->sync_memory pointer copy
    InstanceMemory *sync_memory = nullptr;

    const char *name;
    const char *decorated_name; // Only set for some platforms/calling conventions
#if defined(_WIN32)
    int ordinal_name = -1;
#endif

    void *native = nullptr;
    CallConvention convention;

    const TypeInfo *ret;
    HeapArray<ParameterInfo> parameters;
    int8_t required_parameters;
    int8_t output_parameters;
    bool variadic;

    struct {
        Size stk_size = 0;

        HeapArray<OpData> sync;
        HeapArray<OpData> relay;
        HeapArray<OpData> async;
    } plan;

    // One instruction per argument, the call, and its target literal
    alignas(64) OpData small_sync[MaxDirectCallSize + 2];

    ~FunctionInfo();

    const FunctionInfo *Ref() const
    {
        refcount++;
        return this;
    }

    void Unref() const
    {
        if (--refcount)
            return;
        delete this;
    }
};

class BufferArena {
    K_DELETE_COPY(BufferArena);

    struct Bucket {
        napi_ref ab;
        uint8_t *ptr;
        Size used;
    };

    static const Size BucketSize = Mebibytes(1);

    napi_env env;
    HeapArray<Bucket> buckets;

public:
    BufferArena(napi_env env) : env(env) {}
    ~BufferArena() { Clear(); }

    void Clear();

    uint32_t Allocate(Size len, napi_value *out_u8);

    uint8_t *Access(uint32_t idx)
    {
        Size high = idx / BucketSize;
        Size low = idx % BucketSize;

        return buckets[high].ptr + low;
    }
    const uint8_t *Access(uint32_t idx) const
    {
        Size high = idx / BucketSize;
        Size low = idx % BucketSize;

        return buckets[high].ptr + low;
    }
};

struct InstanceData {
    napi_env env;

    BucketList<TypeInfo> types;
    HashMap<const char *, const TypeInfo *> types_map;
    BucketList<FunctionInfo> callbacks;
    Size base_types_count;

    const TypeInfo *void_type;
    const TypeInfo *char_type;
    const TypeInfo *char16_type;
    const TypeInfo *char32_type;
    const TypeInfo *str_type;
    const TypeInfo *str16_type;
    const TypeInfo *str32_type;

    const TypeInfo *float32boxed_type;
    const TypeInfo *float64rounded_type;

    Napi::ObjectReference object_constructor;
    Napi::FunctionReference construct_lib;
    Napi::FunctionReference construct_type;
    Napi::FunctionReference construct_poll;
    Napi::Reference<Napi::Symbol> active_symbol;

    Napi::FunctionReference wrap_call;
    Napi::FunctionReference wrap_variadic;

    InstanceMemory sync_memory;
    CallContext sync_call;
    TransientAllocator sync_transient { this };
    bool pending_reclaim = false;

    BufferArena scratch;

    ObjectPool<AsyncCall> *async_calls = nullptr;
    int async_temporaries = 0;

    std::thread::id main_thread_id;
    napi_threadsafe_function broker = nullptr;

#if defined(_WIN32)
    MemoryRange<void> real_stack;
#endif

    BucketList<HeapChain> encode_allocators;
    HashMap<void *, HeapChain *> encode_map;

    BlockAllocator str_alloc;

    struct {
        Size sync_stack_size = DefaultSyncStackSize;
        Size sync_heap_size = DefaultSyncHeapSize;
        Size async_stack_size = DefaultAsyncStackSize;
        Size async_heap_size = DefaultAsyncHeapSize;
        int resident_async_pools = DefaultResidentAsyncPools;
        int max_temporaries = DefaultMaxAsyncCalls - DefaultResidentAsyncPools;
        Size max_type_size = DefaultMaxTypeSize;
        int variadic_cache_entries = DefaultVariadicCacheEntries;
    } config;

    struct {
        int64_t disposed = 0;
    } stats;

    InstanceData(napi_env env) : env(env), sync_call(env, this), scratch(env) {}
};
static_assert(MaxResidentAsyncPools >= DefaultResidentAsyncPools);
static_assert(DefaultMaxAsyncCalls >= DefaultResidentAsyncPools);
static_assert(MaxAsyncCalls >= DefaultMaxAsyncCalls);

struct ValueCast {
    napi_env env;
    napi_ref ref;
    const TypeInfo *type;

    ~ValueCast();
};

struct TrampolineInfo {
    int state;

    napi_env env;
    InstanceData *instance;
    MemoryRange<uint8_t> stack;

    const FunctionInfo *proto;
    napi_ref func;
};

struct SharedData {
    std::mutex mutex;

    TrampolineInfo trampolines[MaxTrampolines];
    LocalArray<int16_t, MaxTrampolines> available;

    SharedData()
    {
        available.len = MaxTrampolines;

        for (int16_t i = 0; i < MaxTrampolines; i++) {
            available[i] = i;
        }
    }
};
static_assert(MaxTrampolines <= INT16_MAX);

extern const napi_type_tag LibraryHandleMarker;
extern const napi_type_tag TypeObjectMarker;
extern const napi_type_tag DirectionMarker;
extern const napi_type_tag UnionValueMarker;
extern const napi_type_tag CastMarker;

extern SharedData shared;
extern CallMode sync_mode;

// Some Node-API functions are loaded dynamically to work around bugs or because they are recent
extern napi_status (NAPI_CDECL *node_api_post_finalizer)(node_api_basic_env env, napi_finalize finalize_cb, void* finalize_data, void* finalize_hint);
extern napi_status (NAPI_CDECL *node_api_delete_reference)(node_api_basic_env env, napi_ref ref);
extern napi_status (NAPI_CDECL *node_api_get_buffer_info)(napi_env env, napi_value value, void **data, size_t *length);
extern napi_status (NAPI_CDECL *node_api_create_property_key_utf8)(napi_env env, const char* str, size_t length, napi_value* result);
extern napi_status (NAPI_CDECL *node_api_create_object_with_properties)(napi_env env, napi_value prototype_or_null, const napi_value *property_names,
                                                                        const napi_value *property_values, size_t property_count, napi_value *result);

AsyncCall *AllocateAsyncCall(InstanceData *instance);
void ReleaseAsyncCall(InstanceData *instance, AsyncCall *async);

void ReleaseInstance(InstanceData *instance, bool reusable);

}
