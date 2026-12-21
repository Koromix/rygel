// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#include "lib/native/base/base.hh"
#include "git.hh"

#if defined(_WIN32)
    #include <io.h>
#endif

namespace K {

#pragma pack(push, 1)
struct IdxHeader {
    uint32_t magic;
    uint32_t version;
    uint32_t fanout[256];
};

struct PackHeader {
    uint32_t magic;
    uint32_t version;
    uint32_t objects;
};

struct RefHeader {
    uint8_t magic[4];
    uint8_t version;
    uint8_t block_size[3];
    uint64_t min_update_index;
    uint64_t max_update_index;
};
#pragma pack(pop)

struct DeltaInfo {
    Size base_len;
    Size final_len;
    HeapArray<uint8_t> code;
};

static inline int ParseHexadecimalChar(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    } else if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    } else if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    } else {
        return -1;
    }
}

static inline char FormatHexadecimalChar(int value)
{
    if (value < 10) {
        return (char)('0' + value);
    } else {
        return (char)(('a' - 10) + value);
    }
}

// Make sure there's enough space!
static void DecodeHash(Span<const uint8_t> raw, char *out_id)
{
    int j = 0;
    for (int i = 0; i < raw.len; i++, j += 2) {
        out_id[j + 0] = FormatHexadecimalChar(raw[i] >> 4);
        out_id[j + 1] = FormatHexadecimalChar(raw[i] & 0xF);
    }
    out_id[j] = 0;
}

static bool EncodeHash(Span<const char> id, GitHash *out_hash)
{
    if (id.len != 40 && id.len != 64) {
        LogError("Malformed Git Hash");
        return false;
    }

    for (int i = 0, j = 0; i < id.len; i += 2, j++) {
        int high = ParseHexadecimalChar(id[i + 0]);
        int low = ParseHexadecimalChar(id[i + 1]);

        if (high < 0 || low < 0) [[unlikely]] {
            LogError("Invalid Git Hash");
            return false;
        }

        out_hash->raw[j] = (uint8_t)((high << 4) | low);
    }

    return true;
}

static int64_t ParseVarOffset(Span<const uint8_t> buf, Span<const uint8_t> *out_remain)
{
    int64_t offset = 0;
    Size used = 0;

    if (buf.len) [[likely]] {
        offset = buf[0] & 0x7F;
        used = 1;

        Size max = std::min(buf.len, (Size)6);

        if (buf[0] & 0x80) {
            do {
                offset = ((offset + 1) << 7) + (buf[used] & 0x7F);
            } while (buf[used++] & 0x80 && used < max);
        }
    }

    *out_remain = buf.Take(used, buf.len - used);
    return offset;
}

static Size ParseVarLength(Span<const uint8_t> buf, Span<const uint8_t> *out_remain)
{
    Size len = 0;
    Size used = 0;

    if (buf.len) [[likely]] {
        len = buf[0] & 0x7F;
        used = 1;

        if (buf[0] & 0x80) {
            int shift = 7;
            do {
                len |= (Size)(buf[used] << shift);
                shift += 7;
            } while ((buf[used++] & 0x80) && used < buf.len);
        }
    }

    *out_remain = buf.Take(used, buf.len - used);
    return len;
}

static Size DetectHashFormat(const char *filename)
{
    StreamReader st(filename);
    LineReader reader(&st);
    reader.PushLogFilter();
    K_DEFER { PopLogFilter(); };

    Span<const char> section = {};

    int version = 0;
    char format[256] = {};

    Span<const char> line;
    while (reader.Next(&line)) {
        line = TrimStr(SplitStrAny(line, ";#"));

        if (StartsWith(line, "[")) {
            if (TestStrI(line, "[core]")) {
                section = "core";
            } else if (TestStrI(line, "[extensions]")) {
                section = "extensions";
            } else {
                section = {};
            }
        } else {
            Span<const char> value;
            Span<const char> key = TrimStr(SplitStr(line, '=', &value));
            value = TrimStr(value);

            if (section == "core" && TestStrI(key, "repositoryformatversion")) {
                if (!ParseInt(value, &version))
                    return -1;
            } else if (section == "extensions" && TestStrI(key, "objectformat")) {
                CopyString(value, format);
            }
        }
    }

    if (version == 1 && format[0]) {
        if (TestStr(format, "sha1")) {
            return 20;
        } else if (TestStr(format, "sha256")) {
            return 32;
        } else {
            LogError("Unsupported Git hash format '%1'", format);
            return -1;
        }
    } else {
        return 20;
    }
}

