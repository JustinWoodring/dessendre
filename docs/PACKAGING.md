# Using Dessendre as a library

`dessendre::dessendre` is the static C++26 core: world authoring types, meshes, materials,
content and persona parsing, the CPU baker, and the browser API. On native builds the browser API
reports that it is unavailable; the library does not depend on the DOM or GL. It does not include a
viewer, desktop renderer, world assets, or the browser shell.

Use CMake 3.28 or later and a compiler and standard library with C++26 mode and `std::expected`.
For AppleClang use CMake 4.3 or later so CMake recognizes its C++26 mode. Build the library and
its consumer with compatible toolchains and target architectures.

## Add the checkout to your project

For a checkout or submodule at `vendor/dessendre`:

```cmake
add_subdirectory(vendor/dessendre)
target_link_libraries(my_tool PRIVATE dessendre::dessendre)
```

Include `<dessendre/dessendre.h>` for the world authoring API or `<dessendre/browser.h>` for just
the browser API. The target supplies the include path and C++26 requirement. Source builds that do
not use CMake can still include the public headers with `-I /path/to/dessendre/include`.

## Install and use `find_package`

```bash
DESSENDRE=/absolute/path/to/dessendre
cmake -S "$DESSENDRE" -B .build/dessendre -DCMAKE_BUILD_TYPE=Release
cmake --build .build/dessendre --config Release
cmake --install .build/dessendre --config Release --prefix "$PWD/.build/dessendre-prefix"
```

In the consumer:

```cmake
find_package(dessendre CONFIG REQUIRED)
target_link_libraries(my_tool PRIVATE dessendre::dessendre)
```

Configure the consumer with `-DCMAKE_PREFIX_PATH=/path/to/dessendre-prefix`. You can move the
whole prefix and use its new path without rebuilding the library. Set up a separate build tree
when changing compilers or toolchains.

## Local vcpkg overlay (macOS and Linux)

The port builds the current working tree, including uncommitted changes; it is not a published
registry port. Keep the overlay directory inside the Dessendre checkout. With an existing vcpkg
checkout in `VCPKG_ROOT`, here is a classic-mode install and build of the external consumer:

```bash
triplet=arm64-osx                   # for example, use x64-linux on x86-64 Linux
"$VCPKG_ROOT/vcpkg" install "dessendre:$triplet" \
  --overlay-ports="$DESSENDRE/vcpkg-overlay" --binarysource=clear
cmake -S "$DESSENDRE/tests/package" -B .build/dessendre-vcpkg \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" \
  -DVCPKG_TARGET_TRIPLET="$triplet"
cmake --build .build/dessendre-vcpkg
ctest --test-dir .build/dessendre-vcpkg --output-on-failure
```

Select a toolchain for the triplet that supports C++26. In manifest mode, list `dessendre` in your
project's `vcpkg.json` dependencies and pass `-DVCPKG_OVERLAY_PORTS="$DESSENDRE/vcpkg-overlay"`
when configuring with the vcpkg toolchain. Disable binary caching for local development
(`VCPKG_BINARY_SOURCES=clear`) and remove the already-installed package before rebuilding after source
edits; vcpkg does not track working-tree files outside the port directory in its package ABI hash.

## Emscripten and complete worlds

To use the core in your own Emscripten project, activate emsdk and configure with `emcmake cmake`.
Use `add_subdirectory` as above, or build and install a separate Emscripten copy of the library with
`emcmake cmake -S "$DESSENDRE" -B .build/dessendre-wasm` before building and installing. Do not link
a native archive into a WebAssembly build. The Emscripten target links Embind for the browser API.
If you supply your own page, load `ui/03_browser.js` from the checkout (or `share/dessendre/03_browser.js`
from the Emscripten install) before starting the Emscripten app so the browser bridge is available.
Run the CPU baker natively.

To build a playable world, use the canonical checkout build:

```bash
"$DESSENDRE/tools/build.sh" /path/to/world
```

That build uses `em++`, the WebGL 2 renderer and browser runtime, the generated page shell and
staged world assets. Its output is the world's `.build/web/` tree. The CMake library by itself
cannot generate or run that page. See [Tools](TOOLS.md) for the full build pipeline.

## Check consumption

Run `bash tests/package/check.sh` from the checkout. It builds and runs a small native consumer via
`add_subdirectory`, then installs the core, moves the prefix, and builds and runs the consumer again
via `find_package`.
