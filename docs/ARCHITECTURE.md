# Architecture

Dessendre is two libraries and a page. The **engine without GL** (`dessendre.h`) builds and bakes a world on the
CPU, natively; the **renderer and the runtime** draw it and drive it in the browser; the **page** (`ui/`)
holds everything the visitor reads. A world sits at the junction: it is compiled into both the native tools
and the page from the same sources, so the light that is baked is the light that is walked through.

```mermaid
flowchart LR
  subgraph native[the native tools]
    W[world.cpp\ndessendreWorld()] --> B[tools/bake.sh\nbake.cpp + bake.cpp]
    W --> L[tools/lint.sh\nlint.cpp]
    B --> P[(assets/bake/probes.bin)]
  end
  subgraph page[the page · em++]
    W --> R[runtime.cpp\nmain · the loop]
    R --> G[render.cpp\nWebGL2]
    R <--> J[bridge.h\nEM_JS]
    J <--> U[ui/*.js\nspeech · journal · guide · sounds]
  end
  P --> G
```

## Layers

| layer | files | knows |
|---|---|---|
| math and mesh | `eng.h` | `V3`, `M4` (column-major, GL layout), `MeshBuilder`: `box`, `boxFaces`, `rect`, `quad`, `quadN`, `tri`, `cyl`, `disc`, `sphere`, `ellipsoid`, `lathe`, `torus`, `octa`, `frustum`, `sweep`, `billboard`, `sprite`, `add`. One vertex format: position 3, normal 3, uv 2, material 1. No GL |
| textures | `tex.h` | value noise, fbm, smoothsteps; procedural surfaces (marble, brass, iron, paper, wax, wool, canvas, leather, flame, glow, smoke, leaf); `makeTex`, `makeNormal`, `makeARM` |
| materials | `material.h/.cpp` | a registry of `MatDef`: files or a `SynthSet`, tint, roughness, metal, scale, projection, mode, emission, alpha coverage, sheen, inlay. The renderer batches by it; the baker samples it on the CPU (`matAlbedo`, `matRoughMetal`) |
| glTF | `gltf.h`, `gltf_gl.h` | a loader (nodes, meshes, materials, base colour textures), `gltfPlace` (bottom centre on a point, scaled to a height, yawed, optionally rolled or one node), `gltfBounds`; the GL upload |
| scene | `scene.h` | `Light`, `Zone`, `Grade`, `DynRanges`, the `ProbeAtlas` and its file format |
| content | `content.h/.cpp` | markdown with front matter (`parseFrontMatter`, `loadMarkdown`, `loadRecords`), text helpers |
| the persona | `persona.cpp` | `personaParse`: one markdown file into a `Persona` |
| the bake | `bake.h/.cpp` | `SkyImage`, `bakeProbes`: a BVH over the static mesh and the furniture, cosine-weighted hemisphere sampling, two passes, one probe grid per zone |
| the contract | `world.h` | `World`, `Host`, `Prop`, `Seat`, `Interact`, `Exhibit`, `Persona` — see WORLD_CONTRACT.md |
| the renderer | `render.h/.cpp` | `Renderer`: programs, targets, batches; `draw()` is the frame |
| the runtime | `runtime.cpp`, `bridge.h` | `main()`: the context, the world's init, the furniture, the probes, the input, `frame()`, the overlays, the clerk; `bridge.h` is every call into the page |
| the page | `ui/` | `00_core.js` (config, state, the voice, the gramophone, the lite toggle, `JBridge`) · `05_markdown.js` · `10_journal.js` · `20_curator.js` · `30_examine.js` · `40_audio.js` · `90_page.js` (the console's handle) |

Nothing below `render.h` includes GL; nothing below `bridge.h` touches the DOM. A world includes only
`<dessendre/dessendre.h>` and so compiles natively, which is what makes the bake and the lint possible.

## The light

**Baked.** `tools/bake.sh` builds the world natively, traces it and writes `assets/bake/probes.bin`: for
every zone, a grid of probes (`Zone::probeSpacing` metres apart, 0.3 in a room), each holding the
cosine-weighted incoming light for the six axis directions (RGB, sqrt-encoded) and a local occlusion term.
Sources: every `Light` (static ones are also added analytically at each probe so their pools stay crisp),
the sky (`envHdr`, scaled so the night reads as a deep blue ambient), and `iterations` passes of bounces off
the materials' albedo. The furniture is an occluder through its glTF triangles.

**Live.** At runtime the surface shader reads the probe (a trilinear blend across the zone's grid, a
directional lookup among the six faces), adds the analytic lights — every light in `World::lights` within
reach, each with `flicker`, and with its shadow map when it has a slot — and the environment map for
reflections (roughness-indexed `textureLod`). Four shadow maps of 2048² in a `sampler2DArrayShadow`: a
point light's is a perspective view looking down (or along the wall, `Light::sideways`), the moon's an
ortho box that follows the eye. Static lights are therefore lit twice — baked as bounce, analytic as the key.

**Why both.** The bake gives the soft light of a room — the hearth's glow on the ceiling, the moon through a
window, the warm bounce off a rug — at no runtime cost, and leaks nowhere because zones are baked apart. The
analytic pass keeps what moves crisp: flames that breathe, a candle that is lit, a figure's shadow.

## The frame

`Renderer::draw()`, in order:

1. **Shadow maps** — the depth program over the static batches, the furniture and the dynamic mesh's
   casting range, one per slot given (`setShadows`).
2. **The scene** into an RGBA16F target — the surface program: static batches by material, furniture
   (opaque), the dynamic mesh's opaque and alpha-tested ranges, then the glass and the alpha-blended
   ranges with the depth test on and the depth write off, smoke last.
3. **Light shafts** — half resolution, a radial blur from the depth buffer toward up to four lights.
4. **Screen-space occlusion** — half resolution, blurred twice, over the baked occlusion.
5. **Bloom** — a bright pass at half resolution and two Gaussian rounds.
6. **The composite** — to the canvas: exposure, ACES once, the Kuwahara brush on the far field, the
   occlusion, the shafts, the bloom, the fog (one colour indoors, one out, by zone), the grain, the
   clair-obscur grade with cool shadows.

A lite frame skips 1, 3, 4 and the brush, and is drawn at 60 % of the canvas. The debug views (`__dessendre.view`)
expose each stage.

The surface program shades both faces of every triangle: there is no culling, and `gl_FrontFacing` turns the
normal over, so a quad is a wall and a flag is one quad.

## The runtime's loop

`frame()` each tick: move the visitor against the colliders (a 0.3 m disc, axis-separated) and sound the
footsteps through `World::footstep`; settle the feet on `World::groundY`; ease the eye toward where it
stands or sits; find the zone (`World::zoneAt`), announce it to the page, say its enter line once; pick the
interactable under the crosshair (`pickInteract`: the first box the ray reaches in 2.8 m, ties broken by the
box whose centre lies nearest the ray); call `World::tick`; breathe the flickering lights and hand them to
the renderer with their shadow matrices; build the dynamic mesh through `World::buildDynamic`; draw.

Overlays are a state (`OV_NONE`, journal, index, examine, curator, end card) that freezes movement and
shows the pointer; `close_overlay` is exported so the page can end one. The clerk's retrieval runs over the
entries, the exhibits and the brief's paragraphs (title words weigh six times body words). A paragraph that a
`From the brief` rule sends the question to comes first. A question about whatever is in view — one with no
words of its own, or one asking what is being looked at — is answered from that object's record instead, and
"What is this?" with nothing in view from the brief's opening paragraph. The familiar — the local
LFM3-Omni-2B model — answers when awake from the same records, each cut to the sentence that best matches the
question; for a request to read an entry, the journal file ids follow the records. `[read: <file id>]` at the
question; for a request to read an entry, the journal file ids follow the records. `[read: <file id>]` at the end
of its reply opens an entry. `chat_submit` hands a question to the page and returns at once; the reply comes back through
`chat_answer(id, text)`, and a reply to a question since superseded is dropped. (Suspending `chat_submit`
instead, under Asyncify, trapped the next frame; the callback needs no Asyncify at all.)

## The page

`tools/make_shell.py` inlines the engine's CSS and JS into a world's `src/shell.html`, after a script that
sets `window.DessendreWorld` from `world.yaml`. The modules publish `Dessendre` (state, utils,
`Speech`), `DessendreSpeech`, `DessendreAudio`, `DessendreMarkdown`, and `JBridge`, the bag of functions
`bridge.h` calls. Nothing in the page knows the renderer; nothing in the runtime knows the DOM.

Speech and answers share one browser-local LFM3-Omni-2B session. Audio streams at 24 kHz, and the reader
highlights sentences as they are reached. Set `voice.tts` to choose a supported voice. The clerk answers
until the model is ready or when a generation fails. No system voice is used, and neither narration text
nor questions leave the browser. All other sound is procedural WebAudio: a graph of filtered noise loops and oscillators per room
bed, scheduled a little ahead of time; one-shots for steps, paper, the bell, the piano. The gramophone
composes its lo-fi loop — a slow chord progression over vinyl noise — with the same API.

## Conventions

- **Units.** Metres; y up; yaw in radians in the engine (`0` faces −z) and in degrees at the world's edge
  (`Prop::yaw`, `Seat::yawDeg`).
- **Materials** are ints into the registry; a world keeps an enum in registration order and registers once
  (`if (matCount()) return;`), because the bake, the lint and the page may each call `init`.
- **The dynamic mesh** is rebuilt every frame into a `MeshBuilder` the runtime clears; its four ranges are
  drawn with different state, so a world lays them out in order: opaque casters, cards, blended, smoke.
- **Cloth** (`Cloth`, `eng.h`) is a Verlet grid hung from one edge, held by structural, shear and bend links
  and pressed by a wind through its normals. A world owns one, steps it once a frame in `buildDynamic` with
  the wind it chooses, and emits it with per-corner UVs — the Atelier's flag.
- **No exceptions, no RTTI** (`-fignore-exceptions` is emscripten's default): errors are return values and
  `printf`. A missing texture is reported by `matLoadAll` and the material is never drawn.
- **Versioned static release.** The shell and UI live in `index.html`; the loader, wasm and boot filesystem
  are separate files. The shell manifest versions those and optional house and UI assets by content hash.
