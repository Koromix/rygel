// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#include "lib/native/base/base.hh"
#include "call.hh"
#include "ffi.hh"
#include "type.hh"
#include "util.hh"

#include <napi.h>

namespace K {

static void ReleaseTypeReferences(Napi::BasicEnv env, TypeInfo *type)
{
    for (RecordMember &member: type->members) {
        node_api_delete_reference(env, member.key);
        member.key = nullptr;
    }

    node_api_delete_reference(env, type->dispose_ref);
    node_api_delete_reference(env, type->decode);
    node_api_delete_reference(env, type->encode);
    node_api_delete_reference(env, type->construct);
    node_api_delete_reference(env, type->defn);
}

TypeInfo::~TypeInfo()
{
    if (!instance)
        return;

    ReleaseTypeReferences(instance->env, this);
}

Napi::Function TypeObject::InitClass(InstanceData *instance)
{
    Napi::Env env = instance->env;
    Napi::Function constructor = DefineClass(env, "TypeObject", {}, instance);

    return constructor;
}

TypeObject::TypeObject(const Napi::CallbackInfo &info)
    : Napi::ObjectWrap<TypeObject>(info)
{
    Napi::Env env = info.Env();

    if (info.Length() < 1 || !info[0u].IsExternal()) [[unlikely]] {
        ThrowError<Napi::Error>(env, "Type objects cannot be constructed manually");
        return;
    }

    Napi::External<TypeInfo> external = info[0u].As<Napi::External<TypeInfo>>();

    type = AlignDown(external.Data(), 2);
    temporary = (uintptr_t)external.Data() & 1;

    if (temporary) {
        // Keep weak reference around for future WrapType() calls
        // For permanent types, a strong reference is created inside InitTypeDefinition().
        type->defn = *this;
    }
}

void TypeObject::Finalize(Napi::BasicEnv env)
{
    node_api_delete_reference(env, *this);
    SuppressDestruct();

    if (temporary) {
        TypeInfo *mut = (TypeInfo *)type;

        // Avoid double free (see TypeObject constructor)
        mut->defn = nullptr;
        mut->instance = nullptr;

        ReleaseTypeReferences(env, mut);
        delete type;
    }
}

static inline bool IsIdentifierStart(char c)
{
    return IsAsciiAlpha(c) || c == '_';
}

static inline bool IsIdentifierChar(char c)
{
    return IsAsciiAlphaOrDigit(c) || c == '_';
}

static inline Span<const char> SplitIdentifier(Span<const char> str)
{
    Size offset = 0;

    if (str.len && IsIdentifierStart(str[0])) {
        offset++;

        while (offset < str.len && IsIdentifierChar(str[offset])) {
            offset++;
        }
    }

    Span<const char> token = str.Take(0, offset);
    return token;
}

int ResolveDirections(Span<const char> str)
{
    if (str == "_In_") {
        return 1;
    } else if (str == "_Out_") {
        return 2;
    } else if (str == "_Inout_") {
        return 3;
    } else {
        return 0;
    }
}

static BufferConversion SelectBufferConversion(const TypeInfo *ref)
{
    switch (ref->primitive) {
        case PrimitiveKind::Void:
        case PrimitiveKind::Bool:
        case PrimitiveKind::Int8:
        case PrimitiveKind::UInt8:
        case PrimitiveKind::Int16:
        case PrimitiveKind::UInt16:
        case PrimitiveKind::Int32:
        case PrimitiveKind::UInt32:
        case PrimitiveKind::Int64:
        case PrimitiveKind::UInt64:
        case PrimitiveKind::String:
        case PrimitiveKind::String16:
        case PrimitiveKind::String32:
        case PrimitiveKind::Float32:
        case PrimitiveKind::Float32Boxed:
        case PrimitiveKind::Float64:
        case PrimitiveKind::Float64Rounded:
        case PrimitiveKind::Array:
        case PrimitiveKind::Pointer:
        case PrimitiveKind::Record:
        case PrimitiveKind::Union:
        case PrimitiveKind::Prototype:
        case PrimitiveKind::Callback: return BufferConversion::None;

        case PrimitiveKind::Int16S:
        case PrimitiveKind::UInt16S: return BufferConversion::Swap16;

        case PrimitiveKind::Int32S:
        case PrimitiveKind::UInt32S: return BufferConversion::Swap32;

        case PrimitiveKind::Int64S:
        case PrimitiveKind::UInt64S: return BufferConversion::Swap64;
    }

    K_UNREACHABLE();
}

const TypeInfo *ResolveType(InstanceData *instance, napi_value value, bool permanent, int *out_directions)
{
    Napi::Env env = instance->env;

    // String?
    {
        char str[1024];
        size_t len;

        napi_status status = napi_get_value_string_utf8(env, value, str, K_SIZE(str), &len);

        if (status == napi_ok) {
            Span<const char> remain = MakeSpan(str, (Size)len);

            // Quick path for known types (int, float *, etc.)
            const TypeInfo *type = instance->types_map.FindValue(remain.ptr, nullptr);

            if (!type) {
                if (out_directions) {
                    Span<const char> prefix = SplitIdentifier(remain);
                    int directions = ResolveDirections(prefix);

                    if (directions) {
                        remain = remain.Take(prefix.len, remain.len - prefix.len);
                        remain = TrimStrLeft(remain);

                        *out_directions = directions;
                    } else {
                        *out_directions = 1;
                    }
                }

                type = ResolveType(instance, remain.ptr);

                if (!type) {
                    if (!env.IsExceptionPending()) {
                        ThrowError<Napi::TypeError>(env, "Unknown or invalid type name '%1'", str);
                    }
                    return nullptr;
                }

                // Cache for quick future access
                bool inserted;
                auto bucket = instance->types_map.InsertOrGetDefault(remain.ptr, &inserted);

                if (inserted) {
                    bucket->key = DuplicateString(remain, &instance->str_alloc).ptr;
                    bucket->value = type;
                }
            } else if (out_directions) {
                *out_directions = 1;
            }

            return type;
        }
    }

    napi_valuetype kind = GetKindOf(env, value);

    if (kind == napi_external && CheckValueTag(env, value, &DirectionMarker)) {
        Napi::External<TypeInfo> external = Napi::External<TypeInfo>(env, value);
        const TypeInfo *raw = external.Data();

        const TypeInfo *type = AlignDown(raw, 4);
        K_ASSERT(type);

        if (out_directions) {
            Size delta = (uint8_t *)raw - (uint8_t *)type;
            *out_directions = 1 + (int)delta;
        }

        return type;
    } else if (kind == napi_object && CheckValueTag(env, value, &TypeObjectMarker)) {
        TypeObject *defn = nullptr;
        NAPI_OK(napi_unwrap(env, value, (void **)&defn));

        const TypeInfo *type = defn->GetType();
        bool copy = permanent && defn->IsTemporary();

        if (copy) {
            bool reusable = !type->countedby;
            auto bucket = reusable ? instance->types_map.InsertOrGetDefault(type->name) : nullptr;
            TypeInfo *copy = reusable ? (TypeInfo *)bucket->value : nullptr;

            if (!copy) {
                copy = instance->types.AppendDefault();

                memcpy((void *)copy, (const void *)type, K_SIZE(*type));
                copy->name = DuplicateString(type->name, &instance->str_alloc).ptr;
                copy->type_idx = 0;
                copy->defn = nullptr;
                copy->countedby = type->countedby ? DuplicateString(type->countedby, &instance->str_alloc).ptr : nullptr;
                K_ASSERT(!type->members.len);

                static_assert(!std::is_polymorphic_v<Napi::ObjectReference>);

                if (reusable) {
                    bucket->key = copy->name;
                    bucket->value = copy;
                }
            }

            type = copy;
        }

        if (out_directions) {
            *out_directions = 1;
        }
        return type;
    } else {
        ThrowError<Napi::TypeError>(env, "Unexpected %1 value as type specifier, expected string or type", GetValueVariety(instance, value));
        return nullptr;
    }
}

const TypeInfo *ResolveType(InstanceData *instance, Span<const char> str)
{
    Napi::Env env = instance->env;

    // Each item can be > 0 for array or 0 for a pointer
    LocalArray<Size, 8> arrays;
    uint8_t disposables = 0;

    Span<const char> name;
    Span<const char> after;
    {
        Span<const char> remain = str;

        // Skip initial const qualifiers
        remain = TrimStrLeft(remain);
        while (SplitIdentifier(remain) == "const") {
            remain = remain.Take(6, remain.len - 6);
            remain = TrimStrLeft(remain);
        }
        remain = TrimStrLeft(remain);

        after = remain;

        // Consume one or more identifiers (e.g. unsigned int)
        for (;;) {
            after = TrimStrLeft(after);

            Span<const char> token = SplitIdentifier(after);
            if (!token.len)
                break;
            after = after.Take(token.len, after.len - token.len);
        }

        name = TrimStr(MakeSpan(remain.ptr, after.ptr - remain.ptr));
    }

    // Consume type indirections (pointer, array, etc.)
    while (after.len) {
        if (after[0] == '*') {
            after = after.Take(1, after.len - 1);

            if (!arrays.Available()) [[unlikely]] {
                ThrowError<Napi::Error>(env, "Too many type indirections");
                return nullptr;
            }

            arrays.Append(0);
        } else if (after[0] == '!') {
            after = after.Take(1, after.len - 1);
            disposables |= (1u << arrays.len);
        } else if (after[0] == '[') {
            after = after.Take(1, after.len - 1);

            Size len = 0;

            after = TrimStrLeft(after);
            if (!ParseInt(after, &len, 0, &after) || len < 0) [[unlikely]] {
                ThrowError<Napi::Error>(env, "Invalid array length");
                return nullptr;
            }
            after = TrimStrLeft(after);
            if (!after.len || after[0] != ']') [[unlikely]] {
                ThrowError<Napi::Error>(env, "Expected ']' after array length");
                return nullptr;
            }
            after = after.Take(1, after.len - 1);

            if (!arrays.Available()) [[unlikely]] {
                ThrowError<Napi::Error>(env, "Too many type indirections");
                return nullptr;
            }

            arrays.Append(len);
        } else if (SplitIdentifier(after) == "const") {
            after = after.Take(6, after.len - 6);
        } else {
            after = TrimStrRight(after);

            if (after.len) [[unlikely]] {
                ThrowError<Napi::Error>(env, "Unexpected character '%1' in type specifier", after[0]);
                return nullptr;
            }

            break;
        }

        after = TrimStrLeft(after);
    }

    const TypeInfo *type = instance->types_map.FindValue(name, nullptr);

    if (!type) {
        // Try with cleaned up spaces
        if (name.len < 512) {
            LocalArray<char, 512> buf;
            for (Size i = 0; i < name.len; i++) {
                char c = name[i];

                if (IsAsciiWhite(c)) {
                    buf.Append(' ');
                    while (++i < name.len && IsAsciiWhite(name[i]));
                    i--;
                } else {
                    buf.Append(c);
                }
            }

            type = instance->types_map.FindValue(buf, nullptr);
        }

        if (!type)
            return nullptr;
    }

    for (int i = 0;; i++) {
        if (disposables & (1u << i)) {
            if (type->primitive != PrimitiveKind::Pointer &&
                    type->primitive != PrimitiveKind::String &&
                    type->primitive != PrimitiveKind::String16 &&
                    type->primitive != PrimitiveKind::String32) [[unlikely]] {
                ThrowError<Napi::Error>(env, "Cannot create disposable type for non-pointer");
                return nullptr;
            }

            TypeInfo *copy = instance->types.AppendDefault();

            memcpy((void *)copy, (const void *)type, K_SIZE(*type));
            copy->name = Fmt(&instance->str_alloc, "<anonymous_%1>", instance->types.Count()).ptr;
            copy->type_idx = 0;
            copy->defn = nullptr;
            K_ASSERT(!type->members.len);

            static_assert(!std::is_polymorphic_v<Napi::ObjectReference>);

            copy->dispose = [](InstanceData *instance, const TypeInfo *, const void *ptr) {
                free((void *)ptr);
                instance->stats.disposed++;
            };

            type = copy;
        }

        if (i >= arrays.len)
            break;
        Size len = arrays[i];

        if (len > 0) {
            if (type->primitive == PrimitiveKind::Void) [[unlikely]] {
                ThrowError<Napi::TypeError>(env, "Cannot make array of empty or incomplete type");
                return nullptr;
            }

            if (len > instance->config.max_type_size / type->size) {
                ThrowError<Napi::TypeError>(env, "Array length is too high (max = %1)", instance->config.max_type_size / type->size);
                return nullptr;
            }

            // Can't really use MakeArrayType which creates temporary types
            {
                char name_buf[512];
                Fmt(name_buf, "%1[%2]", type->name, len);

                auto bucket = instance->types_map.InsertOrGetDefault(name_buf);
                TypeInfo *array = (TypeInfo *)bucket->value;

                if (!array) {
                    array = instance->types.AppendDefault();

                    array->instance = instance;
                    array->name = DuplicateString(name_buf, &instance->str_alloc).ptr;

                    InitArrayAttributes(array, type, len);

                    bucket->key = array->name;
                    bucket->value = array;
                }

                type = array;
            }
        } else {
            K_ASSERT(!len);

            type = MakePointerType(instance, type);
            K_ASSERT(type);
        }
    }

    return type;
}

TypeInfo *MakePointerType(InstanceData *instance, const TypeInfo *ref, int count)
{
    K_ASSERT(count >= 1);

    for (int i = 0; i < count; i++) {
        char name_buf[512];
        Fmt(name_buf, "%1%2*", ref->name, EndsWith(ref->name, "*") ? "" : " ");

        auto bucket = instance->types_map.InsertOrGetDefault(name_buf);
        TypeInfo *type = (TypeInfo *)bucket->value;

        if (!type) {
            type = instance->types.AppendDefault();

            type->instance = instance;
            type->name = DuplicateString(name_buf, &instance->str_alloc).ptr;

            if (ref->primitive != PrimitiveKind::Prototype) {
                type->primitive = PrimitiveKind::Pointer;
                type->size = K_SIZE(void *);
                type->align = K_SIZE(void *);
                type->ref.type = ref;
                type->ref.stride = ref->size;
                type->ref.conversion = SelectBufferConversion(ref);
                type->hint = ref->hint;
            } else {
                type->primitive = PrimitiveKind::Callback;
                type->size = K_SIZE(void *);
                type->align = K_SIZE(void *);
                type->ref.type = instance->void_type; // Dummy
                type->proto = ref->proto;
            }

            bucket->key = type->name;
            bucket->value = type;
        }

        ref = bucket->value;
    }

    return (TypeInfo *)ref;
}

static const char *NameArrayHint(ArrayHint hint)
{
    switch (hint) {
        case ArrayHint::Array: return "Array";

        case ArrayHint::Int8Array:
        case ArrayHint::Uint8Array:
        case ArrayHint::Int16Array:
        case ArrayHint::Uint16Array:
        case ArrayHint::Int32Array:
        case ArrayHint::Uint32Array:
        case ArrayHint::BigInt64Array:
        case ArrayHint::BigUint64Array:
        case ArrayHint::Float32Array:
        case ArrayHint::Float64Array: return "Typed";

        case ArrayHint::Buffer: return "Buffer";

        case ArrayHint::String8:
        case ArrayHint::String16:
        case ArrayHint::String32: return "String";
    }

    K_UNREACHABLE();
}

std::unique_ptr<TypeInfo> MakeArrayType(InstanceData *instance, const TypeInfo *ref, Size len, const char *countedby)
{
    return MakeArrayType(instance, ref, len, countedby, ref->hint);
}

std::unique_ptr<TypeInfo> MakeArrayType(InstanceData *instance, const TypeInfo *ref, Size len, const char *countedby, ArrayHint hint)
{
    LocalArray<char, 512> name_buf;
    if (hint != ref->hint) {
        name_buf.len = Fmt(name_buf.data, "%1[%2]:%3", ref->name, len, NameArrayHint(hint)).len;
    } else {
        name_buf.len = Fmt(name_buf.data, "%1[%2]", ref->name, len).len;
    }

    Size extra = name_buf.len + 1 + (countedby ? strlen(countedby) + 1 : 0);
    TypeInfo *type = new (extra) TypeInfo();

    type->instance = instance;
    type->name = (const char *)MemCpy((char *)type + K_SIZE(*type), name_buf.data, name_buf.len + 1);

    InitArrayAttributes(type, ref, len);
    type->hint = hint;

    if (countedby) {
        char *dest = (char *)type->name + name_buf.len + 1;
        type->countedby = strcpy(dest, countedby);
    }

    return std::unique_ptr<TypeInfo>(type);
}

void InitArrayAttributes(TypeInfo *type, const TypeInfo *ref, Size len)
{
    K_ASSERT(len >= 0);
    K_ASSERT(len <= type->instance->config.max_type_size / ref->size);

    type->primitive = PrimitiveKind::Array;
    type->align = ref->align;
    type->size = (int32_t)(len * ref->size);
    type->ref.type = ref;
    type->ref.stride = ref->size;
    type->ref.conversion = SelectBufferConversion(ref);
    type->hint = ref->hint;
}

static bool IsNameJsSafe(Span<const char> str)
{
    const auto test_char = [](int c) { return IsAsciiAlphaOrDigit(c) || c == '_'; };

    // Struct definition forbids names that start with a digit so no need to revalidate
    if (!std::all_of(str.begin(), str.end(), test_char))
        return false;
    if (StartsWith(str, "__"))
        return false;

    return true;
}

static napi_value EncodeFallback(napi_env env, napi_callback_info info)
{
    napi_value args[2];
    size_t count = 2;
    const TypeInfo *type;

    NAPI_OK(napi_get_cb_info(env, info, &count, args, nullptr, (void **)&type));

    InstanceData *instance = type->instance;
    CallContext call(env, instance, nullptr);

    int32_t offset;
    NAPI_OK(napi_get_value_int32(env, args[1], &offset));

    MemSet(type->scratch_mem.ptr + offset, 0, type->size);
    call.PushMembers(args[0], type->members, type->scratch_mem.ptr + offset);

    return nullptr;
}

static napi_value GetValueVariety(napi_env env, napi_callback_info info)
{
    napi_value arg;
    size_t count = 1;
    const InstanceData *instance;

    NAPI_OK(napi_get_cb_info(env, info, &count, &arg, nullptr, (void **)&instance));

    const char *name = GetValueVariety(instance, arg);
    return NewString(env, name);
}

static void InitConverters(InstanceData *instance, const TypeInfo *type)
{
    K_ASSERT(!type->decode);
    K_ASSERT(!type->encode);

    if (type->primitive != PrimitiveKind::Record)
        return;

    Napi::Env env = instance->env;

    static const Span<const char> DecodeIntro = R"(
    (function (u8) {
        let view = new DataView(u8.buffer, u8.byteOffset, u8.byteLength);

        return () => ({
)";
    static const Span<const char> DecodeOutro = R"(        });
    })
)";

    static const Span<const char> EncodeIntro = R"(
    (function (u8, fallback, variety) {
        let view = new DataView(u8.buffer, u8.byteOffset, u8.byteLength);

        return (obj, offset = 0) => {
            if (obj === null || typeof obj !== 'object') {
                let msg = `Unexpected ${variety(obj)} value, expected object`;
                throw new TypeError(msg);
            }

            let v;
)";
    static const Span<const char> EncodeOutro = R"(        };
    })
)";

#if defined(K_BIG_ENDIAN)
    static const char *const DirectLeArg = "false";
    static const char *const SwapLeArg = "true";
#else
    static const char *const DirectLeArg = "true";
    static const char *const SwapLeArg = "false";
#endif

