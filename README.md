# Dessendre

<img src="template/assets/art/dessendre-logo.svg" width="112" alt="Dessendre: a lit arched doorway above descending steps">

[![Dessendre CI](https://github.com/JustinWoodring/dessendre/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/JustinWoodring/dessendre/actions/workflows/ci.yml) · [![Release](https://img.shields.io/github/v/release/JustinWoodring/dessendre)](https://github.com/JustinWoodring/dessendre/releases) · [MIT License](LICENSE)

**A C++26 engine for walkable 3D worlds on the web.** Dessendre gives you the tools of a game engine: WebGL2 rendering, baked lighting, first-person controls, collision, and interactions. Use them to build a game, an exhibition, or a website people can explore as a place.

Describe the world in C++ and ship it as static files. Dessendre also provides interfaces for reading and talking to a guide. No application server or frontend framework required.

Dessendre is pronounced *dess on druh*.

[**dessendre.app**](https://dessendre.app) · Engine website and showcase · [**Visit the Parlour**](https://justinwoodring.github.io/dessendre/) (starter world and exhibition).

![The Parlour’s carved hearth, a framed view of the Atelier, and a window looking out on a moonlit coast](docs/screenshots/parlour.webp)

## Build your first room

Install **Emscripten** (CI uses 6.0.13), **Clang** (CI uses LLVM 23), and **Python 3.11+**. Use a virtual environment for the Python dependencies if your system requires it. From the Dessendre checkout:

```bash
python3 -m pip install -r tools/requirements.txt
./tools/new_world.sh ../my-world
cd ../my-world
python3 -m http.server 8099 --directory .build/web
```

Open [localhost:8099](http://localhost:8099) in a browser with WebGL2. The scaffold copies **The Parlour**: a room with a reading shelf, a rotary telephone that calls the Host, a working light switch, and a window onto a moonlit coast. Edit `src/world.cpp` to make the room your own, then run `./build.sh --bake` after changing geometry or lights. The target directory for `new_world.sh` must not already exist.

To serve the published build offline, download `parlour-site` from a successful [CI run](https://github.com/JustinWoodring/dessendre/actions/workflows/ci.yml), unpack it, and serve it with the same HTTP server.

## What the engine handles

- **Rendering and light:** baked irradiance and occlusion, moving local lights and shadows, selective screen-space reflections, and painterly post-processing.
- **Scene building:** mesh primitives, procedural and image-based materials, glTF props, cloth, and a spatial audit for issues like intersecting props or gaps in reachable floors.
- **Visiting:** first-person keyboard and touch controls, collision, configurable room arrivals, accessible overlays, reduced motion, and a lighter rendering mode.
- **Reading and sound:** journals from Markdown, a guide that can answer from your own content, room audio, and optional browser-local voice. Subtitles and retrieval work without WebGPU or the voice model.
- **Optional browser services:** make HTTP requests, subscribe to server-sent events, exchange WebSocket messages, or save local preferences from C++. The Parlour uses storage to remember its candle and doesn’t need a backend.

**Your world** supplies geometry, materials, lights, content, and custom interactions through `dessendreWorld()`. Start at [the Parlour source](template/src/world.cpp) and [the world contract](docs/WORLD_CONTRACT.md). **Dessendre** runs the world and builds the static release under `.build/web/`.

## Beyond games: The Atelier

[The Atelier](https://github.com/JustinWoodring/atelier) is Justin Woodring’s personal website and portfolio. It uses Dessendre to ask what a website can express when its information has a place: writing sits on shelves, research appears as exhibits, and a systems article becomes an experiment at a workbench. The same work is still available at ordinary web addresses.

Start with the Parlour if you want to build a room. Read [the Atelier engineering guide](https://github.com/JustinWoodring/atelier/blob/main/docs/ENGINEERING.md) to see how a larger project connects a world to real articles and publishes both together.

![The Atelier foyer, a larger world rendered in Dessendre](docs/screenshots/atelier-foyer.webp)

## Docs and contributing

- [Build a world](docs/BUILDING_A_WORLD.md) — a guided tour through the Parlour’s source.
- [World contract](docs/WORLD_CONTRACT.md) — the C++ hooks, content, and page configuration.
- [Engine architecture](docs/ARCHITECTURE.md) — rendering, lighting, and runtime internals.
- [Tools](docs/TOOLS.md) and [publishing](docs/PUBLISHING.md) — the build, bake, audit, and static hosting.
- [Browser APIs](docs/BROWSER.md) — connect a request or live stream to world state without a JavaScript framework.
- [Use Dessendre as a library](docs/PACKAGING.md) — consume the engine’s C++ code through CMake or a local vcpkg overlay.
- [Contributing](CONTRIBUTING.md) — report a bug, choose a local check, or send a pull request.
- [C++ conventions](AGENTS.md) — how to write readable, safe-by-default engine code.

## License

The engine and starter world are [MIT-licensed](LICENSE). The [optional voice module and model](docs/VOICE.md) are downloaded from upstream at runtime and are not covered by that license.
