#!/usr/bin/env bash
# bake.sh — bakes a world's light: compiles the baker natively from the same engine and world sources the
# page uses, then runs it. Rerun whenever the geometry, the furniture or the rig change.
#   bake.sh <world-dir>                 full bake (64 rays per probe face, two passes)
#   BAKE_RAYS=16 bake.sh <world-dir>    a quicker, noisier bake while iterating
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
source "$HERE/tools/cpp_settings.sh"
WORLD=$(cd "${1:-.}" && pwd)
cd "$WORLD"
mkdir -p assets/bake .build
"${CXX:-clang++}" "${native_cpp_flags[@]}" -pthread -o .build/bake \
  "$HERE/tools/bake/bake.cpp" "$HERE/src/bake.cpp" "$HERE/src/material.cpp" \
  "$HERE/src/content.cpp" "$HERE/src/persona.cpp" "$HERE/src/browser.cpp" src/*.cpp
.build/bake assets/ assets/bake/probes.bin content
