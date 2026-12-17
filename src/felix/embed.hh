// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#pragma once

#include "lib/native/base/base.hh"

namespace K {

struct EmbedAsset {
    const char *name;
    CompressionType compression_type;

    const char *src_filename;
};

struct EmbedAssetSet {
    HeapArray<EmbedAsset> assets;
    BlockAllocator str_alloc;
};

enum class EmbedFormat {
    C,
    Json
};
static const char *const EmbedFormatNames[] = {
    "C",
    "Json"
};

enum class EmbedFlag {
    MaxCompression = 1 << 0,
    UseEmbed = 1 << 1,
    UseLiterals = 1 << 2,
    NoSymbols = 1 << 3,
    NoArray = 1 << 4
};
static const char *const EmbedFlagNames[] = {
    "MaxCompression",
    "UseEmbed",
    "UseLiterals",
    "NoSymbols",
    "NoArray"
};

bool ResolveAssets(Span<const char *const> filenames, int strip_count, CompressionType compression_type, EmbedAssetSet *out_set);
bool PackAssets(Span<const EmbedAsset> assets, EmbedFormat format, unsigned int flags, const char *output_path);

}
