// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#pragma once

namespace K {

struct AbiQuirkRules {
    bool sign_extend_uint32;
    bool nan_boxed_float32;
};

#if __riscv_xlen == 64 || defined(__loongarch64)

static constexpr AbiQuirkRules AbiQuirks = {
    .sign_extend_uint32 = true,
    .nan_boxed_float32 = true
};

#else

static constexpr AbiQuirkRules AbiQuirks = {
    .sign_extend_uint32 = false,
    .nan_boxed_float32 = false
};

#endif

}
