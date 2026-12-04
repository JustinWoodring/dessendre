#!/usr/bin/env bash
# Compile only the public browser API and its C++ consumer, then run them in Chromium.
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
output=$(mktemp -d)
trap 'rm -rf -- "$output"' EXIT

"${EMXX:-em++}" -std=c++26 -O1 -lembind -sENVIRONMENT=web -sALLOW_MEMORY_GROWTH=1 \
    -I"$HERE/include" "$HERE/src/browser.cpp" "$HERE/tools/browser_test.cpp" -o "$output/fixture.js"
cp "$HERE/ui/03_browser.js" "$output/browser.js"
python3 "$HERE/tools/browser_test.py" "$output"