    // Heuristic, probably needs adjustments!
    if (type->size >= MaxTypeScratchSize)
        return;

    HeapArray<char> decoder;
    HeapArray<char> encoder;

    const auto fill = [&](Size offset, Size size) {
        while (size >= 8) {
            Fmt(&encoder, "            view.setFloat64(offset + %1, 0);\n", offset);
            offset += 8;
            size -= 8;
        }
        if (size >= 4) {
            Fmt(&encoder, "            view.setInt32(offset + %1, 0);\n", offset);
            offset += 4;
            size -= 4;
        }
        if (size >= 2) {
            Fmt(&encoder, "            view.setInt16(offset + %1, 0);\n", offset);
            offset += 2;
            size -= 2;
        }
        if (size) {
            Fmt(&encoder, "            view.setInt8(offset + %1, 0);\n", offset);
        }
    };

    const auto recurse = [&](const auto &recurse, const char *prefix, int depth, const TypeInfo *type, Size offset) -> bool {
        if (depth > 3)
            return false;

        Size size = 0;

        for (const RecordMember &member: type->members) {
            fill(offset + size, member.offset - size);

            Span<const char> name = member.name;
            bool safe = IsNameJsSafe(name);

            char path[2048];

            if (safe) [[likely]] {
                Fmt(path, "%1.%2", prefix, name);
                Fmt(&decoder, "    %1%2: ", FmtRepeat("    ", depth + 2), name);
                Fmt(&encoder, "\n            v = %1;\n", path);
            } else {
                Fmt(path, "%1['%2']", prefix, FmtEscape(name, '\''));
                Fmt(&decoder, "    %1[\'%2\']: ", FmtRepeat("    ", depth + 2), FmtEscape(name, '\''));
                Fmt(&encoder, "\n            v = %1;\n", path);
            }

            Size advance = member.type->size;

#define NUMBER(MethodSuffix, MemberSize, EndianArg) \
                do { \
                    Fmt(&decoder, "view.get%1(%2, %3),\n", (MethodSuffix), offset + member.offset, (EndianArg)); \
                    Fmt(&encoder, "            if (typeof v === 'number') {\n" \
                                  "                view.set%1(offset + %2, v, %3);\n" \
                                  "            } else if (v === undefined) {\n" \
                                  "                view.set%1(offset + %2, 0, %3);\n" \
                                  "            } else {\n" \
                                  "                fallback(obj, offset);\n" \
                                  "                return;\n" \
                                  "            }\n", \
                        (MethodSuffix), offset + member.offset, (EndianArg)); \
                } while (false);

            switch (member.type->primitive) {
                case PrimitiveKind::Bool: {
                    if (K_SIZE(bool) != 1)
                        return false;

                    Fmt(&decoder, "!!view.getInt8(%1),\n", offset + member.offset);
                    Fmt(&encoder, "            if (typeof v === 'boolean') {\n"
                                  "                view.setInt8(offset + %1, 0 + v);\n"
                                  "            } else if (v === undefined) {\n"
                                  "                view.setInt8(offset + %1, 0);\n"
                                  "            } else {\n"
                                  "                fallback(obj, offset);\n"
                                  "                return;\n"
                                  "            }\n",
                        offset + member.offset);
                } break;

                case PrimitiveKind::Int8: { NUMBER("Int8", 1, ""); } break;
                case PrimitiveKind::UInt8: { NUMBER("Uint8", 1, ""); } break;
                case PrimitiveKind::Int16: { NUMBER("Int16", 2, DirectLeArg); } break;
                case PrimitiveKind::Int16S: { NUMBER("Int16", 2, SwapLeArg); } break;
                case PrimitiveKind::UInt16: { NUMBER("Uint16", 2, DirectLeArg); } break;
                case PrimitiveKind::UInt16S: { NUMBER("Uint16", 2, SwapLeArg); } break;
                case PrimitiveKind::Int32: { NUMBER("Int32", 4, DirectLeArg); } break;
                case PrimitiveKind::Int32S: { NUMBER("Int32", 4, SwapLeArg); } break;
                case PrimitiveKind::UInt32: { NUMBER("Uint32", 4, DirectLeArg); } break;
                case PrimitiveKind::UInt32S: { NUMBER("Uint32", 4, SwapLeArg); } break;
                case PrimitiveKind::Float32: { NUMBER("Float32", 4, DirectLeArg); } break;
                case PrimitiveKind::Float32Boxed: {
                    Fmt(&decoder, "view.get%1(%2, %3),\n", "Float32", offset + member.offset, DirectLeArg);
                    Fmt(&encoder, "            if (typeof v === 'number') {\n"
                                  "                view.set%1(offset + %2, v, %3);\n"
                                  "                view.setInt32(offset + %2 + 4, -1, %3);\n"
                                  "            } else if (v === undefined) {\n"
                                  "                view.set%1(offset + %2, 0, %3);\n"
                                  "                view.setInt32(offset + %2 + 4, -1, %3);\n"
                                  "            } else {\n"
                                  "                fallback(obj, offset);\n"
                                  "                return;\n"
                                  "            }\n",
                        "Float32", offset + member.offset, DirectLeArg);

                    K_ASSERT(advance == 4);
                    advance = 8;
                } break;
                case PrimitiveKind::Float64: { NUMBER("Float64", 8, DirectLeArg); } break;
                case PrimitiveKind::Float64Rounded: {
                    Fmt(&decoder, "view.get%1(%2, %3),\n", "Float64", offset + member.offset, DirectLeArg);
                    Fmt(&encoder, "            if (typeof v === 'number') {\n"
                                  "                view.set%1(offset + %2, Math.fround(v), %3);\n"
                                  "            } else if (v === undefined) {\n"
                                  "                view.set%1(offset + %2, 0, %3);\n"
                                  "            } else {\n"
                                  "                fallback(obj, offset);\n"
                                  "                return;\n"
                                  "            }\n",
                        "Float64", offset + member.offset, DirectLeArg);
                } break;

                case PrimitiveKind::Record: {
                    Fmt(&decoder, "{\n");
                    Fmt(&encoder, "            if (v == null || typeof v !== 'object') {\n"
                                  "                fallback(obj, offset);\n"
                                  "                return;\n"
                                  "            }\n");

                    if (!recurse(recurse, path, depth + 1, member.type, offset + member.offset))
                        return false;

                    Fmt(&decoder, "    %1},\n", FmtRepeat("    ", depth + 2));
                } break;

                case PrimitiveKind::Void:
                case PrimitiveKind::Int64:
                case PrimitiveKind::Int64S:
                case PrimitiveKind::UInt64:
                case PrimitiveKind::UInt64S:
                case PrimitiveKind::String:
                case PrimitiveKind::String16:
                case PrimitiveKind::String32:
                case PrimitiveKind::Pointer:
                case PrimitiveKind::Union:
                case PrimitiveKind::Array:
                case PrimitiveKind::Callback:
                case PrimitiveKind::Prototype: return false;
            }

#undef NUMBER

            size = member.offset + advance;
        }

        fill(offset + size, type->size - size);

        return true;
    };

