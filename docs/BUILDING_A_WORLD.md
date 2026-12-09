# Building a world

From a fresh checkout to a room someone can walk into. Keep [`template/src/world.cpp`](../template/src/world.cpp)
open as a reference; the snippets below isolate one idea at a time.

## 0. Start

Install Emscripten (6.0.13 in CI), Clang (LLVM 23 in CI), and Python 3.11+. From the Dessendre checkout,
`python3 -m pip install -r tools/requirements.txt` installs the YAML parser (use a virtual environment where needed).

```bash
tools/new_world.sh ~/Projects/my-world                # copies the template, renames it, builds it
cd ~/Projects/my-world && python3 -m http.server 8099 --directory .build/web
```

You have the Parlour under a new name: a furnished room with a hearth, readings about the engine,
and a window onto a 3D night landscape. The Atelier print and Dessendre mark show how to make an
object inspectable without adding custom JavaScript.

## 1. The numbers

A world begins as constants in metres. Write the room's extent, its height, where the door and the window
are, where the fire is, where the moon is:

```cpp
constexpr float room_west_edge = -3.f; // Metres along the X axis.
constexpr float room_east_edge = 3.f;
const V3 fireplace_position{-3.08f, 0.24f, 0.f};
const V3 moon_direction = norm(V3{-.64f, .155f, -.73f});
```

Draw it first if the room is not trivial: `tools/lint.sh . --plan` writes one top-down drawing per zone into
`.build/lint/` with the colliders, the props, the seats and what **E** can reach.

## 2. Materials

Materials are registered once, in a fixed order; the enum is that order. Two shorthands cover everything:

```cpp
matDefFiles("walnut", "tex/walnut_diff.jpg", "tex/walnut_nor_gl.jpg", "tex/walnut_arm.jpg", V3{0.46f,0.34f,0.24f}, -1.f, 0.f, 0.55f, PR_WORLD, MM_SURF);
matDefSynth("floor", SynthSet{texPlanks, plankHeight, nullptr, nullptr, 512, 512, true}, V3{1.16f, 1.10f, 1.06f}, 0.52f, 0.f, 0.5f, PR_XZ, MM_SURF);
```

- A **file material** names an albedo, a normal map (OpenGL convention, green up) and a packed
  occlusion/roughness/metal map under the asset root; a negative roughness or metal reads the arm map.
- A **procedural material** is a `TexFn` — `void(float u, float v, float* rgba)` — and optionally a height
  function (becomes a normal map) and roughness and metal functions. The engine's `tex.h` has marble, brass,
  iron, paper, wax, wool, canvas, leather and the sprites; a world adds its own in a few lines:
  `texPlanks` in the template is six boards to the tile, each with its tone and grain, in ten lines.
- `tint` multiplies the albedo; `scale` is tiles per metre (`PR_WORLD`, `PR_XZ`) or a uv multiplier
  (`PR_UV`). `MM_SURF` is lit; `MM_UNLIT` is albedo × emission (sprites, backdrops); `MM_GLASS` is
  transparent; `MM_CARD` is alpha-tested and lit; `MM_EMISSIVE` is lit plus albedo × emission; `MM_SKY` is
  the procedural night by direction. `alphaCoverage` makes the albedo's alpha a cut-out; `additive` makes an
  unlit material add light (flames, glows); `sheen` gives velvet its rim; `inlay` sets a metal into the
  surface by a mask function of position and normal.

A material's id is stable only within a build: register in one function, call it from `init`, and never
register twice (`if (matCount()) return;`).

## 3. The house

`buildStatic(MeshBuilder& mb)` builds everything that never moves into one mesh. `MeshBuilder` has the
primitives (`box`, `cyl`, `quad`, `rect`, `lathe`, `sweep`, `frustum`, `sphere`); `add(src, matrix)` places a
built piece. The template's `wallX` shows the one idea a room needs: a wall is a box split around its
holes. Build with relief — a mantel that stands proud of the plaster, a skirting, a sill — and let faces
meet at edges, never at the same plane: two faces on one plane shimmer. The lint finds them, and finds
anywhere the visitor can stand with no floor under them (a hole in the ground: the sky shows through).

Push the colliders as you build (`w.cols.push_back({x0, z0, x1, z1})`), and the interactables:

