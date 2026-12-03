#!/usr/bin/env bash
# lint.sh — a world's spatial audit, natively (tools/lint/lint.cpp): faces that shimmer, props that intersect
# a wall or each other, props off the floor, colliders that miss their prop, seats that look the wrong way.
#   lint.sh <world-dir> [--plan] [--all]      --plan also draws each zone top-down into .build/lint/<zone>.svg
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
WORLD=$(cd "${1:-.}" && pwd)
shift || true
cd "$WORLD"
mkdir -p .build
clang++ -std=c++2b -O2 -march=native -I"$HERE/include" -I"$HERE/src" -o .build/dessendre-lint \
  "$HERE/tools/lint/lint.cpp" "$HERE/src/material.cpp" "$HERE/src/content.cpp" "$HERE/src/persona.cpp" src/*.cpp
.build/dessendre-lint "$WORLD" "$@"
