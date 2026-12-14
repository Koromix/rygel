#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

const koffi = require('..');
const assert = require('node:assert');
const path = require('node:path');
const util = require('node:util');
const { cnoke } = require('./package.json');

let node_major = parseInt(process.versions.node, 10);
let allow_slow = !process.argv.slice(2).includes('--no_slow');
let test_view = !process.argv.slice(2).includes('--no_view');

// We need to change this on Windows because the DLL CRT might
// not (probably not) match the one used by Node.js!
let free_ptr = koffi.free;

const StrFree = koffi.disposable('str', ptr => free_ptr(ptr));
const Str16Free = koffi.disposable('str16_free', koffi.types.str16, ptr => free_ptr(ptr));
const WideStrFree = koffi.disposable(null, 'wchar_t *', ptr => free_ptr(ptr));

const Pack1 = koffi.struct('Pack1', {
    a: 'int'
});
const Pack2 = koffi.struct('Pack2', {
    a: 'int',
    b: 'int'
});
const Pack3 = koffi.struct('Pack3', {
    a: 'int',
    b: 'int',
    c: 'int'
});

const Float1 = koffi.struct('Float1', {
    f: 'float'
})
const Float2 = koffi.struct('Float2', {
    a: 'float',
    b: 'float'
});
const Float3 = koffi.struct('Float3', {
    a: 'float',
    b: 'float[2]'
});
const Float2B = koffi.struct('Float2B', {
    ff: koffi.array('float', 2, 'Array')
});
const Float2C = koffi.struct('Float2C', {
    ff: koffi.array('float', 2, 'Typed')
});
const Float4B = koffi.struct('Float4B', {
    ff: koffi.array('float', 4, 'Array')
});
const Float4C = koffi.struct('Float4C', {
    ff: koffi.array('float', 4, 'Typed')
});

const Double2 = koffi.struct('Double2', {
    a: 'double',
    b: 'double'
});
const Double3 = koffi.struct('Double3', {
    a: 'double',
    s: koffi.struct({
        b: 'double',
        c: 'double'
    })
});

const FloatInt = koffi.struct('FloatInt', {
    f: 'float',
    i: 'int'
});
const IntFloat = koffi.struct('IntFloat', {
    i: 'int',
    f: 'float'
});

const MixedFloat = koffi.struct('MixedFloat', {
    i: 'int',
    f: 'float',
    ff: 'float[2]'
});
const BoolInt = koffi.struct('BoolInt', {
    b: 'bool',
    i: 'int'
});
const MixedInts = koffi.struct('MixedInts', {
    b: 'bool',
    i: 'int64_t',
    u: 'uint64_t'
});

const BFG = koffi.struct('BFG', {
    a: 'int8_t',
    e: [8, 'short'],
    b: 'int64_t',
    c: 'char',
    d: 'const char *',
    inner: koffi.struct({
        f: 'float',
        g: 'double'
    })
});
const PackedBFG = koffi.pack('PackedBFG', {
    a: 'int8_t',
    b: 'int64_t',
    c: 'char',
    d: 'char *',
    e: 'short',
    inner: koffi.pack(null, {
        f: 'float',
        g: 'double'
    })
});
const AliasBFG = koffi.alias('AliasBFG', PackedBFG);

const FixedString = koffi.struct('FixedString', {
    buf: koffi.array('int8', 64)
});
const FixedString2 = koffi.struct('FixedString2', {
    buf: koffi.array('char', 64)
});
const FixedString3 = koffi.struct('FixedString3', {
    buf: koffi.array('int8', 64, 'Buffer')
});

const FixedWide = koffi.struct('FixedWide', {
    buf: koffi.array('char16', 64, 'Typed')
});
const FixedWide2 = koffi.struct('FixedWide2', {
    buf: koffi.array('char16', 64)
});

const SingleU32 = koffi.struct('SingleU32', { v: 'uint32_t' });
const SingleU64 = koffi.struct('SingleU64', { v: 'uint64_t' });
const SingleI64 = koffi.struct('SingleI64', { v: 'int64_t' });

const IntContainer = koffi.struct('IntContainer', {
    values: koffi.array('int', 16),
    len: 'int'
});

const StrStruct = koffi.struct('StrStruct', {
    str: 'str',
    str16: koffi.types.string16
});

const EndianInts = koffi.struct('EndianInts', {
    i16le: 'int16_le_t',
    i16be: 'int16_be_t',
    u16le: 'uint16_le_t',
    u16be: 'uint16_be_t',
    i32le: 'int32_le_t',
    i32be: 'int32_be_t',
    u32le: 'uint32_le_t',
    u32be: 'uint32_be_t',
    i64le: 'int64_le_t',
    i64be: 'int64_be_t',
    u64le: 'uint64_le_t',
    u64be: 'uint64_be_t'
});

const BigText = koffi.struct('BigText', {
    text: koffi.array('uint8_t', 262145)
});

const BufferInfo = koffi.struct('BufferInfo', {
    len: 'int',
    _: 'int', // dummy
    ptr: 'uint8_t *'
});

const BinaryIntFunc = koffi.proto('int BinaryIntFunc(int a, int b)');
const VariadicIntFunc = koffi.proto('int VariadicIntFunc(int n, ...)');

const OpaqueStruct = koffi.opaque('OpaqueStruct');

const VariableArray = koffi.struct('VariableArray', {
    len: 'int',
    values: koffi.array('int', 'len', 16)
});

const DynamicArray = koffi.struct('DynamicArray', {
    len: 'int',
    ptr: koffi.pointer(null, 'int', 'len')
});

const Enum1 = koffi.enumeration('Enum1', { A: 0, B: 42 });
const Enum2 = koffi.enumeration('Enum2', { A: -1, B: 2147483647 });

main();

async function main() {
    try {
        await test();
        console.log('Success!');
    } catch (err) {
        console.error(err);
        process.exit(1);
    }
}