```cpp
w.inters.push_back({x0, y0, z0, x1, y1, z1, AC_JOURNAL, 0, "<b>E</b> &nbsp;·&nbsp; Read — the Journal"});
```

A seat is where the eye comes to rest and where it looks:

```cpp
w.seats.push_back({V3{CHAIR.x, 1.15f, CHAIR.z}, chairYaw});    // yaw in degrees, toward the hearth
```

### glTF furniture

List the model folders, then place instances. The model's bounding box lands with its bottom centre on
`pos`, scaled to `h` metres tall. For a model authored facing +z, a yaw of −90° makes it face −x.

```cpp
w.models = {{"ArmChair_01"}, {"round_wooden_table_01", false}};
w.props.push_back({0, V3{-1.2f, 0.f, 0.f}, -90.f, 1.05f});    // a +z-front chair facing −x, with a collider
```

`roll = 90` lays a model on its side (a row of books becomes a stack); `node` uses one node’s bounds
for placement and collision, but does not hide the other meshes. `dye` tints the upholstery.
The Atelier keeps a `Room` helper with `inst`, `col`, `inter` and `seat` so a
placement and its collider sit on one line; copy it (`src/builders.h`) if you like the discipline.

For an outside model, export **glTF 2.0 Separate** (not GLB), apply object transforms, and keep its
external buffer and texture paths alongside the `.gltf`. For the first example above, place the model
at `assets/models/ArmChair_01/ArmChair_01_1k.gltf`. Use triangle meshes with normals and UVs, ordinary
JPEG/PNG textures, and no Draco, meshopt, or KTX2 compression. The furniture path places static meshes;
keep animated props under your world’s dynamic hook. Inspect facing and bounds with `tools/lint.sh . --plan`,
then look at the imported materials in the browser. For downloaded assets, record author, source URL,
license, and changes alongside the packed files, and commit or stage those files before building.

## 4. The light

```cpp
const std::optional<int> fireplace_light_index = dessendre::add_light(world, Light{
    .pos = fireplace_position,
    .col = V3{1.f, 0.62f, 0.30f},
    .radius = 4.f,
    .intensity = 2.4f,
    .flicker = true,
    .dynamic = true,
    .shadow = 0,
    .sideways = true,
    .name = "fire",
});
```

A fire is a point light of a warm colour with `flicker`, casting one of the four shadow maps; a wall fire
looks along the wall (`sideways`). The moon is `directional` with `dir` toward it and a slot of its own. A
candle is a small light the world switches through `Host::setLightBase`. The lamps provide local pools
of light and the bake carries the indirect light. Tune the lights together with `grade.exposure`.

`add_light` returns an empty result when the renderer has no more light slots. Keep the index only
when you need to switch or dim the light, and check it before use.

Zones are the bake's volumes and the page's rooms: `{mn, mx, label, key, probeSpacing}` with index 0 the
outdoors. A zone's `key` names its ambient bed, its suggested questions and its enter line.

## 5. What moves

```cpp
static void buildDynamic(MeshBuilder& dst, float t, float camYaw, const DynState& st, DynRanges& ranges){
    dst.clear();
    ranges.cast = 0;                                              // opaque, casting shadows: a figure, a pendulum
    /* … */
    ranges.cards = (int)dst.v.size();                              // alpha-tested: foliage, blossoms
    /* … */
    ranges.blend = (int)dst.v.size();                              // alpha-blended: flames, glows, embers; smoke last
}
```

Called every frame with the time, the camera's yaw (for billboards: `dst.sprite(p, w, h, camYaw, M_FLAME)`)
and the player, eye, look and zone. Keep it small; the runtime clears and re-uploads the mesh each frame.

## 6. The content

Drop markdown with front matter under `content/journals/` — it becomes the shelf and the Journal, images
and all:

```markdown
+++
title = "The First Page"
date = "2026-01-01"
description = "What a world is for."
+++
```

In `init`, give `loadMarkdown(content_root, sources, world.entries)` a `std::array` of
`MdSource{subdir, kind, recursive}` values. The loader takes a `std::span`, so no separate count is needed.
`world.shelves` lists the kinds in display order.

The guide reads one Markdown file (`personaParse`). Full-screen `Exhibit` values come from wherever the
world's facts live. The Atelier, for example, reads `content/honours/*.md` through `loadRecords`.

## 7. The verbs

