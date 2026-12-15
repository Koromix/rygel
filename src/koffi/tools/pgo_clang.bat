@echo off
setlocal

cd "%~dp0\.."

set PGO_DIR="%cd%\..\..\bin\Koffi\pgo\clang"

rmdir /S /Q "%PGO_DIR%" 2>NUL
mkdir "%PGO_DIR%"

node "../cnoke/cnoke.js" clean --release
node "../cnoke/cnoke.js" -d "PGO_GENERATE=%PGO_DIR%" --clang --release -v

node ../cnoke/cnoke.js -D benchmark/compare --release -v
node ../cnoke/cnoke.js -D test --release -v

echo Running tests and benchmarks to generate profile data...
node benchmark/compare/rand.js Koffi >NUL
node benchmark/compare/atoi.js Koffi >NUL
node benchmark/compare/memset.js Koffi >NUL
node benchmark/compare/qsort.js Koffi >NUL
node benchmark/compare/raylib.js Koffi >NUL
for /l %%x in (1, 1, 100) do node --no-deprecation test/sync.js --no_slow >NUL
for /l %%x in (1, 1, 100) do node --no-deprecation test/async.js --no_slow >NUL
for /l %%x in (1, 1, 100) do node --no-deprecation test/callbacks.js --no_poll >NUL

llvm-profdata merge -output="%PGO_DIR%\koffi.profdata" "%PGO_DIR%\*.profraw"

node "../cnoke/cnoke.js" clean --release
node "../cnoke/cnoke.js" -d "PGO_PROFILE=%PGO_DIR%\koffi.profdata" --clang --release -v
