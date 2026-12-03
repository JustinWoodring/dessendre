#!/usr/bin/env bash
# build.sh — this world in one page, built with Dessendre. The engine is looked for in $DESSENDRE, then in the
# directory above (the template's own place), then in a sibling (../dessendre), then in ./engine (a submodule).
set -euo pipefail
cd "$(dirname "$0")"
for e in "${DESSENDRE:-}" "$PWD/.." "$PWD/../dessendre" "$PWD/engine"; do
  if [ -n "$e" ] && [ -f "$e/tools/build.sh" ]; then exec "$e/tools/build.sh" "$PWD" "$@"; fi
done
echo "Dessendre not found: set DESSENDRE=/path/to/dessendre" >&2; exit 1