    decoder.Append(DecodeIntro);
    encoder.Append(EncodeIntro);
    if (!recurse(recurse, "obj", 0, type, 0))
        return;
    decoder.Append(DecodeOutro);
    encoder.Append(EncodeOutro);

    napi_value u8;
    Span<uint8_t> scratch_mem;
    uint32_t scratch_idx;
    {
        // Make sure each scratch user (including last one) gets extra room
        // The first one is only for decoding and C++ encoding, and the three other
        // ones are for JS encoders. Add some extra room (16 bytes) for fixed-size
        // PushBufferRegX instructions, which might overcopy.
        // Also ensure at least 64 bytes for CallHfa users
        Size size4 = 4 * type->size;
        Size alloc = std::max(size4 + 16, (Size)64);

        scratch_idx = instance->scratch.Allocate(alloc, &u8);
        scratch_mem = MakeSpan(instance->scratch.Access(scratch_idx), size4);
    }

    napi_value decode;
    napi_value encode;
    {
        napi_value undefined;
        NAPI_OK(napi_get_undefined(env, &undefined));

        // Decoder
        {
            napi_value str;
            napi_value build;

            NAPI_OK(napi_create_string_utf8(env, decoder.ptr, decoder.len, &str));

            if (napi_run_script(env, str, &build) != napi_ok) {
                env.GetAndClearPendingException();
                return;
            }
            if (napi_call_function(env, undefined, build, 1, &u8, &decode) != napi_ok) {
                env.GetAndClearPendingException();
                return;
            }
        }

        // Encoder
        {
            napi_value str;
            napi_value build;

            NAPI_OK(napi_create_string_utf8(env, encoder.ptr, encoder.len, &str));

            if (napi_run_script(env, str, &build) != napi_ok) {
                env.GetAndClearPendingException();
                return;
            }

            napi_value fallback;
            napi_value variety;
            NAPI_OK(napi_create_function(env, nullptr, 0, EncodeFallback, (void *)type, &fallback));
            NAPI_OK(napi_create_function(env, nullptr, 0, GetValueVariety, (void *)instance, &variety));

            napi_value args[] = { u8, fallback, variety };

            if (napi_call_function(env, undefined, build, K_LEN(args), args, &encode) != napi_ok) {
                env.GetAndClearPendingException();
                return;
            }
        }
    }

