// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#pragma once

#include "lib/native/base/base.hh"

namespace K {

struct InstanceData;
struct FunctionInfo;
struct OpData;

struct AbiQuirkRules {
    bool sign_extend_uint32;
};

#if __riscv_xlen == 64 || defined(__loongarch64)

static constexpr AbiQuirkRules AbiQuirks = {
    .sign_extend_uint32 = true
};

#else

static constexpr AbiQuirkRules AbiQuirks = {
    .sign_extend_uint32 = false
};

#endif

Size AnalyseFunction(InstanceData *instance, const FunctionInfo *func, HeapArray<OpData> *out_sync, const char **out_decorated = nullptr);

}
