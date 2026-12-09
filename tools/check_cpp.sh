#!/usr/bin/env bash
# Check Dessendre, or pass a world directory and its maintained formatting paths.
# LLVM 23 is used in CI; CLANG_FORMAT and CLANG_TIDY can select versioned binaries.
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
source "$HERE/tools/cpp_settings.sh"
shopt -s nullglob
clang_format=${CLANG_FORMAT:-clang-format}
clang_tidy=${CLANG_TIDY:-clang-tidy}

if [[ "$(uname -s)" == Darwin ]]; then
    native_cpp_flags+=(-isysroot "${SDKROOT:-$(xcrun --show-sdk-path)}")
fi

if (( $# )); then
    cd "$1"
    shift
    if (( ! $# )); then
        echo "usage: check_cpp.sh [world-dir format-file ...]" >&2
        exit 2
    fi
    "$clang_format" --dry-run --Werror --style=file "$@"
    "$clang_tidy" --config-file=.clang-tidy src/*.cpp tools/*.cpp -- -Isrc "${native_cpp_flags[@]}"
    exit
fi

cd "$HERE"
# Whole-file formatting for maintained units, without restyling the legacy engine.
"$clang_format" --dry-run --Werror --style=file \
    include/dessendre/browser.h src/browser.cpp tools/browser_test.cpp \
    src/content.cpp src/content.h src/file.h tools/inspect/inspect.cpp \
    tests/engine/test_engine.cpp
"$clang_tidy" --config-file=.clang-tidy \
    src/{bake,browser,content,material,persona}.cpp tools/{bake/bake,inspect/inspect,lint/lint}.cpp template/src/*.cpp \
    tests/engine/test_engine.cpp \
    -- "${native_cpp_flags[@]}" -pthread

# Let the SDK install its headers if necessary, then use its target and sysroot flags.
em++ "${cpp_flags[@]}" -E -x c++ - </dev/null >/dev/null
wasm_flags=$(em++ "${cpp_flags[@]}" --cflags)
# --cflags is shell-quoted; parse it without evaluating it as shell code.
python3 -c '
import os
import shlex
import sys

flags, checker, *args = sys.argv[1:]
os.execvp(checker, [checker, *args, *shlex.split(flags)])
' "$wasm_flags" "$clang_tidy" --config-file=.clang-tidy \
    src/{browser,render,runtime}.cpp tools/browser_test.cpp -- "${cpp_flags[@]}"