    NAPI_OK(napi_create_reference(env, decode, 1, &type->decode));
    NAPI_OK(napi_create_reference(env, encode, 1, &type->encode));
    type->scratch_mem = scratch_mem;
    type->scratch_idx = scratch_idx;
}

static napi_value InitTypeDefinition(InstanceData *instance, const TypeInfo *type, bool temporary)
{
    K_ASSERT(!type->defn);

    Napi::Env env = instance->env;

    // Encode temporary information in unused pointer bits
    TypeInfo *ptr = (TypeInfo *)((uint8_t *)type + temporary);

    Napi::External<TypeInfo> external = Napi::External<TypeInfo>::New(env, ptr);
    Napi::Object defn = instance->construct_type.New({ external });
    SetValueTag(env, defn, &TypeObjectMarker);

    defn.Set("name", NewString(env, type->name));
    defn.Set("primitive", PrimitiveKindNames[(int)type->primitive]);
    defn.Set("size", NewNumber(env, type->size));
    defn.Set("alignment", NewNumber(env, type->align));
    defn.Set("disposable", NewBool(env, !!type->dispose));

    if (!temporary) {
        // Assign before to avoid possible recursion crash.
        // Temporary types borrow the result from napi_wrap, see TypeObject constructor.
        NAPI_OK(napi_create_reference(env, defn, 1, &type->defn));
    }
    K_ASSERT(type->defn);

    switch (type->primitive) {
        case PrimitiveKind::Void:
        case PrimitiveKind::Bool:
        case PrimitiveKind::Int8:
        case PrimitiveKind::UInt8:
        case PrimitiveKind::Int16:
        case PrimitiveKind::Int16S:
        case PrimitiveKind::UInt16:
        case PrimitiveKind::UInt16S:
        case PrimitiveKind::Int32:
        case PrimitiveKind::Int32S:
        case PrimitiveKind::UInt32:
        case PrimitiveKind::UInt32S:
        case PrimitiveKind::Int64:
        case PrimitiveKind::Int64S:
        case PrimitiveKind::UInt64:
        case PrimitiveKind::UInt64S:
        case PrimitiveKind::String:
        case PrimitiveKind::String16:
        case PrimitiveKind::String32:
        case PrimitiveKind::Float32:
        case PrimitiveKind::Float32Boxed:
        case PrimitiveKind::Float64:
        case PrimitiveKind::Float64Rounded: {} break;

        case PrimitiveKind::Array: {
            uint32_t len = type->size / type->ref.type->size;
            defn.Set("length", NewNumber(env, len));
            defn.Set("hint", NameArrayHint(type->hint));
        } [[fallthrough]];
        case PrimitiveKind::Pointer: {
            napi_value ref = WrapType(instance, type->ref.type);
            defn.Set("ref", ref);
        } break;
        case PrimitiveKind::Record:
        case PrimitiveKind::Union: {
            Napi::Object members = Napi::Object::New(env);

            for (const RecordMember &member: type->members) {
                Napi::Object obj = Napi::Object::New(env);

                obj.Set("name", member.name);
                obj.Set("type", WrapType(instance, member.type));
                obj.Set("offset", member.offset);
                if (type->primitive == PrimitiveKind::Record && member.type->countedby) {
                    obj.Set("countedBy", member.type->countedby);
                }

                members.Set(member.name, obj);
            }

            members.Freeze();
            defn.Set("members", members);

            InitConverters(instance, type);
        } break;

        case PrimitiveKind::Prototype:
        case PrimitiveKind::Callback: {
            napi_value meta = DescribeFunction(instance, type->proto);
            defn.Set("proto", meta);
        } break;
    }

    return defn;
}