GitVersioneer::~GitVersioneer()
{
    for (int fd: idx_files) {
        CloseDescriptor(fd);
    }
    for (int fd: pack_files) {
        CloseDescriptor(fd);
    }
}

bool GitVersioneer::IsAvailable()
{
    return IsDecompressorAvailable(CompressionType::Zlib);
}

bool GitVersioneer::Prepare(const char *root_directory)
{
    K_ASSERT(!repo_directory);

    if (!IsAvailable()) {
        LogError("Cannot use git versioning without zlib support");
        return false;
    }

    repo_directory = Fmt(&str_alloc, "%1%/.git", TrimStrRight(root_directory, K_PATH_SEPARATORS)).ptr;

    const char *config_filename = Fmt(&str_alloc, "%1%/config", repo_directory).ptr;
    const char *tables_filename = Fmt(&str_alloc, "%1%/reftable/tables.list", repo_directory).ptr;
    const char *packed_filename = Fmt(&str_alloc, "%1%/packed-refs", repo_directory).ptr;
    const char *unpacked_directory = Fmt(&str_alloc, "%1%/refs/tags", repo_directory).ptr;
    const char *head_filename = Fmt(&str_alloc, "%1%/HEAD", repo_directory).ptr;

    // Read hash format
    if (TestFile(config_filename)) {
        Size len = DetectHashFormat(config_filename);
        if (len < 0)
            return false;
        hash_len = len;
    }

    // Prepare base object directories
    HeapArray<const char *> object_directories;
    {
        const char *obj_directory = Fmt(&str_alloc, "%1%/objects", repo_directory).ptr;
        object_directories.Append(obj_directory);
    }

    // Load alternate object directories (if any)
    for (Size i = 0; i < object_directories.len; i++) {
        const char *obj_directory = object_directories[i];
        const char *alternate_filename = Fmt(&str_alloc, "%1%/info/alternates", obj_directory).ptr;

        if (TestFile(alternate_filename)) {
            StreamReader st(alternate_filename);
            LineReader reader(&st);

            Span<const char> line;
            while (reader.Next(&line)) {
                const char *obj_directory = DuplicateString(line, &str_alloc).ptr;
                object_directories.Append(obj_directory);
            }
            if (!reader.IsValid())
                return false;
        }
    }

    // List IDX and pack files
    for (const char *obj_directory: object_directories) {
        const char *pack_directory = Fmt(&str_alloc, "%1%/pack", obj_directory).ptr;

        if (!EnumerateFiles(pack_directory, "*.idx", 0, 1024, &str_alloc, &idx_filenames))
            return false;

        for (const char *idx_filename: idx_filenames) {
            const char *pack_filename = Fmt(&str_alloc, "%1.pack", MakeSpan(idx_filename, strlen(idx_filename) - 4)).ptr;
            pack_filenames.Append(pack_filename);
        }

        for (int i = 0; i < idx_filenames.len; i++) {
            idx_files.Append(-1);
        }
        for (int i = 0; i < pack_filenames.len; i++) {
            pack_files.Append(-1);
        }

        Span<char> loose_filename = Fmt(&str_alloc, "%1%/%2", obj_directory, FmtRepeat("_", hash_len * 2 + 1));
        loose_filenames.Append(loose_filename);
    }

    // Read reftable files
    if (TestFile(tables_filename)) {
        if (!ReadReftables(tables_filename))
            return false;
    } else {
        if (TestFile(packed_filename) && !ReadPackedRefs(packed_filename))
            return false;
        if (TestFile(unpacked_directory) && !ReadUnpackedRefs(unpacked_directory))
            return false;
        if (TestFile(head_filename) && !ReadHead(head_filename))
            return false;
    }

    return true;
}

