// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#pragma once

#include "lib/native/base/base.hh"
#include "ffi.hh"

#include <napi.h>

namespace K {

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

    void Clear()
    {
        for (const Bucket &bucket: buckets) {
            NAPI_OK(node_api_delete_reference(env, bucket.ab));
        }
        buckets.Clear();
    }

    uint32_t Allocate(Size len, napi_value *out_u8)
    {
        len = AlignLen(len, 16);
        K_ASSERT(len <= BucketSize);

        Bucket *bucket = buckets.len ? &buckets[buckets.len - 1] : nullptr;
        napi_value ab = nullptr;

        if (bucket && len <= BucketSize - bucket->used) {
            NAPI_OK(napi_get_reference_value(env, bucket->ab, &ab));
        } else {
            bucket = buckets.AppendDefault();

            NAPI_OK(napi_create_arraybuffer(env, BucketSize, (void **)&bucket->ptr, &ab));
            NAPI_OK(napi_create_reference(env, ab, 1, &bucket->ab));
        }

        uint32_t idx = ((uint32_t)(buckets.len - 1) * BucketSize) | (uint32_t)bucket->used;

        napi_value u8;
        NAPI_OK(napi_create_typedarray(env, napi_uint8_array, (size_t)len, ab, (size_t)bucket->used, &u8));

        bucket->used += len;

        *out_u8 = u8;
        return idx;
    }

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

class UnionValue: public Napi::ObjectWrap<UnionValue> {
    InstanceData *instance;
    const TypeInfo *type;

    Size active_idx = -1;

    HeapArray<uint8_t> raw;

public:
    static Napi::Function InitClass(InstanceData *instance, const TypeInfo *type);

    UnionValue(const Napi::CallbackInfo &info);

    void Finalize(Napi::BasicEnv env) override;

    const TypeInfo *GetType() { return type; }
    const RecordMember *GetMember() const { return (active_idx >= 0) ? &type->members[active_idx] : nullptr; }