async function test() {
    let lib_filename = path.join(__dirname, cnoke.output, 'sync' + koffi.extension);
    let lib = koffi.load(lib_filename);

    const CallFree = lib.func('void CallFree(void *ptr)');
    const GetMinusOne1 = lib.func('int8_t GetMinusOne1(void)');
    const GetMinusOne2 = lib.func('int16_t GetMinusOne2(void)');
    const GetMinusOne4 = lib.func('int32_t GetMinusOne4(void)');
    const GetMinusOne8 = lib.func('int64_t GetMinusOne8(void *dummy)');
    const FillPack1 = lib.func('FillPack1', 'void', ['int', koffi.out(koffi.pointer(Pack1))]);
    const RetPack1 = lib.func('RetPack1', Pack1, ['int']);
    const AddPack1 = lib.fastcall('AddPack1', 'void', ['int', koffi.inout(koffi.pointer(Pack1))]);
    const FillPack2 = lib.func('FillPack2', 'void', ['int', 'int', koffi.out(koffi.pointer(Pack2))]);
    const RetPack2 = lib.func('RetPack2', Pack2, ['int', 'int']);
    const AddPack2 = lib.fastcall('AddPack2', 'void', ['int', 'int', koffi.inout(koffi.pointer(Pack2))]);
    const FillPack3 = lib.func('FillPack3', 'void', ['int', 'int', 'int', koffi.out(koffi.pointer(Pack3))]);
    const RetPack3 = lib.func('RetPack3', Pack3, ['int', 'int', 'int']);
    const AddPack3 = lib.func('__fastcall', 'AddPack3', 'void', ['int', 'int', 'int', koffi.inout(koffi.pointer(Pack3))]);
    const PackFloat1 = lib.func('Float1 PackFloat1(float f, _Out_ Float1 *out)');
    const ThroughFloat1 = lib.func('Float1 ThroughFloat1(Float1 f1)');
    const PackFloat2 = lib.func('Float2 PackFloat2(float a, float b, _Out_ Float2 *out)');
    const ThroughFloat2 = lib.func('Float2 ThroughFloat2(Float2 f2)');
    const ThroughFloat2Odd = lib.func('Float2 ThroughFloat2Odd(float a, float b, float c, float d, float e, float f, float g, float h, float i, Float2 f2)');
    const PackFloat3 = lib.func('Float3 PackFloat3(float a, float b, float c, _Out_ Float3 *out)');
    const ThroughFloat3 = lib.func('Float3 ThroughFloat3(Float3 f3)');
    const PackFloat2B = lib.func('Float2B PackFloat2B(float a, float b, _Out_ Float2B *out)');
    const ThroughFloat2B = lib.func('Float2B ThroughFloat2B(Float2B f2)');
    const PackFloat2C = lib.func('Float2C PackFloat2B(float a, float b, _Out_ Float2C *out)');
    const ThroughFloat2C = lib.func('Float2C ThroughFloat2B(Float2C f2)');
    const PackDouble2 = lib.func('Double2 PackDouble2(double a, double b, _Out_ Double2 *out)');
    const PackDouble3 = lib.func('Double3 PackDouble3(double a, double b, double c, _Out_ Double3 *out)');
    const ThroughDouble3 = lib.func('Double3 ThroughDouble3(Double3 d3)');
    const ReverseFloatInt = lib.func('IntFloat ReverseFloatInt(FloatInt sfi)');
    const ReverseIntFloat = lib.func('FloatInt ReverseIntFloat(IntFloat sif)');
    const ConcatenateToInt1 = lib.func('ConcatenateToInt1', 'int64_t', Array(12).fill('int8_t'));
    const ConcatenateToInt4 = lib.func('ConcatenateToInt4', 'int64_t', Array(12).fill('int32_t'));
    const ConcatenateToInt8 = lib.func('ConcatenateToInt8', 'int64_t', Array(12).fill('int64_t'));
    const ConcatenateToStr1 = lib.func('ConcatenateToStr1', 'str', [...Array(8).fill('int8_t'), koffi.struct('IJK1', { i: 'int8_t', j: 'int8_t', k: 'int8_t' }), 'int8_t']);
    const ConcatenateToStr4 = lib.func('ConcatenateToStr4', 'str', [...Array(8).fill('int32_t'), koffi.pointer(koffi.struct('IJK4', { i: 'int32_t', j: 'int32_t', k: 'int32_t' })), 'int32_t']);
    const ConcatenateToStr8 = lib.func('ConcatenateToStr8', 'str', [...Array(8).fill('int64_t'), koffi.struct('IJK8', { i: 'int64_t', j: 'int64_t', k: 'int64_t' }), 'int64_t']);
    const MakeBFG = lib.func('BFG __stdcall MakeBFG(_Out_ BFG *p, int x, double y, const char *str)');
    const MakePackedBFG = lib.func('AliasBFG __fastcall MakePackedBFG(int x, double y, _Out_ PackedBFG *p, const char *str)');
    const MakePolymorphBFG = lib.func('void MakePolymorphBFG(int type, int x, double y, const char *str, _Out_ void *p)');
    const ReturnBigString = process.platform == 'win32' ?
                            lib.stdcall(1, koffi.disposable('str', CallFree), ['str']) :
                            lib.func('const char *! __stdcall ReturnBigString(const char *str)');
    const PrintFmt = lib.func('PrintFmt', StrFree, ['const char *', '...']);
    const PrintFmtWide = lib.func('PrintFmtWide', WideStrFree, ['const wchar_t *', '...']);
    const Concat16 = lib.func('str16_free Concat16(const char16_t *str1, const char16_t *str2)');
    const Concat16Out1 = lib.func('void Concat16Out(const char16_t *str1, const char16_t *str2, _Out_ const str16_free *)');
    const Concat16Out2 = lib.func('Concat16Out', 'void', [koffi.pointer('char16_t'), koffi.pointer('char16_t'), koffi.out(koffi.pointer(Str16Free))]);
    const ReturnFixedStr = lib.func('FixedString ReturnFixedStr(FixedString str)');
    const ReturnFixedStr2 = lib.func('FixedString2 ReturnFixedStr(FixedString2 str)');
    const ReturnFixedStr3 = lib.func('FixedString3 ReturnFixedStr(FixedString3 str)');
    const ReturnFixedWide = lib.func('FixedWide ReturnFixedWide(FixedWide str)');
    const ReturnFixedWide2 = lib.func('FixedWide2 ReturnFixedWide(FixedWide2 str)');
    const ThroughUInt32UU = lib.func('uint32_t ThroughUInt32UU(uint32_t v)');
    const ThroughUInt32SS = lib.func('SingleU32 ThroughUInt32SS(SingleU32 s)');
    const ThroughUInt32SU = lib.func('SingleU32 ThroughUInt32SU(uint32_t v)');
    const ThroughUInt32US = lib.func('uint32_t ThroughUInt32US(SingleU32 s)');
    const ThroughUInt64UU = lib.func('uint64_t ThroughUInt64UU(uint64_t v)');
    const ThroughUInt64SS = lib.func('SingleU64 ThroughUInt64SS(SingleU64 s)');
    const ThroughUInt64SU = lib.func('SingleU64 ThroughUInt64SU(uint64_t v)');
    const ThroughUInt64US = lib.func('uint64_t ThroughUInt64US(SingleU64 s)');
    const ThroughInt64II = lib.func('int64_t ThroughInt64II(int64_t v)');
    const ThroughInt64SS = lib.func('SingleI64 ThroughInt64SS(SingleI64 s)');
    const ThroughInt64SI = lib.func('SingleI64 ThroughInt64SI(int64_t v)');
    const ThroughInt64IS = lib.func('int64_t ThroughInt64IS(SingleI64 s)');
    const ArrayToStruct = lib.func('IntContainer ArrayToStruct(int *ptr, int len)');
    const FillRange = lib.func('void FillRange(int init, int step, _Out_ int *out, int len)');
    const MultiplyIntegers = lib.func('void MultiplyIntegers(int multiplier, _Inout_ int *values, int len)');
    const ThroughStr = lib.func('str ThroughStr(StrStruct s)');
    const ThroughStr16 = lib.func('str16 ThroughStr16(StrStruct s)');
    const ReverseBytes = lib.func('void ReverseBytes(_Inout_ void *array, int)');
    const CopyEndianInts1 = lib.func('void CopyEndianInts1(EndianInts ints, _Out_ uint8_t *buf)');
    const CopyEndianInts2 = lib.func('void CopyEndianInts2(int16_le_t i16le, int16_be_t i16be, uint16_le_t u16le, uint16_be_t u16be, ' +
                                                          'int32_le_t i32le, int32_be_t i32be, uint32_le_t u32le, uint32_be_t u32be, ' +
                                                          'int64_le_t i64le, int64_be_t i64be, uint64_le_t u64le, uint64_be_t u64be, ' +
                                                          '_Out_ void *out)');
    const ReturnEndianInt2SL = lib.func('int16_le_t ReturnEndianInt2(int16_be_t v)');
    const ReturnEndianInt2SB = lib.func('int16_be_t ReturnEndianInt2(int16_le_t v)');
    const ReturnEndianInt2UL = lib.func('uint16_le_t ReturnEndianInt2(uint16_be_t v)');
    const ReturnEndianInt2UB = lib.func('uint16_be_t ReturnEndianInt2(uint16_le_t v)');
    const ReturnEndianInt4SL = lib.func('int32_le_t ReturnEndianInt4(int32_be_t v)');
    const ReturnEndianInt4SB = lib.func('int32_be_t ReturnEndianInt4(int32_le_t v)');
    const ReturnEndianInt4UL = lib.func('uint32_le_t ReturnEndianInt4(uint32_be_t v)');
    const ReturnEndianInt4UB = lib.func('uint32_be_t ReturnEndianInt4(uint32_le_t v)');
    const ReturnEndianInt8SL = lib.func('int64_le_t ReturnEndianInt8(int64_be_t v)');
    const ReturnEndianInt8SB = lib.func('int64_be_t ReturnEndianInt8(int64_le_t v)');
    const ReturnEndianInt8UL = lib.func('uint64_le_t ReturnEndianInt8(uint64_be_t v)');
    const ReturnEndianInt8UB = lib.func('uint64_be_t ReturnEndianInt8(uint64_le_t v)');
    const ReverseBigText = lib.func('BigText ReverseBigText(BigText buf)');
    const UpperCaseStrAscii = lib.func('size_t UpperCaseStrAscii(const char *str, _Out_ char *out)');
    const UpperCaseStrAscii16 = lib.func('size_t UpperCaseStrAscii16(const char16_t *str16, _Out_ char16_t *out)');
    const UpperCaseStrAscii32 = lib.func('size_t UpperCaseStrAscii32(const char32_t *str32, _Out_ char32_t *out)');
    const UpperToInternalBuffer1 = lib.func('void UpperToInternalBuffer(const char *str, _Out_ char **ptr)');
    const UpperToInternalBuffer2 = lib.func('void UpperToInternalBuffer(const char *str, _Out_ uint8_t **ptr)');
    const ChangeDirectory = lib.func('void ChangeDirectory(const char *dirname)');
    const ComputeLengthUntilNulV = lib.func('int ComputeLengthUntilNul(void *ptr)');
    const ComputeLengthUntilNulB = lib.func('int ComputeLengthUntilNul(int8_t *ptr)');
    const ComputeLengthUntilNul16 = lib.func('int ComputeLengthUntilNul16(int16_t *ptr)');
    const ReverseStringVoid = lib.func('void ReverseStringVoid(_Inout_ void *ptr)');
    const ReverseString16Void = lib.func('void ReverseString16Void(_Inout_ void *ptr)');
    const GetBinaryIntFunction = lib.func('BinaryIntFunc *GetBinaryIntFunction(const char *name)');
    const GetVariadicIntFunction = lib.func('VariadicIntFunc *GetVariadicIntFunction(const char *name)');
    const FillBufferDirect = lib.func('void FillBufferDirect(BufferInfo info, int c)');
    const FillBufferIndirect = lib.func('void FillBufferIndirect(const BufferInfo *info, int c)');
    const FillBuffer = lib.func('void FillBuffer(void *ptr, int c, size_t len)');
    const GetLatin1String = lib.func('const uint8_t *GetLatin1String()');
    const BoolToInt = lib.func('int BoolToInt(bool a)');
    const BoolToMask12 = lib.func('unsigned int BoolToMask12(bool a, bool b, bool c, bool d, bool e, bool f,' +
                                                            'bool g, bool h, bool i, bool j, bool k, bool l)');
    const IfElseInt = lib.func('int IfElseInt(bool cond, int a, int b)');
    const IfElseStr = lib.func('const char *IfElseStr(const char *a, const char *b, bool cond)');
    const sym_int = lib.symbol('sym_int', 'int');
    const sym_str = lib.symbol('sym_str', 'const char *');
    const sym_int3 = lib.symbol('sym_int3', 'int [ 3 ]');
    const GetSymbolInt = lib.func('int GetSymbolInt()');
    const GetSymbolStr = lib.func('const char *GetSymbolStr()');
    const GetSymbolInt3 = lib.func('void GetSymbolInt3(_Out_ int *out)');
    const WriteConfigure16 = lib.func('void WriteConfigure16(char16_t *buf, int size)');
    const WriteString16 = lib.func('void WriteString16(const char16_t *str)');
    const WriteConfigure32 = lib.func('void WriteConfigure32(char32_t *buf, int size)');
    const WriteString32 = lib.func('void WriteString32(const char32_t *str)');
    const ReturnBool = lib.func('bool ReturnBool(int value)');
    const ComputeWideLength = lib.func('int ComputeWideLength(const wchar_t *str)');
    const FillOpaqueStruct = lib.func('void FillOpaqueStruct(unsigned int value, _Out_ OpaqueStruct *opaque)');
    const InitVariableArray = lib.func('void InitVariableArray(_Out_ VariableArray *arr, int len, int start, int step)');
    const MultArray = lib.func('void MultArray(_Inout_ VariableArray *arr, int mult)');
    const InitDynamicArray = lib.func('void InitDynamicArray(_Inout_ DynamicArray *arr, int start, int step)');
    const ReturnEnumValue = lib.func('int ReturnEnumValue(Enum1 e)');
    const GetEnumPrimitive1 = lib.func('const char *GetEnumPrimitive1()');
    const GetEnumPrimitive2 = lib.func('const char *GetEnumPrimitive2()');
    const GetEnumPrimitive3 = lib.func('const char *GetEnumPrimitive3()');
    const GetEnumPrimitive4 = lib.func('const char *GetEnumPrimitive4()');
    const GetEnumPrimitive5 = lib.func('const char *GetEnumPrimitive5()');
    const StringLength = lib.func('size_t StringLength(const char *str)');
    const StringLength16 = lib.func('size_t StringLength16(const char16_t *str)');
    const ConcatMany1 = lib.func('const char *! ConcatMany(const char **strings, size_t count)');
    const ConcatMany2 = lib.func('const char *! ConcatMany(void **strings, size_t count)');
    const SumInts = lib.func('int SumInts(int a, int b, int c, int d, int e, int f)');
    const SumBools = lib.func('int SumBools(bool a, bool b, bool c, bool d, bool e, bool f)');
    const CopyEndian16A = lib.func('void CopyBuffer(int16_be_t *in, int len, _Out_ int16_le_t *out)');
    const CopyEndian16B = lib.func('void CopyBuffer(int16_le_t *in, int len, _Out_ int16_be_t *out)');
    const CopyEndian32A = lib.func('void CopyBuffer(int32_be_t *in, int len, _Out_ int32_le_t *out)');
    const CopyEndian32B = lib.func('void CopyBuffer(int32_le_t *in, int len, _Out_ int32_be_t *out)');
    const CopyEndian64A = lib.func('void CopyBuffer(int64_be_t *in, int len, _Out_ int64_le_t *out)');
    const CopyEndian64B = lib.func('void CopyBuffer(int64_le_t *in, int len, _Out_ int64_be_t *out)');
    const ReverseAndSumBE = lib.func('int32_t ReverseAndSum(_Inout_ int32_be_t *ptr, int len)');
    const AllocStack = lib.func('int AllocStack(int len)');
    const Int8ToDouble = lib.func('double Int8ToDouble(int8_t v);');
    const UInt8ToDouble = lib.func('double UInt8ToDouble(uint8_t v);');
    const Int16ToDouble = lib.func('double Int16ToDouble(int16_t v);');
    const UInt16ToDouble = lib.func('double UInt16ToDouble(uint16_t v);');
    const Int32ToDouble = lib.func('double Int32ToDouble(int32_t v);');
    const UInt32ToDouble = lib.func('double UInt32ToDouble(uint32_t v);');
    const IsMaxUInt32 = lib.func('bool IsMaxUInt32(uint32_t x)');
    const GreaterThanInt32Max = lib.func('bool GreaterThanInt32Max(uint32_t x)');
    const AddFloat2Multi = lib.func('Float2 AddFloat2Multi(Float2 a, float mult, Float2 b)');
    const AddDouble2Multi = lib.func('Double2 AddDouble2Multi(Double2 a, double mult, Double2 b)');
    const ConcatenateIJK4 = lib.func('ConcatenateIJK4', 'str', ['int32_t', 'int32_t', 'int32_t', koffi.resolve('IJK4')]);
    const Delete = lib.func('Float2 delete(Float2 f2)');
    const ThroughFloat4B = lib.func('Float4B ThroughFloat4B(Float4B f4)');
    const ThroughFloat4C = lib.func('Float4C ThroughFloat4B(Float4C f4)');
    const ThroughMixedFloat = lib.func('MixedFloat ThroughMixedFloat(MixedFloat s)');
    const ThroughBoolInt = lib.func('BoolInt ThroughBoolInt(BoolInt s)');
    const ThroughMixedInts = lib.func('MixedInts ThroughMixedInts(MixedInts s)');
    const MulFloatScalar = lib.func('double MulFloatScalar(float x)');
    const MulFloat1Member = lib.func('double MulFloat1Member(Float1 f1)');
    const EchoFloat = lib.func('float EchoFloat(float x)');
    const ThroughFloat2Far = lib.func('Float2 ThroughFloat2Far(float a, float b, float c, float d, float e, float f, float g, float h, float i, ' +
                                      'float j, float k, float l, float m, float n, Float2 f2, int z)');
    const SumVariadicFloats = lib.func('SumVariadicFloats', 'double', ['int', '...']);
    const SumVariadicInts = lib.func('SumVariadicInts', 'int64_t', ['int', '...']);

    free_ptr = CallFree;

    // Check that temporary arrays go away after GC
    let temporary_types = [];

    if (global.gc != null)
        console.log('Heap usage before tests:', formatMib(process.memoryUsage().heapUsed));

    for (let iter = 0; iter < 30; iter++) {
        // Make sure changing config fails after koffi.load()
        assert.throws(() => koffi.config({ resident_async_pools: 8 }), /Cannot change Koffi configuration once a library has been loaded/);

        // Simple signed value returns
        assert.equal(GetMinusOne1(), -1);
        assert.equal(GetMinusOne2(), -1);
        assert.equal(GetMinusOne4(), -1);
        assert.equal(GetMinusOne8(null), -1);

        // Simple tests with Pack1
        {
            let p = {};

            FillPack1(777, p);
            assert.deepEqual(p, { a: 777 });

            let q = RetPack1(6);
            assert.deepEqual(q, { a: 6 });

            AddPack1(6, p);
            assert.deepEqual(p, { a: 783 });
        }

        // Simple tests with Pack2
        {
            let p = {};

            FillPack2(123, 456, p);
            assert.deepEqual(p, { a: 123, b: 456 });

            let q = RetPack2(6, 9);
            assert.deepEqual(q, { a: 6, b: 9 });

            AddPack2(6, 9, p);
            assert.deepEqual(p, { a: 129, b: 465 });
        }

        // Simple tests with Pack3
        {
            let p = {};

            FillPack3(1, 2, 3, p);
            assert.deepEqual(p, { a: 1, b: 2, c: 3 });

            let q = RetPack3(6, 9, -12);
            assert.deepEqual(q, { a: 6, b: 9, c: -12 });

            AddPack3(6, 9, -12, p);
            assert.deepEqual(p, { a: 7, b: 11, c: -9 });
        }

        // HFA tests
        {
            let f1p = {};
            let f1 = PackFloat1(2, f1p);
            assert.deepEqual(f1, { f: 2 });
            assert.deepEqual(f1, f1p);
            assert.deepEqual(ThroughFloat1({ f: 2 }), f1);
            assert.deepEqual(ThroughFloat1(f1), f1);

            let f2p = {};
            let f2 = PackFloat2(1.5, 3.0, f2p);
            assert.deepEqual(f2, { a: 1.5, b: 3.0 });
            assert.deepEqual(f2, f2p);
            assert.deepEqual(ThroughFloat2({ a: 1.5, b: 3.0 }), f2);
            assert.deepEqual(ThroughFloat2(f2), f2);
            assert.deepEqual(ThroughFloat2Odd(1, 2, 3, 4, 5, 6, 7, 8, 9, { a: 1.5, b: 3.0 }), f2);
            assert.deepEqual(ThroughFloat2Odd(7, 8, 9, 10, 11, 12, 13, 14, 15, f2), f2);

            let f2bp = {};
            let f2b = PackFloat2B(1.5, 3.0, f2bp);
            assert.deepEqual(f2b, { ff: [1.5, 3.0] });
            assert.deepEqual(f2b, f2bp);
            assert.deepEqual(ThroughFloat2B({ ff: [1.5, 3.0] }), f2b);
            assert.deepEqual(ThroughFloat2B(f2b), f2b);

            let f2cp = {};
            let f2c = PackFloat2C(1.5, 3.0, f2cp);
            assert.deepEqual(f2c, { ff: Float32Array.from([1.5, 3.0]) });
            assert.deepEqual(f2c, f2cp);
            assert.deepEqual(ThroughFloat2C({ ff: [1.5, 3.0] }), f2c);
            assert.deepEqual(ThroughFloat2C(f2c), f2c);

            let f3p = {};
            let f3 = PackFloat3(20.0, 30.0, 40.0, f3p);
            assert.deepEqual(f3, { a: 20.0, b: Float32Array.from([30.0, 40.0]) });
            assert.deepEqual(f3, f3p);
            assert.deepEqual(ThroughFloat3({ a: 20.0, b: [30.0, 40.0] }), f3);
            assert.deepEqual(ThroughFloat3(f3), f3);

            let d2p = {};
            let d2 = PackDouble2(1.0, 2.0, d2p);
            assert.deepEqual(d2, { a: 1.0, b: 2.0 });
            assert.deepEqual(d2, d2p);

            let d3p = {};
            let d3 = PackDouble3(0.5, 10.0, 5.0, d3p);
            assert.deepEqual(d3, { a: 0.5, s: { b: 10.0, c: 5.0 } });
            assert.deepEqual(d3, d3p);
        }

        // Mixed int/float structs
        {
            let sif = { i: 4, f: 2.0 };
            assert.deepEqual(ReverseIntFloat(sif), { i: 2, f: 4 });
            assert.deepEqual(ReverseFloatInt(sif), { i: 2, f: 4 });

            assert.throws(() => ReverseFloatInt(null), /expected object/);
            assert.throws(() => ReverseFloatInt(12), /expected object/);
        }

        // Many parameters
        {
            assert.equal(ConcatenateToInt1(5, 6, 1, 2, 3, 9, 4, 4, 0, 6, 8, 7), 561239440687);
            assert.equal(ConcatenateToInt4(5, 6, 1, 2, 3, 9, 4, 4, 0, 6, 8, 7), 561239440687);
            assert.equal(ConcatenateToInt8(5, 6, 1, 2, 3, 9, 4, 4, 0, 6, 8, 7), 561239440687);
            assert.equal(ConcatenateToStr1(5, 6, 1, 2, 3, 9, 4, 4, { i: 0, j: 6, k: 8 }, 7), '561239440687');
            assert.equal(ConcatenateToStr4(5, 6, 1, 2, 3, 9, 4, 4, { i: 0, j: 6, k: 8 }, 7), '561239440687');
            assert.equal(ConcatenateToStr8(5, 6, 1, 2, 3, 9, 4, 4, { i: 0, j: 6, k: 8 }, 7), '561239440687');
        }

        // Big struct
        {
            let out = {};
            let bfg = MakeBFG(out, 2, 7, '__Hello123456789++++foobarFOOBAR!__');
            assert.deepEqual(bfg, { a: 2, b: 4, c: -25, d: 'X/__Hello123456789++++foobarFOOBAR!__/X', e: 54, inner: { f: 14, g: 5 } });
            assert.deepEqual(out, bfg);
        }

        // Packed struct
        {
            let out = {};
            let bfg = MakePackedBFG(2, 7, out, '__Hello123456789++++foobarFOOBAR!__');
            assert.deepEqual(bfg, { a: 2, b: 4, c: -25, d: 'X/__Hello123456789++++foobarFOOBAR!__/X', e: 54, inner: { f: 14, g: 5 } });
            assert.deepEqual(out, bfg);
        }

        // Polymorph pointer
        {
            let bfg = {};

            MakePolymorphBFG(0, 2, 7, 'boo', koffi.as(bfg, 'BFG *'));
            assert.deepEqual(bfg, { a: 2, b: 4, c: -25, d: 'X/boo/X', e: 54, inner: { f: 14, g: 5 }});

            MakePolymorphBFG(1, 2, 7, 'bies', koffi.as(bfg, 'PackedBFG *'));
            assert.deepEqual(bfg, { a: 2, b: 4, c: -25, d: 'X/bies/X', e: 54, inner: { f: 14, g: 5 }});
        }

        // Big string
        {
            let str = 'fooBAR!'.repeat(1024 * 1024);
            assert.equal(ReturnBigString(str), str);
        }

        // Classic variadic print
        {
            let test_wchar = (detectGlibc() || process.platform == 'win32');

            for (let i = 0; i < 10; i++) {
                for (let j = 0; j < 10; j++) {
                    // char
                    {
                        let disposed = koffi.stats().disposed;

                        let str = PrintFmt(`foo %s ${i % 2 ? '%d' : '%g'} %g %s`, 'str', 'FOO', i % 2 ? 'int' : 'double', 200, 'double', 1.5, 'str', 'BAR');
                        assert.equal(str, 'foo FOO 200 1.5 BAR');

                        assert.equal(koffi.stats().disposed, disposed + 1);
                    }

                    // wchar_t
                    if (test_wchar) {
                        let disposed = koffi.stats().disposed;

                        let msvc = (process.platform == 'win32' && process.env.MSYSTEM == null);
                        let fmt = msvc ? 'foo %d %g %S %s' : 'foo %d %g %s %ls';
                        let str = PrintFmtWide(fmt, 'int', 200, 'double', 1.5, 'str', 'BAR', 'wchar_t *', '\u{1F600} ><');
                        assert.equal(str, 'foo 200 1.5 BAR \u{1F600} ><');

                        assert.equal(koffi.stats().disposed, disposed + 1);
                    }
                }
            }
        }

        // Test variadic signature cache
        {
            const signatures = [
                ['literal', 'literal'],
                ['int 42', 'int %d', 'int', 42],
                ['double 1.5', 'double %g', 'double', 1.5],
                ['str BAR', 'str %s', 'str', 'BAR']
            ];

            for (let [expected, ...args] of signatures)
                assert.equal(PrintFmt(...args), expected);

            // Switch from the hot string signature to the first secondary entry
            for (let i = 0; i < 16; i++)
                assert.equal(PrintFmt('double %g', 'double', i + 0.5), `double ${i}.5`);

            assert.throws(() => PrintFmt('int %d', 'int'), /Missing value argument for variadic call/);
            assert.throws(() => PrintFmt('int %d', new String('int'), 42), /expected string or type/);

            for (const [expected, ...args] of signatures)
                assert.equal(PrintFmt(...args), expected);

            // Insert a fifth signature and revisit the oldest one
            assert.equal(PrintFmt('%s %d', 'str', 'mixed', 'int', 7), 'mixed 7');
            assert.equal(PrintFmt('literal'), 'literal');
            assert.equal(PrintFmt('%s %d', 'str', 'mixed', 'int', 8), 'mixed 8');
        }

        // UTF-16LE strings
        {
            let disposed = koffi.stats().disposed;

            assert.ok(Concat16.info.result.disposable);
            assert.ok(koffi.introspect(Concat16.info.result).disposable);

            let str = Concat16('Hello ', 'World!');
            assert.equal(str, 'Hello World!');

            assert.equal(koffi.stats().disposed, disposed + 1);
        }

        // Test output disposable type parsed with '!'
        {
            let disposed = koffi.stats().disposed;
            let ptr = [null];

            Concat16Out1('Hello ', 'World...', ptr);
            assert.equal(ptr[0], 'Hello World...');

            Concat16Out2('Hello ', 'World...', ptr);
            assert.equal(ptr[0], 'Hello World...');

            assert.equal(koffi.stats().disposed, disposed + 2);
        }

        // String to/from fixed-size buffers
        {
            let str = { buf: 'Hello!' };
            assert.deepEqual(ReturnFixedStr(str), { buf: Int8Array.from([72, 101, 108, 108, 111, 33, ...Array(58).fill(0)]) });
            assert.deepEqual(ReturnFixedStr2(str), { buf: 'Hello!' });
            assert.deepEqual(ReturnFixedStr3(str), { buf: Buffer.from([72, 101, 108, 108, 111, 33, ...Array(58).fill(0)]) });
            assert.deepEqual(ReturnFixedWide(str), { buf: Int16Array.from([72, 101, 108, 108, 111, 33, ...Array(58).fill(0)]) });
            assert.deepEqual(ReturnFixedWide2(str), { buf: 'Hello!' });
        }

        // Big numbers
        {
            assert.strictEqual(ThroughUInt32UU(4294967284), 4294967284);
            assert.deepStrictEqual(ThroughUInt32SS({ v: 4294967284 }), { v: 4294967284 });
            assert.deepStrictEqual(ThroughUInt32SU(4294967284), { v: 4294967284 });
            assert.strictEqual(ThroughUInt32US({ v: 4294967284 }), 4294967284);

            assert.strictEqual(ThroughUInt64UU(9007199254740992n), 9007199254740992);
            assert.deepStrictEqual(ThroughUInt64SS({ v: 9007199254740992n }), { v: 9007199254740992 });
            assert.deepStrictEqual(ThroughUInt64SU(9007199254740992n), { v: 9007199254740992 });
            assert.strictEqual(ThroughUInt64US({ v: 9007199254740992n }), 9007199254740992);
            assert.strictEqual(ThroughUInt64UU(9007199254740993n), 9007199254740993n);
            assert.deepStrictEqual(ThroughUInt64SS({ v: 9007199254740993n }), { v: 9007199254740993n });
            assert.deepStrictEqual(ThroughUInt64SU(9007199254740993n), { v: 9007199254740993n });
            assert.strictEqual(ThroughUInt64US({ v: 9007199254740993n }), 9007199254740993n);
            assert.strictEqual(ThroughUInt64UU(18446744073709551598n), 18446744073709551598n);
            assert.deepStrictEqual(ThroughUInt64SS({ v: 18446744073709551598n }), { v: 18446744073709551598n });
            assert.deepStrictEqual(ThroughUInt64SU(18446744073709551598n), { v: 18446744073709551598n });
            assert.strictEqual(ThroughUInt64US({ v: 18446744073709551598n }), 18446744073709551598n);

            assert.strictEqual(ThroughInt64II(-9007199254740992), -9007199254740992);
            assert.deepStrictEqual(ThroughInt64SS({ v: -9007199254740992 }), { v: -9007199254740992 });
            assert.deepStrictEqual(ThroughInt64SI(-9007199254740992), { v: -9007199254740992 });
            assert.strictEqual(ThroughInt64IS({ v: -9007199254740992 }), -9007199254740992);
            assert.strictEqual(ThroughInt64II(-9007199254740993n), -9007199254740993n);
            assert.deepStrictEqual(ThroughInt64SS({ v: -9007199254740993n }), { v: -9007199254740993n });
            assert.deepStrictEqual(ThroughInt64SI(-9007199254740993n), { v: -9007199254740993n });
            assert.strictEqual(ThroughInt64IS({ v: -9007199254740993n }), -9007199254740993n);
            assert.strictEqual(ThroughInt64II(-9223372036854775803n), -9223372036854775803n);
            assert.deepStrictEqual(ThroughInt64SS({ v: -9223372036854775803n }), { v: -9223372036854775803n });
            assert.deepStrictEqual(ThroughInt64SI(-9223372036854775803n), { v: -9223372036854775803n });
            assert.strictEqual(ThroughInt64IS({ v: -9223372036854775803n }), -9223372036854775803n);
        }

        // Array pointers as input
        {
            let arr1 = [5, 7, 8, 4];
            let arr2 = Int32Array.from([8, 454, 6, 3, 45]);

            assert.deepEqual(ArrayToStruct(arr1, 0), { values: Int32Array.from(Array(16).fill(0)), len: 0 });
            assert.deepEqual(ArrayToStruct(arr1, 3), { values: Int32Array.from([5, 7, 8, ...Array(13).fill(0)]), len: 3 });
            assert.deepEqual(ArrayToStruct(arr2, 4), { values: Int32Array.from([8, 454, 6, 3, ...Array(12).fill(0)]), len: 4 });
            assert.deepEqual(ArrayToStruct(arr2, 2), { values: Int32Array.from([8, 454, ...Array(14).fill(0)]), len: 2 });
        }

        // Array pointers as output
        {
            let out1 = Array(10);
            let out2 = new Int32Array(10);
            let mult = -3;
            let ret = null;

            FillRange(2, 7, out1, out1.length);
            ret = FillRange(13, 3, out2, out2.length);

            assert.strictEqual(ret, undefined);
            assert.deepEqual(out1, [2, 9, 16, 23, 30, 37, 44, 51, 58, 65]);
            assert.deepEqual(out2, new Int32Array([13, 16, 19, 22, 25, 28, 31, 34, 37, 40]));

            MultiplyIntegers(-1, out1, out1.length - 2);
            MultiplyIntegers(3, out2, out2.length - 3);
            assert.deepEqual(out1, [-2, -9, -16, -23, -30, -37, -44, -51, 58, 65]);
            assert.deepEqual(out2, new Int32Array([3 * 13, 3 * 16, 3 * 19, 3 * 22, 3 * 25, 3 * 28, 3 * 31, 34, 37, 40]));
        }

        // Test struct strings
        {
            assert.equal(ThroughStr({ str: 'Hello', str16: null }), 'Hello');
            assert.equal(ThroughStr({ str: null, str16: 'Hello' }), null);
            assert.equal(ThroughStr16({ str: null, str16: 'World!' }), 'World!');
            assert.equal(ThroughStr16({ str: 'World!', str16: null }), null);
        }

        // Transparent typed arrays for void pointers
        {
            let arr8 = Uint8Array.from([1, 2, 3, 4, 5]);
            let arr16 = Int16Array.from([1, 2, 3, 4, 5]);

            ReverseBytes(arr8, arr8.byteLength);
            assert.deepEqual(arr8, Uint8Array.from([5, 4, 3, 2, 1]));

            ReverseBytes(arr16, arr16.byteLength);
            assert.deepEqual(arr16, Int16Array.from([1280, 1024, 768, 512, 256]));

            ReverseBytes(koffi.address(arr8), arr8.byteLength);
            assert.deepEqual(arr8, Uint8Array.from([1, 2, 3, 4, 5]));
        }

        // Endian-sensitive integer types
        {
            let ints = {
                i16le: 0x7BCD,
                i16be: 0x7BCD,
                u16le: 0x7BCD,
                u16be: 0x7BCD,
                i32le: 0x4EADBEEF,
                i32be: 0x4EADBEEF,
                u32le: 0x4EADBEEF,
                u32be: 0x4EADBEEF,
                i64le: 0x0123456789ABCDEFn,
                i64be: 0x0123456789ABCDEFn,
                u64le: 0x0123456789ABCDEFn,
                u64be: 0x0123456789ABCDEFn
            };

            let out1 = new Uint8Array(56);
            let out2 = new Uint8Array(56);

            CopyEndianInts1(ints, out1);
            CopyEndianInts2(ints.i16le, ints.i16be, ints.u16le, ints.u16be,
                            ints.i32le, ints.i32be, ints.u32le, ints.u32be,
                            ints.u64le, ints.u64be, ints.u64le, ints.u64be, out2);

            assert.deepEqual(out1, Uint8Array.from([
                0xCD, 0x7B, 0x7B, 0xCD,
                0xCD, 0x7B, 0x7B, 0xCD,
                0xEF, 0xBE, 0xAD, 0x4E, 0x4E, 0xAD, 0xBE, 0xEF,
                0xEF, 0xBE, 0xAD, 0x4E, 0x4E, 0xAD, 0xBE, 0xEF,
                0xEF, 0xCD, 0xAB, 0x89, 0x67, 0x45, 0x23, 0x01, 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF,
                0xEF, 0xCD, 0xAB, 0x89, 0x67, 0x45, 0x23, 0x01, 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF
            ]));
            assert.deepEqual(out2, out1);

            assert.equal(ReturnEndianInt2SL(0x7B6D), 0x6D7B);
            assert.equal(ReturnEndianInt2SB(0x7B6D), 0x6D7B);
            assert.equal(ReturnEndianInt2UL(0x7B6D), 0x6D7B);
            assert.equal(ReturnEndianInt2UB(0x7B6D), 0x6D7B);
            assert.equal(ReturnEndianInt4SL(0x4EADBE4F), 0x4FBEAD4E);
            assert.equal(ReturnEndianInt4SB(0x4EADBE4F), 0x4FBEAD4E);
            assert.equal(ReturnEndianInt4UL(0x4EADBE4F), 0x4FBEAD4E);
            assert.equal(ReturnEndianInt4UB(0x4EADBE4F), 0x4FBEAD4E);
            assert.equal(ReturnEndianInt8SL(0x0123456789ABCD3Fn), 0x3FCDAB8967452301n);
            assert.equal(ReturnEndianInt8SB(0x0123456789ABCD3Fn), 0x3FCDAB8967452301n);
            assert.equal(ReturnEndianInt8UL(0x0123456789ABCD3Fn), 0x3FCDAB8967452301n);
            assert.equal(ReturnEndianInt8UB(0x0123456789ABCD3Fn), 0x3FCDAB8967452301n);
        }

        // Test big structs
        {
            let text = 'hello!foo!bar'.repeat(20165);
            let expected = text.split('').reverse().join('');

            let big = { text: Buffer.from(text) };
            let ret = ReverseBigText(big);

            assert.equal(Buffer.from(ret.text).toString(), expected);
        }

        // Test output string arguments
        {
            let str = ['\0'.repeat(128)];

            let len = UpperCaseStrAscii('fooBAR_\u{1F600}+', str);

            assert.equal(len, 12);
            assert.equal(str[0], 'FOOBAR_\u{1F600}+');
        }

        // Test output string16 arguments
        {
            let str = ['\0'.repeat(128)];

            let len = UpperCaseStrAscii16('fooBAR_\u{1F600}+', str);

            assert.equal(len, 10);
            assert.equal(str[0], 'FOOBAR_\u{1F600}+');
        }

        // Test output string32 arguments
        {
            let str = ['\0'.repeat(128)];

            let len = UpperCaseStrAscii32('fooBAR_\u{1F600}+', str);

            assert.equal(len, 9);
            assert.equal(str[0], 'FOOBAR_\u{1F600}+');
        }

        // Do the same but with an internal buffer
        {
            let ptr1 = [null];
            let ptr2 = [null];

            UpperToInternalBuffer1('HeLlO WoRlD', ptr1);
            UpperToInternalBuffer2('BoNjOuR MoNdE', ptr2);

            assert.equal(ptr1[0], 'HELLO WORLD');
            assert.ok(typeof ptr2[0] == 'bigint' || util.types.isExternal(ptr2[0]));
            assert.equal(koffi.decode(ptr2[0], 'char', -1), 'BONJOUR MONDE');
            assert.equal(koffi.decode.string(ptr2[0]), 'BONJOUR MONDE');
            assert.equal(koffi.decode.string(ptr2[0], 7), 'BONJOUR');

            if (test_view && node_major >= 18) {
                // Seems unstable before Node 18
                let view = Buffer.from(koffi.view(ptr2[0], 7));
                assert.equal(view.toString(), 'BONJOUR');
            }
        }

        // Use raw buffers for struct output
        {
            let buf = Buffer.alloc(koffi.sizeof('Float3') * 8);

            for (let i = 0; i < 8; i++) {
                let ptr1 = [null];
                let ptr2 = buf.subarray(i * koffi.sizeof('Float3'), (i + 1) * koffi.sizeof('Float3'));

                // Output type
                let type = koffi.pointer(koffi.array('uint8_t', koffi.sizeof('Float3')));

                PackFloat3(20.0, 30.0, 40.0, koffi.as(ptr1, type));
                PackFloat3(i * 2, -30.0, -31.0, ptr2);

                assert.deepEqual(koffi.decode(ptr1[0], 'Float3'), { a: 20.0, b: Float32Array.from([30.0, 40.0])});
                assert.deepEqual(koffi.decode(ptr1[0].buffer, 'Float3'), { a: 20.0, b: Float32Array.from([30.0, 40.0])});

                assert.ok(ptr2 instanceof Buffer);
                assert.deepEqual(koffi.decode(ptr2, 'Float3'), { a: i * 2, b: Float32Array.from([-30.0, -31.0])});
                assert.deepEqual(koffi.decode(ptr2.buffer, 'Float3'), { a: 0, b: Float32Array.from([-30.0, -31.0])});

                assert.deepEqual(koffi.decode(ptr2, 'float', 3), Float32Array.from([i * 2, -30.0, -31.0]));
            }
        }

        // Use buffers as _Inout_ argument
        {
            let array1 = Uint32Array.from([12, 45, -2]);
            let array2 = Uint32Array.from([-12, -45, 2]);

            AddPack3(2, 42, -5, array1);
            AddPack3(2, 42, -5, array2.buffer);

            assert.deepEqual(koffi.decode(array1, 'Pack3'), { a: 14, b: 87, c: -7 });
            assert.deepEqual(koffi.decode(array2, 'Pack3'), { a: -10, b: -3, c: -3 });
        }

        // Test errno
        if (process.platform != 'win32') {
            koffi.errno(1);
            assert.equal(koffi.errno(), 1);

            ChangeDirectory('/nonexistent');
            assert.equal(koffi.errno(), koffi.os.errno.ENOENT);
        }

        // Support null in koffi.address()
        assert.strictEqual(koffi.address(null), 0n);

        // Test polymorphic input string arguments
        assert.equal(ComputeLengthUntilNulV(koffi.as([1, 2, 42, 0], 'int8_t *')), 3);
        assert.equal(ComputeLengthUntilNulV('Hello World!'), 12);
        assert.equal(ComputeLengthUntilNulB([1, 42, 0]), 2);
        assert.equal(ComputeLengthUntilNulB('Hello..'), 7);
        assert.equal(ComputeLengthUntilNul16([0xAAAA, 0xAAAA, 42, 0]), 3);
        assert.equal(ComputeLengthUntilNul16('ẹỊ¢a'), 4);

        // Test input/output strings with polymorphic arguments
        {
            let ptr = ['Hello World!'];

            ReverseStringVoid(ptr);
            assert.equal(ptr[0], '!dlroW olleH');

            ReverseStringVoid(koffi.as(ptr, 'char *'));
            assert.equal(ptr[0], 'Hello World!');

            ReverseString16Void(koffi.as(ptr, 'char16_t *'))
            assert.equal(ptr[0], '!dlroW olleH');
        }

        // Call function pointers directly
        assert.equal(koffi.call(GetBinaryIntFunction('add'), BinaryIntFunc, 4, 5), 9);
        assert.equal(koffi.call(GetBinaryIntFunction('substract'), 'BinaryIntFunc', 4, 5), -1);
        assert.equal(koffi.call(GetBinaryIntFunction('multiply'), BinaryIntFunc, 3, 8), 24);
        assert.equal(koffi.call(GetBinaryIntFunction('divide'), BinaryIntFunc, 100, 2), 50);
        assert.equal(GetBinaryIntFunction('missing'), null);

        // Call decoded function pointers
        {
            test_binary('add', 4, 5, 9);
            test_binary('substract', 4, 5, -1);
            test_binary('multiply', 3, 8, 24);
            test_binary('divide', 100, 2, 50);

            function test_binary(type, a, b, expected) {
                let ptr = GetBinaryIntFunction(type);
                let func = koffi.decode(ptr, BinaryIntFunc);

                assert.equal(func(a, b), expected);
            }
        }

        // Try variadic function pointers
        assert.equal(koffi.call(GetVariadicIntFunction('add'), VariadicIntFunc, 3, 'int', 4, 'int', 5, 'int', 12), 21);
        assert.equal(koffi.call(GetVariadicIntFunction('multiply'), VariadicIntFunc, 1, 'int', 2, 'int', 21), 2);
        assert.equal(koffi.call(GetVariadicIntFunction('multiply'), VariadicIntFunc, 2, 'int', 2, 'int', 21), 42);
        assert.equal(GetBinaryIntFunction('missing'), null);

        // Communicate through raw buffers
        {
            let buf1 = { len: 6, ptr: new Uint8Array(8) };
            let buf2 = { len: 10, ptr: new Uint8Array(10) };

            assert.deepEqual(koffi.introspect(BufferInfo).members, {
                len: { name: 'len', type: koffi.resolve('int'), offset: 0 },
                ptr: { name: 'ptr', type: koffi.resolve('uint8_t *'), offset: 8 }
            });

            FillBufferDirect(buf1, 42);
            FillBufferIndirect(buf2, 24);

            assert.deepEqual(buf1.ptr, Uint8Array.from([42, 42, 42, 42, 42, 42, 0, 0]));
            assert.deepEqual(buf2.ptr, Uint8Array.from([24, 24, 24, 24, 24, 24, 24, 24, 24, 24]));

            FillBuffer(buf1.ptr, 27, 5);
            FillBuffer(koffi.address(buf1.ptr) + 1n, 89, 2);
            assert.deepEqual(buf1.ptr, Uint8Array.from([27, 89, 89, 27, 27, 42, 0, 0]));
        }

        // Allow users to skip members
        {
            let ints = {
                i16le: 0x7BCD,
                i16be: 0x7BCD,
                i32le: 0x4EADBEEF,
                i32be: 0x4EADBEEF,
                i64le: 0x0123456789ABCDEFn,
                i64be: 0x0123456789ABCDEFn
            };

            let out = new Uint8Array(56);

            CopyEndianInts1(ints, out);

            assert.deepEqual(out, Uint8Array.from([
                0xCD, 0x7B, 0x7B, 0xCD,
                0, 0, 0, 0,
                0xEF, 0xBE, 0xAD, 0x4E, 0x4E, 0xAD, 0xBE, 0xEF,
                0, 0, 0, 0, 0, 0, 0, 0,
                0xEF, 0xCD, 0xAB, 0x89, 0x67, 0x45, 0x23, 0x01, 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF,
                0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
            ]));
        }

        // Decode non-UTF-8 string
        {
            let ptr = GetLatin1String();
            let array = koffi.decode(ptr, 'uint8_t', -1);
            let str = Buffer.from(array.buffer).toString('latin1');

            assert.equal(str, 'Microsoft®²');
        }

        // Test boolean parameters
        assert.equal(BoolToInt(true), 1);
        assert.equal(BoolToInt(false), 0);
        assert.equal(BoolToMask12(true, false, false, true, true, false, true, false, false, false, true, false), 0b100110100010);
        assert.equal(BoolToMask12(false, true, true, false, false, false, false, true, false, false, true, true), 0b011000010011);
        assert.equal(IfElseInt(true, 42, 24), 42);
        assert.equal(IfElseInt(false, 42, 24), 24);
        assert.equal(IfElseStr("foo", "bar", true), "foo");
        assert.equal(IfElseStr("FIRST", "SECOND", false), "SECOND");

        // Encode variables
        {
            let prev_types = koffi.stats().types;

            koffi.encode(sym_int, 'int', 12);
            koffi.encode(sym_str, 'const char *', 'I think...');
            koffi.encode(sym_str, 'const char *', 'I can encode!');
            koffi.encode(sym_int3, 'int', [4, 2, 42], 3);

            assert.equal(GetSymbolInt(), 12);
            assert.equal(GetSymbolStr(), 'I can encode!');

            let out3 = [0, 0, 0];
            GetSymbolInt3(out3);
            assert.deepEqual(out3, [4, 2, 42]);

            assert.equal(koffi.stats().types, prev_types);
        }

        // Allow self-referencing structs and unions
        if (!iter) {
            assert.doesNotThrow(() => { koffi.struct('SelfRef1', { self: 'SelfRef1 *' }); });
            assert.throws(
                () => { koffi.struct('SelfRef2', { self: 'SelfRef2' }); },
                {
                    name: 'TypeError',
                    message: /Type SelfRef2 cannot be used as a member/
                }
            );
            assert.doesNotThrow(() => { koffi.union('SelfRef3', { self: 'SelfRef3 *' }); });
            assert.throws(
                () => { koffi.struct('SelfRef4', { self: 'SelfRef4' }); },
                {
                    name: 'TypeError',
                    message: /Type SelfRef4 cannot be used as a member/
                }
            );
        }

        // Check various array type errors
        assert.throws(() => lib.func('int[3] WhoCares()'), /Array types decay to pointers/);
        assert.throws(() => koffi.struct('JohnDoe', { a: 'int[3]!' }), /Cannot create disposable type for non-pointer/);
        assert.throws(() => koffi.struct('JaneDoe', { a: 'int!' }), /Cannot create disposable type for non-pointer/);
        assert.throws(() => lib.func('void WhoKnows(const char *ptr, int[5] arg)'), /Array types decay to pointers/);
        assert.throws(() => lib.func('void NoBody(const char *ptr, int arg[5])'), /Array types decay to pointers/);

        // Allocate buffer and write in later call (char16_t variant)
        {
            let ptr = koffi.alloc('char16_t', 9);

            WriteConfigure16(ptr, 9);

            WriteString16('Hello');
            assert.equal(koffi.decode.string16(ptr), 'Hello');
            assert.equal(koffi.decode.string16(ptr, 4), 'Hell');

            WriteString16('Hello World!');
            assert.equal(koffi.decode(ptr, 'char16_t', -1), 'Hello Wo');

            koffi.free(ptr);
        }

        // Allocate buffer and write in later call (char32_t variant)
        {
            let ptr = koffi.alloc('char32_t', 8);

            WriteConfigure32(ptr, 8);

            WriteString32('Hello');
            assert.equal(koffi.decode.string32(ptr), 'Hello');
            assert.equal(koffi.decode.string32(ptr, 4), 'Hell');

            WriteString32('Hello World!');
            assert.equal(koffi.decode(ptr, 'char32_t', -1), 'Hello W');

            koffi.free(ptr);
        }

        // Test invalid names
        assert.throws(() => koffi.struct(' Space', { dummy: 'int' }), /Invalid type name/);
        assert.throws(() => koffi.union('4deux', { dummy: 'int', }), /Invalid type name/);
        assert.throws(() => koffi.struct('MemberNameIsWrong', { 'dummy ': 'int' }), /Invalid member name/);

        // Test weird bool return values
        assert.equal(ReturnBool(0), false);
        assert.equal(ReturnBool(1), true);
        assert.equal(ReturnBool(-1), true);
        assert.equal(ReturnBool(-2), true);
        assert.equal(ReturnBool(0xFFFFFE), true);

        // Check wchar_t encoding
        assert.equal(ComputeWideLength("00000000"), 8);
        assert.equal(ComputeWideLength("000000000"), 9);
        assert.equal(ComputeWideLength("0000000000"), 10);
        assert.equal(ComputeWideLength("00000000000"), 11);
        assert.equal(ComputeWideLength("000000000000"), 12);
        assert.equal(ComputeWideLength("0000000000000"), 13);
        assert.equal(ComputeWideLength("00000000000000"), 14);
        assert.equal(ComputeWideLength("000000000000000"), 15);
        assert.equal(ComputeWideLength("0000000000000000"), 16);

        // Redefine opaque type to concrete struct
        if (!iter) {
            koffi.struct(OpaqueStruct, {
                a: 'int',
                b: 'int',
                c: 'int',
                d: 'int'
            });

            let opaque = {};
            FillOpaqueStruct(0xFB422708, opaque);

            assert.throws(() => koffi.struct(OpaqueStruct, { dummy: 'int' }), /Cannot redefine non-opaque type/);
            assert.deepEqual(opaque, { a: 0xFB, b: 0x42, c: 0x27, d: 0x8 });
        }

        // Define anonymous function types
        {
            const AnonymousFuncs = [
                koffi.proto(koffi.types.int, ['int', 'int', 'int']),
                koffi.proto('int', ['int', 'int', 'int']),
                koffi.proto('__stdcall', 'int', ['int', 'int', 'int']),
                koffi.proto('__stdcall', koffi.types.int, ['int', 'int', 'int']),
                koffi.proto('int (int a, int b, int c, int d)'),
                koffi.proto(null, 'int', ['int', 'int', 'int']),
                koffi.proto(null, koffi.types.int, ['int', 'int', 'int'])
            ];

            for (let type of AnonymousFuncs) {
                let info = koffi.introspect(type);

                assert.equal(info.primitive, 'Prototype');
                assert.match(info.name, /^<anonymous_[0-9]+>$/);
            }
        }

        // Regression tests for crash with missing type
        assert.throws(() => lib.func('void MissingFunc(MissingType)'), /Unknown or invalid type name 'MissingType'/);
        assert.throws(() => lib.func('void MissingFunc(_Out_ MissingType)'), /Unknown or invalid type name 'MissingType'/);

        // Test variable-length array output
        {
            let arr = {};

            arr.len = 0;
            InitVariableArray(arr, arr.len, 1, 2);
            assert.deepEqual(arr, { len: 0, values: new Int32Array([]) });

            arr.len = 2;
            InitVariableArray(arr, arr.len, 4, 3);
            assert.deepEqual(arr, { len: 2, values: new Int32Array([4, 7]) });

            arr.len = 5;
            InitVariableArray(arr, arr.len, 3, 8);
            assert.deepEqual(arr, { len: 5, values: new Int32Array([3, 11, 19, 27, 35]) });
        }

        // Test dynamic-length pointer output
        {
            let arr = null;

            arr = { len: 0, ptr: [] }; InitDynamicArray(arr, 1, 2);
            assert.deepEqual(arr, { len: 0, ptr: new Int32Array([]) });

            arr = { len: 2, ptr: [0, 0] }; InitDynamicArray(arr, 4, 3);
            assert.deepEqual(arr, { len: 2, ptr: new Int32Array([4, 7]) });

            arr = { len: 5, ptr: new Uint32Array(5) }; InitDynamicArray(arr, 3, 8);
            assert.deepEqual(arr, { len: 5, ptr: new Int32Array([3, 11, 19, 27, 35]) });

            arr = { len: 4, ptr: new Uint32Array(5) };
            assert.throws(() => InitDynamicArray(arr, 3, 8), /Mismatched dynamic length between 'len' and actual array/);
        }

        // Check encoding of dynamic-sized struct
        {
            let arr = { len: 4, values: [3, 12, 21, 30] };

            MultArray(arr, 2);
            assert.deepEqual(arr, { len: 4, values: new Int32Array([6, 24, 42, 60]) });

            arr.len = 5;
            assert.throws(() => MultArray(arr, 2), /Mismatched dynamic length between 'len' and actual array/);
        }

        // Make sure obvious dynamic-length errors get caught
        assert.throws(() => koffi.struct('InvalidStruct', { count: 'int', values: koffi.array('int', 'len', 16) }), /Record type InvalidStruct does not have member 'len'/);
        assert.throws(() => koffi.struct('InvalidStruct', { len: 'str', values: koffi.array('int', 'len', 16) }), /Dynamic length member len is not an integer/);

        // Test enums with implicit types (only if Koffi 3.x)
        if (!iter) {
            assert.equal(ReturnEnumValue(Enum1.values.A), 0);
            assert.equal(ReturnEnumValue(Enum1.values.B), 42);
            assert.equal(GetEnumPrimitive1(), Enum1.primitive);
            assert.equal(GetEnumPrimitive2(), Enum2.primitive);

            if (process.platform != 'win32') {
                const Enum3 = koffi.enumeration('Enum3', { A: -1, B: 2147483648 });
                const Enum4 = koffi.enumeration('Enum4', { A: 0, B: 2147483648 });
                const Enum5 = koffi.enumeration('Enum5', { A: 0, B: 9223372036854775808n });

                assert.equal(GetEnumPrimitive3(), Enum3.primitive);
                assert.equal(GetEnumPrimitive4(), Enum4.primitive);
                assert.equal(GetEnumPrimitive5(), Enum5.primitive);
            } else {
                assert.throws(() => koffi.enumeration('Enum3', { A: -1, B: 2147483648 }), /Cannot find storage type wide enough for enum values/);
                assert.throws(() => koffi.enumeration('Enum4', { A: 0, B: 2147483648 }), /Cannot find storage type wide enough for enum values/);
                assert.throws(() => koffi.enumeration('Enum5', { A: 0, B: 9223372036854775808n }), /Cannot find storage type wide enough for enum values/);
            }
        }

        // Test enums with explicit storage (only if Koffi 3.x)
        if (!iter) {
            assert.equal(koffi.enumeration({}, 'uint64_t').primitive, 'UInt64');
            assert.equal(koffi.enumeration({}, 'int').primitive, 'Int32');
            assert.equal(koffi.enumeration('EnumX', {}, 'uint64_t').primitive, 'UInt64');
            assert.equal(koffi.enumeration('EnumY', {}, 'short').primitive, 'Int16');
            assert.throws(() => koffi.enumeration({}, 'float'), /Expected integer type for underlying enum storage type/);
        }

        // Test fast decode functions
        assert.equal(koffi.decode.int8(Int8Array.from([7])), 7);
        assert.equal(koffi.decode.int16(Int16Array.from([8])), 8);
        assert.equal(koffi.decode.int32(Int32Array.from([9])), 9);
        assert.equal(koffi.decode.int64(BigInt64Array.from([90071992547409910n])), 90071992547409910n);
        assert.equal(koffi.decode.uint8(Uint8Array.from([142])), 142);
        assert.equal(koffi.decode.uint16(Uint16Array.from([42424])), 42424);
        assert.equal(koffi.decode.uint32(Uint32Array.from([12])), 12);
        assert.equal(koffi.decode.uint64(BigUint64Array.from([90071992547409911n])), 90071992547409911n);
        assert.equal(koffi.decode.float(Float32Array.from([42])), 42);
        assert.equal(koffi.decode.double(Float64Array.from([24])), 24);

        // Concatenate array of strings
        {
            let strings = ['Hello', ' World,', ' HOW YA DOIN?'];
            let expected = 'Hello World, HOW YA DOIN?';

            assert.equal(ConcatMany1(strings, strings.length), expected);
            assert.equal(ConcatMany2(strings, strings.length), expected);
        }

        // Test buffer size checks
        {
            let buf = Buffer.alloc(8);

            assert.throws(() => koffi.encode(buf, 'char', 'Hello World!', 10), /Expected buffer with size superior or equal/);
            assert.throws(() => koffi.encode(buf, 'char', 'Hello!', 10), /Expected buffer with size superior or equal/);
            assert.throws(() => koffi.decode(buf, 'char', 10), /Expected buffer with size superior or equal/);

            koffi.encode(buf, 'char', 'Hello World!', -1);
            assert.equal(koffi.decode(buf, 'char', 5), 'Hello');
            assert.equal(koffi.decode(buf, 'char', -1), 'Hello W');
        }

        // Test boundary conditions between fast and slow string handling paths
        if (!iter && allow_slow) {
            let pattern = '👉🫠👉🫠🫠👉🫠🫠';

            let bytes8 = Buffer.from(pattern, 'utf8').length;
            let bytes16 = Buffer.from(pattern, 'utf16le').length;

            let heap_size = koffi.config().sync_heap_size;

            for (let i = 2048; i < 8192; i++) {
                let str = pattern.repeat(i / bytes8);
                let expected = Buffer.from(str, 'utf8').length;

                assert.equal(StringLength(str), expected);
            }
            for (let i = heap_size - 256; i < heap_size + 256; i++) {
                let str = pattern.repeat(i / bytes8);
                let expected = Buffer.from(str, 'utf8').length;

                assert.equal(StringLength(str), expected);
            }

            for (let i = heap_size / 2 - 1024; i < heap_size / 2 + 1024; i += 32) {
                let str = pattern.repeat(i / bytes16);
                let expected = Buffer.from(str, 'utf16le').length / 2;

                assert.equal(StringLength16(str), expected);
            }
        }

        // Try to ensure registers used for bool arguments don't carry garbage
        assert.equal(SumInts(127436, 2828, 181818, 1111, -4, -6), 313183);
        assert.equal(SumBools(true, true, false, true, false, false), 3);

        // Test automatic endianness conversion of pointer arguments
        {
            let int16 = new Int16Array([0x7BCD, 0xBE42, 0x1234]);
            let out16 = new Int16Array(3);
            let int32 = new Int32Array([0x12345678, 0x9ABCDEF0, 0xAD27CF23]);
            let out32 = new Int32Array(3);
            let int64 = new BigInt64Array([0x7BCDEABD12345678n, 0x458EAB6FC236ABCFn, 0x12AB34CD56EF4242n]);
            let out64 = new BigInt64Array(3);

            CopyEndian16A(int16, int16.byteLength, out16);
            assert.deepEqual(out16, new Int16Array([0xCD7B, 0x42BE, 0x3412]));
            CopyEndian16B(int16, int16.byteLength, out16);
            assert.deepEqual(out16, new Int16Array([0xCD7B, 0x42BE, 0x3412]));

            CopyEndian32A(int32, int32.byteLength, out32);
            assert.deepEqual(out32, new Int32Array([0x78563412, 0xF0DEBC9A, 0x23CF27AD]));
            CopyEndian32B(int32, int32.byteLength, out32);
            assert.deepEqual(out32, new Int32Array([0x78563412, 0xF0DEBC9A, 0x23CF27AD]));

            CopyEndian64A(int64, int64.byteLength, out64);
            assert.deepEqual(out64, new BigInt64Array([0x78563412BDEACD7Bn, 0xCFAB36C26FAB8E45n, 0x4242EF56CD34AB12n]));
            CopyEndian64B(int64, int64.byteLength, out64);
            assert.deepEqual(out64, new BigInt64Array([0x78563412BDEACD7Bn, 0xCFAB36C26FAB8E45n, 0x4242EF56CD34AB12n]));
        }

        // In-place endianness conversion of pointer argument
        {
            let int32 = new Int32Array([0x02345608, 0x0ABCDE0F, 0x0D27CF03]);
            let ret = ReverseAndSumBE(int32, int32.length);

            assert.equal(ret, -63907597);
            assert.deepEqual(int32, new Int32Array([0xFECBA9F7, 0xF64321F0, 0xF3D830FC]));
        }

        // Test big stack
        {
            let overhead = 1024;
            let stack = koffi.config().sync_stack_size - overhead;

            assert.equal(AllocStack(stack), stack * 2);
        }

        // Test simple number decoding
        assert.equal(Int8ToDouble(-1), -1);
        assert.equal(Int16ToDouble(-2), -2);
        assert.equal(Int32ToDouble(-3), -3);
        assert.equal(UInt8ToDouble(0xFF), 0xFF);
        assert.equal(UInt16ToDouble(0xFFFF), 0xFFFF);
        assert.equal(UInt32ToDouble(0xFFFFFFFF), 0xFFFFFFFF);

        // Array types names
        {
            let prev_types = koffi.stats().types;

            assert.equal(koffi.array('int16_t', 42).name, 'int16_t[42]');
            assert.equal(koffi.array('int16_t', 42, 'String').name, 'int16_t[42]:String');
            assert.equal(koffi.array('char', 42, 'String').name, 'char[42]');
            assert.equal(koffi.array('char', 42, 'Array').name, 'char[42]:Array');

            // Should not result in duplicated types
            assert.equal(koffi.array('int16_t', 42).name, 'int16_t[42]');
            assert.equal(koffi.array('int16_t', 42, 'String').name, 'int16_t[42]:String');
            assert.equal(koffi.array('char', 42, 'String').name, 'char[42]');
            assert.equal(koffi.array('char', 42, 'Array').name, 'char[42]:Array');

            assert.equal(koffi.stats().types, prev_types);
        }

        // Regression test for array countedBy confusion
        {
            let prev_types = koffi.stats().types;

            const Confused1 = koffi.struct({
                len: 'int',
                array: koffi.array('int', 'len', 42)
            });
            const Confused2 = koffi.struct({
                count: 'int',
                array: koffi.array('int', 42)
            });
            const Confused3 = koffi.struct({
                count: 'int',
                array: koffi.array('int', 'count', 42)
            });
            const Confused4 = koffi.struct({
                len: 'int',
                array: koffi.array('int', 42)
            });

            assert.equal(Confused1.members.array.countedBy, 'len');
            assert.equal(Confused2.members.array.countedBy, undefined);
            assert.equal(Confused3.members.array.countedBy, 'count');
            assert.equal(Confused4.members.array.countedBy, undefined);

            assert.equal(koffi.stats().types, prev_types + 6 + (iter ? 0 : 1));
        }

        for (let i = 0; i < 10000; i++) {
            let prev_types = koffi.stats().types;

            let rnd = 1 + Math.floor(Math.random() * 1000000);
            let type = koffi.array('short', rnd);

            assert.equal(type, koffi.type(type));
            assert.equal(koffi.stats().types, prev_types);

            temporary_types.push(new WeakRef(type));
        }

        // Test RV64/Loong64 integer sign-extension rule
        assert.equal(IsMaxUInt32(0xFFFFFFFE), false);
        assert.equal(IsMaxUInt32(0xFFFFFFFF), true);
        assert.equal(GreaterThanInt32Max(0x7FFFFFFF), false);
        assert.equal(GreaterThanInt32Max(0x80000000), true);
        assert.equal(GreaterThanInt32Max(0x80000001), true);
        assert.equal(GreaterThanInt32Max(0xFFFFFFFF), true);

        // Test encode fallback path
        assert.deepEqual(ThroughFloat2({ a: 1.5, b: 3n }), { a: 1.5, b: 3.0 });
        assert.throws(() => ThroughFloat2({ a: 1.5, b: "foo" }), /Unexpected String value/);
        assert.deepEqual(Delete({ a: 1.5, b: 3.0 }), { a: 1.5, b: 3.0 });

        // Test call that takes repeated struct type
        assert.deepEqual(AddFloat2Multi({ a: 42, b: 21 }, 2, { a: 1, b: 3 }), { a: 85, b: 45 });
        assert.deepEqual(AddFloat2Multi({ a: 7, b: 15 }, 3, { a: 6, b: 11 }), { a: 27, b: 56 });

        // Test encode with missing scalar members (they should be replace with 0)
        assert.deepEqual(AddFloat2Multi({ a: 42 }, 2, { a: 1 }), { a: 85, b: 0 });
        assert.deepEqual(AddFloat2Multi({ a: 7, b: 15 }, 3, { a: 6, b: 11 }), { a: 27, b: 56 });
        assert.deepEqual(AddFloat2Multi({ a: 42 }, 2, { a: 1 }), { a: 85, b: 0 });

        // Test nested record behavior on the fast path
        assert.deepEqual(ThroughDouble3({ a: 1.0, s: { b: 2.0, c: 3.0 } }), { a: 1.0, s: { b: 2.0, c: 3.0 } });
        assert.deepEqual(ThroughDouble3({ s: { b: 2.0, c: 3.0 } }), { a: 0.0, s: { b: 2.0, c: 3.0 } });
        assert.deepEqual(ThroughDouble3({ a: 1.0 }), { a: 1.0, s: { b: 0.0, c: 0.0 } });
        assert.throws(() => ThroughDouble3({ a: 1.0, s: 5 }), /Unexpected Number value/);

        // Missing float members must decode as 0.0, not NaN or garbage
        assert.deepEqual(ThroughFloat1({}), { f: 0.0 });
        assert.deepEqual(ThroughFloat2({ b: 3.0 }), { a: 0.0, b: 3.0 });
        assert.deepEqual(ThroughFloat2({}), { a: 0.0, b: 0.0 });
        assert.deepEqual(ThroughFloat2Odd(1, 2, 3, 4, 5, 6, 7, 8, 9, { a: 1.5 }), { a: 1.5, b: 0.0 });
        assert.deepEqual(ThroughFloat2Odd(1, 2, 3, 4, 5, 6, 7, 8, 9, { b: 3.0 }), { a: 0.0, b: 3.0 });
        assert.deepEqual(ThroughFloat2Far(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, { a: 1.5, b: 3.0 }, 42), { a: 1.5, b: 3.0 });
        assert.deepEqual(ThroughFloat2Far(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, { b: 3.0 }, 42), { a: 0.0, b: 3.0 });

        // Missing and short array members
        assert.deepEqual(ThroughFloat3({ b: [30.0, 40.0] }), { a: 0.0, b: Float32Array.from([30.0, 40.0]) });
        assert.deepEqual(ThroughFloat3({ a: 20.0, b: [30.0] }), { a: 20.0, b: Float32Array.from([30.0, 0.0]) });
        assert.deepEqual(ThroughFloat3({ a: 20.0 }), { a: 20.0, b: Float32Array.from([0.0, 0.0]) });
        assert.deepEqual(ThroughFloat4B({ ff: [1, 2] }), { ff: [1, 2, 0, 0] });
        assert.deepEqual(ThroughFloat4B({}), { ff: [0, 0, 0, 0] });
        assert.deepEqual(ThroughFloat4C({ ff: Float32Array.from([1, 2]) }), { ff: Float32Array.from([1, 2, 0, 0]) });
        assert.deepEqual(ThroughFloat4C({}), { ff: Float32Array.from([0, 0, 0, 0]) });
        assert.deepEqual(ThroughFloat4C({ ff: Float32Array.from([1, 2, 3, 4, 5, 6]) }), { ff: Float32Array.from([1, 2, 3, 4]) });

        // Short arrays in reshaped float array members: the second element must decode as 0.0
        assert.deepEqual(ThroughFloat2B({ ff: [123.25, 456.5] }), { ff: [123.25, 456.5] });
        assert.deepEqual(ThroughFloat2B({ ff: [7.5] }), { ff: [7.5, 0.0] });
        assert.deepEqual(ThroughFloat2C({ ff: Float32Array.from([123.25, 456.5]) }), { ff: Float32Array.from([123.25, 456.5]) });
        assert.deepEqual(ThroughFloat2C({ ff: Float32Array.from([7.5]) }), { ff: Float32Array.from([7.5, 0.0]) });

        // Detect stale scratch bytes: encode with all members present first, then with missing members
        assert.deepEqual(ThroughFloat4B({ ff: [11, 22, 33, 44] }), { ff: [11, 22, 33, 44] });
        assert.deepEqual(ThroughFloat4B({}), { ff: [0, 0, 0, 0] });
        assert.deepEqual(ThroughFloat2({ a: 123.25, b: 3n }), { a: 123.25, b: 3.0 });
        assert.deepEqual(ThroughFloat2({ b: 2n }), { a: 0.0, b: 2.0 });
        assert.deepEqual(ConcatenateToStr1(5, 6, 1, 2, 3, 9, 4, 4, { i: 9, j: 6, k: 8 }, 7), '561239449687');
        assert.deepEqual(ConcatenateToStr1(5, 6, 1, 2, 3, 9, 4, 4, { j: 6, k: 8 }, 7), '561239440687');

        // Mixed scalar/array member struct (always encoded through the C++ fallback path)
        assert.deepEqual(ThroughMixedFloat({ f: 2.0 }), { i: 0, f: 2.0, ff: Float32Array.from([0, 0]) });
        assert.deepEqual(ThroughMixedFloat({ i: 3, ff: [1] }), { i: 3, f: 0.0, ff: Float32Array.from([1, 0]) });
        assert.deepEqual(ThroughMixedFloat({}), { i: 0, f: 0.0, ff: Float32Array.from([0, 0]) });

        // Wrong-typed member values must throw TypeError instead of crashing the process (forgotten abort() bug)
        assert.throws(() => ConcatenateIJK4(5, 6, 1, { i: 'foo', j: 3, k: 4 }), TypeError);
        assert.throws(() => ConcatenateIJK4(5, 6, 1, { i: {}, j: 3, k: 4 }), TypeError);
        assert.throws(() => ThroughMixedFloat({ i: 'foo', f: 2.0, ff: [1, 2] }), TypeError);
        assert.throws(() => ThroughMixedFloat({ i: 1, f: 'bar', ff: [1, 2] }), TypeError);
        assert.throws(() => ThroughMixedFloat({ i: 1, f: 2.0, ff: 'baz' }), TypeError);

        // Single-precision (fround) tests to exercise float64(float32(d)) code paths (PPC64)
        assert.equal(MulFloatScalar(0.1), Math.fround(Math.fround(0.1) * Math.fround(0.1)));
        assert.equal(MulFloatScalar(3.141592653589793), Math.fround(Math.fround(3.141592653589793) * Math.fround(3.141592653589793)));
        assert.equal(MulFloat1Member({ f: 0.1 }), Math.fround(Math.fround(0.1) * Math.fround(0.1)));
        assert.equal(MulFloat1Member({}), 0);
        assert.equal(EchoFloat(0.1), Math.fround(0.1));
        assert.equal(EchoFloat(2.5), 2.5);
        assert.deepEqual(ThroughFloat1({ f: 0.1 }), { f: Math.fround(0.1) });
        assert.deepEqual(PackFloat2(0.1, 0.2, {}), { a: Math.fround(0.1), b: Math.fround(0.2) });

        // Test variadic promotion rules
        assert.equal(SumVariadicFloats(3, 'float', 0.5, 'float', 1.5, 'float', 2.0), 4.0);
        assert.equal(SumVariadicFloats(2, 'float', 0.1, 'float', 0.1), Math.fround(0.1) * 2);
        assert.equal(SumVariadicFloats(0), 0.0);
        assert.equal(SumVariadicInts(3, 'int8_t', 200, 'uint8_t', 200, 'int16_t', 40000), -25392);
        assert.equal(SumVariadicInts(2, 'bool', true, 'bool', false), 1);
        assert.equal(SumVariadicInts(1, 'uint16_t', 65535), 65535);
        assert.equal(SumVariadicInts(1, 'int32_t', -1000000), -1000000);
        assert.equal(SumVariadicInts(0), 0);

        // Specific test to test split struct in AAPCS32 ABI
        assert.equal(ConcatenateIJK4(5, 6, 1, { i: 2, j: 3, k: 4 }), '561234');

        // Test bool and 64-bit integer members to avoid regressions with JS conversion
        assert.deepEqual(ThroughBoolInt({ b: true, i: 5 }), { b: true, i: 5 });
        assert.deepEqual(ThroughBoolInt({ b: false, i: -3 }), { b: false, i: -3 });
        assert.deepEqual(ThroughBoolInt({ i: 7 }), { b: false, i: 7 });
        assert.deepEqual(ThroughBoolInt({}), { b: false, i: 0 });
        assert.throws(() => ThroughBoolInt({ b: 'foo', i: 5 }), TypeError);
        assert.deepEqual(ThroughMixedInts({ b: true, i: -9007199254740992, u: 18446744073709551598n }), { b: true, i: -9007199254740992, u: 18446744073709551598n });
        assert.deepEqual(ThroughMixedInts({ b: false, i: 9007199254740993n, u: 9007199254740993n }), { b: false, i: 9007199254740993n, u: 9007199254740993n });
        assert.deepEqual(ThroughMixedInts({ b: true, i: -4294967296, u: 4294967296 }), { b: true, i: -4294967296, u: 4294967296 });
        assert.deepEqual(ThroughMixedInts({ b: true, i: -9223372036854775808n, u: 18446744073709551615n }), { b: true, i: -9223372036854775808n, u: 18446744073709551615n });
        assert.deepEqual(ThroughMixedInts({}), { b: false, i: 0, u: 0 });
        assert.throws(() => ThroughMixedInts({ i: 'foo' }), /Unexpected String value/);

        // Test reported function names and arity
        assert.equal(Int32ToDouble.name, 'Int32ToDouble');
        assert.equal(ConcatenateToInt4.name, 'ConcatenateToInt4');
        assert.equal(MakePolymorphBFG.name, 'MakePolymorphBFG');
        assert.equal(ThroughFloat2.name, 'ThroughFloat2');
        assert.equal(ThroughDouble3.name, 'ThroughDouble3');
        assert.equal(AddFloat2Multi.name, 'AddFloat2Multi');
        assert.equal(Delete.name, 'delete');
        assert.equal(PrintFmt.name, 'PrintFmt');
        assert.equal(Int32ToDouble.async.name, 'Int32ToDouble');
        assert.equal(ConcatenateToInt4.async.name, 'ConcatenateToInt4');
        assert.equal(MakePolymorphBFG.async.name, 'MakePolymorphBFG');
        assert.equal(ThroughFloat2.async.name, 'ThroughFloat2');
        assert.equal(ThroughDouble3.async.name, 'ThroughDouble3');
        assert.equal(AddFloat2Multi.async.name, 'AddFloat2Multi');
        assert.equal(Delete.async.name, 'delete');
        assert.equal(Int32ToDouble.length, 1);
        assert.equal(ConcatenateToInt4.length, 12);
        assert.equal(MakePolymorphBFG.length, 5);
        assert.equal(PackFloat2.length, 3);
        assert.equal(ThroughFloat2.length, 1);
        assert.equal(ThroughDouble3.length, 1);
        assert.equal(AddFloat2Multi.length, 3);
        assert.equal(PackDouble3.length, 4);
        assert.equal(PrintFmt.length, 1);
        assert.equal(Delete.length, 1);
        assert.equal(Int32ToDouble.async.length, 1 + 1);
        assert.equal(ConcatenateToInt4.async.length, 12 + 1);
        assert.equal(MakePolymorphBFG.async.length, 5 + 1);
        assert.equal(PackFloat2.async.length, 3 + 1);
        assert.equal(ThroughFloat2.async.length, 1 + 1);
        assert.equal(ThroughDouble3.async.length, 1 + 1);
        assert.equal(AddFloat2Multi.async.length, 3 + 1);
        assert.equal(PackDouble3.async.length, 4 + 1);
        assert.equal(Delete.async.length, 1 + 1);

        if (global.gc != null) {
            await new Promise(resolve => setTimeout(resolve, 0));
            global.gc();

            if (!iter)
                console.log('Heap usage after first iteration:', formatMib(process.memoryUsage().heapUsed));
        }
    }

    if (global.gc != null) {
        for (let i = 0; i < 3; i++) {
            await new Promise(resolve => setTimeout(resolve, 0));
            global.gc();
        }

        let refs = temporary_types.reduce((acc, ref) => acc + (ref.deref() ? 1 : 0), 0);
        assert.ok(refs < temporary_types.length); // Can't be sure the GC got them all

        temporary_types.length = 0;

        for (let i = 0; i < 3; i++) {
            await new Promise(resolve => setTimeout(resolve, 0));
            global.gc();
        }

        console.log('Heap usage after last iteration:', formatMib(process.memoryUsage().heapUsed));
    }

    lib.unload();
}

function detectGlibc() {
    let report = getProcessReport();

    if (process.platform != 'linux')
        return false;
    if (report.header?.glibcVersionRuntime == null)
        return false;

    return true;
}

function getProcessReport() {
    let report = process.report.getReport();

    // Convoluted way to avoid TypeScript error when accessing report.header?
    // without using any TypeScript syntax (such as "as any").
    let obj = {};
    for (let key in report)
        obj[key] = report[key];
    return obj;
}

function formatMib(size) {
    return (size / 1024 / 1024).toFixed(1) + ' MiB';
}
