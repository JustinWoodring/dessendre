# Contributing to Dessendre

Thanks for helping make Dessendre better. This repository is for the engine, its tools, and the Parlour starter world. For changes to Justin Woodring’s portfolio, its writing, or the rooms and exhibits in the Atelier, use [the Atelier repository](https://github.com/JustinWoodring/atelier) instead.

## Report a problem or propose an idea

Open an [issue](https://github.com/JustinWoodring/dessendre/issues). For a bug, include the engine commit, your operating system and browser (or compiler for a native tool), the steps to reproduce it, and what you expected to happen. A reproduction in the Parlour or a small world is more useful than a full portfolio checkout. For rendering or input problems, add the relevant settings (such as Lite mode or touch controls) and a screenshot or console error if it helps.

For a new engine feature or a change to the world API, start with an issue so we can work out what belongs in the engine and what can stay in a world. Send sensitive security reports privately via the [maintainer’s security contact](https://justinwoodring.com/.well-known/security.txt), not a public issue.

## Work on a change

Follow the [README quickstart](README.md#build-your-first-room) to install the toolchain and scaffold a test world. Keep the world outside the engine checkout. The main entry points are:

- [`src/`](src/) and [`include/dessendre/`](include/dessendre/) for the renderer, runtime, native bake code, and world API.
- [`ui/`](ui/) for the browser UI, input, and audio.
- [`tools/`](tools/) and [`template/`](template/) for building, auditing, and scaffolding worlds.

From the engine checkout, choose the check that exercises your change:

| Change | Check |
| --- | --- |
| Journal Markdown | `node --test tools/test_markdown.js` (CI uses Node.js 24). |
| Runtime, renderer, or browser UI | `./tools/build.sh ../my-world`, then reload the served world and try the changed behavior. For input or overlays, check keyboard focus and the relevant touch or desktop controls. |
| Geometry, placement, or bake tools | `./tools/lint.sh ../my-world --plan` for spatial findings, and `./tools/build.sh ../my-world --bake` when checking baked lighting. |
| Scaffolding or packaging | Run `./tools/new_world.sh ../fresh-world` into a new directory, then `./tools/export.sh ../fresh-world ../site-preview`. Serve the preview and open it over HTTP. |

[CI](https://github.com/JustinWoodring/dessendre/actions/workflows/ci.yml) tests the Markdown renderer and builds, audits, and exports a fresh Parlour on Ubuntu. WebGPU and the voice download are not required to check the engine’s standard path.

## Open a pull request

Keep it focused. Explain the behavior change and list what you checked; include before/after screenshots for changes that are easier to see than describe. If a change affects world authors, update the [world contract](docs/WORLD_CONTRACT.md), the relevant [guide](docs/BUILDING_A_WORLD.md), or the [template](template/) as needed. Leave generated `.build/` files out of the pull request. For third-party code or assets, document the source and verify the redistribution terms before adding them. Original engine contributions are under the [MIT License](LICENSE).