    void SetRaw(const uint8_t *ptr);
    const uint8_t *GetRaw() const { return raw.ptr; }

private:
    Napi::Value Getter(const Napi::CallbackInfo &info);
    void Setter(const Napi::CallbackInfo &info, const Napi::Value &value);
};

template <typename T, typename... Args>
void ThrowError(Napi::Env env, const char *msg, Args... args)
{
    char buf[1024];
    Fmt(buf, msg, args...);

    auto err = T::New(env, buf);
    err.ThrowAsJavaScriptException();
}

static K_FORCE_INLINE napi_valuetype GetKindOf(napi_env env, napi_value value)
{
    napi_valuetype kind = napi_undefined;
    NAPI_OK(napi_typeof(env, value, &kind));

    return kind;
}

void SetValueTag(napi_env env, napi_value value, const void *marker);
bool CheckValueTag(napi_env env, napi_value value, const void *marker);

static K_FORCE_INLINE bool IsNullOrUndefined(napi_valuetype kind)
{
    return kind == napi_null || kind == napi_undefined;
}

static K_FORCE_INLINE bool IsNullOrUndefined(napi_env env, napi_value value)
{
    napi_valuetype kind = GetKindOf(env, value);
    return IsNullOrUndefined(kind);
}

static K_FORCE_INLINE bool IsArray(napi_env env, napi_value value)
{
    bool array = false;
    napi_is_array(env, value, &array);

    return array;
}

static K_FORCE_INLINE bool IsObject(napi_env env, napi_value value)
{
    if (GetKindOf(env, value) != napi_object)
        return false;
    if (IsArray(env, value))
        return false;

    return true;
}

static K_FORCE_INLINE bool IsTypedArray(napi_env env, napi_value value)
{
    bool typedarray = false;
    napi_is_typedarray(env, value, &typedarray);
    return typedarray;
}

static K_FORCE_INLINE bool IsArrayBuffer(napi_env env, napi_value value)
{
    bool arraybuffer = false;
    napi_is_arraybuffer(env, value, &arraybuffer);
    return arraybuffer;
}

static K_FORCE_INLINE bool IsBuffer(napi_env env, napi_value value)
{
    bool buffer = false;
    napi_is_buffer(env, value, &buffer);
    return buffer;
}

static K_FORCE_INLINE napi_value GetReferenceValue(napi_env env, napi_ref ref)
{
    napi_value value;
    NAPI_OK(napi_get_reference_value(env, ref, &value));

    return value;
}

static K_FORCE_INLINE uint32_t GetArrayLength(napi_env env, napi_value array)
{
    uint32_t length = 0;
    NAPI_OK(napi_get_array_length(env, array, &length));

    return length;
}

#define TRY_NUMBER(CType, NumberFunc, NumberType, BigIntFunc, BigIntType) \
    static K_FORCE_INLINE bool TryNumber(napi_env env, napi_value value, CType *out_value) \
    { \
        { \
            NumberType v; \
             \
            if (NumberFunc(env, value, &v) == napi_ok) [[likely]] { \
                *out_value = (CType)v; \
                return true; \
            } \
        } \
         \
        { \
            BigIntType v; \
            bool lossless; \
             \
            if (BigIntFunc(env, value, &v, &lossless) == napi_ok) { \
                *out_value = (CType)v; \
                return true; \
            } \
        } \
         \
        return false; \
    }

TRY_NUMBER(int8_t, napi_get_value_int32, int32_t, napi_get_value_bigint_int64, int64_t)
TRY_NUMBER(uint8_t, napi_get_value_int32, int32_t, napi_get_value_bigint_int64, int64_t)
TRY_NUMBER(int16_t, napi_get_value_int32, int32_t, napi_get_value_bigint_int64, int64_t)
TRY_NUMBER(uint16_t, napi_get_value_int32, int32_t, napi_get_value_bigint_int64, int64_t)
TRY_NUMBER(int32_t, napi_get_value_int32, int32_t, napi_get_value_bigint_int64, int64_t)
TRY_NUMBER(uint32_t, napi_get_value_uint32, uint32_t, napi_get_value_bigint_int64, int64_t)
TRY_NUMBER(int64_t, napi_get_value_int64, int64_t, napi_get_value_bigint_int64, int64_t)
TRY_NUMBER(uint64_t, napi_get_value_int64, int64_t, napi_get_value_bigint_uint64, uint64_t)
TRY_NUMBER(float, napi_get_value_double, double, napi_get_value_bigint_int64, int64_t)
TRY_NUMBER(double, napi_get_value_double, double, napi_get_value_bigint_int64, int64_t)

#undef TRY_NUMBER

static K_FORCE_INLINE bool TryPointer(napi_env env, napi_value value, void **out_ptr)
{
    if (node_api_get_buffer_info(env, value, out_ptr, nullptr) == napi_ok)
        return true;

    // BigInt pointers
    {
        uint64_t u64;
        bool lossless;
        napi_status status = napi_get_value_bigint_uint64(env, value, &u64, &lossless);

        if (status == napi_ok) {
            *out_ptr = (void *)(uintptr_t)u64;
            return true;
        }
    }

    napi_valuetype kind = GetKindOf(env, value);

    if (IsNullOrUndefined(kind)) {
        *out_ptr = nullptr;
        return true;
    } else if (kind == napi_number) {
        int64_t i;
        napi_status status = napi_get_value_int64(env, value, &i);
        K_ASSERT(status == napi_ok);

        *out_ptr = (void *)(uintptr_t)i;
        return true;
    }

    if (napi_get_arraybuffer_info(env, value, out_ptr, nullptr) == napi_ok)
        return true;

    return false;
}

static K_FORCE_INLINE bool TryPointer(napi_env env, napi_value value, void **out_ptr, Size *out_len)
{
    if (size_t len = 0; node_api_get_buffer_info(env, value, out_ptr, &len) == napi_ok) {
        *out_len = (Size)len;
        return true;
    }

    // BigInt pointers
    {
        uint64_t u64;
        bool lossless;
        napi_status status = napi_get_value_bigint_uint64(env, value, &u64, &lossless);

        if (status == napi_ok) {
            *out_ptr = (void *)(uintptr_t)u64;
            *out_len = -1;

            return true;
        }
    }

    napi_valuetype kind = GetKindOf(env, value);

    if (IsNullOrUndefined(kind)) {
        *out_ptr = nullptr;
        *out_len = -1;

        return true;
    } else if (kind == napi_number) {
        int64_t i;
        napi_status status = napi_get_value_int64(env, value, &i);
        K_ASSERT(status == napi_ok);

        *out_ptr = (void *)(uintptr_t)i;
        *out_len = -1;

        return true;
    }

    if (size_t len = 0; napi_get_arraybuffer_info(env, value, out_ptr, &len) == napi_ok) {
        *out_len = (Size)len;
        return true;
    }

    *out_len = (Size)kind;
    return false;
}

// This stuffs the napi_valuetype (kind) in the return value, which is reversed: 0 (napi_undefined) means success
// Use with care :)
static K_FORCE_INLINE int TryPointerFast(napi_env env, napi_value value, void **out_ptr)
{
    if (node_api_get_buffer_info(env, value, out_ptr, nullptr) == napi_ok)
        return 0;

    // BigInt pointers
    {
        uint64_t u64;
        bool lossless;
        napi_status status = napi_get_value_bigint_uint64(env, value, &u64, &lossless);

        if (status == napi_ok) {
            *out_ptr = (void *)(uintptr_t)u64;
            return 0;
        }
    }

    napi_valuetype kind = GetKindOf(env, value);

    if (IsNullOrUndefined(kind)) {
        *out_ptr = nullptr;
        return 0;
    } else if (kind == napi_number) {
        int64_t i;
        napi_status status = napi_get_value_int64(env, value, &i);
        K_ASSERT(status == napi_ok);

        *out_ptr = (void *)(uintptr_t)i;
        return 0;
    }

    if (napi_get_arraybuffer_info(env, value, out_ptr, nullptr) == napi_ok)
        return 0;

    K_ASSERT(kind != 0);
    return (int)kind;
}

static K_FORCE_INLINE bool TryBuffer(napi_env env, napi_value value, Span<uint8_t> *out_buffer)
{
    void *ptr = nullptr;
    size_t len = 0;

    if (node_api_get_buffer_info(env, value, &ptr, &len) == napi_ok) {
        *out_buffer = MakeSpan((uint8_t *)ptr, (Size)len);
        return true;
    } else if (napi_get_arraybuffer_info(env, value, &ptr, &len) == napi_ok) {
        *out_buffer = MakeSpan((uint8_t *)ptr, (Size)len);
        return true;
    }

    return false;
}

static K_FORCE_INLINE napi_value GetUndefined(Napi::Env env) { napi_value value; NAPI_OK(napi_get_undefined(env, &value)); return value; }
static K_FORCE_INLINE napi_value GetNull(Napi::Env env) { napi_value value; NAPI_OK(napi_get_null(env, &value)); return value; }

static K_FORCE_INLINE napi_value NewBool(Napi::Env env, bool b) { napi_value value; NAPI_OK(napi_get_boolean(env, b, &value)); return value; }

static K_FORCE_INLINE napi_value NewNumber(Napi::Env env, char i) { napi_value value; NAPI_OK(napi_create_int32(env, (int32_t)i, &value)); return value; }
static K_FORCE_INLINE napi_value NewNumber(Napi::Env env, signed char i) { napi_value value; NAPI_OK(napi_create_int32(env, (int32_t)i, &value)); return value; }
static K_FORCE_INLINE napi_value NewNumber(Napi::Env env, unsigned char i) { napi_value value; NAPI_OK(napi_create_uint32(env, (uint32_t)i, &value)); return value; }
static K_FORCE_INLINE napi_value NewNumber(Napi::Env env, short i) { napi_value value; NAPI_OK(napi_create_int32(env, (int32_t)i, &value)); return value; }
static K_FORCE_INLINE napi_value NewNumber(Napi::Env env, unsigned short i) { napi_value value; NAPI_OK(napi_create_uint32(env, (uint32_t)i, &value)); return value; }
static K_FORCE_INLINE napi_value NewNumber(Napi::Env env, int i) { napi_value value; NAPI_OK(napi_create_int32(env, (int32_t)i, &value)); return value; }
static K_FORCE_INLINE napi_value NewNumber(Napi::Env env, unsigned int i) { napi_value value; NAPI_OK(napi_create_uint32(env, (uint32_t)i, &value)); return value; }
#if LONG_MAX == INT32_MAX
static K_FORCE_INLINE napi_value NewNumber(Napi::Env env, long i) { napi_value value; NAPI_OK(napi_create_int32(env, (int32_t)i, &value)); return value; }
static K_FORCE_INLINE napi_value NewNumber(Napi::Env env, unsigned long i) { napi_value value; NAPI_OK(napi_create_uint32(env, (uint32_t)i, &value)); return value; }
#endif

template <typename T>
static K_FORCE_INLINE napi_value NewNumber(Napi::Env env, T i)
{
    static_assert(sizeof(T) == 8);

    napi_value value;

    if constexpr (std::is_signed_v<T>) {
        if (i <= 9007199254740992ll && i >= -9007199254740992ll) {
            NAPI_OK(napi_create_int64(env, (int64_t)i, &value));
            return value;
        }

        NAPI_OK(napi_create_bigint_int64(env, (int64_t)i, &value));
        return value;
    } else {
        if (i <= 9007199254740992ull) {
            NAPI_OK(napi_create_int64(env, (int64_t)i, &value));
            return value;
        }

        NAPI_OK(napi_create_bigint_uint64(env, (uint64_t)i, &value));
        return value;
    }
}

static K_FORCE_INLINE napi_value NewNumber(Napi::Env env, float f) { napi_value value; NAPI_OK(napi_create_double(env, (double)f, &value)); return value; }
static K_FORCE_INLINE napi_value NewNumber(Napi::Env env, double d) { napi_value value; NAPI_OK(napi_create_double(env, d, &value)); return value; }

template <typename T>
static K_FORCE_INLINE Size NullTerminatedLength(const T *ptr)
{
    Size len = 0;
    while (ptr[len]) {
        len++;
    }
    return len;
}
template <typename T>
static K_FORCE_INLINE Size NullTerminatedLength(const T *ptr, Size max)
{
    Size len = 0;
    while (len < max && ptr[len]) {
        len++;
    }
    return len;
}

static K_FORCE_INLINE napi_value NewString(Napi::Env env, const char *ptr, Size len)
{
    napi_value value;
    if (ptr) {
        NAPI_OK(napi_create_string_utf8(env, ptr, (size_t)len, &value));
    } else {
        NAPI_OK(napi_get_null(env, &value));
    }
    return value;
}
static K_FORCE_INLINE napi_value NewString(Napi::Env env, const char *ptr)
{
    napi_value value;
    if (ptr) {
        NAPI_OK(napi_create_string_utf8(env, ptr, NAPI_AUTO_LENGTH, &value));
    } else {
        NAPI_OK(napi_get_null(env, &value));
    }
    return value;
}

static K_FORCE_INLINE napi_value NewString(Napi::Env env, const char16_t *ptr, Size len)
{
    napi_value value;
    if (ptr) {
        NAPI_OK(napi_create_string_utf16(env, ptr, (size_t)len, &value));
    } else {
        NAPI_OK(napi_get_null(env, &value));
    }
    return value;
}
static K_FORCE_INLINE napi_value NewString(Napi::Env env, const char16_t *ptr)
{
    napi_value value;
    if (ptr) {
        NAPI_OK(napi_create_string_utf16(env, ptr, NAPI_AUTO_LENGTH, &value));
    } else {
        NAPI_OK(napi_get_null(env, &value));
    }
    return value;
}

napi_value NewString(Napi::Env env, const char32_t *ptr, Size len);
napi_value NewString(Napi::Env env, const char32_t *ptr);

napi_value DecodeObject(InstanceData *instance, const uint8_t *origin, const TypeInfo *type);
void DecodeObject(InstanceData *instance, napi_value obj, const uint8_t *origin, const TypeInfo *type);

napi_value DecodeArray(InstanceData *instance, const uint8_t *origin, const TypeInfo *type);
napi_value DecodeArray(InstanceData *instance, const uint8_t *origin, const TypeInfo *type, uint32_t len);
void DecodeElements(InstanceData *instance, napi_value array, const uint8_t *origin, const TypeInfo *type, uint32_t len);
INLINE_UNITY void DecodeBuffer(Span<uint8_t> buffer, const uint8_t *origin, const TypeInfo *type);

napi_value Decode(InstanceData *instance, const uint8_t *ptr, const TypeInfo *type);

static K_FORCE_INLINE napi_value GetOwnPropertyNames(napi_env env, napi_value obj)
{
    K_ASSERT(IsObject(env, obj));

    napi_value result;
    napi_status status = napi_get_all_property_names(env, obj, napi_key_own_only,
                                                     (napi_key_filter)(napi_key_enumerable | napi_key_skip_symbols),
                                                     napi_key_numbers_to_strings, &result);
    K_ASSERT(status == napi_ok);

    return result;
}

static K_FORCE_INLINE napi_value WrapPointer(Napi::Env env, void *ptr)
{
    napi_value value;

    if (ptr) {
        NAPI_OK(napi_create_bigint_uint64(env, (uint64_t)(uintptr_t)ptr, &value));
    } else {
        NAPI_OK(napi_get_null(env, &value));
    }

    return value;
}

bool DetectCallConvention(Span<const char> name, CallConvention *out_convention);

void DumpMemory(const char *type, Span<const uint8_t> bytes);

}