napi_value WrapType(InstanceData *instance, const TypeInfo *type, bool freeze)
{
    Napi::Env env = instance->env;

    if (type->defn) {
        napi_value defn;
        NAPI_OK(napi_get_reference_value(env, type->defn, &defn));
        K_ASSERT(defn);

        return defn;
    } else {
        napi_value defn = InitTypeDefinition(instance, type, false);

        if (freeze) {
            NAPI_OK(napi_object_freeze(env, defn));
        }

        return defn;
    }
}

napi_value WrapType(InstanceData *instance, std::unique_ptr<TypeInfo> type)
{
    K_ASSERT(!type->defn);

    napi_value defn = InitTypeDefinition(instance, type.release(), true);
    NAPI_OK(napi_object_freeze(instance->env, defn));

    return defn;
}

static int AnalyseFlatRec(const TypeInfo *type, int offset, int count, FunctionRef<void(const TypeInfo *type, int offset, int count)> func)
{
    if (type->primitive == PrimitiveKind::Record) {
        for (int i = 0; i < count; i++) {
            for (const RecordMember &member: type->members) {
                offset = AnalyseFlatRec(member.type, offset, 1, func);
            }
        }
    } else if (type->primitive == PrimitiveKind::Union) {
        for (int i = 0; i < count; i++) {
            int next = offset;
            for (const RecordMember &member: type->members) {
                next = std::max(next, AnalyseFlatRec(member.type, offset, 1, func));
            }
            offset = next;
        }
    } else if (type->primitive == PrimitiveKind::Array) {
        count *= type->size / type->ref.type->size;
        offset = AnalyseFlatRec(type->ref.type, offset, count, func);
    } else {
        func(type, offset, count);
        offset += count;
    }

    return offset;
}

