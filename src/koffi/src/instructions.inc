// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#if !defined(INSTRUCTION)
    #error Please define INSTRUCTION() before including primitives.inc
#endif

#define PRIMITIVE(Name) INSTRUCTION(Push ## Name)
#include "primitives.inc"
INSTRUCTION(PushAggregateReg)
INSTRUCTION(PushAggregatePair)
INSTRUCTION(PushAggregateSplit)
INSTRUCTION(PushAggregateMem)

// Optimized routines selected by interp.cc, don't pick them in ABI code
INSTRUCTION(PushStringFast)
INSTRUCTION(PushPointerFast)

// Encode structs with JS wrapper
INSTRUCTION(PushBufferReg)
INSTRUCTION(PushBufferPair)
INSTRUCTION(PushBufferSplit)
INSTRUCTION(PushBufferMem)

INSTRUCTION(ConfigRelay)

#define PRIMITIVE(Name) INSTRUCTION(Run ## Name)
#include "primitives.inc"
INSTRUCTION(RunAggregateG)
INSTRUCTION(RunAggregateF)
INSTRUCTION(RunAggregateD)
INSTRUCTION(RunAggregateGG)
INSTRUCTION(RunAggregateDD)
INSTRUCTION(RunAggregateGD)
INSTRUCTION(RunAggregateDG)
INSTRUCTION(RunAggregateHfa)
INSTRUCTION(RunAggregateMem)
#define PRIMITIVE(Name) INSTRUCTION(Run ## Name ## X)
#include "primitives.inc"
INSTRUCTION(RunAggregateGX)
INSTRUCTION(RunAggregateFX)
INSTRUCTION(RunAggregateDX)
INSTRUCTION(RunAggregateGGX)
INSTRUCTION(RunAggregateDDX)
INSTRUCTION(RunAggregateGDX)
INSTRUCTION(RunAggregateDGX)
INSTRUCTION(RunAggregateHfaX)
INSTRUCTION(RunAggregateMemX)

// Optimized 1-to-1 routines
INSTRUCTION(Int8ToInt8)
INSTRUCTION(UInt8ToUInt8)
INSTRUCTION(Int16ToInt16)
INSTRUCTION(UInt16ToUInt16)
INSTRUCTION(Int32ToInt32)
INSTRUCTION(UInt32ToUInt32)
INSTRUCTION(Int64ToInt64)
INSTRUCTION(UInt64ToUInt64)
INSTRUCTION(Float32ToFloat32)
INSTRUCTION(Float64ToFloat64)
INSTRUCTION(Int64ToFloat64)
INSTRUCTION(Float64ToInt64)
INSTRUCTION(Int32ToFloat32)
INSTRUCTION(Float32ToInt32)
INSTRUCTION(Int64ToFloat32)
INSTRUCTION(Float32ToInt64)
INSTRUCTION(Int32ToFloat64)
INSTRUCTION(Float64ToInt32)
INSTRUCTION(StringToInt32)
INSTRUCTION(Int32ToString)
INSTRUCTION(PointerToInt32)
INSTRUCTION(Int32ToPointer)

// Return conversion through JS wrapper
INSTRUCTION(RunBufferG)
INSTRUCTION(RunBufferF)
INSTRUCTION(RunBufferD)
INSTRUCTION(RunBufferGG)
INSTRUCTION(RunBufferDD)
INSTRUCTION(RunBufferGD)
INSTRUCTION(RunBufferDG)
INSTRUCTION(RunBufferHfa)
INSTRUCTION(RunBufferMem)
INSTRUCTION(RunBufferGX)
INSTRUCTION(RunBufferFX)
INSTRUCTION(RunBufferDX)
INSTRUCTION(RunBufferGGX)
INSTRUCTION(RunBufferDDX)
INSTRUCTION(RunBufferGDX)
INSTRUCTION(RunBufferDGX)
INSTRUCTION(RunBufferHfaX)
INSTRUCTION(RunBufferMemX)

INSTRUCTION(Yield)

INSTRUCTION(CallG)
INSTRUCTION(CallF)
INSTRUCTION(CallD)
INSTRUCTION(CallGG)
INSTRUCTION(CallDD)
INSTRUCTION(CallGD)
INSTRUCTION(CallDG)
INSTRUCTION(CallHfa)
INSTRUCTION(CallMem)
INSTRUCTION(CallGX)
INSTRUCTION(CallFX)
INSTRUCTION(CallDX)
INSTRUCTION(CallGGX)
INSTRUCTION(CallDDX)
INSTRUCTION(CallGDX)
INSTRUCTION(CallDGX)
INSTRUCTION(CallHfaX)
INSTRUCTION(CallMemX)

#define PRIMITIVE(Name) INSTRUCTION(Return ## Name)
#include "primitives.inc"
INSTRUCTION(ReturnAggregateReg)
INSTRUCTION(ReturnAggregateMem)

#undef INSTRUCTION