const char *GitVersioneer::Version(Span<const char> key, Allocator *alloc)
{
    if (!commits.len)
        return "dev";

    // Mimic git short hashes
    char id[12];
    DecodeHash(MakeSpan(commits[0].raw, 5), id + 1);
    id[0] = 'g';
    id[10] = 0;

    int64_t min_date = prefix_map.FindValue(key, -1);

    if (min_date >= 0) {
        Span<const char> prefix = Fmt(&str_alloc, "refs/tags/%1/", key);

        Size idx = 0;

        while (idx < max_delta_count) {
            LocalArray<const char *, 8> *tags = hash_map.Find(commits[idx]);

            if (tags) {
                for (const char *tag: *tags) {
                    if (tag && StartsWith(tag, prefix) && tag[prefix.len]) {
                        if (idx) {
                            const char *version = Fmt(alloc, "%1-dev-%2_%3", tag + prefix.len, idx, id).ptr;
                            return version;
                        } else {
                            const char *version = DuplicateString(tag + prefix.len, alloc).ptr;
                            return version;
                        }
                    }
                }
            }

            Size next = idx + 1;
            K_ASSERT(next <= commits.len);

            if (next == commits.len) {
                GitHash parent = {};
                bool found = false;
                int64_t date = -1;

                bool success = ReadAttributes(commits[idx], [&](Span<const char> key, Span<const char> value) {
                    if (key == "parent") {
                        if (!EncodeHash(value, &parent))
                            return false;
                        found = true;
                    } else if (key == "committer") {
                        SplitStrReverse(value, ' ', &value);
                        Span<const char> utc = SplitStrReverse(value, ' ', &value);

                        if (ParseInt(utc, &date, (int)ParseFlag::End)) {
                            date *= 1000;
                        }
                    }

                    return true;
                });

                date = (date < 0) ? INT64_MAX : date;

                if (!success)
                    return nullptr;
                if (!found)
                    break;
                if (date < min_date)
                    break;

                commits.Append(parent);
            }

            idx = next;
        }
    }

    const char *version = Fmt(alloc, "dev-%1", id).ptr;
    return version;
}

bool GitVersioneer::CacheTagInfo(Span<const char> tag, const GitHash &id)
{
    K_ASSERT(StartsWith(tag, "refs/tags/"));

    GitHash target = {};
    {
        bool found = false;

        bool success = ReadAttributes(id, [&](Span<const char> key, Span<const char> value) {
            if (key == "object") {
                if (!EncodeHash(value, &target))
                    return false;
                found = true;
            }

            return true;
        });

        if (!success)
            return false;
        if (!found)
            return true;
    }

    int64_t date = -1;
    bool success = ReadAttributes(target, [&](Span<const char> key, Span<const char> value) {
        if (key == "committer") {
            SplitStrReverse(value, ' ', &value);
            Span<const char> utc = SplitStrReverse(value, ' ', &value);

            if (ParseInt(utc, &date, (int)ParseFlag::End)) {
                date *= 1000;
            }
        }

        return true;
    });

    if (!success)
        return false;
    if (date < 0) {
        char id[65];
        DecodeHash(MakeSpan(target.raw, hash_len), id);

        LogError("Cannot find commit date for '%1'", id);
        return false;
    }

    Span<const char> copy = DuplicateString(tag, &str_alloc);
    Span<const char> prefix = SplitStr(copy.Take(10, copy.len - 10), '/');

    ref_map.Set(copy.ptr, target);

    // A commit hash can map to zero, one or more tags
    {
        LocalArray<const char *, 8> *tags = hash_map.InsertOrGet(target, {});

        if (tags->Available()) [[likely]] {
            tags->Append(copy.ptr);
        } else {
            LogWarning("Too many tags on commit");
        }
    }

    // This tag prefix exists!
    {
        int64_t *ptr = prefix_map.InsertOrGet(prefix, INT64_MAX);
        *ptr = std::min(*ptr, date - max_delta_date);
    }

    return true;
}

bool GitVersioneer::CacheTagInfo(Span<const char> tag, Span<const char> id)
{
    GitHash hash = {};
    if (!EncodeHash(id, &hash))
        return false;
    return CacheTagInfo(tag, hash);
}

bool GitVersioneer::ReadAttributes(Span<const char> id, FunctionRef<bool(Span<const char> key, Span<const char> value)> func)
{
    GitHash hash = {};
    if (!EncodeHash(id, &hash))
        return false;
    return ReadAttributes(hash, func);
}