int AnalyseFlat(const TypeInfo *type, FunctionRef<void(const TypeInfo *type, int offset, int count)> func)
{
    return AnalyseFlatRec(type, 0, 1, func);
}

const TypeInfo *ReshapeAggregate(InstanceData *instance, const TypeInfo *type, const ReshapeConfig &config)
{
    K_ASSERT(type->defn);
    K_ASSERT(config.stride);

    if (!type->reshaped) {
        Napi::Env env = instance->env;

        TypeInfo *reshaped = nullptr;

        switch (type->primitive) {
            case PrimitiveKind::Record: {
                napi_value defn;
                NAPI_OK(napi_get_reference_value(env, type->defn, &defn));

                reshaped = instance->types.AppendDefault();

                memcpy((void *)reshaped, (const void *)type, K_SIZE(*type));
                memset((void *)&reshaped->members, 0, K_SIZE(reshaped->members));
                reshaped->type_idx = 0;
                reshaped->members.Reserve(type->members.len);
                reshaped->size = 0;
                reshaped->decode = nullptr;
                reshaped->encode = nullptr;
                reshaped->scratch_mem = {};
                NAPI_OK(napi_create_reference(env, defn, 1, &reshaped->defn));

                for (RecordMember member: type->members) {
                    member.offset = reshaped->size;
                    member.type = ReshapeAggregate(instance, member.type, config);

                    if (member.key) {
                        napi_value key;
                        NAPI_OK(napi_get_reference_value(env, member.key, &key));
                        NAPI_OK(napi_create_reference(env, key, 1, &member.key));
                    }

                    reshaped->members.Append(member);
                    reshaped->size += (int)AlignLen(member.type->size, config.stride);

                    member.key = nullptr;
                }

                InitConverters(instance, reshaped);
            } break;

            case PrimitiveKind::Union: {
                napi_value defn;
                NAPI_OK(napi_get_reference_value(env, type->defn, &defn));

                reshaped = instance->types.AppendDefault();

                memcpy((void *)reshaped, (const void *)type, K_SIZE(*type));
                memset((void *)&reshaped->members, 0, K_SIZE(reshaped->members));
                reshaped->type_idx = 0;
                reshaped->members.Reserve(type->members.len);
                reshaped->size = 0;
                NAPI_OK(napi_create_reference(env, defn, 1, &reshaped->defn));

                for (RecordMember member: type->members) {
                    member.type = ReshapeAggregate(instance, member.type, config);

                    if (member.key) {
                        napi_value key;
                        NAPI_OK(napi_get_reference_value(env, member.key, &key));
                        NAPI_OK(napi_create_reference(env, key, 1, &member.key));
                    }

                    reshaped->members.Append(member);
                    reshaped->size = std::max(reshaped->size, member.type->size);

                    member.key = nullptr;
                }

                Napi::Object construct = UnionValue::InitClass(instance, reshaped);
                NAPI_OK(napi_create_reference(env, construct, 1, &reshaped->construct));
            } break;

            case PrimitiveKind::Array: {
                reshaped = instance->types.AppendDefault();

                napi_value defn;
                NAPI_OK(napi_get_reference_value(env, type->defn, &defn));

                memcpy((void *)reshaped, (const void *)type, K_SIZE(*type));
                reshaped->type_idx = 0;
                reshaped->ref.type = ReshapeAggregate(instance, reshaped->ref.type, config);
                reshaped->ref.stride = config.stride;
                reshaped->ref.conversion = config.conversion;
                reshaped->size = (type->size / type->ref.stride) * config.stride;
                NAPI_OK(napi_create_reference(env, defn, 1, &reshaped->defn));
            } break;

            case PrimitiveKind::Float32: return config.float32 ? config.float32 : type;
            case PrimitiveKind::Float64: return config.float64 ? config.float64 : type;

            default: return type;
        }

        type->reshaped = reshaped;
    }

    return type->reshaped;
}

