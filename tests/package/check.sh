#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

cmake -S "$root/tests/package" -B "$work/vendored" -DCMAKE_BUILD_TYPE=Debug \
  -DDESSENDRE_SOURCE_DIR="$root"
cmake --build "$work/vendored" --config Debug --parallel
ctest --test-dir "$work/vendored" -C Debug --output-on-failure

cmake --install "$work/vendored" --config Debug --prefix "$work/original"
mv "$work/original" "$work/relocated"
cmake -S "$root/tests/package" -B "$work/installed" -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_PREFIX_PATH="$work/relocated" \
  -DCMAKE_FIND_ROOT_PATH="$work/relocated" -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ONLY
cmake --build "$work/installed" --config Debug --parallel
ctest --test-dir "$work/installed" -C Debug --output-on-failure
