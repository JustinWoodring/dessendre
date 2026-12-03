# Dessendre

[![Dessendre CI](https://github.com/JustinWoodring/dessendre/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/JustinWoodring/dessendre/actions/workflows/ci.yml) · [MIT License](LICENSE)

**A C++23 game engine for small, walkable worlds in the browser.** Describe a place in C++, bake its lighting, and ship it as static files. Dessendre supplies the WebGL2 renderer, first-person controls, interaction prompts, and interfaces for reading and talking to a guide. No application server or frontend framework required.

Dessendre is pronounced *dess on druh*.

![The Parlour, with a framed Monet, oak furniture, and a window looking out to moonlit pines](docs/screenshots/parlour.webp)

## Build your first room

Install **Emscripten** (`em++`, CI uses 6.0.13), **Clang** with C++23 support, and **Python 3.11+**. Use a virtual environment for the Python dependencies if your system requires it. From the Dessendre checkout:

```bash
python3 -m pip install -r tools/requirements.txt
./tools/new_world.sh ../my-world
cd ../my-world
python3 -m http.server 8099 --directory .build/web
```

Open [localhost:8099](http://localhost:8099) in a browser with WebGL2. The scaffold copies **The Parlour**, a one-room example with procedural furniture, a framed painting, and a window onto a 3D night landscape. Edit `src/world.cpp` to make the room your own, then run `./build.sh --bake` after changing the geometry or lights. The target directory for `new_world.sh` must not already exist.

Just want to look around? Download `parlour-site` from a successful [CI run](https://github.com/JustinWoodring/dessendre/actions/workflows/ci.yml), unpack it, and serve that directory with the same HTTP server.

## What the engine handles

- **Rendering and light:** baked irradiance and occlusion, moving local lights and shadows, selective screen-space reflections, and painterly post-processing.
- **Scene building:** mesh primitives, procedural and image-based materials, glTF props, cloth, and a spatial audit for issues like intersecting props or gaps in reachable floors.
- **Visiting:** first-person keyboard and touch controls, collision, configurable room arrivals, accessible overlays, reduced motion, and a lighter rendering mode.
- **Reading and sound:** journals from Markdown, a guide that can answer from your own content, room audio, and optional browser-local voice. Subtitles and retrieval work without WebGPU or the voice model.

**Your world** supplies geometry, materials, lights, content, and custom interactions through `dessendreWorld()`. Start at [the Parlour source](template/src/world.cpp) and [the world contract](docs/WORLD_CONTRACT.md). **Dessendre** runs the world and builds the static release under `.build/web/`.

## See a larger world: The Atelier

[The Atelier](https://github.com/JustinWoodring/atelier) is Justin Woodring’s personal site and portfolio, with a text entrance and a 3D house built with Dessendre. It is also a worked example of a larger world: room-by-room authoring, exhibits tied to real articles, staged asset loading, and a static publishing pipeline. For a minimal starting point, use the Parlour template; for examples of those larger patterns, follow [the Atelier engineering guide](https://github.com/JustinWoodring/atelier/blob/main/docs/ENGINEERING.md).

![The Atelier foyer, a larger world rendered in Dessendre](docs/screenshots/atelier-foyer.webp)

## Docs and contributing

- [Build a world](docs/BUILDING_A_WORLD.md) — a guided tour through the Parlour’s source.
- [World contract](docs/WORLD_CONTRACT.md) — the C++ hooks, content, and page configuration.
- [Engine architecture](docs/ARCHITECTURE.md) — rendering, lighting, and runtime internals.
- [Tools](docs/TOOLS.md) and [publishing](docs/PUBLISHING.md) — the build, bake, audit, and static hosting.
- [Contributing](CONTRIBUTING.md) — report a bug, choose a local check, or send a pull request.

## License

The engine and starter world are [MIT-licensed](LICENSE). The [optional voice module and model](docs/VOICE.md) are downloaded from upstream at runtime and are not covered by that license.
