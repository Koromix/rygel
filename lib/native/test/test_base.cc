// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Niels Martignène <niels.martignene@protonmail.com>

#include "lib/native/base/base.hh"
#include "test.hh"

#include <string>
#include <unordered_map>
#if !defined(_WIN32)
    #include <fnmatch.h>
#endif

// Comparative benchmarks
#if defined(_WIN32)
    extern "C" __declspec(dllimport) int __stdcall PathMatchSpecA(const char *pszFile, const char *pszSpec);
#endif
#include "musl/fnmatch.h"
#include "vendor/stb/stb_sprintf.h"
#include "vendor/fmt/include/fmt/format.h"
#include "vendor/fmt/include/fmt/compile.h"

namespace K {

TEST_FUNCTION("base/FormatDouble")
{
    char buf[512];

    // Simple stuff
    TEST_STR(Fmt(buf, "%1", 0.0), "0");
    TEST_STR(Fmt(buf, "%1", 1e-4), "0.0001");
    TEST_STR(Fmt(buf, "%1", 1e-7), "1e-7");
    TEST_STR(Fmt(buf, "%1", 9.999e-7), "9.999e-7");
    TEST_STR(Fmt(buf, "%1", 1e10), "10000000000");
    TEST_STR(Fmt(buf, "%1", 1e11), "100000000000");
    TEST_STR(Fmt(buf, "%1", 1234e7), "12340000000");
    TEST_STR(Fmt(buf, "%1", 1234e-2), "12.34");
    TEST_STR(Fmt(buf, "%1", 1234e-6), "0.001234");

    // Float vs Double
    TEST_STR(Fmt(buf, "%1", 0.1f), "0.1");
    TEST_STR(Fmt(buf, "%1", double(0.1f)), "0.10000000149011612");

    // Typical Grisu/Grisu2/Grisu3 errors
    TEST_STR(Fmt(buf, "%1", 1e23), "1e+23");
    TEST_STR(Fmt(buf, "%1", 9e-265), "9e-265");
    TEST_STR(Fmt(buf, "%1", 5.423717798060526e+125), "5.423717798060526e+125");
    TEST_STR(Fmt(buf, "%1", 1.372371880954233e-288), "1.372371880954233e-288");
    TEST_STR(Fmt(buf, "%1", 55388492.622190244), "55388492.622190244");
    TEST_STR(Fmt(buf, "%1", 2.2506787569811123e-253), "2.2506787569811123e-253");
    TEST_STR(Fmt(buf, "%1", 2.9802322387695312e-8), "2.9802322387695312e-8");

    // Fixed precision
    TEST_STR(Fmt(buf, "%1", FmtDouble(12.243, 2, 2)), "12.24");
    TEST_STR(Fmt(buf, "%1", FmtDouble(0.1, 1, 1)), "0.1");
    TEST_STR(Fmt(buf, "%1", FmtDouble(0.8, 1, 1)), "0.8");
    TEST_STR(Fmt(buf, "%1", FmtDouble(0.01, 1, 1)), "0.0");
    TEST_STR(Fmt(buf, "%1", FmtDouble(0.08, 1, 1)), "0.1");
    TEST_STR(Fmt(buf, "%1", FmtDouble(0.001, 1, 1)), "0.0");
    TEST_STR(Fmt(buf, "%1", FmtDouble(0.008, 1, 1)), "0.0");
    TEST_STR(Fmt(buf, "%1", FmtDouble(9.999, 1, 1)), "10.0");
    TEST_STR(Fmt(buf, "%1", FmtDouble(9.55, 1, 1)), "9.6");
    TEST_STR(Fmt(buf, "%1", FmtDouble(9.95, 1, 1)), "10.0");
    TEST_STR(Fmt(buf, "%1", FmtDouble(0.02, 0, 1)), "0");
    TEST_STR(Fmt(buf, "%1", FmtDouble(0.2, 0, 0)), "0");
    TEST_STR(Fmt(buf, "%1", FmtDouble(0.6, 0, 0)), "0");
    TEST_STR(Fmt(buf, "%1", FmtDouble(1.6, 0, 0)), "2");
    TEST_STR(Fmt(buf, "%1", FmtDouble(10.6, 0, 0)), "11");
    TEST_STR(Fmt(buf, "%1", FmtDouble(10.2, 0, 0)), "10");
}

TEST_FUNCTION("base/FormatSize")
{
    char buf[512];

    // Memory sizes (binary / 1024)
    TEST_STR(Fmt(buf, "%1", FmtMemSize(999)), "999 B");
    TEST_STR(Fmt(buf, "%1", FmtMemSize(1024)), "1.000 kiB");
    TEST_STR(Fmt(buf, "%1", FmtMemSize(1025)), "1.001 kiB");
    TEST_STR(Fmt(buf, "%1", FmtMemSize(10240)), "10.00 kiB");
    TEST_STR(Fmt(buf, "%1", FmtMemSize(10243)), "10.00 kiB");
    TEST_STR(Fmt(buf, "%1", FmtMemSize(10247)), "10.01 kiB");
    TEST_STR(Fmt(buf, "%1", FmtMemSize(1048523)), "1023.9 kiB");
    TEST_STR(Fmt(buf, "%1", FmtMemSize(1048524)), "1.000 MiB");
    TEST_STR(Fmt(buf, "%1", FmtMemSize(1073688136)), "1023.9 MiB");
    TEST_STR(Fmt(buf, "%1", FmtMemSize(1073688137)), "1.000 GiB");
    TEST_STR(Fmt(buf, "%1", FmtMemSize(10736881370)), "10.00 GiB");
    TEST_STR(Fmt(buf, "%1", FmtMemSize(107368813700)), "100.0 GiB");

    // Disk sizes (SI / 1000)
    TEST_STR(Fmt(buf, "%1", FmtDiskSize(999)), "999 B");
    TEST_STR(Fmt(buf, "%1", FmtDiskSize(1000)), "1.000 kB");
    TEST_STR(Fmt(buf, "%1", FmtDiskSize(1001)), "1.001 kB");
    TEST_STR(Fmt(buf, "%1", FmtDiskSize(10000)), "10.00 kB");
    TEST_STR(Fmt(buf, "%1", FmtDiskSize(10001)), "10.00 kB");
    TEST_STR(Fmt(buf, "%1", FmtDiskSize(10005)), "10.01 kB");
    TEST_STR(Fmt(buf, "%1", FmtDiskSize(999900)), "999.9 kB");
    TEST_STR(Fmt(buf, "%1", FmtDiskSize(999949)), "999.9 kB");
    TEST_STR(Fmt(buf, "%1", FmtDiskSize(999999)), "1.000 MB");
    TEST_STR(Fmt(buf, "%1", FmtDiskSize(1000000)), "1.000 MB");
    TEST_STR(Fmt(buf, "%1", FmtDiskSize(1001499)), "1.001 MB");
    TEST_STR(Fmt(buf, "%1", FmtDiskSize(1001500)), "1.002 MB");
    TEST_STR(Fmt(buf, "%1", FmtDiskSize(1000000000)), "1.000 GB");
    TEST_STR(Fmt(buf, "%1", FmtDiskSize(1001499000)), "1.001 GB");
    TEST_STR(Fmt(buf, "%1", FmtDiskSize(1001500000)), "1.002 GB");
    TEST_STR(Fmt(buf, "%1", FmtDiskSize(10000000000000)), "10000.0 GB");
}

TEST_FUNCTION("base/MatchPathName")
{
#define CHECK_PATH_SPEC(Pattern, Path, Expected) \
        TEST_EQ(MatchPathName((Path), (Pattern)), (Expected))

    // Stolen from FreeBSD
    CHECK_PATH_SPEC("", "", true);
    CHECK_PATH_SPEC("a", "a", true);
    CHECK_PATH_SPEC("a", "b", false);
#if defined(_WIN32)
    CHECK_PATH_SPEC("a", "A", true);
#else
    CHECK_PATH_SPEC("a", "A", false);
#endif
    CHECK_PATH_SPEC("*", "a", true);
    CHECK_PATH_SPEC("*", "aa", true);
    CHECK_PATH_SPEC("*a", "a", true);
    CHECK_PATH_SPEC("*a", "b", false);
    CHECK_PATH_SPEC("*a*", "b", false);
    CHECK_PATH_SPEC("*a*b*", "ab", true);
    CHECK_PATH_SPEC("*a*b*", "qaqbq", true);
    CHECK_PATH_SPEC("*a*bb*", "qaqbqbbq", true);
    CHECK_PATH_SPEC("*a*bc*", "qaqbqbcq", true);
    CHECK_PATH_SPEC("*a*bb*", "qaqbqbb", true);
    CHECK_PATH_SPEC("*a*bc*", "qaqbqbc", true);
    CHECK_PATH_SPEC("*a*bb", "qaqbqbb", true);
    CHECK_PATH_SPEC("*a*bc", "qaqbqbc", true);
    CHECK_PATH_SPEC("*a*bb", "qaqbqbbq", false);
    CHECK_PATH_SPEC("*a*bc", "qaqbqbcq", false);
    CHECK_PATH_SPEC("*a*a*a*a*a*a*a*a*a*a*", "aaaaaaaaa", false);
    CHECK_PATH_SPEC("*a*a*a*a*a*a*a*a*a*a*", "aaaaaaaaaa", true);
    CHECK_PATH_SPEC("*a*a*a*a*a*a*a*a*a*a*", "aaaaaaaaaaa", true);
    CHECK_PATH_SPEC(".*.*.*.*.*.*.*.*.*.*", ".........", false);
    CHECK_PATH_SPEC(".*.*.*.*.*.*.*.*.*.*", "..........", true);
    CHECK_PATH_SPEC(".*.*.*.*.*.*.*.*.*.*", "...........", true);
    CHECK_PATH_SPEC("*?*?*?*?*?*?*?*?*?*?*", "123456789", false);
    CHECK_PATH_SPEC("??????????*", "123456789", false);
    CHECK_PATH_SPEC("*??????????", "123456789", false);
    CHECK_PATH_SPEC("*?*?*?*?*?*?*?*?*?*?*", "1234567890", true);
    CHECK_PATH_SPEC("??????????*", "1234567890", true);
    CHECK_PATH_SPEC("*??????????", "1234567890", true);
    CHECK_PATH_SPEC("*?*?*?*?*?*?*?*?*?*?*", "12345678901", true);
    CHECK_PATH_SPEC("??????????*", "12345678901", true);
    CHECK_PATH_SPEC("*??????????", "12345678901", true);
    CHECK_PATH_SPEC(".*", ".", true);
    CHECK_PATH_SPEC(".*", "..", true);
    CHECK_PATH_SPEC(".*", ".a", true);
    CHECK_PATH_SPEC("a*", "a.", true);
    CHECK_PATH_SPEC("a/a", "a/a", true);
    CHECK_PATH_SPEC("a/*", "a/a", true);
    CHECK_PATH_SPEC("*/a", "a/a", true);
    CHECK_PATH_SPEC("*/*", "a/a", true);
    CHECK_PATH_SPEC("a*b/*", "abbb/x", true);
    CHECK_PATH_SPEC("a*b/*", "abbb/.x", true);
    CHECK_PATH_SPEC("*", "a/a", false);
    CHECK_PATH_SPEC("*/*", "a/a/a", false);
    CHECK_PATH_SPEC("a", "a/b", false);
    CHECK_PATH_SPEC("*", "a/b", false);
    CHECK_PATH_SPEC("*b", "a/b", false);

    // Stolen from glibc
    CHECK_PATH_SPEC("*.c", "foo.c", true);
    CHECK_PATH_SPEC("*.c", ".c", true);
    CHECK_PATH_SPEC("*.a", "foo.c", false);
    CHECK_PATH_SPEC("*.c", ".foo.c", true);
    CHECK_PATH_SPEC("a/*.c", "a/x.c", true);
    CHECK_PATH_SPEC("a*.c", "a/x.c", false);
    CHECK_PATH_SPEC("*/foo", "/foo", true);
    CHECK_PATH_SPEC("*", "a/b", false);
    CHECK_PATH_SPEC("??""/b", "aa/b", true);
    CHECK_PATH_SPEC("???b", "aa/b", false);

    // Those are mine
    CHECK_PATH_SPEC("xxx", "xxx", true);
    CHECK_PATH_SPEC("x?x", "xxx", true);
    CHECK_PATH_SPEC("xxxx", "xxx", false);
    CHECK_PATH_SPEC("x*x", "xxx", true);
    CHECK_PATH_SPEC("*c", "abc", true);
    CHECK_PATH_SPEC("*b", "abc", false);
    CHECK_PATH_SPEC("a*", "abc", true);
    CHECK_PATH_SPEC("*d*", "abc", false);
    CHECK_PATH_SPEC("*b*", "abc", true);
    CHECK_PATH_SPEC("a*d*/f", "abcqzdde/f", true);
    CHECK_PATH_SPEC("a*d**f", "abcqzdde/f", true);
    CHECK_PATH_SPEC("a*d*f", "abcqzdde/f", false);

#undef CHECK_PATH_SPEC
}

TEST_FUNCTION("base/FastRandom")
{
    for (int i = 0; i < 2; i++) {
        FastRandom rng(42);

        TEST_EQ(rng.GetInt(1, 24097), 18776);
        TEST_EQ(rng.GetInt(1, 24097), 20580);
        TEST_EQ(rng.GetInt(1, 24097), 12480);
        TEST_EQ(rng.GetInt(1, 24097), 13705);
        TEST_EQ(rng.GetInt(1, 24097), 23606);
        TEST_EQ(rng.GetInt(1, 24097), 18997);
        TEST_EQ(rng.GetInt(1, 24097), 3751);
        TEST_EQ(rng.GetInt(1, 24097), 2556);
        TEST_EQ(rng.GetInt(1, 24097), 20979);
        TEST_EQ(rng.GetInt(1, 24097), 9832);
        TEST_EQ(rng.GetInt(1, 24097), 5825);
        TEST_EQ(rng.GetInt(1, 24097), 1645);
        TEST_EQ(rng.GetInt(1, 24097), 3272);
        TEST_EQ(rng.GetInt(1, 24097), 3614);
        TEST_EQ(rng.GetInt(1, 24097), 21157);
        TEST_EQ(rng.GetInt(1, 24097), 19320);
        TEST_EQ(rng.GetInt(1, 24097), 6459);
        TEST_EQ(rng.GetInt(1, 24097), 12383);
        TEST_EQ(rng.GetInt(1, 24097), 2714);
        TEST_EQ(rng.GetInt(1, 24097), 791);
        TEST_EQ(rng.GetInt(1, 24097), 3227);
    }

    for (int i = 0; i < 2; i++) {
        FastRandom rng(24);

        TEST_EQ(rng.GetInt(1, 24097), 931);
        TEST_EQ(rng.GetInt(1, 24097), 10937);
        TEST_EQ(rng.GetInt(1, 24097), 23722);
        TEST_EQ(rng.GetInt(1, 24097), 4287);
        TEST_EQ(rng.GetInt(1, 24097), 3511);
        TEST_EQ(rng.GetInt(1, 24097), 4221);
        TEST_EQ(rng.GetInt(1, 24097), 24011);
        TEST_EQ(rng.GetInt(1, 24097), 12267);
        TEST_EQ(rng.GetInt(1, 24097), 19237);
        TEST_EQ(rng.GetInt(1, 24097), 17957);
        TEST_EQ(rng.GetInt(1, 24097), 12928);
        TEST_EQ(rng.GetInt(1, 24097), 7037);
        TEST_EQ(rng.GetInt(1, 24097), 4299);
        TEST_EQ(rng.GetInt(1, 24097), 14853);
        TEST_EQ(rng.GetInt(1, 24097), 4323);
        TEST_EQ(rng.GetInt(1, 24097), 4861);
        TEST_EQ(rng.GetInt(1, 24097), 19231);
        TEST_EQ(rng.GetInt(1, 24097), 12924);
        TEST_EQ(rng.GetInt(1, 24097), 9126);
        TEST_EQ(rng.GetInt(1, 24097), 20133);
        TEST_EQ(rng.GetInt(1, 24097), 20881);
    }

    for (int i = 4; i < 1000; i++) {
        FastRandom rng;

        for (int j = 0; j < 10000; j++) {
            int value = rng.GetInt(0, i);
            TEST_EX(value >= 0 && value < i, "GetInt(0, %2): %1 >= 0 && %1 < %2", value, i);
        }

        for (int j = 0; j < 10000; j++) {
            int64_t value = rng.GetInt64(0, i);
            TEST_EX(value >= 0 && value < i, "GetInt(0, %2): %1 >= 0 && %1 < %2", value, i);
        }
    }
}

TEST_FUNCTION("base/CmpStr")
{
#define CMP_GT(Str1, Str2) \
        do { \
            Span<const char> span1 = (Str1); \
            Span<const char> span2 = (Str2); \
             \
            TEST_GT(CmpStr(span1.ptr, span2.ptr), 0); \
            TEST_GT(CmpStr(span1, span2.ptr), 0); \
            TEST_GT(CmpStr(span1.ptr, span2), 0); \
            TEST_GT(CmpStr(span1, span2), 0); \
        } while (false)
#define CMP_LT(Str1, Str2) \
        do { \
            Span<const char> span1 = (Str1); \
            Span<const char> span2 = (Str2); \
             \
            TEST_LT(CmpStr(span1.ptr, span2.ptr), 0); \
            TEST_LT(CmpStr(span1, span2.ptr), 0); \
            TEST_LT(CmpStr(span1.ptr, span2), 0); \
            TEST_LT(CmpStr(span1, span2), 0); \
        } while (false)
#define CMP_EQ(Str1, Str2) \
        do { \
            Span<const char> span1 = (Str1); \
            Span<const char> span2 = (Str2); \
             \
            TEST_EQ(CmpStr(span1.ptr, span2.ptr), 0); \
            TEST_EQ(CmpStr(span1, span2.ptr), 0); \
            TEST_EQ(CmpStr(span1.ptr, span2), 0); \
            TEST_EQ(CmpStr(span1, span2), 0); \
        } while (false)

    CMP_GT("b", "a");
    CMP_LT("a", "b");
    CMP_LT("aa", "b");
    CMP_GT("abc", "ab");
    CMP_LT("ab", "abc");

    CMP_GT("10", "1");
    CMP_LT("10", "2");
    CMP_LT("ab-10", "ab-2");
    CMP_LT("ab-10", "ac-10");

    CMP_LT("1", "10");
    CMP_GT("2", "10");
    CMP_GT("ab-2", "ab-10");
    CMP_GT("ac-10", "ab-10");

    CMP_LT("00001", "02");
    CMP_LT("00002", "02");
    CMP_LT("00003", "02");
    CMP_LT("P00001", "P02");
    CMP_LT("P00002", "P02");
    CMP_LT("P00003", "P02");

    CMP_EQ("01", "01");
    CMP_EQ("02", "02");
    CMP_EQ("01ab", "01ab");
    CMP_LT("01ab", "01ac");
    CMP_GT("01ac", "01ab");

    CMP_GT("20", "10");
    CMP_LT("10", "20");
    CMP_GT("X20", "X10");
    CMP_LT("X10", "X20");

#undef CMP_EQ
#undef CMP_LT
#undef CMP_GT
}

TEST_FUNCTION("base/CmpNatural")
{
    TEST_GT(CmpNatural("b", "a"), 0);
    TEST_LT(CmpNatural("a", "b"), 0);
    TEST_LT(CmpNatural("aa", "b"), 0);
    TEST_GT(CmpNatural("abc", "ab"), 0);
    TEST_LT(CmpNatural("ab", "abc"), 0);

    TEST_GT(CmpNatural("10", "1"), 0);
    TEST_GT(CmpNatural("10", "2"), 0);
    TEST_GT(CmpNatural("ab-10", "ab-2"), 0);
    TEST_LT(CmpNatural("ab-10", "ac-10"), 0);

    TEST_LT(CmpNatural("1", "10"), 0);
    TEST_LT(CmpNatural("2", "10"), 0);
    TEST_LT(CmpNatural("ab-2", "ab-10"), 0);
    TEST_GT(CmpNatural("ac-10", "ab-10"), 0);

    TEST_LT(CmpNatural("00001", "02"), 0);
    TEST_EQ(CmpNatural("00002", "02"), 0);
    TEST_GT(CmpNatural("00003", "02"), 0);
    TEST_LT(CmpNatural("P00001", "P02"), 0);
    TEST_EQ(CmpNatural("P00002", "P02"), 0);
    TEST_GT(CmpNatural("P00003", "P02"), 0);
    TEST_EQ(CmpNatural("02", "00002"), 0);

    TEST_EQ(CmpNatural("01", "01"), 0);
    TEST_EQ(CmpNatural("02", "02"), 0);
    TEST_EQ(CmpNatural("01ab", "01ab"), 0);
    TEST_LT(CmpNatural("01ab", "01ac"), 0);
    TEST_GT(CmpNatural("01ac", "01ab"), 0);

    TEST_GT(CmpNatural("20", "10"), 0);
    TEST_GT(CmpNatural("20", "11"), 0);
    TEST_GT(CmpNatural("20", "12"), 0);
    TEST_GT(CmpNatural("22", "12"), 0);
    TEST_GT(CmpNatural("23", "12"), 0);
    TEST_LT(CmpNatural("10", "20"), 0);
    TEST_LT(CmpNatural("11", "20"), 0);
    TEST_LT(CmpNatural("12", "20"), 0);
    TEST_LT(CmpNatural("12", "22"), 0);
    TEST_LT(CmpNatural("12", "23"), 0);
    TEST_GT(CmpNatural("X20", "X10"), 0);
    TEST_GT(CmpNatural("X20", "X12"), 0);
    TEST_LT(CmpNatural("X10", "X20"), 0);
    TEST_LT(CmpNatural("X12", "X20"), 0);

    TEST_GT(CmpNatural("00002t", "02s"), 0);
    TEST_LT(CmpNatural("00002s", "02t"), 0);
    TEST_LT(CmpNatural("02s", "00002t"), 0);
    TEST_GT(CmpNatural("02t", "00002s"), 0);
}

TEST_FUNCTION("base/ParseBool")
{
    PushLogFilter([](LogLevel, const char *, const char *, FunctionRef<LogFunc>) {});
    K_DEFER { PopLogFilter(); };

#define VALID(Str, Flags, Value, Remain) \
        do { \
            bool value; \
            Span<const char> remain; \
            bool valid = ParseBool((Str), &value, (Flags), &remain); \
             \
            TEST_EX(valid && value == (Value) && remain.len == (Remain), \
                    "%1: Valid %2 [%3] == %4 %5 [%6]", (Str), (Value), (Remain), valid ? "Valid" : "Invalid", value, remain.len); \
        } while (false)
#define INVALID(Str, Flags) \
        do { \
            bool value; \
            bool valid = ParseBool((Str), &value, (Flags)); \
             \
            TEST_EX(!valid, "%1: Invalid == %2 %3", (Str), valid ? "Valid" : "Invalid", value); \
        } while (false)

    VALID("1", K_DEFAULT_PARSE_FLAGS, true, 0);
    VALID("on", K_DEFAULT_PARSE_FLAGS, true, 0);
    VALID("y", K_DEFAULT_PARSE_FLAGS, true, 0);
    VALID("yes", K_DEFAULT_PARSE_FLAGS, true, 0);
    VALID("true", K_DEFAULT_PARSE_FLAGS, true, 0);

    VALID("0", K_DEFAULT_PARSE_FLAGS, false, 0);
    VALID("off", K_DEFAULT_PARSE_FLAGS, false, 0);
    VALID("n", K_DEFAULT_PARSE_FLAGS, false, 0);
    VALID("no", K_DEFAULT_PARSE_FLAGS, false, 0);
    VALID("false", K_DEFAULT_PARSE_FLAGS, false, 0);

    VALID("true", K_DEFAULT_PARSE_FLAGS, true, 0);
    VALID("TrUe", K_DEFAULT_PARSE_FLAGS, true, 0);
    INVALID("trues", K_DEFAULT_PARSE_FLAGS);
    VALID("FALSE!", 0, false, 1);
    VALID("Y", K_DEFAULT_PARSE_FLAGS, true, 0);
    INVALID("YE", K_DEFAULT_PARSE_FLAGS);
    VALID("yes", 0, true, 0);
    VALID("yes!!!", 0, true, 3);
    VALID("n+", 0, false, 1);
    VALID("no+", 0, false, 1);
    INVALID("no+", K_DEFAULT_PARSE_FLAGS);

#undef INVALID
#undef VALID
}

TEST_FUNCTION("base/ParseSize")
{
    PushLogFilter([](LogLevel, const char *, const char *, FunctionRef<LogFunc>) {});
    K_DEFER { PopLogFilter(); };

#define VALID(Str, Flags, Value, Remain) \
        do { \
            int64_t value; \
            Span<const char> remain; \
            bool valid = ParseSize((Str), &value, (Flags), &remain); \
             \
            TEST_EX(valid && value == (Value) && remain.len == (Remain), \
                    "%1: Valid %2 [%3] == %4 %5 [%6]", (Str), (Value), (Remain), valid ? "Valid" : "Invalid", value, remain.len); \
        } while (false)
#define INVALID(Str, Flags) \
        do { \
            int64_t value; \
            bool valid = ParseSize((Str), &value, (Flags)); \
             \
            TEST_EX(!valid, "%1: Invalid == %2 %3", (Str), valid ? "Valid" : "Invalid", value); \
        } while (false)

    VALID("1", K_DEFAULT_PARSE_FLAGS, 1, 0);
    VALID("2147483648", K_DEFAULT_PARSE_FLAGS, 2147483648, 0);
    VALID("4294967295", K_DEFAULT_PARSE_FLAGS, 4294967295, 0);
    INVALID("1S", K_DEFAULT_PARSE_FLAGS);

    VALID("4B", K_DEFAULT_PARSE_FLAGS, 4, 0);
    VALID("4k", K_DEFAULT_PARSE_FLAGS, 4000, 0);
    VALID("4M", K_DEFAULT_PARSE_FLAGS, 4000000, 0);
    VALID("4G", K_DEFAULT_PARSE_FLAGS, 4000000000, 0);
    VALID("4T", K_DEFAULT_PARSE_FLAGS, 4000000000000ll, 0);
    VALID("4s", 0, 4, 1);
    INVALID("4s", K_DEFAULT_PARSE_FLAGS);

    VALID("4G", K_DEFAULT_PARSE_FLAGS, 4000000000, 0);
    VALID("4Gi", 0, 4000000000, 1);
    INVALID("4Gi", K_DEFAULT_PARSE_FLAGS);

#undef INVALID
#undef VALID
}

TEST_FUNCTION("base/ParseDuration")
{
    PushLogFilter([](LogLevel, const char *, const char *, FunctionRef<LogFunc>) {});
    K_DEFER { PopLogFilter(); };

#define VALID(Str, Flags, Value, Remain) \
        do { \
            int64_t value; \
            Span<const char> remain; \
            bool valid = ParseDuration((Str), &value, (Flags), &remain); \
             \
            TEST_EX(valid && value == (Value) && remain.len == (Remain), \
                    "%1: Valid %2 [%3] == %4 %5 [%6]", (Str), (Value), (Remain), valid ? "Valid" : "Invalid", value, remain.len); \
        } while (false)
#define INVALID(Str, Flags) \
        do { \
            int64_t value; \
            bool valid = ParseDuration((Str), &value, (Flags)); \
             \
            TEST_EX(!valid, "%1: Invalid == %2 %3", (Str), valid ? "Valid" : "Invalid", value); \
        } while (false)

    VALID("1", K_DEFAULT_PARSE_FLAGS, 1000, 0);
    VALID("300", K_DEFAULT_PARSE_FLAGS, 300000, 0);
    INVALID("1p", K_DEFAULT_PARSE_FLAGS);

    VALID("4s", K_DEFAULT_PARSE_FLAGS, 4000, 0);
    VALID("4m", K_DEFAULT_PARSE_FLAGS, 4000 * 60, 0);
    VALID("4h", K_DEFAULT_PARSE_FLAGS, 4000 * 3600, 0);
    VALID("4d", K_DEFAULT_PARSE_FLAGS, 4000 * 86400, 0);
    VALID("4w", 0, 4000, 1);
    INVALID("4w", K_DEFAULT_PARSE_FLAGS);

    VALID("4d", K_DEFAULT_PARSE_FLAGS, 4000 * 86400, 0);
    VALID("4dt", 0, 4000 * 86400, 1);
    INVALID("4dt", K_DEFAULT_PARSE_FLAGS);

#undef INVALID
#undef VALID
}

TEST_FUNCTION("base/LocalDate")
{
#define WEEKDAY(Str, WeekDay) \
        do { \
            LocalDate date; \
            TEST(ParseDate((Str), &date)); \
            int weekday = date.IsoWeekDay(); \
            TEST_EX(weekday == (WeekDay), "%1: weekday %2, expected %3", (Str), weekday, (WeekDay)); \
        } while (false)

    // Random list generated with Python, with isoweekday()
    WEEKDAY("2111-02-26", 4);
    WEEKDAY("2144-03-22", 7);
    WEEKDAY("2015-12-03", 4);
    WEEKDAY("2177-03-29", 6);
    WEEKDAY("2078-09-21", 3);
    WEEKDAY("1947-10-27", 1);
    WEEKDAY("2028-02-13", 7);
    WEEKDAY("2171-01-18", 5);
    WEEKDAY("2037-10-06", 2);
    WEEKDAY("1938-11-16", 3);
    WEEKDAY("1950-05-29", 1);
    WEEKDAY("2017-05-09", 2);
    WEEKDAY("2194-07-15", 2);
    WEEKDAY("2006-07-03", 1);
    WEEKDAY("2015-02-11", 3);
    WEEKDAY("1984-11-26", 1);
    WEEKDAY("2147-12-14", 4);
    WEEKDAY("1915-08-03", 2);
    WEEKDAY("1902-10-11", 6);
    WEEKDAY("1953-01-06", 2);
    WEEKDAY("2070-03-19", 3);
    WEEKDAY("2083-11-27", 6);
    WEEKDAY("2116-02-27", 4);
    WEEKDAY("1995-04-09", 7);
    WEEKDAY("2193-05-26", 7);
    WEEKDAY("2101-01-20", 4);
    WEEKDAY("2025-07-25", 5);
    WEEKDAY("2136-09-06", 4);
    WEEKDAY("2148-05-03", 5);
    WEEKDAY("1940-11-09", 6);
    WEEKDAY("2064-12-08", 1);
    WEEKDAY("2108-01-29", 7);
    WEEKDAY("2100-04-19", 1);
    WEEKDAY("2022-12-11", 7);
    WEEKDAY("2133-03-19", 4);
    WEEKDAY("1971-03-04", 4);
    WEEKDAY("2188-08-31", 7);
    WEEKDAY("1929-10-08", 2);
    WEEKDAY("2189-04-25", 6);
    WEEKDAY("2071-07-26", 7);
    WEEKDAY("2155-11-15", 6);
    WEEKDAY("2063-04-13", 5);
    WEEKDAY("2198-09-07", 5);
    WEEKDAY("2080-11-30", 6);
    WEEKDAY("1944-07-22", 6);
    WEEKDAY("2017-09-23", 6);
    WEEKDAY("2152-12-07", 4);
    WEEKDAY("2055-06-20", 7);
    WEEKDAY("2080-04-06", 6);
    WEEKDAY("2115-08-08", 4);
    WEEKDAY("2028-08-05", 6);
    WEEKDAY("2114-09-09", 7);
    WEEKDAY("2041-10-01", 2);
    WEEKDAY("2098-12-29", 1);
    WEEKDAY("2056-04-28", 5);
    WEEKDAY("1930-05-29", 4);
    WEEKDAY("2136-07-21", 6);
    WEEKDAY("1908-02-10", 1);
    WEEKDAY("2138-09-06", 6);
    WEEKDAY("1902-12-05", 5);
    WEEKDAY("2076-09-07", 1);
    WEEKDAY("2008-01-29", 2);
    WEEKDAY("2157-02-03", 4);
    WEEKDAY("1927-10-22", 6);
    WEEKDAY("2134-06-16", 3);
    WEEKDAY("2157-03-12", 6);
    WEEKDAY("1963-03-28", 4);
    WEEKDAY("2030-09-17", 2);
    WEEKDAY("2138-08-27", 3);
    WEEKDAY("2006-03-13", 1);
    WEEKDAY("1932-10-12", 3);
    WEEKDAY("2163-08-06", 6);
    WEEKDAY("2152-12-12", 2);
    WEEKDAY("2037-01-06", 2);
    WEEKDAY("2187-09-29", 6);
    WEEKDAY("1903-03-09", 1);
    WEEKDAY("2055-02-19", 5);
    WEEKDAY("1909-06-18", 5);
    WEEKDAY("1935-12-01", 7);
    WEEKDAY("2159-05-29", 2);
    WEEKDAY("2021-08-03", 2);
    WEEKDAY("2159-12-16", 7);
    WEEKDAY("2042-10-20", 1);
    WEEKDAY("1916-12-29", 5);
    WEEKDAY("1901-04-24", 3);
    WEEKDAY("1991-03-30", 6);
    WEEKDAY("1999-05-13", 4);
    WEEKDAY("2082-05-16", 6);
    WEEKDAY("2187-07-04", 3);
    WEEKDAY("2060-06-20", 7);
    WEEKDAY("2040-06-20", 3);
    WEEKDAY("1990-11-14", 3);
    WEEKDAY("2044-08-03", 3);
    WEEKDAY("2072-12-07", 3);
    WEEKDAY("2002-07-19", 5);
    WEEKDAY("2089-01-07", 5);
    WEEKDAY("2082-12-13", 7);
    WEEKDAY("2071-11-13", 5);
    WEEKDAY("2129-07-25", 1);
    WEEKDAY("2000-07-30", 7);
    WEEKDAY("2119-12-15", 5);
    WEEKDAY("2146-11-10", 4);
    WEEKDAY("1969-05-13", 2);
    WEEKDAY("2091-03-25", 7);
    WEEKDAY("1986-07-14", 1);
    WEEKDAY("2005-12-03", 6);
    WEEKDAY("2068-07-14", 6);
    WEEKDAY("2088-04-06", 2);
    WEEKDAY("2009-06-12", 5);
    WEEKDAY("2168-07-10", 7);
    WEEKDAY("2166-12-22", 1);
    WEEKDAY("2011-02-14", 1);
    WEEKDAY("1986-06-29", 7);
    WEEKDAY("2193-09-21", 6);
    WEEKDAY("2061-05-28", 6);
    WEEKDAY("1962-04-16", 1);
    WEEKDAY("2116-11-27", 5);
    WEEKDAY("1980-06-30", 1);
    WEEKDAY("2069-07-22", 1);
    WEEKDAY("1936-01-25", 6);
    WEEKDAY("2001-06-05", 2);
    WEEKDAY("2196-12-01", 4);
    WEEKDAY("2034-07-05", 3);
    WEEKDAY("2119-03-28", 2);
    WEEKDAY("2026-04-17", 5);
    WEEKDAY("1985-04-24", 3);
    WEEKDAY("1946-03-11", 1);
    WEEKDAY("1925-03-04", 3);
    WEEKDAY("1971-11-20", 6);
    WEEKDAY("2028-03-31", 5);
    WEEKDAY("2161-02-18", 3);
    WEEKDAY("2092-02-09", 6);
    WEEKDAY("1943-08-28", 6);
    WEEKDAY("1938-04-06", 3);
    WEEKDAY("2139-04-29", 3);
    WEEKDAY("2112-03-09", 3);
    WEEKDAY("2188-05-26", 1);
    WEEKDAY("1914-08-16", 7);
    WEEKDAY("2110-07-30", 3);
    WEEKDAY("2101-09-19", 1);
    WEEKDAY("1985-05-21", 2);
    WEEKDAY("2134-04-16", 5);
    WEEKDAY("1985-01-23", 3);
    WEEKDAY("1949-04-26", 2);
    WEEKDAY("2153-09-22", 6);
    WEEKDAY("2038-06-04", 5);
    WEEKDAY("2055-02-10", 3);
    WEEKDAY("2068-11-29", 4);
    WEEKDAY("2094-09-23", 4);
    WEEKDAY("2126-03-20", 3);
    WEEKDAY("2102-11-16", 4);
    WEEKDAY("2004-12-02", 4);
    WEEKDAY("1999-11-23", 2);
    WEEKDAY("1972-04-29", 6);
    WEEKDAY("2009-06-09", 2);
    WEEKDAY("2099-07-27", 1);
    WEEKDAY("1928-10-14", 7);
    WEEKDAY("2144-07-21", 2);
    WEEKDAY("2146-11-15", 2);
    WEEKDAY("1966-07-15", 5);
    WEEKDAY("2061-08-31", 3);
    WEEKDAY("2177-06-26", 4);
    WEEKDAY("1926-11-19", 5);
    WEEKDAY("1937-09-09", 4);
    WEEKDAY("1976-07-14", 3);
    WEEKDAY("2056-10-04", 3);
    WEEKDAY("2102-12-17", 7);
    WEEKDAY("2174-07-11", 1);
    WEEKDAY("2059-04-12", 6);
    WEEKDAY("2158-09-16", 6);
    WEEKDAY("2081-02-12", 3);
    WEEKDAY("2161-09-06", 7);
    WEEKDAY("2146-09-22", 4);
    WEEKDAY("2061-06-05", 7);
    WEEKDAY("1996-12-04", 3);
    WEEKDAY("1978-04-26", 3);
    WEEKDAY("2182-07-11", 4);
    WEEKDAY("2117-04-02", 5);
    WEEKDAY("2110-06-18", 3);
    WEEKDAY("2009-06-06", 6);
    WEEKDAY("2153-05-21", 1);
    WEEKDAY("1920-06-10", 4);
    WEEKDAY("2009-11-10", 2);
    WEEKDAY("1972-01-04", 2);
    WEEKDAY("2132-06-15", 7);
    WEEKDAY("2071-02-28", 6);
    WEEKDAY("2131-04-30", 1);
    WEEKDAY("2039-06-11", 6);
    WEEKDAY("1925-06-14", 7);
    WEEKDAY("1913-02-28", 5);
    WEEKDAY("1920-01-26", 1);
    WEEKDAY("2074-12-07", 5);
    WEEKDAY("1931-05-25", 1);
    WEEKDAY("2052-02-12", 1);
    WEEKDAY("2030-09-06", 5);
    WEEKDAY("2083-05-02", 7);
    WEEKDAY("1951-09-27", 4);
    WEEKDAY("2156-11-02", 2);
    WEEKDAY("2191-04-26", 2);
    WEEKDAY("2028-07-28", 5);

#undef WEEKDAY
}

// Based on Google Fuchsia, under Apache license
static bool ReferenceValidateUtf8(const char *buf, size_t len)
{
    const uint8_t *data = (const uint8_t *)buf;
    uint64_t pos = 0;
    uint64_t next_pos = 0;
    uint32_t code_point = 0;

    while (pos < len) {
        unsigned char byte = data[pos];
        if (byte < 0b10000000) {
            pos++;
            continue;
        } else if ((byte & 0b11100000) == 0b11000000) {
            next_pos = pos + 2;
            if (next_pos > len) {
                return false;
            }
            if ((data[pos + 1] & 0b11000000) != 0b10000000) {
                return false;
            }
            // range check
            code_point = (byte & 0b00011111) << 6 | (data[pos + 1] & 0b00111111);
            if (code_point < 0x80 || 0x7ff < code_point) {
                return false;
            }
        } else if ((byte & 0b11110000) == 0b11100000) {
            next_pos = pos + 3;
            if (next_pos > len) {
                return false;
            }
            if ((data[pos + 1] & 0b11000000) != 0b10000000) {
                return false;
            }
            if ((data[pos + 2] & 0b11000000) != 0b10000000) {
                return false;
            }
            // range check
            code_point = (byte & 0b00001111) << 12 |
                                     (data[pos + 1] & 0b00111111) << 6 |
                                     (data[pos + 2] & 0b00111111);
            if (code_point < 0x800 || 0xffff < code_point ||
                    (0xd7ff < code_point && code_point < 0xe000)) {
                return false;
            }
        } else if ((byte & 0b11111000) == 0b11110000) { // 0b11110000
            next_pos = pos + 4;
            if (next_pos > len) {
                return false;
            }
            if ((data[pos + 1] & 0b11000000) != 0b10000000) {
                return false;
            }
            if ((data[pos + 2] & 0b11000000) != 0b10000000) {
                return false;
            }
            if ((data[pos + 3] & 0b11000000) != 0b10000000) {
                return false;
            }
            // range check
            code_point =
                    (byte & 0b00000111) << 18 | (data[pos + 1] & 0b00111111) << 12 |
                    (data[pos + 2] & 0b00111111) << 6 | (data[pos + 3] & 0b00111111);
            if (code_point < 0xffff || 0x10ffff < code_point) {
                return false;
            }
        } else {
            // we may have a continuation
            return false;
        }
        pos = next_pos;
    }

    return true;
}

class CodePointGenerator {
    FastRandom *rng;

public:
    CodePointGenerator(FastRandom *rng) : rng(rng) {}

