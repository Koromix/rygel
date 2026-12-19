// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#pragma once

#include "lib/native/base/base.hh"

namespace K {

union GitHash {
    uint8_t raw[32] = {};
    uint64_t u64;

    uint64_t Hash() const { return u64; }

    bool operator==(const GitHash &other) const { return !memcmp(raw, other.raw, K_SIZE(raw)); }
    bool operator!=(const GitHash &other) const { return !(*this == other); }
};

class GitVersioneer {
    struct PackLocation {
        Size idx;
        int64_t offset;
    };

    const char *repo_directory = nullptr;
    Size hash_len = 20;

    // Prepared stuff
    HashMap<const char *, GitHash> ref_map;
    HashMap<GitHash, LocalArray<const char *, 8>> hash_map;
    HashMap<Span<const char>, int64_t> prefix_map;
    HeapArray<const char *> idx_filenames;
    HeapArray<const char *> pack_filenames;

    // Descriptor cache
    HeapArray<int> idx_files;
    HeapArray<int> pack_files;

    // Already known commit IDs
    HeapArray<GitHash> commits;

    // Reuse for performance
    HeapArray<Span<char>> loose_filenames;

    BlockAllocator str_alloc;

public:
    int64_t max_delta_date = 14 * 86400000ll;
    Size max_delta_count = 2000;

    ~GitVersioneer();

    static bool IsAvailable();

    bool Prepare(const char *root_directory);

    bool IsValid() const { return commits.len; }

    // String remains valid until object is destroyed
    const char *Version(Span<const char> key, Allocator *alloc);

private:
    bool CacheTagInfo(Span<const char> tag, const GitHash &id);
    bool CacheTagInfo(Span<const char> tag, Span<const char> id);

    bool ReadAttributes(Span<const char> id, FunctionRef<bool(Span<const char> key, Span<const char> value)> func);
    bool ReadAttributes(const GitHash &hash, FunctionRef<bool(Span<const char> key, Span<const char> value)> func);

    bool ReadLooseAttributes(const char *filename, FunctionRef<bool(Span<const char> key, Span<const char> value)> func);

    bool FindInIndexes(Size start_idx, const GitHash &hash, PackLocation *out_location);
    bool ReadPackAttributes(Size idx, int64_t offset, FunctionRef<bool(Span<const char> key, Span<const char> value)> func);
    bool ReadPackObject(int fd, int64_t offset, int *out_type, HeapArray<uint8_t> *out_obj);

    bool ReadPackedRefs(const char *filename);
    bool ReadUnpackedRefs(const char *directory);
    bool ReadHead(const char *filename);

    bool ReadReftables(const char *filename);
    bool ReadReftable(const char *filename, HashMap<const char *, const char *> *links);
};

}