bool GitVersioneer::ReadAttributes(const GitHash &hash, FunctionRef<bool(Span<const char> key, Span<const char> value)> func)
{
    Size suffix_len = 2 * hash_len + 1;

    // Try loose files
    for (Span<char> loose_filename: loose_filenames) {
        char *ptr = loose_filename.end() - suffix_len;

        DecodeHash(hash.raw[0], ptr);
        ptr[2] = *K_PATH_SEPARATORS;
        DecodeHash(MakeSpan(hash.raw + 1, hash_len - 1), ptr + 3);

        if (!TestFile(loose_filename.ptr))
            continue;

        return ReadLooseAttributes(loose_filename.ptr, func);
    }

    // Try packed files
    PackLocation location = {};
    if (!FindInIndexes(0, hash, &location))
        return false;

    return ReadPackAttributes(location.idx, location.offset, func);
}

bool GitVersioneer::ReadLooseAttributes(const char *filename, FunctionRef<bool(Span<const char> key, Span<const char> value)> func)
{
    StreamReader st(filename, CompressionType::Zlib);
    LineReader reader(&st);

    Span<char> line = {};

    // Skip NUL character in first line
    if (reader.Next(&line)) {
        Size nul = strnlen(line.ptr, line.len);

        if (nul < line.len) {
            line.ptr += nul + 1;
            line.len -= nul - 1;
        }
    }

    do {
        line.len = strnlen(line.ptr, line.len);

        if (!line.len)
            break;

        Span<const char> value;
        Span<const char> key = TrimStr(SplitStr(line, ' ', &value));
        value = TrimStr(value);

        if (!func(key, value))
            return false;
    } while (reader.Next(&line));

    return true;
}

static bool SeekFile(int fd, int64_t offset)
{
#if defined(_WIN32)
    int64_t ret = _lseeki64(fd, (int64_t)offset, SEEK_SET);
#else
    off_t ret = lseek(fd, (off_t)offset, SEEK_SET);
#endif

    if (ret < 0) {
        LogError("Failed to seek IDX or PACK file: %1", strerror(errno));
        return false;
    }

    return true;
}

static bool ReadSection(int fd, int64_t offset, Size len, void *out_ptr)
{
    if (!SeekFile(fd, offset))
        return false;

#if defined(_WIN32)
    Size read_len = _read(fd, out_ptr, (unsigned int)len);
#else
    Size read_len = K_RESTART_EINTR(read(fd, out_ptr, (size_t)len), < 0);
#endif
    if (read_len < 0)
        return false;
    if (read_len < len) {
        LogError("Truncated data in IDX or PACK file");
        return false;
    }

    return true;
}

bool GitVersioneer::FindInIndexes(Size start_idx, const GitHash &hash, PackLocation *out_location)
{
    for (Size i = 0; i < idx_filenames.len; i++) {
        Size idx = (start_idx + i) % idx_filenames.len;
        int fd = idx_files[idx];

        if (fd < 0) {
            const char *idx_filename = idx_filenames[idx];

            fd = OpenFile(idx_filename, (int)OpenFlag::Read);
            if (fd < 0)
                return false;
            idx_files[idx] = fd;
        }

        IdxHeader header = {};
        if (!ReadSection(fd, 0, K_SIZE(header), &header))
            return false;
        if (BigEndian(header.magic) != 0xFF744F63 || BigEndian(header.version) != 2) {
            LogError("Invalid or unsupported IDX file");
            return false;
        }

        int64_t from = (int64_t)hash_len * (hash.raw[0] ? BigEndian(header.fanout[hash.raw[0] - 1]) : 0);
        int64_t to = (int64_t)hash_len * BigEndian(header.fanout[hash.raw[0]]);
        int64_t total = BigEndian(header.fanout[255]);

        // Load compact names
        HeapArray<uint8_t> names;
        {
            if (to < from) {
                LogError("Invalid IDX file");
                return false;
            } else if (to == from) {
                continue;
            }

            names.AppendDefault(to - from);

            if (!ReadSection(fd, K_SIZE(header) + from, names.len, names.ptr))
                return false;
        }

        // XXX: Switch to binary search
        int64_t name = -1;
        for (int64_t j = 0; j < names.len; j += hash_len) {
            if (!memcmp(names.ptr + j, hash.raw, hash_len)) {
                name = (from + j) / hash_len;
                break;
            }
        }
        if (name < 0)
            continue;

        out_location->idx = idx;

        // Read offset
        {
            int64_t offsets = K_SIZE(header) + (hash_len + 4) * total;

            // Read offset into PACK file
            uint32_t offset4 = 0;
            if (!ReadSection(fd, offsets + 4 * name, 4, &offset4))
                return false;
            offset4 = BigEndian(offset4);

            if (offset4 & 0x80000000u) {
                int64_t idx8 = offset4 & 0x7FFFFFFFu;
                int64_t pos8 = offsets + 4 * total + 8 * idx8;

                int64_t offset8 = 0;
                if (!ReadSection(fd, pos8, 8, &offset8))
                    return false;
                out_location->offset = BigEndian(offset8);
            } else {
                out_location->offset = offset4;
            }
        }

        return true;
    }

    char id[65];
    DecodeHash(MakeSpan(hash.raw, hash_len), id);

    return false;
}

