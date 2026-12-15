#!/bin/sh

set -e

cd "$(dirname $0)/.."

PGO_DIR="$(pwd)/../../bin/Koffi/pgo/gcc"

export CC="${CC:-gcc}"
export CXX="${CXX:-g++}"

rm -rf "$PGO_DIR"
mkdir -p "$PGO_DIR"

node ../cnoke/cnoke.js clean --release
node ../cnoke/cnoke.js -d "PGO_GENERATE=$PGO_DIR" --release -v

node ../cnoke/cnoke.js -D benchmark/compare --release -v
node ../cnoke/cnoke.js -D test --release -v

echo "Running tests and benchmarks to generate profile data..."
node benchmark/compare/rand.js Koffi >/dev/null
node benchmark/compare/atoi.js Koffi >/dev/null
node benchmark/compare/memset.js Koffi >/dev/null
node benchmark/compare/qsort.js Koffi >/dev/null
node benchmark/compare/raylib.js Koffi >/dev/null
for x in {1..100}; do
    node --no-deprecation test/sync.js --no_slow >/dev/null
done
for x in {1..100}; do
    node --no-deprecation test/async.js --no_slow >/dev/null
done
for x in {1..100}; do
    node --no-deprecation test/callbacks.js --no_poll >/dev/null
done

node ../cnoke/cnoke.js clean --release
node ../cnoke/cnoke.js -d "PGO_PROFILE=$PGO_DIR/" --release -v