bool CanPassType(const TypeInfo *type, int directions)
{
    if (type->countedby)
        return false;

    if (directions & 2) {
        if (type->primitive == PrimitiveKind::Pointer)
            return true;
        if (type->primitive == PrimitiveKind::String)
            return true;
        if (type->primitive == PrimitiveKind::String16)
            return true;
        if (type->primitive == PrimitiveKind::String32)
            return true;

        return false;
    } else {
        if (!type->size)
            return false;
        if (type->primitive == PrimitiveKind::Array)
            return false;
        if (type->primitive == PrimitiveKind::Prototype)
            return false;
        if (type->primitive == PrimitiveKind::Callback && type->proto->variadic)
            return false;

        return true;
    }
}

bool CanReturnType(const TypeInfo *type)
{
    if (type->countedby)
        return false;

    if (!type->size && type != type->instance->void_type)
        return false;
    if (type->primitive == PrimitiveKind::Array)
        return false;
    if (type->primitive == PrimitiveKind::Prototype)
        return false;

    return true;
}

bool CanStoreType(const TypeInfo *type)
{
    if (!type->size)
        return false;
    if (type->primitive == PrimitiveKind::Prototype)
        return false;
    if (type->primitive == PrimitiveKind::Callback && type->proto->variadic)
        return false;

    return true;
}