bool GitVersioneer::ReadPackAttributes(Size idx, int64_t offset, FunctionRef<bool(Span<const char> key, Span<const char> value)> func)
{
    int fd = pack_files[idx];

    if (fd < 0) {
        const char *pack_filename = pack_filenames[idx];

        fd = OpenFile(pack_filename, (int)OpenFlag::Read);
        if (fd < 0)
            return false;
        pack_files[idx] = fd;

        // Check PACK header
        PackHeader header = {};
        if (!ReadSection(fd, 0, K_SIZE(header), &header))
            return false;
        if (BigEndian(header.magic) != 0x5041434B || BigEndian(header.version) != 2) {
            LogError("Invalid or unsupported PACK file");
            return false;
        }
    }

    int type = -1;
    HeapArray<uint8_t> obj;
    HeapArray<DeltaInfo> deltas;

    // Stack up deltas until we find a base object
    for (;;) {
        obj.RemoveFrom(0);

        if (!ReadPackObject(fd, offset, &type, &obj))
            return false;

        if (type != 6 && type != 7)
            break;

        Span<const uint8_t> remain = {};

        if (type == 6) { // OBJ_OFS_DELTA
            MemCpy(&offset, obj.ptr, K_SIZE(offset));
            remain = obj.Take(K_SIZE(offset), obj.len - K_SIZE(offset));
        } else if (type == 7) { // OBJ_REF_DELTA
            GitHash hash = {};
            MemCpy(hash.raw, obj.ptr, hash_len);

            PackLocation location = {};
            if (!FindInIndexes(idx, hash, &location))
                return false;
            if (location.idx != idx) [[unlikely]] {
                LogError("Cannot resolve delta with other file");
                return false;
            }
            offset = location.offset;

            remain = obj.Take(hash_len, obj.len - hash_len);
        }

        DeltaInfo *delta = deltas.AppendDefault();

        delta->base_len = ParseVarLength(remain, &remain);
        delta->final_len = ParseVarLength(remain, &remain);
        if (!remain.len) [[unlikely]] {
            LogError("Corrupt object delta");
            return false;
        }
        delta->code.Append(remain);
    }

    // Apply delta instructions
    for (Size i = deltas.len - 1; i >= 0; i--) {
        const DeltaInfo &delta = deltas[i];

        HeapArray<uint8_t> base;
        std::swap(base, obj);

        if (delta.base_len != base.len) [[unlikely]] {
            LogError("Size mismatch in delta object %1 %2 %3", delta.base_len, delta.final_len, base.len);
            return false;
        }

        for (Size j = 0; j < delta.code.len;) {
            uint8_t cmd = delta.code[j++];

            if (cmd & 0x80) {
                int64_t offset = 0;
                Size len = 0;

                if (delta.code.len - i < PopCount((uint32_t)(cmd & 0x7F))) [[unlikely]] {
                    LogError("Corrupt object delta");
                    return false;
                }

                offset |= (cmd & 0x01) ? (delta.code[j++] << 0) : 0;
                offset |= (cmd & 0x02) ? (delta.code[j++] << 8) : 0;
                offset |= (cmd & 0x04) ? (delta.code[j++] << 16) : 0;
                offset |= (cmd & 0x08) ? (delta.code[j++] << 24) : 0;
                len |= (cmd & 0x10) ? (delta.code[j++] << 0) : 0;
                len |= (cmd & 0x20) ? (delta.code[j++] << 8) : 0;
                len |= (cmd & 0x40) ? (delta.code[j++] << 16) : 0;
                len = len ? len : 0x10000;

                if (offset < 0 || offset + len > base.len) [[unlikely]] {
                    LogError("Corrupt object delta");
                    return false;
                }

                obj.Append(base.Take((Size)offset, len));
            } else if (cmd) {
                if (cmd > delta.code.len - j) [[unlikely]] {
                    LogError("Corrupt object delta");
                    return false;
                }

                obj.Append(delta.code.Take(j, cmd));
                j += cmd;
            } else {
                LogError("Invalid delta command");
                return false;
            }
        }

        if (delta.final_len != obj.len) [[unlikely]] {
            LogError("Size mismatch in delta object %1 %2 %3", delta.base_len, delta.final_len, base.len);
            return false;
        }
    }

    if (type >= 1 && type <= 4) {
        Span<const char> remain = obj.As<char>();

        while (remain.len) {
            Span<const char> line = SplitStrLine(remain, &remain);

            if (!line.len)
                break;

            Span<const char> value;
            Span<const char> key = TrimStr(SplitStr(line, ' ', &value));
            value = TrimStr(value);

            if (!func(key, value))
                return false;
        }

        return true;
    } else {
        LogError("Expect commit object, unexpected object 0x%1", FmtHex(type));
        return false;
    }
}

