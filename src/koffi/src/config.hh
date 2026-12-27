// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#pragma once

#include "lib/native/base/base.hh"

namespace K {

#if defined(UNITY_BUILD)
    #define INLINE_UNITY K_FORCE_INLINE
#else
    #define INLINE_UNITY
#endif

static const Size DefaultSyncStackSize = Mebibytes(2);
static const Size DefaultSyncHeapSize = Mebibytes(1);
static const Size DefaultAsyncStackSize = Kibibytes(128);
static const Size DefaultAsyncHeapSize = Kibibytes(128);
static const int DefaultResidentAsyncPools = 8;
static const int DefaultMaxAsyncCalls = 256;
static const Size DefaultMaxTypeSize = Mebibytes(64);
static const int DefaultVariadicCacheEntries = 8;

static const int MaxResidentAsyncPools = 32;
static const int MaxAsyncCalls = 4096;
static const Size MaxParameters = 64;
static const Size MaxTrampolines = 8192;
static const Size MaxDirectCallSize = 12;
static const Size MaxTypeScratchSize = 128;
static const int MaxVariadicCacheEntries = 32;

static const int CallbackScopeBatchSize = 32;
static const Size UnusedStackBytes = 64;

}
