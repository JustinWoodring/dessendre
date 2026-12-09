# Tools

All of them take a world directory. A world's own `build.sh`, `bake.sh` and `lint.sh` are three-line wrappers
that find the engine (`$DESSENDRE`, a sibling `../dessendre`, or `./engine`) and hand it the directory.

## `tools/build.sh <world-dir> [--bake]`

Makes the page. In order: the world’s `tools/prepare.sh` if it has one (for instance, to typeset documents);
the bake, if `assets/bake/probes.bin` is missing or `--bake` is given; the shell
(`make_shell.py`); then one `em++`:

```
em++ -std=c++26 -O2 -sSINGLE_FILE=0 … --preload-file .build/preload@/ \
     src/runtime.cpp src/render.cpp … <world>/src/*.cpp -o .build/web/index.js
```

Publish `.build/web/` as a tree. The shell carries the UI and manifest; `index.js`, `index.wasm`
and `index.data` carry the loader, runtime and boot filesystem. The URLs include a content version.
Optional `world.yaml` `loading.entry` waits for Enter before requesting the loader; `bootModels`
keeps listed model directories in the boot pack and streams the rest in `deferred.data`; `direct`
serves matched assets only when the UI requests them; `deferred` globs route matched assets into the
deferred pack instead of the boot pack — the world loads without them, and `load_deferred_models`
(called by the page when the deferred pack lands) uploads them and rebuilds the static mesh, so
geometry the world gates on the material existing (framed documents, portraits) appears then. Pack
files outside `assets/models/` and `assets/tex/` stay in the page's filesystem for the overlays to
read. Materials whose files are deferred draw only once their pack arrives, so keep anything visible
before entering indoors out of `deferred`. Keep anything read at native startup in the boot pack.

Flags worth knowing: `-sINITIAL_MEMORY=256MB` (a world with many large textures may want more),
`-sALLOW_MEMORY_GROWTH=1`, `-sSTACK_SIZE=5242880` (the native tools and the bake recurse deeply).

## `tools/export.sh <built-world-dir> <static-destination>`

Stages every release file in a static host’s publish tree, verifying its version before promotion.
Export into a fresh staging directory; see [Publishing](PUBLISHING.md) for cache setup.

## `tools/bake.sh <world-dir>`

Bakes the light. Compiles `tools/bake/bake.cpp` with the engine's native sources and the world's, natively
(`-O2 -march=native -pthread`), and runs it: `<assets>/ <assets>/bake/probes.bin> content`. The same
`dessendreWorld()` the page calls fills the scene; `DESSENDRE_CONTENT` is set so the world's `init` finds its
content. Environment: `BAKE_RAYS=16` for a quick, noisy bake while iterating (64 by default), `BAKE_ITER`,
`BAKE_THREADS`. The bake prints the probe count and the atlas size; a house of four rooms takes about a
minute on twelve threads.

Re-bake after changing geometry, furniture, the rig or any albedo the bounce depends on. The page works
without a bake (the lamps alone light it) and says so in the console.

## `tools/inspect.sh <world-dir> [options]`

Terminal scene-tree inspector, asset budget auditor, and headless profiler (`tools/inspect/inspect.cpp`),
native, in a second or two. Like React DevTools in the terminal, it inspects the compiled world contract
against `world.yaml`, `assets/`, and `assets/bake/probes.bin`:

- `--tree[=<zone>]` — hierarchical zone tree showing static material batches, lights, detail groups, furniture props, interactables, and seats.
- `--assets` — `boot` / `deferred` / `direct` / `content` disk sizes, glTF triangle/texture footprints, decoded CPU/GPU memory estimates, and `probes.bin` metrics.
- `--lights` — per-light properties, shadow slot usage, and per-zone dynamic light overlap.
- `--profile [N]` — startup phase timings plus an `N`-frame (default `120`) headless `tick` / `stepActors` / `buildDynamic` profile and dynamic shadow-caster mutation check.
- `--inspect <query>` — substring lookup across zones, materials, models, lights, interactables, and exhibits.
- `--json` — structured JSON output (`--no-color` disables ANSI colors).

In a running browser page, `window.__dessendre.profile()` returns live renderer counters (`drawCalls`, `triangles`, per-pass draws, `texBinds`, `vaoBinds`, `matApplies`, `progSwitches`, `shadowSize`, `cpuDrawMs`, and active quality/frame-pacing state).

## `tools/test_engine.sh`

Runs Dessendre’s native C++ engine unit/regression suite (`tests/engine/test_engine.cpp`) and Python packaging/shell/inspector regression suite (`tests/engine/test_tools.py`). Covers math and `MeshBuilder`, `CpuTex` and normal-grid generation, JSON and front-matter/persona parsing, glTF loading, BVH light baking and `probes.bin` roundtrips, `pack_web.py` boot/deferred splits, `make_shell.py`, and `inspect.sh`.

## `tools/lint.sh <world-dir> [--plan] [--all]`

The spatial audit (`tools/lint/lint.cpp`), native, in seconds. It reports, and exits non-zero when it finds
anything:

| finding | meaning |
|---|---|
| `same-plane` | two faces of different materials on one plane, overlapping by more than 5 cm², where the overlap can be seen from inside a room: not under a collider, not within 6 cm in front of a solid, and with no parallel face of the same material behind it (that is the solid's own far side). They will shimmer. `--all` lists same-material pairs too |
| `floor gap` | a point the visitor can reach from the spawn (a flood over the colliders, steps of at most 20 cm) with no horizontal face within a metre under their feet: a hole in the ground, the sky showing through. Listed by metre square |
| `prop-in-prop` | two props' turned boxes overlap on the floor and in height by more than 2 cm |
| `prop-in-wall` | a prop's box crosses a collider that is not its own (a wall, another object's box) |
| `collider-small` | the box a world wrote beside a prop covers under half of the prop's bounds |
| `float/sink` | a floor-standing prop whose bottom is more than 3 cm off the floor, resting on nothing |
| `seat-facing` | a seat that looks more than 30° from where the chair under it faces |
| `seat-offset` | a seat more than 45 cm ahead of or behind its chair's centre |

A prop is checked only if it `collide`s (tabletop items are placed by hand, above the floor). A seat with no
prop near it is a static seat — a log by the fire, a bench the world built — and passes.

`--plan` also writes one top-down drawing per zone into `.build/lint/<zone key>.svg`: the colliders in grey,
what **E** can reach outlined in orange, every prop as a turned box with an arrow for its front, every seat
as a dot looking along a dashed line. Open them in a browser; misplacements are obvious at a glance.

## `tools/lint_mobile.py <world-dir> [--live] [--budget-mb N]`

The mobile profile. Phones jetsam a page's renderer at a fixed per-process footprint cap, and the
page then crash-loops; this check estimates that footprint from the packed world before a phone
loads it. The static audit mirrors `pack_web.py`'s routing, reads each boot image's pixel
dimensions, applies the runtime's mobile texture cap (1024 px on touch devices,
`DESSENDRE_TEXTURE_CAP` to override), and fails when the projection — wasm initial memory, the
loader's two working copies of the boot pack, decoded textures, and a decode transient — crosses
the budget. It also fails when a `deferred` glob matched nothing, and warns when the boot pack is
big enough that a phone download may not finish. `lint.sh` runs it after the spatial audit.

`--live` additionally boots the built site in a phone-sized browser (iPhone viewport, DPR 3,
touch) — point `DESSENDRE_CHROMIUM` at Chrome, or let it find one — taps Enter, and reports the
engine's own `__dessendre.info()`. A renderer death under emulation fails the check. SwiftShader
renders on the CPU, so the live boot exercises the startup path; only a real phone proves the GPU
and jetsam budgets.

## `tools/new_world.sh <dir> [id]`

Starts a world from `template/`: copies it, replaces the parlour's name with `<id>` everywhere (letters,
digits and dashes; the default is the directory's name), builds it.

## `tools/make_shell.py <world-dir> <engine-dir>`

Inlines `world.yaml` as a script setting `window.DessendreWorld`, then `ui/*.css` and
`ui/*.js` by name order into `src/shell.html`'s `{{{ CONFIG }}}`, `{{{ CSS }}}` and `{{{ JS }}}`.
`{{{ SCRIPT }}}` is filled by `pack_web.py` in the final HTML. `make_shell.py` refuses literal script end
tags in inlined modules and writes `.build/shell.html` for packaging.

## `tools/check_cpp.sh`

Runs `clang-format` on the maintained C++ subset and `clang-tidy`/Clang Static Analyzer with the
native and Emscripten compiler flags. Use LLVM 23 and an activated SDK. This is separate from the
spatial audit above; see [Contributing](../CONTRIBUTING.md#work-on-a-change) for the check to run.

## `node --test tools/test_markdown.js`

The page's markdown (`ui/05_markdown.js`) against a sample of the CommonMark 0.31.2 examples, the page's own
extensions (tables, footnotes, image tokens) and the hostile input it must escape. Runs in well under a second;
run it after touching that module.

## The asset pipeline (a world's own)

The engine doesn’t supply a world’s scenery assets. A world that wants photographs, models, or paintings
owns its asset pipeline. [The Atelier engineering guide](https://github.com/JustinWoodring/atelier/blob/main/docs/ENGINEERING.md#author-and-audit-a-room)
shows one way to do it:

- `tools/fetch_assets.sh` — fetches visual assets from CC0 and public-domain sources, such as Poly Haven
  for textures, HDRIs and models. The Atelier records the sources and terms in `assets/SOURCES.md`.
- `tools/pack_assets.py` — makes the shipped `assets/` from the originals in `assets_src/`: only the texture
  sets the materials name and the model directories the world places, re-encoded to a budget (hero sets
  2048/1024, the rest 1024/512, JPEG at 80), paintings at 1600 px, documents at 1800. Idempotent.
- `tools/make_documents.py` — typesets a world's records (degrees, a charter, a poster) into images and
  engraves the plates into the label atlas, from the same records the exhibits read.
- `tools/export_prop.py` — a headless Blender recipe for static, uncompressed glTF furniture. Invoke
  with `blender -b prop.blend --python-exit-code 1 --python tools/export_prop.py -- /new/path/NAME`.

Inspect the printed boot and deferred sizes after adding assets.