bool GitVersioneer::ReadPackObject(int fd, int64_t offset, int *out_type, HeapArray<uint8_t> *out_obj)
{
    int64_t base = offset;

    int type = 0;
    Size len = 0;
    {
        uint8_t chunk[6] = {};
        if (!ReadSection(fd, offset, K_SIZE(chunk), chunk))
            return false;

        type = (chunk[0] >> 4) & 0x7;
        len = chunk[0] & 0xF;

        Size used = 1;
        if (chunk[0] & 0x80) {
            int shift = 4;
            do {
                len |= (Size)(chunk[used] << shift);
                shift += 7;
            } while ((chunk[used++] & 0x80) && used < K_LEN(chunk));
        }
        offset += used;

        if (used != K_SIZE(chunk) && !SeekFile(fd, offset))
            return false;
    }

    // Deal with delta encoding
    if (type == 6) { // OBJ_OFS_DELTA
        uint8_t chunk[6] = {};
        if (!ReadSection(fd, offset, K_SIZE(chunk), chunk))
            return false;

        Span<const uint8_t> remain;
        int64_t negative = base - ParseVarOffset(chunk, &remain);
        offset += remain.ptr - chunk;

        out_obj->Append(MakeSpan((const uint8_t *)&negative, K_SIZE(negative)));

        if (!SeekFile(fd, offset))
            return false;
    } else if (type == 7) { // OBJ_REF_DELTA
        uint8_t hash[32];
        if (!ReadSection(fd, offset, hash_len, hash))
            return false;
        offset += hash_len;

        out_obj->Append(MakeSpan(hash, hash_len));
    }

    StreamReader reader(fd, "<pack>", CompressionType::Zlib);
    {
        Size prev_len = out_obj->len;
        if (reader.ReadAll(Mebibytes(2), out_obj) < 0)
            return false;
        if (len != out_obj->len - prev_len) [[unlikely]] {
            LogError("Packed object size mismatch");
            return false;
        }
    }
    *out_type = type;

    return true;
}

bool GitVersioneer::ReadPackedRefs(const char *filename)
{
    StreamReader st(filename);
    LineReader reader(&st);

    Span<const char> line = {};
    while (reader.Next(&line)) {
        if (!line.len || ParseHexadecimalChar(line[0]) < 0)
            continue;

        Span<const char> ref = {};
        Span<const char> id = SplitStr(line, ' ', &ref);

        if (StartsWith(ref, "refs/tags/")) {
            if (!CacheTagInfo(ref, id))
                return false;
        } else if (StartsWith(ref, "refs/heads/")) {
            const char *head = DuplicateString(ref, &str_alloc).ptr;

            GitHash hash = {};
            if (!EncodeHash(id, &hash))
                return false;

            ref_map.Set(head, hash);
        }

    }
    if (!reader.IsValid())
        return false;

    return true;
}

