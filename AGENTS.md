# Working on Dessendre

Dessendre is a C++26 engine for walkable browser worlds. Start with the [build guide](docs/BUILDING_A_WORLD.md) and the [Parlour](template/src/world.cpp) before changing the world contract. Rendering and browser input belong in the engine; specific rooms, exhibits, and services belong in worlds. The Atelier is a separate downstream project.

## Write C++ another person can read

- Use descriptive `snake_case` for new functions, fields, parameters and locals; use `PascalCase` for named types. Keep existing public names unless you are intentionally migrating their callers and documentation. Prefer `candle_is_lit` to `b` or a global-looking name that says nothing about lifetime.
- Treat `auto` like TypeScript inference: use it when the initializer already explains the type. Spell out domain types at boundaries and in teaching examples: `World& world`, `Host& host`, `const V3 light_position`, `std::span<const MdSource> sources`. Specify units in names or nearby comments where the distinction is not obvious, especially degrees versus radians.
- Prefer values, references for required borrows, RAII for owning resources, and `std::span` or `std::string_view` for bounded, non-owning inputs. Never store a view past its owner. Use standard algorithms for recognizable operations; keep an explicit loop if it explains the invariant better or avoids extra passes.
- Initialize state where it is declared. Use `std::optional` for absence, `std::expected` for recoverable failures, and `enum class` for closed sets in new interfaces. Validate lengths and indexes where they enter the system. Never assume an asset, decoded message, or browser API succeeded. Use `constexpr`, inline functions, or constrained templates rather than new macros; keep required toolchain macros at platform boundaries.
- Avoid avoidable copies and per-frame allocation. Before extracting a helper, identify the shared invariant or a clear standalone responsibility. Prefer named ordinary functions over a general framework. Document limits, ownership, units, and failure modes, not what each line literally does.

Further reading: Klaus Iglberger’s [memory safety series](https://www.modernescpp.com/index.php/cpp-and-memory-safety-part-1/)
and its [algorithm-based rewrite](https://www.modernescpp.com/index.php/cpp-and-memory-safety-part-2/).

## Verify the boundary you changed

- C++: `tools/check_cpp.sh` runs with LLVM 23 tools and the active Emscripten SDK. See [contributor checks](CONTRIBUTING.md#work-on-a-change) for coverage and commands. Format new maintained C++ with `.clang-format`; don’t reformat unrelated legacy geometry or vendor code inside a feature change.
- Browser services: see [the browser API guide](docs/BROWSER.md). Start operations in world hooks, drain events in `World::tick`, let handles own cancellation, and keep a world usable without optional services. Treat browser responses and storage as untrusted data; never put them directly into HTML-backed labels.
- Scene changes: `tools/lint.sh <world-dir> --plan` is a spatial audit, not a C++ analyzer. Build and inspect the served world; rebake only if the scene or baked lighting changed. Update the public guide and starter example whenever the authoring contract changes.
