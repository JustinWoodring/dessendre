#!/usr/bin/env bash
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
# shellcheck source=tools/cpp_settings.sh
source "$HERE/tools/cpp_settings.sh"

mkdir -p "$HERE/.build"
CXX="${CXX:-$(command -v clang++ || command -v g++)}"
"$CXX" "${native_cpp_flags[@]}" -pthread \
    "$HERE/tests/engine/test_engine.cpp" "$HERE/src/bake.cpp" "$HERE/src/material.cpp" \
    "$HERE/src/content.cpp" "$HERE/src/persona.cpp" "$HERE/src/browser.cpp" \
    -o "$HERE/.build/test_engine"

"$HERE/.build/test_engine"

PY="${PYTHON:-$(command -v python3)}"
"$PY" -m unittest discover -s "$HERE/tests/engine" -p "test_*.py" -v
