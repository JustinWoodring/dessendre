#!/usr/bin/env bash
# build.sh — compile a world to <world>/.build/web for static hosting.
#   build.sh <world-dir> [--bake]      (default: the current directory; --bake re-bakes the light first)
#   <world>/tools/prepare.sh, if it exists, runs first (world-specific asset generation).
#   <world>/assets/bake/probes.bin is baked on the first build; run tools/bake.sh again after changing
#   geometry, furniture or the rig.
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
source "$HERE/tools/cpp_settings.sh"
WORLD=$(cd "${1:-.}" && pwd)
shift || true
cd "$WORLD"
[ -x tools/prepare.sh ] && tools/prepare.sh
if [ "${1:-}" = "--bake" ] || [ ! -f assets/bake/probes.bin ]; then "$HERE/tools/bake.sh" "$WORLD"; fi
python3 "$HERE/tools/make_shell.py" "$WORLD" "$HERE"
python3 "$HERE/tools/pack_web.py" stage "$WORLD" "$WORLD/.build/web"
em++ "${cpp_flags[@]}" \
  -sMAX_WEBGL_VERSION=2 \
  -sSINGLE_FILE=0 \
  -sALLOW_MEMORY_GROWTH=1 \
  -sINITIAL_MEMORY=256MB \
  -sSTACK_SIZE=5242880 \
  -sENVIRONMENT=web \
  -sEXPORTED_RUNTIME_METHODS=ccall,FS \
  -sEXPORTED_FUNCTIONS=_main,_start_game,_chat_submit,_chat_answer,_open_journal_index,_open_journal_file,_open_archive,_curator_open,_examine_exhibit,_mark_read,_close_overlay,_load_deferred_models,_visit_needs_deferred,_debug_teleport,_debug_look,_debug_info,_debug_profile,_debug_view,_debug_grade,_debug_lite \
  -lembind \
  --preload-file .build/preload@/ \
  "$HERE/src/runtime.cpp" "$HERE/src/render.cpp" "$HERE/src/bake.cpp" "$HERE/src/material.cpp" \
  "$HERE/src/content.cpp" "$HERE/src/persona.cpp" "$HERE/src/browser.cpp" \
  src/*.cpp \
  -o .build/web/index.js
python3 "$HERE/tools/pack_web.py" finish "$WORLD" "$WORLD/.build/web"
echo "  serve:  python3 -m http.server 8099 --directory '$WORLD/.build/web'"
