#!/usr/bin/env bash
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
# shellcheck source=tools/cpp_settings.sh
source "$HERE/tools/cpp_settings.sh"

WORLD="${1:?usage: tools/inspect.sh <world-dir> [options]}"
shift
WORLD="$(cd "$WORLD" && pwd)"
OUT="$WORLD/.build/dessendre-inspect"
mkdir -p "$WORLD/.build"

CXX="${CXX:-$(command -v clang++ || command -v g++)}"
"$CXX" "${native_cpp_flags[@]}" -pthread \
    "$HERE/tools/inspect/inspect.cpp" "$HERE/src/bake.cpp" "$HERE/src/material.cpp" \
    "$HERE/src/content.cpp" "$HERE/src/persona.cpp" "$HERE/src/browser.cpp" \
    "$WORLD/src/"*.cpp -o "$OUT"

cd "$WORLD"
exec "$OUT" "$@"