bool GitVersioneer::ReadUnpackedRefs(const char *directory)
{
    HeapArray<const char *> filenames;
    if (!EnumerateFiles(directory, nullptr, 3, 4096, &str_alloc, &filenames))
        return false;

    Size prefix_len = strlen(repo_directory) + 1;

    for (const char *filename: filenames) {
        LocalArray<char, 512> buf;
        buf.len = ReadFile(filename, buf.data);
        if (buf.len < 0)
            return false;

        Span<const char> id = TrimStr(buf.As());
        const char *ref = filename + prefix_len;

#if defined(_WIN32)
        char *ptr = (char *)ref;

        for (Size i = 0; ptr[i]; i++) {
            ptr[i] = (ptr[i] == '\\' ? '/' : ptr[i]);
        }
#endif

        if (StartsWith(ref, "refs/tags/") && !CacheTagInfo(ref, id))
            return false;
    }

    return true;
}

bool GitVersioneer::ReadHead(const char *filename)
{
    LocalArray<char, 512> buf;
    buf.len = ReadFile(filename, buf.data);
    if (buf.len < 0)
        return false;

    if (StartsWith(buf, "ref: ")) {
        Span<const char> ref = TrimStr(buf.Take(4, buf.len - 4));

        const char *filename = Fmt(&str_alloc, "%1%/%2", repo_directory, TrimStr(buf.Take(4, buf.len - 4))).ptr;

        if (TestFile(filename)) {
            buf.len = ReadFile(filename, buf.data);
            if (buf.len < 0)
                return false;

            GitHash hash = {};
            if (!EncodeHash(TrimStr(buf.As()), &hash))
                return false;

            commits.Append(hash);
        } else {
            const GitHash *hash = ref_map.Find(ref);

            if (!hash) {
                LogError("Current branch does not seem to contain any commit");
                return false;
            }

            commits.Append(*hash);
        }
    } else {
        GitHash hash = {};
        if (!EncodeHash(TrimStr(buf.As()), &hash))
            return false;

        commits.Append(hash);
    }

    return true;
}

static int ReadUInt16(const uint8_t ptr[2]) { return ((int)ptr[0] << 8) | (int)ptr[1]; }
static int ReadUInt24(const uint8_t ptr[3]) { return ((int)ptr[0] << 16) | ((int)ptr[1] << 8) | (int)ptr[2]; }

bool GitVersioneer::ReadReftables(const char *filename)
{
    HashMap<const char *, const char *> links;

    // Read all tables
    {
        StreamReader st(filename);
        LineReader reader(&st);

        Span<const char> line = {};
        while (reader.Next(&line)) {
            const char *filename = Fmt(&str_alloc, "%1%/reftable%/%2", repo_directory, line).ptr;

            if (TestFile(filename) && !ReadReftable(filename, &links))
                return false;
        }
    }

    // Resolve HEAD
    {
        const GitHash *hash = ref_map.Find("HEAD");

        if (!hash) {
            const char *target = links.FindValue("HEAD", nullptr);

            for (Size i = 0; target && i < 6; i++) {
                hash = ref_map.Find(target);
                if (hash)
                    break;
                target = links.FindValue(target, nullptr);
            }

            if (!hash) {
                LogError("Current branch does not seem to contain any HEAD");
                return false;
            }
        }

        commits.Append(*hash);
    }

    return true;
}