Everything the runtime does is in `ActType`. What is yours goes through `AC_CUSTOM` and `World::onAction`.
The template gives the candle a named action ID, updates its light through `host.setLightBase`, and calls
`dessendre::set_action_label(world, host, candle_action_id, label)` to update its prompt without searching
the interaction list yourself.

The candle also shows how optional browser state fits: `on_action` saves it, and the first `tick` reads it
back. Missing or blocked storage leaves a working, unlit candle. See [Browser APIs](BROWSER.md) for HTTP,
server-sent events, and WebSockets.

## 8. Bake, build, look

```bash
./build.sh --bake          # the light, then the page (the bake runs again only when you ask)
tools/lint.sh . --plan     # the audit: shimmering faces, holes in the floor, props in walls or in each other, seats that look the wrong way
python3 -m http.server 8099 --directory .build/web
```

Then the console's handle, to be everywhere at once:

```js
__dessendre.teleport(0, 0, -90, 0)      // stand at the origin, look west
__dessendre.view(8)                     // albedo · 11 the probes · 13 the baked occlusion · 0 back to the light
__dessendre.grade(0, 1, 1, 1, 1)        // brush off: see the geometry as it is
__dessendre.lite(true)
```

Re-bake whenever the geometry, the furniture or the rig change. Publish the entire `.build/web/` tree
as one static release.

## 9. Building for phones

A phone jetsams a page's renderer process at a fixed per-process footprint cap — the tab reloads,
dies again, and the visitor sees a crash loop. The cap sits well below the device's free memory, so
a world that runs on a desktop can still die on a phone. Dessendre holds the boot inside the budget;
keep these rules and check your work:

- **The boot pack is what a phone holds at once.** `loading.bootModels` streams furniture the world
  needs later in the deferred pack, and `loading.deferred` globs route any other asset there too.
  Everything else boots.
- **Anything read at startup boots with the world.** A manifest parsed in `init` or at material
  registration belongs in the boot pack — the deferred globs match by name, and a manifest caught by
  `assets/art/*` is a blank exhibit panel hours later. Defer by extension (`assets/art/*.jpg`) when a
  directory mixes images with manifests.
- **Geometry gated on its material appears when the pack lands.** A framed document or portrait built
  only while `matHasTex` is true does not exist until its texture arrives; the runtime retries the
  deferred textures and rebuilds the static mesh then. Anything the landing card renders — the camp's
  ground, bark, and sky — must boot, or the visitor stares at untextured scenery.
- **The overlays read the pack afterwards.** Pack files outside `assets/models/` and `assets/tex/`
  stay in the page's filesystem for exhibits and journals; the engine unlinks only what it uploads.
- **Phones decode into a 1024px cap** (`DESSENDRE_TEXTURE_CAP` overrides), and the renderer frees each
  decoded map as soon as the GPU holds it — decoded textures stop counting against the budget right
  after boot.

Check the boot before you publish:

```bash
tools/lint.sh .                  # the mobile profile runs after the spatial audit
tools/lint_mobile.py . --live    # also boots the built world in a phone-sized browser
```

The static lint mirrors the pack routing, reads each boot image's dimensions, applies the mobile cap,
and fails when the projection — wasm memory, the loader's working copies of the pack, the decoded
textures — crosses the budget. It also fails when a `deferred` glob matched nothing, and warns when
the boot pack is big enough that a phone download may not finish. SwiftShader renders on the CPU, so
the live boot exercises the startup path; only a real phone proves the GPU and jetsam budgets — test
there before you ship.

## 10. The page

Change `src/shell.html`'s menu copy and brand; the fonts and the look are the engine's CSS unless you
override it in the template's `<style>`. [`world.yaml`](WORLD_CONTRACT.md#worldyaml) carries the guide's
names, voice and audio settings. [Publishing](PUBLISHING.md) covers static hosts and text entrances.

## See a larger world

[The Atelier](https://github.com/JustinWoodring/atelier) is Justin Woodring’s personal site and portfolio,
not part of the engine or a prerequisite for your own world. It is a reference for using Dessendre in a
larger project: rooms with custom interactions, glTF furniture and colliders, exhibits tied to real
articles, and a text entrance alongside the 3D world. Follow [its engineering guide](https://github.com/JustinWoodring/atelier/blob/main/docs/ENGINEERING.md)
to see which pieces the site owns and how it assembles them.