    int32_t GetCodePoint()
    {
        int len = rng->GetInt(1, 5);

        switch (len) {
            case 1: return rng->GetInt(1, 0x80);
            case 2: return rng->GetInt(0x80, 0x800);
            case 3: {
                int c = 0;

                do {
                    c = rng->GetInt(0x800, 0x10000);
                } while (c >= 0xD800 && c < 0xE000);

                return c;
            } break;
            case 4: return rng->GetInt(0x10000, 0x110000);
        }

        K_UNREACHABLE();
    }
};

TEST_FUNCTION("base/IsValidUtf8")
{
    // Hard-coded tests
    // Adapted from: https://github.com/simdutf/is_utf8/blob/main/tests/unit.cpp
    {
        static const char *const ValidSequences[] = { "a", "abcde12345", "\x71", "\x75\x4c", "\x7f\x4c\x23\x3c\x3a\x6f\x5d\x44\x13\x70" };
        static const char *const InvalidSequences[] = {
            "\xc3\x28",
            "\xa0\xa1",
            "\xe2\x28\xa1",
            "\xe2\x82\x28",
            "\xf0\x28\x8c\xbc",
            "\xf0\x90\x28\xbc",
            "\xf0\x28\x8c\x28",
            "\xc0\x9f",
            "\xf5\xff\xff\xff",
            "\xed\xa0\x81",
            "\xf8\x90\x80\x80\x80",
            "123456789012345\xed",
            "123456789012345\xf1",
            "123456789012345\xc2",
            "\xC2\x7F",
            "\xce",
            "\xce\xba\xe1",
            "\xce\xba\xe1\xbd",
            "\xce\xba\xe1\xbd\xb9\xcf",
            "\xce\xba\xe1\xbd\xb9\xcf\x83\xce",
            "\xce\xba\xe1\xbd\xb9\xcf\x83\xce\xbc\xce",
            "\xdf",
            "\xef\xbf",
            "\x80",
            "\x91\x85\x95\x9e",
            "\x6c\x02\x8e\x18",
            "\x25\x5b\x6e\x2c\x32\x2c\x5b\x5b\x33\x2c\x34\x2c\x05\x29\x2c\x33\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b"
            "\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5d\x2c\x35\x2e\x33\x2c\x39\x2e\x33"
            "\x2c\x37\x2e\x33\x2c\x39\x2e\x34\x2c\x37\x2e\x33\x2c\x39\x2e\x33\x2c\x37"
            "\x2e\x33\x2c\x39\x2e\x34\x5d\x5d\x5d\x5d\x5d\x5d\x5d\x5d\x5d\x5d\x5d\x5d"
            "\x5d\x5d\x5d\x5d\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x20\x01\x01"
            "\x01\x01\x01\x02\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x23\x0a\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x7e\x7e\x0a\x0a\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x5b\x5b"
            "\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5d\x2c\x37"
            "\x2e\x33\x2c\x39\x2e\x33\x2c\x37\x2e\x33\x2c\x39\x2e\x34\x2c\x37\x2e\x33"
            "\x2c\x39\x2e\x33\x2c\x37\x2e\x33\x2c\x39\x2e\x34\x5d\x5d\x5d\x5d\x5d\x5d"
            "\x5d\x5d\x5d\x5d\x5d\x5d\x5d\x5d\x5d\x01\x01\x80\x01\x01\x01\x79\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01",
            "[[[[[[[[[[[[[[["
            "\x80\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x010\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01",
            "\x20\x0b\x01\x01\x01\x64\x3a\x64\x3a\x64\x3a\x5b\x5b\x5b\x5b\x5b\x5b\x5b"
            "\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b"
            "\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x5b\x30\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x80\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
            "\x01\x01\x01\x01\x01",
            "\x80",
            "\x90",
            "\xa1",
            "\xb2",
            "\xc3",
            "\xd4",
            "\xe5",
            "\xf6\xc3\xb1"
        };

        for (const char *good: ValidSequences) {
            Span<const char> span = good;

            TEST_EX(IsValidUtf8(good), "Wrongly detected as invalid UTF-8 sequence: %1", FmtHex(span.As<const uint8_t>()));
            TEST_EX(IsValidUtf8(span), "Wrongly detected as invalid UTF-8 sequence: %1", FmtHex(span.As<const uint8_t>()));
        }

        for (const char *bad: InvalidSequences) {
            Span<const char> span = bad;

            TEST_EX(!IsValidUtf8(bad), "Wrongly detected as valid UTF-8 sequence: %1", FmtHex(span.As<const uint8_t>()));
            TEST_EX(!IsValidUtf8(span), "Wrongly detected as valid UTF-8 sequence: %1", FmtHex(span.As<const uint8_t>()));
        }
    }

    // Test all 1, 2 and 3-byte sequences against reference
    {
        LocalArray<char, 8> buf;

        for (int i = 0; i <= 0xFFFFFF; i++) {
            if (i <= 0xFF) {
                buf.data[0] = (char)i;
                buf.data[1] = 0;
                buf.len = 1;
            } else if (i <= 0xFFFF) {
                buf.data[0] = (char)((i >> 8) & 0xFF);
                buf.data[1] = (char)(i  & 0xFF);
                buf.data[2] = 0;
                buf.len = 2;
            } else {
                buf.data[0] = (char)((i >> 16) & 0xFF);
                buf.data[1] = (char)((i >> 8)  & 0xFF);
                buf.data[2] = (char)(i  & 0xFF);
                buf.data[3] = 0;
                buf.len = 3;
            }

            if (strlen(buf.data) == (size_t)buf.len) {
                TEST_EQ(IsValidUtf8(buf.data), ReferenceValidateUtf8(buf.data, buf.len));
            }
            TEST_EQ(IsValidUtf8(buf), ReferenceValidateUtf8(buf.data, buf.len));
        }
    }

    // Random byte sequences
    {
        FastRandom rng(42);
        CodePointGenerator cp(&rng);

        for (int i = 0; i < 10000; i++) {
            int target = rng.GetInt(4, 256);
            LocalArray<char, 4096> buf;

            for (int j = 0; j < target; j++) {
                int32_t c = cp.GetCodePoint();
                buf.len += EncodeUtf8(c, buf.end());
            }
            buf.data[buf.len] = 0;

            K_ASSERT(ReferenceValidateUtf8(buf.data, buf.len));

            TEST_EX(IsValidUtf8(buf.data), "Wrongly detected as invalid UTF-8 string: %1", FmtHex(buf.As<const uint8_t>()));
            TEST_EX(IsValidUtf8(buf), "Wrongly detected as invalid UTF-8 string: %1", FmtHex(buf.As<const uint8_t>()));

            // Mutate single bits to invalidate
            for (int j = 0; j < 100; j++) {
                LocalArray<char, K_SIZE(buf.data)> mutated;
                MemCpy(mutated.data, buf.data, buf.len);
                mutated.len = buf.len;
                mutated.data[mutated.len] = 0;

                int pos = rng.GetInt(0, (int)mutated.len * 8);
                mutated[pos / 8] ^= 1 << (pos % 8);

                while (ReferenceValidateUtf8(mutated.data, mutated.len) || !mutated[pos / 8]) {
                    mutated[pos / 8] ^= 1 << (pos % 8);
                    pos = rng.GetInt(0, (int)mutated.len * 8);
                    mutated[pos / 8] ^= 1 << (pos % 8);
                }
                K_ASSERT(!ReferenceValidateUtf8(mutated.data, mutated.len));

                TEST_EX(!IsValidUtf8(mutated.data), "Wrongly detected as valid UTF-8 string: %1", FmtHex(mutated.As<const uint8_t>()));
                TEST_EX(!IsValidUtf8(mutated), "Wrongly detected as valid UTF-8 string: %1", FmtHex(mutated.As<const uint8_t>()));
            }

            // Test truncation
            {
                int truncate = rng.GetInt(1, (int)buf.len);

                LocalArray<char, K_SIZE(buf.data)> truncated;
                MemSet(truncated.data, 0x80, buf.len);
                MemCpy(truncated.data, buf.data, truncate);
                truncated.len = truncate;
                truncated.data[truncated.len] = 0;

                TEST_EQ(IsValidUtf8(truncated.data), ReferenceValidateUtf8(truncated.data, truncated.len));
                TEST_EQ(IsValidUtf8(truncated), ReferenceValidateUtf8(truncated.data, truncated.len));
            }
        }
    }
}

TEST_FUNCTION("base/ChaCha20")
{
    struct TestCase {
        uint8_t key[32];
        uint8_t iv[8];
        uint64_t counter;
        int len;
        uint8_t stream[1024];
    };

    // Got these from RFC 7539: https://datatracker.ietf.org/doc/rfc7539/
    static const TestCase tests[] = {
        {
            { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
            { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
            0, 64,
            { 0x76, 0xB8, 0xE0, 0xAD, 0xA0, 0xF1, 0x3D, 0x90, 0x40, 0x5D, 0x6A, 0xE5, 0x53, 0x86, 0xBD, 0x28, 0xBD, 0xD2, 0x19, 0xB8, 0xA0, 0x8D, 0xED, 0x1A, 0xA8, 0x36, 0xEF, 0xCC, 0x8B, 0x77, 0x0D, 0xC7, 0xDA, 0x41, 0x59, 0x7C, 0x51, 0x57, 0x48, 0x8D, 0x77, 0x24, 0xE0, 0x3F, 0xB8, 0xD8, 0x4A, 0x37, 0x6A, 0x43, 0xB8, 0xF4, 0x15, 0x18, 0xA1, 0x1C, 0xC3, 0x87, 0xB6, 0x69, 0xB2, 0xEE, 0x65, 0x86 }
        },
        {
            { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 },
            { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
            0, 64,
            { 0x45, 0x40, 0xF0, 0x5A, 0x9F, 0x1F, 0xB2, 0x96, 0xD7, 0x73, 0x6E, 0x7B, 0x20, 0x8E, 0x3C, 0x96, 0xEB, 0x4F, 0xE1, 0x83, 0x46, 0x88, 0xD2, 0x60, 0x4F, 0x45, 0x09, 0x52, 0xED, 0x43, 0x2D, 0x41, 0xBB, 0xE2, 0xA0, 0xB6, 0xEA, 0x75, 0x66, 0xD2, 0xA5, 0xD1, 0xE7, 0xE2, 0x0D, 0x42, 0xAF, 0x2C, 0x53, 0xD7, 0x92, 0xB1, 0xC4, 0x3F, 0xEA, 0x81, 0x7E, 0x9A, 0xD2, 0x75, 0xAE, 0x54, 0x69, 0x63 }
        },
        {
            { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
            { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
            1, 64,
            { 0x9F, 0x07, 0xE7, 0xBE, 0x55, 0x51, 0x38, 0x7A, 0x98, 0xBA, 0x97, 0x7C, 0x73, 0x2D, 0x08, 0x0D, 0xCB, 0x0F, 0x29, 0xA0, 0x48, 0xE3, 0x65, 0x69, 0x12, 0xC6, 0x53, 0x3E, 0x32, 0xEE, 0x7A, 0xED, 0x29, 0xB7, 0x21, 0x76, 0x9C, 0xE6, 0x4E, 0x43, 0xD5, 0x71, 0x33, 0xB0, 0x74, 0xD8, 0x39, 0xD5, 0x31, 0xED, 0x1F, 0x28, 0x51, 0x0A, 0xFB, 0x45, 0xAC, 0xE1, 0x0A, 0x1F, 0x4B, 0x79, 0x4D, 0x6F }
        },
        {
            { 0x00, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
            { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
            2, 64,
            { 0x72, 0xD5, 0x4D, 0xFB, 0xF1, 0x2E, 0xC4, 0x4B, 0x36, 0x26, 0x92, 0xDF, 0x94, 0x13, 0x7F, 0x32, 0x8F, 0xEA, 0x8D, 0xA7, 0x39, 0x90, 0x26, 0x5E, 0xC1, 0xBB, 0xBE, 0xA1, 0xAE, 0x9A, 0xF0, 0xCA, 0x13, 0xB2, 0x5A, 0xA2, 0x6C, 0xB4, 0xA6, 0x48, 0xCB, 0x9B, 0x9D, 0x1B, 0xE6, 0x5B, 0x2C, 0x09, 0x24, 0xA6, 0x6C, 0x54, 0xD5, 0x45, 0xEC, 0x1B, 0x73, 0x74, 0xF4, 0x87, 0x2E, 0x99, 0xF0, 0x96 }
        },
        {
            { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
            { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 },
            0, 60,
            { 0xDE, 0x9C, 0xBA, 0x7B, 0xF3, 0xD6, 0x9E, 0xF5, 0xE7, 0x86, 0xDC, 0x63, 0x97, 0x3F, 0x65, 0x3A, 0x0B, 0x49, 0xE0, 0x15, 0xAD, 0xBF, 0xF7, 0x13, 0x4F, 0xCB, 0x7D, 0xF1, 0x37, 0x82, 0x10, 0x31, 0xE8, 0x5A, 0x05, 0x02, 0x78, 0xA7, 0x08, 0x45, 0x27, 0x21, 0x4F, 0x73, 0xEF, 0xC7, 0xFA, 0x5B, 0x52, 0x77, 0x06, 0x2E, 0xB7, 0xA0, 0x43, 0x3E, 0x44, 0x5F, 0x41, 0xE3 }
        },
        {
            { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
            { 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
            0, 64,
            { 0xEF, 0x3F, 0xDF, 0xD6, 0xC6, 0x15, 0x78, 0xFB, 0xF5, 0xCF, 0x35, 0xBD, 0x3D, 0xD3, 0x3B, 0x80, 0x09, 0x63, 0x16, 0x34, 0xD2, 0x1E, 0x42, 0xAC, 0x33, 0x96, 0x0B, 0xD1, 0x38, 0xE5, 0x0D, 0x32, 0x11, 0x1E, 0x4C, 0xAF, 0x23, 0x7E, 0xE5, 0x3C, 0xA8, 0xAD, 0x64, 0x26, 0x19, 0x4A, 0x88, 0x54, 0x5D, 0xDC, 0x49, 0x7A, 0x0B, 0x46, 0x6E, 0x7D, 0x6B, 0xBD, 0xB0, 0x04, 0x1B, 0x2F, 0x58, 0x6B }
        },
        {
            { 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F },
            { 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07 },
            0, 256,
            { 0xF7, 0x98, 0xA1, 0x89, 0xF1, 0x95, 0xE6, 0x69, 0x82, 0x10, 0x5F, 0xFB, 0x64, 0x0B, 0xB7, 0x75, 0x7F, 0x57, 0x9D, 0xA3, 0x16, 0x02, 0xFC, 0x93, 0xEC, 0x01, 0xAC, 0x56, 0xF8, 0x5A, 0xC3, 0xC1, 0x34, 0xA4, 0x54, 0x7B, 0x73, 0x3B, 0x46, 0x41, 0x30, 0x42, 0xC9, 0x44, 0x00, 0x49, 0x17, 0x69, 0x05, 0xD3, 0xBE, 0x59, 0xEA, 0x1C, 0x53, 0xF1, 0x59, 0x16, 0x15, 0x5C, 0x2B, 0xE8, 0x24, 0x1A, 0x38, 0x00, 0x8B, 0x9A, 0x26, 0xBC, 0x35, 0x94, 0x1E, 0x24, 0x44, 0x17, 0x7C, 0x8A, 0xDE, 0x66, 0x89, 0xDE, 0x95, 0x26, 0x49, 0x86, 0xD9, 0x58, 0x89, 0xFB, 0x60, 0xE8, 0x46, 0x29, 0xC9, 0xBD, 0x9A, 0x5A, 0xCB, 0x1C, 0xC1, 0x18, 0xBE, 0x56, 0x3E, 0xB9, 0xB3, 0xA4, 0xA4, 0x72, 0xF8, 0x2E, 0x09, 0xA7, 0xE7, 0x78, 0x49, 0x2B, 0x56, 0x2E, 0xF7, 0x13, 0x0E, 0x88, 0xDF, 0xE0, 0x31, 0xC7, 0x9D, 0xB9, 0xD4, 0xF7, 0xC7, 0xA8, 0x99, 0x15, 0x1B, 0x9A, 0x47, 0x50, 0x32, 0xB6, 0x3F, 0xC3, 0x85, 0x24, 0x5F, 0xE0, 0x54, 0xE3, 0xDD, 0x5A, 0x97, 0xA5, 0xF5, 0x76, 0xFE, 0x06, 0x40, 0x25, 0xD3, 0xCE, 0x04, 0x2C, 0x56, 0x6A, 0xB2, 0xC5, 0x07, 0xB1, 0x38, 0xDB, 0x85, 0x3E, 0x3D, 0x69, 0x59, 0x66, 0x09, 0x96, 0x54, 0x6C, 0xC9, 0xC4, 0xA6, 0xEA, 0xFD, 0xC7, 0x77, 0xC0, 0x40, 0xD7, 0x0E, 0xAF, 0x46, 0xF7, 0x6D, 0xAD, 0x39, 0x79, 0xE5, 0xC5, 0x36, 0x0C, 0x33, 0x17, 0x16, 0x6A, 0x1C, 0x89, 0x4C, 0x94, 0xA3, 0x71, 0x87, 0x6A, 0x94, 0xDF, 0x76, 0x28, 0xFE, 0x4E, 0xAA, 0xF2, 0xCC, 0xB2, 0x7D, 0x5A, 0xAA, 0xE0, 0xAD, 0x7A, 0xD0, 0xF9, 0xD4, 0xB6, 0xAD, 0x3B, 0x54, 0x09, 0x87, 0x46, 0xD4, 0x52, 0x4D, 0x38, 0x40, 0x7A, 0x6D, 0xEB, 0x3A, 0xB7, 0x8F, 0xAB, 0x78, 0xC9 }
        }
    };

    for (const TestCase &test: tests) {
        uint32_t state[16];
        uint8_t stream[1024];

        uint64_t counter = LittleEndian(test.counter);
        InitChaCha20(state, test.key, test.iv, (const uint8_t *)&counter);

        for (Size i = 0; i < test.len; i += 64) {
            RunChaCha20(state, stream + i);
        }

        TEST(!memcmp(stream, test.stream, test.len));
    }
}

TEST_FUNCTION("base/OptionParser")
{
    // Empty

    {
        OptionParser opt({});

        TEST_EQ(opt.Next(), nullptr);
        TEST_EQ(opt.ConsumeNonOption(), nullptr);
    }

    // Short options

    {
        const char *args[] = {"-f"};
        OptionParser opt(args);

        TEST_STR(opt.Next(), "-f");
        TEST_EQ(opt.Next(), nullptr);
        TEST_EQ(opt.ConsumeNonOption(), nullptr);
    }

    {
        const char *args[] = {"-foo", "-b"};
        OptionParser opt(args);

        TEST_STR(opt.Next(), "-f");
        TEST_STR(opt.Next(), "-o");
        TEST_STR(opt.Next(), "-o");
        TEST_STR(opt.Next(), "-b");
        TEST_EQ(opt.Next(), nullptr);
        TEST_EQ(opt.ConsumeNonOption(), nullptr);
    }

    // Long options

    {
        const char *args[] = {"--foobar"};
        OptionParser opt(args);

        TEST_STR(opt.Next(), "--foobar");
        TEST_EQ(opt.Next(), nullptr);
        TEST_EQ(opt.ConsumeNonOption(), nullptr);
    }

    {
        const char *args[] = {"--foo", "--bar"};
        OptionParser opt(args);

        TEST_STR(opt.Next(), "--foo");
        TEST_STR(opt.Next(), "--bar");
        TEST_EQ(opt.Next(), nullptr);
        TEST_EQ(opt.ConsumeNonOption(), nullptr);
    }

    // Mixed tests

    {
        const char *args[] = {"--foo", "-bar"};
        OptionParser opt(args);

        TEST_STR(opt.Next(), "--foo");
        TEST_STR(opt.Next(), "-b");
        TEST_STR(opt.Next(), "-a");
        TEST_STR(opt.Next(), "-r");
        TEST_EQ(opt.Next(), nullptr);
        TEST_EQ(opt.ConsumeNonOption(), nullptr);
    }

    {
        const char *args[] = {"-foo", "--bar", "-FOO"};
        OptionParser opt(args);

        TEST_STR(opt.Next(), "-f");
        TEST_STR(opt.Next(), "-o");
        TEST_STR(opt.Next(), "-o");
        TEST_STR(opt.Next(), "--bar");
        TEST_STR(opt.Next(), "-F");
        TEST_STR(opt.Next(), "-O");
        TEST_STR(opt.Next(), "-O");
        TEST_EQ(opt.Next(), nullptr);
        TEST_EQ(opt.ConsumeNonOption(), nullptr);
    }

    // Values

    {
        const char *args[] = {"-f", "bar"};
        OptionParser opt(args);

        TEST_STR(opt.Next(), "-f");
        TEST_STR(opt.ConsumeValue(), "bar");
        TEST_EQ(opt.Next(), nullptr);
        TEST_EQ(opt.ConsumeNonOption(), nullptr);
    }

    {
        const char *args[] = {"-fbar"};
        OptionParser opt(args);

        TEST_STR(opt.Next(), "-f");
        TEST_STR(opt.ConsumeValue(), "bar");
        TEST_EQ(opt.Next(), nullptr);
        TEST_EQ(opt.ConsumeNonOption(), nullptr);
    }

    {
        const char *args[] = {"--foo=bar"};
        OptionParser opt(args);

        TEST_STR(opt.Next(), "--foo");
        TEST_STR(opt.ConsumeValue(), "bar");
        TEST_EQ(opt.Next(), nullptr);
        TEST_EQ(opt.ConsumeNonOption(), nullptr);
    }

    {
        const char *args[] = {"--foo", "bar"};
        OptionParser opt(args);

        TEST_STR(opt.Next(), "--foo");
        TEST_STR(opt.ConsumeValue(), "bar");
        TEST_EQ(opt.Next(), nullptr);
        TEST_EQ(opt.ConsumeNonOption(), nullptr);
    }

    {
        const char *args[] = {"bar", "--foo"};
        OptionParser opt(args);

        TEST_STR(opt.Next(), "--foo");
        TEST_EQ(opt.ConsumeValue(), nullptr);
        TEST_EQ(opt.Next(), nullptr);
        TEST_STR(opt.ConsumeNonOption(), "bar");
        TEST_EQ(opt.ConsumeNonOption(), nullptr);
    }

    // Positional tests

    {
        const char *args[] = {"foo", "bar"};
        OptionParser opt(args);

        TEST_STR(opt.ConsumeNonOption(), "foo");
        TEST_STR(opt.ConsumeNonOption(), "bar");
        TEST_EQ(opt.Next(), nullptr);
        TEST_EQ(opt.ConsumeNonOption(), nullptr);
    }

    {
        const char *args[] = {"foo", "--foobar", "bar"};
        OptionParser opt(args);

        opt.Next();
        opt.Next();
        TEST_STR(opt.ConsumeNonOption(), "foo");
        TEST_STR(opt.ConsumeNonOption(), "bar");
        TEST_EQ(opt.Next(), nullptr);
        TEST_EQ(opt.ConsumeNonOption(), nullptr);
    }

    {
        const char *args[] = {"foobar", "--", "foo", "--bar"};
        OptionParser opt(args);

        opt.Next();
        TEST_STR(opt.ConsumeNonOption(), "foobar");
        TEST_STR(opt.ConsumeNonOption(), "foo");
        TEST_STR(opt.ConsumeNonOption(), "--bar");
        TEST_EQ(opt.Next(), nullptr);
        TEST_EQ(opt.ConsumeNonOption(), nullptr);
    }

    {
        const char *args[] = {"foo", "FOO", "foobar", "--", "bar", "BAR", "barfoo", "BARFOO"};
        OptionParser opt(args);

        opt.Next();
        TEST_STR(opt.ConsumeNonOption(), "foo");
        TEST_STR(opt.ConsumeNonOption(), "FOO");
        TEST_STR(opt.ConsumeNonOption(), "foobar");
        TEST_STR(opt.ConsumeNonOption(), "bar");
        TEST_STR(opt.ConsumeNonOption(), "BAR");
        TEST_STR(opt.ConsumeNonOption(), "barfoo");
        TEST_STR(opt.ConsumeNonOption(), "BARFOO");
        TEST_EQ(opt.Next(), nullptr);
        TEST_EQ(opt.ConsumeNonOption(), nullptr);
    }

    // ConsumeNonOption

    {
        const char *args[] = {"foo", "-f", "bar"};
        OptionParser opt(args);

        TEST_STR(opt.ConsumeNonOption(), "foo");
        TEST_STR(opt.Next(), "-f");
        TEST_STR(opt.ConsumeNonOption(), "bar");
        TEST_EQ(opt.Next(), nullptr);
    }

    {
        const char *args[] = {"bar1", "-foo", "bar2"};
        OptionParser opt(args);

        TEST_STR(opt.ConsumeNonOption(), "bar1");
        TEST_STR(opt.Next(), "-f");
        TEST_STR(opt.Next(), "-o");
        TEST_STR(opt.Next(), "-o");
        TEST_STR(opt.ConsumeNonOption(), "bar2");
        TEST_EQ(opt.Next(), nullptr);
    }

    // Complex tests

    {
        const char *args[] = {"--foo1", "bar", "fooBAR", "-foo2", "--foo3=BAR", "-fbar",
                              "--", "FOOBAR", "--", "--FOOBAR"};
        OptionParser opt(args);

        TEST_STR(opt.Next(), "--foo1");
        TEST_STR(opt.ConsumeValue(), "bar");
        TEST_STR(opt.Next(), "-f");
        TEST_STR(opt.Next(), "-o");
        TEST_EQ(opt.ConsumeValue(), nullptr);
        TEST_STR(opt.Next(), "-o");
        TEST_STR(opt.Next(), "-2");
        TEST_STR(opt.Next(), "--foo3");
        TEST_STR(opt.ConsumeValue(), "BAR");
        TEST_STR(opt.Next(), "-f");
        TEST_STR(opt.ConsumeValue(), "bar");
        TEST_EQ(opt.Next(), nullptr);
        TEST_STR(opt.ConsumeNonOption(), "fooBAR");
        TEST_STR(opt.ConsumeNonOption(), "FOOBAR");
        TEST_STR(opt.ConsumeNonOption(), "--");
        TEST_EQ(opt.Next(), nullptr);
        TEST_STR(opt.ConsumeNonOption(), "--FOOBAR");
        TEST_EQ(opt.Next(), nullptr);
        TEST_EQ(opt.ConsumeNonOption(), nullptr);
    }

    // Skip mode

    {
        const char *args[] = {"-f", "FOO", "--bar", "--foo", "BAR"};
        OptionParser opt(args, OptionMode::Skip);

        TEST_STR(opt.Next(), "-f");
        TEST_STR(opt.Next(), "--bar");
        TEST_STR(opt.Next(), "--foo");
        TEST_STR(opt.ConsumeNonOption(), "BAR");
        TEST_STR(opt.Next(), nullptr);
        TEST_STR(opt.ConsumeNonOption(), nullptr);
    }

    // Stop mode

    {
        const char *args[] = {"-f", "--bar", "FOO", "--foo", "BAR"};
        OptionParser opt(args, OptionMode::Stop);

        TEST_STR(opt.Next(), "-f");
        TEST_STR(opt.Next(), "--bar");
        TEST_STR(opt.Next(), nullptr);
        TEST_STR(opt.ConsumeNonOption(), "FOO");
        TEST_STR(opt.ConsumeNonOption(), "--foo");
        TEST_STR(opt.ConsumeNonOption(), "BAR");
        TEST_STR(opt.ConsumeNonOption(), nullptr);
    }
}

TEST_FUNCTION("base/PathCheck")
{
#define TEST_ABS(Path, Expected) \
        do { \
            const char *str1 = (Path); \
            Span<const char> str2 = str1; \
            bool expected = (Expected); \
             \
            TEST_EQ(PathIsAbsolute(str1), expected); \
            TEST_EQ(PathIsAbsolute(str2), expected); \
        } while (false)
#define TEST_DOTDOT(Path, Expected) \
        do { \
            const char *str1 = (Path); \
            Span<const char> str2 = str1; \
            bool expected = (Expected); \
                \
            TEST_EQ(PathContainsDotDot(str1), expected); \
            TEST_EQ(PathContainsDotDot(str2), expected); \
        } while (false)

    TEST_ABS("foo", false);
    TEST_ABS("", false);
    TEST_ABS("/foo", true);
    TEST_ABS("/", true);
#if defined(_WIN32)
    TEST_ABS("\\foo", true);
    TEST_ABS("\\", true);
    TEST_ABS("C:foo", true); // Technically not absolute but it seems safer to deal with it this way
    TEST_ABS("C:/foo", true);
    TEST_ABS("C:/", true);
    TEST_ABS("C:\\foo", true);
    TEST_ABS("C:\\", true);
#endif

    TEST_DOTDOT("..", true);
    TEST_DOTDOT("/..", true);
    TEST_DOTDOT("/../", true);
    TEST_DOTDOT("a..", false);
    TEST_DOTDOT("..b", false);
    TEST_DOTDOT("..b", false);
    TEST_DOTDOT("foo/bar/..", true);
    TEST_DOTDOT("foo/../bar", true);
    TEST_DOTDOT("foo../bar", false);
    TEST_DOTDOT("foo/./bar", false);
#if defined(_WIN32)
    TEST_DOTDOT("..", true);
    TEST_DOTDOT("\\..", true);
    TEST_DOTDOT("\\..\\", true);
    TEST_DOTDOT("a..", false);
    TEST_DOTDOT("..b", false);
    TEST_DOTDOT("..b", false);
    TEST_DOTDOT("foo\\bar\\..", true);
    TEST_DOTDOT("foo\\..\\bar", true);
    TEST_DOTDOT("foo..\\bar", false);
    TEST_DOTDOT("foo\\.\\bar", false);
#endif

#undef TEST_DOTDOT
#undef TEST_ABS
}

TEST_FUNCTION("base/NormalizePath")
{
    BlockAllocator temp_alloc;

#if defined(_WIN32)
    #define SEP "\\"
#else
    #define SEP "/"
#endif

    TEST_STR(NormalizePath("", &temp_alloc), "");
    TEST_STR(NormalizePath(".", &temp_alloc), ".");
    TEST_STR(NormalizePath("foo/", &temp_alloc), "foo");
    TEST_STR(NormalizePath("foo/..", &temp_alloc), ".");
    TEST_STR(NormalizePath("foo/../..", &temp_alloc), "..");
    TEST_STR(NormalizePath("foo/../bar", &temp_alloc), "bar");
    TEST_STR(NormalizePath("foo/././bar", &temp_alloc), "foo" SEP "bar");
    TEST_STR(NormalizePath("foo/2/../bar", &temp_alloc), "foo" SEP "bar");
    TEST_STR(NormalizePath("foo/", "/bar", &temp_alloc), SEP "bar" SEP "foo");
    TEST_STR(NormalizePath("/foo/foo/", "/bar", &temp_alloc), SEP "foo" SEP "foo");
    TEST_STR(NormalizePath("/", &temp_alloc), SEP);

    TEST_STR(NormalizePath("", (int)NormalizeFlag::EndWithSeparator, &temp_alloc), "");
    TEST_STR(NormalizePath(".", (int)NormalizeFlag::EndWithSeparator, &temp_alloc), "." SEP);
    TEST_STR(NormalizePath("foo/", (int)NormalizeFlag::EndWithSeparator, &temp_alloc), "foo" SEP);
    TEST_STR(NormalizePath("foo/..", (int)NormalizeFlag::EndWithSeparator, &temp_alloc), "." SEP);
    TEST_STR(NormalizePath("foo/../..", (int)NormalizeFlag::EndWithSeparator, &temp_alloc), ".." SEP);
    TEST_STR(NormalizePath("foo/../bar", (int)NormalizeFlag::EndWithSeparator, &temp_alloc), "bar" SEP);
    TEST_STR(NormalizePath("foo/././bar", (int)NormalizeFlag::EndWithSeparator, &temp_alloc), "foo" SEP "bar" SEP);
    TEST_STR(NormalizePath("foo/2/../bar", (int)NormalizeFlag::EndWithSeparator, &temp_alloc), "foo" SEP "bar" SEP);
    TEST_STR(NormalizePath("foo/", "/bar", (int)NormalizeFlag::EndWithSeparator, &temp_alloc), SEP "bar" SEP "foo" SEP);
    TEST_STR(NormalizePath("/foo/foo/", "/bar", (int)NormalizeFlag::EndWithSeparator, &temp_alloc), SEP "foo" SEP "foo" SEP);
    TEST_STR(NormalizePath("/", (int)NormalizeFlag::EndWithSeparator, &temp_alloc), SEP);

#undef SEP

#if defined(_WIN32)
    TEST_STR(NormalizePath("foo/././bar", (int)NormalizeFlag::ForceSlash, &temp_alloc), "foo/bar");
    TEST_STR(NormalizePath("foo/2/../bar", (int)NormalizeFlag::ForceSlash, &temp_alloc), "foo/bar");
    TEST_STR(NormalizePath("foo/", "/bar", (int)NormalizeFlag::ForceSlash, &temp_alloc), "/bar/foo");
    TEST_STR(NormalizePath("/foo/foo/", "/bar", (int)NormalizeFlag::ForceSlash, &temp_alloc), "/foo/foo");
    TEST_STR(NormalizePath("/", (int)NormalizeFlag::ForceSlash, &temp_alloc), "/");
#endif

#if !defined(_WIN32)
    {
        K_DEFER_C(home = GetEnv("HOME")) { setenv("HOME", home, 1); };
        setenv("HOME", "/home/foo", 1);

        TEST_STR(NormalizePath("~", &temp_alloc), "/home/foo");
        TEST_STR(NormalizePath("~/", &temp_alloc), "/home/foo");
        TEST_STR(NormalizePath("~/bar", &temp_alloc), "/home/foo/bar");

        TEST_STR(NormalizePath("~", (int)NormalizeFlag::EndWithSeparator, &temp_alloc), "/home/foo/");
        TEST_STR(NormalizePath("~/", (int)NormalizeFlag::EndWithSeparator, &temp_alloc), "/home/foo/");
        TEST_STR(NormalizePath("~/bar", (int)NormalizeFlag::EndWithSeparator, &temp_alloc), "/home/foo/bar/");
        TEST_STR(NormalizePath("~", (int)NormalizeFlag::NoExpansion, &temp_alloc), "~");
        TEST_STR(NormalizePath("~/", (int)NormalizeFlag::NoExpansion, &temp_alloc), "~");
    }
#endif
}

struct IntBucket {
    int key;
    int value;

    K_HASHTABLE_HANDLER(IntBucket, key);
};

struct StrBucket {
    const char *key;
    int value;

    K_HASHTABLE_HANDLER(StrBucket, key);
};

TEST_FUNCTION("base/Bitset")
{
    for (int i = 0; i < 256; i++) {
        HashSet<Size> values;
        Bitset<4242> bitset;

        for (int j = 0; j < 256; j++) {
            int rnd = GetRandomInt(0, bitset.Bits);
            bool set = GetRandomInt(0, 8);

            if (set) {
                values.Set(rnd);
            } else {
                values.Remove(rnd);
            }
            bitset.Set(rnd, set);
        }

        for (int j = 0; j < bitset.Bits; j++) {
            TEST_EQ(bitset.Test(j), !!values.Find(j));
        }

        // Test iterator (1)
        TEST_EQ(std::count_if(bitset.begin(), bitset.end(), [&](Size v) { return values.Find(v); }), values.table.count);

        // Test iterator (2)
        {
            HashSet<Size> copy(values);
            TEST_EQ(copy.table.count, values.table.count);

            for (Size bit: bitset) {
                copy.Remove(bit);
            }

            TEST_EQ(copy.table.count, 0);
        }

        TEST_EQ(bitset.PopCount(), values.table.count);
    }
}

TEST_FUNCTION("base/HashTable")
{
    BlockAllocator temp_alloc;

    // Integer keys

    for (int i = 0; i < 16; i++) {
        std::unordered_map<int, int> ref;

        HashTable<int, IntBucket> table;
        HashMap<int, int> map;
        HashSet<int> set;

        for (int j = 0; j < 1000; j++) {
            int key = 0;
            do {
                key = GetRandomInt(0, INT_MAX);
            } while (ref.count(key));

            TEST(!map.Find(key));
            TEST(!set.Find(key));

            int value = GetRandomInt(0, INT_MAX);
            ref[key] = value;

            table.Set({ key, value });
            map.Set(key, value);
            set.Set(key);
        }

        for (const auto &it: ref) {
            if (it.first % 3) {
                Size prev = table.count;

                table.Remove(it.first);
                map.Remove(it.first);
                set.Remove(it.first);

                TEST_EQ(table.count, prev - 1);
                TEST_EQ(map.table.count, prev - 1);
                TEST_EQ(set.table.count, prev - 1);
            }
        }

        for (const auto &it: ref) {
            if (it.first % 3) {
                TEST(!table.Find(it.first));
                TEST(!map.Find(it.first));
                TEST(!set.Find(it.first));
            } else {
                TEST_EQ(table.FindValue(it.first, {}).value, it.second);
                TEST_EQ(map.FindValue(it.first, 0), it.second);
                TEST(set.Find(it.first));
            }
        }
    }

    // String keys

    for (int i = 0; i < 16; i++) {
        std::unordered_map<std::string, int> ref;

        HashTable<const char *, StrBucket> table;
        HashMap<const char *, int> map;
        HashSet<const char *> set;

        for (int j = 0; j < 1000; j++) {
            std::string key;
            do {
                char buf[16];
                Fmt(buf, "%1", FmtRandom(8));
                key = std::string(buf);
            } while (ref.count(key));

            TEST(!table.Find(key.c_str()));
            TEST(!map.Find(key.c_str()));
            TEST(!set.Find(key.c_str()));

            int value = GetRandomInt(0, INT_MAX);
            ref[key] = value;

            const char *copy = DuplicateString(key.c_str(), &temp_alloc).ptr;

            table.Set({ copy, value });
            map.Set(copy, value);
            set.Set(copy);
        }

        for (const auto &it: ref) {
            char c = *it.first.c_str();

            if (c % 3) {
                Size prev = table.count;

                table.Remove(it.first.c_str());
                map.Remove(it.first.c_str());
                set.Remove(it.first.c_str());

                TEST_EQ(table.count, prev - 1);
                TEST_EQ(map.table.count, prev - 1);
                TEST_EQ(set.table.count, prev - 1);
            }
        }

        for (const auto &it: ref) {
            char c = *it.first.c_str();

            if (c % 3) {
                TEST(!table.Find(it.first.c_str()));
                TEST(!map.Find(it.first.c_str()));
                TEST(!set.Find(it.first.c_str()));
            } else {
                TEST_EQ(table.FindValue(it.first.c_str(), {}).value, it.second);
                TEST_EQ(map.FindValue(it.first.c_str(), 0), it.second);
                TEST(set.Find(it.first.c_str()));
            }
        }
    }
}

BENCHMARK_FUNCTION("base/Fmt")
{
    static const int iterations = 1600000;

#if defined(_WIN32)
    FILE *fp = fopen("\\\\.\\NUL", "wb");
    int fd = fileno(fp);
#else
    int fd = OpenFile("/dev/null", (int)OpenFlag::Write);
    FILE *fp = fdopen(fd, "wb");
#endif
    K_ASSERT(fp);
    K_DEFER { fclose(fp); };

    StreamWriter writer(fd, "/dev/null", WriteBufferMode::Block);
    K_ASSERT(writer.IsValid());

    RunBenchmark("printf", iterations, [&](Size) {
        fprintf(fp, "%d:%d:%g:%s:%p:%c:%%\n", 1234, 42, -313.3, "str", (void*)1000, 'X');
    });

    RunBenchmark("snprintf", iterations, [&](Size) {
        char buf[1024];
        snprintf(buf, K_SIZE(buf), "%d:%d:%g:%s:%p:%c:%%\n", 1234, 42, -313.3, "str", (void*)1000, 'X');
    });

#if !defined(_WIN32)
    RunBenchmark("asprintf", iterations, [&](Size) {
        char *str = nullptr;
        int ret = asprintf(&str, "%d:%d:%g:%s:%p:%c:%%\n", 1234, 42, -313.3, "str", (void*)1000, 'X');
        (void)ret;
        free(str);
    });
#endif

    RunBenchmark("stbsp_snprintf", iterations, [&](Size) {
        char buf[1024];
        stbsp_snprintf(buf, K_SIZE(buf), "%d:%d:%g:%s:%p:%c:%%\n", 1234, 42, -313.3, "str", (void*)1000, 'X');
    });

    RunBenchmark("fmt::format_to", iterations, [&](Size) {
        char buf[1024];
        fmt::format_to(buf, "{}:{}:{}:{}:{}:{}%\n", 1234, 42, -313.3, "str", (void *)1000, 'X');
    });

    RunBenchmark("fmt::format_to (FMT_COMPILE)", iterations, [&](Size) {
        char buf[1024];
        fmt::format_to(buf, FMT_COMPILE("{}:{}:{}:{}:{}:{}%\n"), 1234, 42, -313.3, "str", (void *)1000, 'X');
    });

    RunBenchmark("base Fmt", iterations, [&](Size) {
        LocalArray<char, 1024> buf;
        buf.len = Fmt(buf.data, "%1:%2:%3:%4:%5:%6:%%\n", 1234, 42, -313.3, "str", (void*)1000, 'X').len;
    });

    RunBenchmark("base Fmt (allocator)", iterations, [&](Size) {
        BlockAllocator temp_alloc;
        Fmt(&temp_alloc, "%1:%2:%3:%4:%5:%6:%%\n", 1234, 42, -313.3, "str", (void*)1000, 'X');
    });

    RunBenchmark("base Fmt (heap)", iterations, [&](Size) {
        HeapArray<char> buf;
        Fmt(&buf, "%1:%2:%3:%4:%5:%6:%%\n", 1234, 42, -313.3, "str", (void*)1000, 'X');
        buf.RemoveFrom(0);
    });

    RunBenchmark("base Print", iterations, [&](Size) {
        Print(&writer, "%1:%2:%3:%4:%5:%6:%%\n", 1234, 42, -313.3, "str", (void*)1000, 'X');
    });
}

BENCHMARK_FUNCTION("base/MatchPathName")
{
    static const int iterations = 3000000;

#if defined(_WIN32)
    RunBenchmark("PathMatchSpecA", iterations, [&](Size) {
        PathMatchSpecA("aaa/bbb", "a*/*b");
    });
#else
    RunBenchmark("fnmatch", iterations, [&](Size) {
        fnmatch("a*/*b", "aaa/bbb", FNM_PATHNAME);
    });
#endif

    RunBenchmark("fnmatch (musl)", iterations, [&](Size) {
        musl_fnmatch("a*/*b", "aaa/bbb", MUSL_FNM_PATHNAME);
    });

    RunBenchmark("MatchPathName", iterations, [&](Size) {
        MatchPathName("aaa/bbb", "a*/*b");
    });
}

BENCHMARK_FUNCTION("base/Random")
{
    static const int iterations = 5000000;

    srand(42);
    RunBenchmark("rand", iterations, [&](Size) {
        int x;

        do {
            x = rand();
        } while (x >= (RAND_MAX - RAND_MAX % 24096));

        x %= 24096;
    });

    FastRandom rng(42);
    RunBenchmark("FastRandom::GetInt", iterations, [&](Size) {
        rng.GetInt(0, 24096);
    });

    RunBenchmark("GetRandomInt", iterations, [&](Size) {
        GetRandomInt(0, 24096);
    });
}

BENCHMARK_FUNCTION("base/HashTable")
{
    static const int iterations = 4000000;

    HeapArray<std::string> keys;
    HeapArray<int> values;
    HeapArray<std::string> known;
    HeapArray<std::string> unknown;

    std::unordered_map<std::string, int> map1;
    HashMap<Span<const char>, int> map2;
    HashMap<const char *, int> map3;
    unsigned int sum = 0;

    for (int i = 0; i < iterations; i++) {
        char buf[32];
        Fmt(buf, "%1", FmtRandom(16));

        std::string key(buf);
        int value = GetRandomInt(0, 16);

        keys.Append(key);
        known.Append(key);
        values.Append(value);

        // Try to make sure the C string version is available
        (void)key.c_str();
    }

    for (int i = 0; i < iterations; i++) {
        char key[32]; Fmt(key, "%1", FmtRandom(16));
        unknown.Append(std::string(key));
    }

    FastRandomRNG<size_t> rng;
    std::shuffle(known.begin(), known.end(), rng);

    RunBenchmark("std::unordered_map (set)", iterations, [&](Size i) {
        map1[keys[i]] = values[i];
    });

    RunBenchmark("HashMap<Span> (set)", iterations, [&](Size i) {
        Span<const char> key = { keys[i].c_str(), (Size)keys[i].size() };
        map2.Set(key, values[i]);
    });

    RunBenchmark("HashMap<const char *> (set)", iterations, [&](Size i) {
        const char *key = keys[i].c_str();
        map3.Set(key, values[i]);
    });

    RunBenchmark("std::unordered_map (known)", iterations, [&](Size i) {
        const auto it = map1.find(known[i]);
        sum += (it != map1.end()) ? (unsigned int)it->second : 0;
    });

    RunBenchmark("HashMap<Span> (known)", iterations, [&](Size i) {
        Span<const char> key = { known[i].c_str(), (Size)known[i].size() };
        int *ptr = map2.Find(key);

        sum += ptr ? (unsigned int)*ptr : 0;
    });

    RunBenchmark("HashMap<const char *> (known)", iterations, [&](Size i) {
        const char *key = known[i].c_str();
        int *ptr = map3.Find(key);

        sum += ptr ? (unsigned int)*ptr : 0;
    });

    RunBenchmark("std::unordered_map (unknown)", iterations, [&](Size i) {
        const auto it = map1.find(unknown[i]);
        sum += (it != map1.end()) ? (unsigned int)it->second : 0;
    });

    RunBenchmark("HashMap<Span> (unknown)", iterations, [&](Size i) {
        Span<const char> key = { unknown[i].c_str(), (Size)unknown[i].size() };
        int *ptr = map2.Find(key);

        sum += ptr ? (unsigned int)*ptr : 0;
    });

    RunBenchmark("HashMap<const char *> (unknown)", iterations, [&](Size i) {
        const char *key = unknown[i].c_str();
        int *ptr = map3.Find(key);

        sum += ptr ? (unsigned int)*ptr : 0;
    });

    RunBenchmark("std::unordered_map (remove)", iterations, [&](Size i) {
        map1.erase(known[i]);
    });

    RunBenchmark("HashMap<Span> (remove)", iterations, [&](Size i) {
        Span<const char> key = { known[i].c_str(), (Size)known[i].size() };
        map2.Remove(key);
    });

    RunBenchmark("HashMap<const char *> (remove)", iterations, [&](Size i) {
        const char *key = known[i].c_str();
        map3.Remove(key);
    });
}

TEST_FUNCTION("base/CRC32")
{
#define TEST_CRC(Str, Expected) \
        do { \
            Span<const char> span = (Str); \
            TEST_EQ(CRC32(0, span.As<const uint8_t>()), (Expected)); \
        } while (false)

    TEST_CRC("", 0u);
    TEST_CRC("123456789", 0xCBF43926u);
    TEST_CRC("Lorem ipsum dolor sit amet, consectetur adipiscing elit. In suscipit lacinia odio, ut maximus lorem aliquet vel. "
             "Fusce lacus sapien, interdum nec laoreet at, pretium vel tortor. Nunc id urna eget augue maximus pharetra vitae et quam. "
             "Suspendisse potenti. Praesent vitae maximus magna. Nunc tempor metus ipsum, eu venenatis metus cursus in. "
             "Donec rutrum sem a arcu pulvinar tristique. Nulla facilisi. Sed eu fringilla augue. Mauris tempus bibendum massa, eu euismod justo convallis eget. "
             "Morbi sit amet facilisis nunc, et pharetra nunc. Nullam gravida mi vitae mauris viverra, non accumsan ante egestas. "
             "Pellentesque habitant morbi tristique senectus et netus et malesuada fames ac turpis egestas.", 0x310BA7A4u);

#undef TEST_CRC
}

TEST_FUNCTION("base/CRC32C")
{
#define TEST_CRC(Str, Expected) \
        do { \
            Span<const char> span = (Str); \
            TEST_EQ(CRC32C(0, span.As<const uint8_t>()), (Expected)); \
        } while (false)

    TEST_CRC("", 0u);
    TEST_CRC("123456789", 0xE3069283);
    TEST_CRC("Lorem ipsum dolor sit amet, consectetur adipiscing elit. In suscipit lacinia odio, ut maximus lorem aliquet vel. "
             "Fusce lacus sapien, interdum nec laoreet at, pretium vel tortor. Nunc id urna eget augue maximus pharetra vitae et quam. "
             "Suspendisse potenti. Praesent vitae maximus magna. Nunc tempor metus ipsum, eu venenatis metus cursus in. "
             "Donec rutrum sem a arcu pulvinar tristique. Nulla facilisi. Sed eu fringilla augue. Mauris tempus bibendum massa, eu euismod justo convallis eget. "
             "Morbi sit amet facilisis nunc, et pharetra nunc. Nullam gravida mi vitae mauris viverra, non accumsan ante egestas. "
             "Pellentesque habitant morbi tristique senectus et netus et malesuada fames ac turpis egestas.", 0x8B4AC0B7);

#undef TEST_CRC
}

TEST_FUNCTION("base/CRC64xz")
{
#define TEST_CRC(Str, Expected) \
        do { \
            Span<const char> span = (Str); \
            TEST_EQ(CRC64xz(0, span.As<const uint8_t>()), (Expected)); \
        } while (false)

    TEST_CRC("", 0ull);
    TEST_CRC("123456789", 0x995DC9BBDF1939FAull);
    TEST_CRC("Lorem ipsum dolor sit amet, consectetur adipiscing elit. In suscipit lacinia odio, ut maximus lorem aliquet vel. "
             "Fusce lacus sapien, interdum nec laoreet at, pretium vel tortor. Nunc id urna eget augue maximus pharetra vitae et quam. "
             "Suspendisse potenti. Praesent vitae maximus magna. Nunc tempor metus ipsum, eu venenatis metus cursus in. "
             "Donec rutrum sem a arcu pulvinar tristique. Nulla facilisi. Sed eu fringilla augue. Mauris tempus bibendum massa, eu euismod justo convallis eget. "
             "Morbi sit amet facilisis nunc, et pharetra nunc. Nullam gravida mi vitae mauris viverra, non accumsan ante egestas. "
             "Pellentesque habitant morbi tristique senectus et netus et malesuada fames ac turpis egestas.", 0x20C36CB9E094C3A8ull);

#undef TEST_CRC
}

TEST_FUNCTION("base/CRC64nvme")
{
#define TEST_CRC(Str, Expected) \
        do { \
            Span<const char> span = (Str); \
            TEST_EQ(CRC64nvme(0, span.As<const uint8_t>()), (Expected)); \
        } while (false)

    TEST_CRC("", 0ull);
    TEST_CRC("123456789", 0xAE8B14860A799888ull);
    TEST_CRC("Lorem ipsum dolor sit amet, consectetur adipiscing elit. In suscipit lacinia odio, ut maximus lorem aliquet vel. "
             "Fusce lacus sapien, interdum nec laoreet at, pretium vel tortor. Nunc id urna eget augue maximus pharetra vitae et quam. "
             "Suspendisse potenti. Praesent vitae maximus magna. Nunc tempor metus ipsum, eu venenatis metus cursus in. "
             "Donec rutrum sem a arcu pulvinar tristique. Nulla facilisi. Sed eu fringilla augue. Mauris tempus bibendum massa, eu euismod justo convallis eget. "
             "Morbi sit amet facilisis nunc, et pharetra nunc. Nullam gravida mi vitae mauris viverra, non accumsan ante egestas. "
             "Pellentesque habitant morbi tristique senectus et netus et malesuada fames ac turpis egestas.", 0xDA3CA874A87E0AC1ull);

#undef TEST_CRC
}

}
