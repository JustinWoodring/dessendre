#!/usr/bin/env bash
# bake.sh — bakes a world's light: compiles the baker natively from the same engine and world sources the
# page uses, then runs it. Rerun whenever the geometry, the furniture or the rig change.
#   bake.sh <world-dir>                 full bake (64 rays per probe face, two passes)
#   BAKE_RAYS=16 bake.sh <world-dir>    a quicker, noisier bake while iterating
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
WORLD=$(cd "${1:-.}" && pwd)
cd "$WORLD"
mkdir -p assets/bake .build
clang++ -std=c++2b -O2 -march=native -pthread -I"$HERE/include" -I"$HERE/src" -o .build/bake \
  "$HERE/tools/bake/bake.cpp" "$HERE/src/bake.cpp" "$HERE/src/material.cpp" "$HERE/src/content.cpp" "$HERE/src/persona.cpp" src/*.cpp
.build/bake assets/ assets/bake/probes.bin content