const char *GetValueVariety(const InstanceData *instance, napi_value value)
{
    Napi::Env env = instance->env;
    napi_valuetype kind = GetKindOf(env, value);

    if (kind == napi_external) {
        if (CheckValueTag(env, value, &CastMarker)) {
            Napi::External<ValueCast> external = Napi::External<ValueCast>(env, value);
            ValueCast *cast = external.Data();

            return cast->type->name;
        }

        if (CheckValueTag(env, value, &LibraryHandleMarker))
            return "LibraryHandle";
        if (CheckValueTag(env, value, &TypeObjectMarker))
            return "TypeObject";

        if (CheckValueTag(env, value, &UnionValueMarker)) {
            UnionValue *u = nullptr;
            napi_unwrap(env, value, (void **)&u);

            return u->GetType()->name;
        }

        for (const TypeInfo &type: instance->types) {
            if (type.ref.type && CheckValueTag(env, value, type.ref.type))
                return type.name;
        }
    }

    if (IsArray(env, value)) {
        return "Array";
    } else if (IsTypedArray(env, value)) {
        Napi::TypedArray array = Napi::TypedArray(env, value);

        switch (array.TypedArrayType()) {
            case napi_int8_array: return "Int8Array";
            case napi_uint8_array: return "Uint8Array";
            case napi_uint8_clamped_array: return "Uint8ClampedArray";
            case napi_int16_array: return "Int16Array";
            case napi_uint16_array: return "Uint16Array";
            case napi_int32_array: return "Int32Array";
            case napi_uint32_array: return "Uint32Array";
            case napi_float16_array: return "Float16Array";
            case napi_float32_array: return "Float32Array";
            case napi_float64_array: return "Float64Array";
            case napi_bigint64_array: return "BigInt64Array";
            case napi_biguint64_array: return "BigUint64Array";
        }
    } else if (IsArrayBuffer(env, value)) {
        return "ArrayBuffer";
    } else if (IsBuffer(env, value)) {
        return "Buffer";
    }

    switch (kind) {
        case napi_undefined: return "Undefined";
        case napi_null: return "Null";
        case napi_boolean: return "Boolean";
        case napi_number: return "Number";
        case napi_string: return "String";
        case napi_symbol: return "Symbol";
        case napi_object: return "Object";
        case napi_function: return "Function";
        case napi_external: return "External";
        case napi_bigint: return "BigInt";
    }

    // This should not be possible, but who knows...
    return "Unknown";
}

}