bool GitVersioneer::ReadReftable(const char *filename, HashMap<const char *, const char *> *links)
{
    StreamReader st(filename);

    // Reuse for performance
    HeapArray<uint8_t> buf;
    HeapArray<char> name;

    buf.Reserve(512);
    buf.len = st.ReadFill(buf.TakeAvailable());
    if (buf.len < 0)
        return false;

    // Handle header
    Size block_size;
    Size skip_len;
    {
        if (buf.len < K_SIZE(RefHeader))
            goto error;

        const RefHeader *header = (RefHeader *)buf.ptr;

        if (memcmp(header->magic, "REFT", 4))
            goto error;
        if (header->version == 1) {
            if (hash_len != 20)
                goto error;

            skip_len = K_SIZE(RefHeader);
        } else if (header->version == 2) {
            if (buf.len < K_SIZE(RefHeader) + 4)
                goto error;

            const char *type = (const char *)buf.ptr + K_SIZE(RefHeader);

            if (!memcmp(type, "sha1", 4)) {
                if (hash_len != 20)
                    goto error;
            } else if (!memcmp(type, "s256", 4)) {
                if (hash_len != 32)
                    goto error;
            } else {
                goto error;
            }

            skip_len = K_SIZE(RefHeader) + 4;
        } else {
            goto error;
        }

        block_size = (uint32_t)ReadUInt24(header->block_size);

        if (block_size) {
            if (block_size > (2 << 23))
                goto error;

            buf.Reserve(block_size);
        }
    }

    // Parse ref blocks
    for (;;) {
        if (buf.Available()) {
            Size read = st.ReadFill(buf.TakeAvailable());
            if (read < 0)
                return false;
            buf.len += read;
        }

        if (buf.len <= skip_len + 4)
            goto error;
        if (buf[skip_len] != 'r')
            break;

        Size block_len = ReadUInt24(buf.ptr + skip_len + 1);
        Size use_len = block_size ? block_size : block_len;

        if (buf.len < use_len) {
            if (block_size) {
                if (buf.len < block_len)
                    goto error;

                use_len = block_len;
            } else {
                buf.Grow(use_len - buf.len);

                Size read = st.ReadFill(buf.TakeAvailable());
                if (read < 0)
                    return false;
                buf.len += read;

                if (buf.len < use_len)
                    goto error;
            }
        }
        if (block_len < skip_len + 6 || block_len > buf.len)
            goto error;

        Span<const uint8_t> block = buf.Take(skip_len + 4, block_len - skip_len - 4);

        // Remove restart offsets from the end
        {
            int count = ReadUInt16(block.end() - 2);
            block.len -= 2 + count * 3;

            if (block.len < 0)
                goto error;
        }

        name.len = 0;

        // Parse ref records, consuming block in the process
        while (block.len) {
            Size prefix_len = ParseVarOffset(block, &block);
            Size suffix_len = ParseVarOffset(block, &block);

            int type = (int)(suffix_len & 0x7);
            suffix_len >>= 3;

            if (prefix_len > name.len || suffix_len >= block.len)
                goto error;

            name.len = prefix_len;
            name.Append(MakeSpan((const char *)block.ptr, suffix_len));
            name.Grow(1);
            name.ptr[name.len] = 0;

            block = block.Take((Size)suffix_len, block.len - (Size)suffix_len);

            // Skip update index
            ParseVarOffset(block, &block);

            if (type == 0) {
                GitHash *ptr = ref_map.Find(name.ptr);

                if (ptr) {
                    if (StartsWith(name, "refs/tags/")) {
                        LocalArray<const char *, 8> *tags = hash_map.Find(*ptr);

                        if (tags) {
                            Size j = 0;
                            for (Size i = 0; i < tags->len; i++) {
                                (*tags)[j] = (*tags)[i];
                                j += !TestStr((*tags)[i], name);
                            }
                            tags->len = j;
                        }
                    }

                    ref_map.Remove(ptr);
                }

                links->Remove(name.ptr);
            } else if (type == 1 || type == 2) {
                Size len = type * hash_len;
                if (len > block.len)
                    goto error;

                GitHash hash = {};
                MemCpy(hash.raw, block.ptr, hash_len);

                if (StartsWith(name, "refs/tags/")) {
                    if (!CacheTagInfo(name, hash))
                        return false;
                } else {
                    const char *name2 = DuplicateString(name, &str_alloc).ptr;
                    ref_map.Set(name2, hash);
                }

                links->Remove(name.ptr);

                block = block.Take(len, block.len - len);
            } else if (type == 3) {
                Size len = ParseVarOffset(block, &block);
                if (len > block.len)
                    goto error;

                const char *from = DuplicateString(name, &str_alloc).ptr;
                const char *target = DuplicateString(block.Take(0, len).As<const char>(), &str_alloc).ptr;

                ref_map.Remove(name.ptr);
                links->Set(from, target);

                block = block.Take(len, block.len - len);
            } else {
                goto error;
            }
        }

        if (buf.len > use_len) {
            MemMove(buf.ptr, buf.ptr + use_len, buf.len - use_len);
        }
        buf.len -= use_len;

        skip_len = 0;
    }

    return true;

error:
    LogError("Failed to parse reftable '%1'", filename);
    return false;
}

}
