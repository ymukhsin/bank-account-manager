#!/usr/bin/env bash
# run_tests.sh — build the domain tests and run them somewhere harmless.
#
# The binary is built into a temp directory and executed from there, because
# FileStorage writes data/*.txt relative to the working directory. Running from
# the repo root would overwrite the real account data with test fixtures.
set -uo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

echo "compiling tests..."

# Every translation unit except main.cpp, which already provides its own main().
sources=()
for f in "$ROOT"/src/*.cpp; do
    [ "$(basename "$f")" = "main.cpp" ] && continue
    sources+=("$f")
done

if ! g++ -std=c++17 -Wall -Wextra -I"$ROOT/include" \
        "${sources[@]}" "$ROOT/tests/test_banking.cpp" \
        -o "$TMP/test_banking"; then
    echo "FAILED: tests did not compile"
    exit 1
fi

cd "$TMP" || exit 1
./test_banking
