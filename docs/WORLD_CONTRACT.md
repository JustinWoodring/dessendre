# The world contract

A world is a directory. It hands the runtime one `World` (src/world.h) through one function, and the runtime
does the rest. This page lists every field, every hook, every convention a world must keep, and the files
around it.

```
my-world/
  build.sh            exec's the engine's tools/build.sh with this directory
  world.yaml          page configuration: id, guide names, voice, ambience and recorded footsteps
  src/
    world.cpp         (any names) — includes <dessendre/dessendre.h>, defines World& dessendreWorld()
    shell.html        the page: hud, menu, boot veil; three placeholders, see below
  content/
    journals/*.md     the library: every page with front matter (recursive)
    curator.md        the guide: the brief and the lines (or any name: the world's init reads it)
  assets/             photographs, models, documents — whatever the world's materials name
    bake/probes.bin   the light bake (written by tools/bake.sh; commit it, or bake on deploy)
  tools/prepare.sh    optional: runs before every build (syncing content, typesetting documents)
  tools/              the world's own: asset pipelines, document typesetting
```

## `World& dessendreWorld()`

Defined once, in the world's sources. Called by the runtime's `main()`, by the bake and by the lint, so it
must do nothing that needs a browser: fill the fields and the hooks, nothing more. The runtime appends prop
colliders to `cols` after `buildStatic` — hand back a mutable reference (a function-local `static`).

### Identity and arrival

| field | meaning |
|---|---|
| `id` | the storage namespace (`<id>.visited`, `<id>.lite`, the read ledger) and the bake's content variable |
| `title` | the world's name, for logs |
| `spawn`, `spawnYaw` | where the visitor's feet arrive, and the first look (yaw in radians; 0 faces −z, +π/2 faces +x) |
| `envHdr` | an equirectangular `.hdr` under the asset root, for reflections and the bake's sky (`""` = a black sky) |
| `grade` | the look (`Grade`, scene.h): exposure, probe and sky gain, bloom, shafts, occlusion, brush, grain, the two fogs, `moonDir` for the moon in the sky |

### The scene, read every frame

| field | meaning |
|---|---|
| `cols` | `Collider{x0, z0, x1, z1}`: boxes on the floor the visitor cannot enter. Walls, furniture, the hearth |
| `actors` | moving `ActorBounds{feet, radius}` discs, solid to the walking visitor. The world updates these as its actors move. They are not a pathfinder or a baked obstacle. |
| `propBounds` | placed 3D boxes for collidable glTF props, populated by the runtime for worlds using `prepareActors`. The world can use these for sight tests and path clearance. |
| `inters` | `Interact{x0..z1, type, arg, label}`: what **E** reaches. The box is world-space; the label is HTML (a leading `<b>E</b> &nbsp;·&nbsp;` is the house style) |
| `seats` | `Seat{eye, yawDeg, id, pitch}`: where **E → sit** takes the eye. `yawDeg` is where the visitor looks (0 faces −z, 90 faces +x, 180 faces +z) |
| `props` | `Prop{model, pos, yaw, h, roll, node, dye, collide}`: one glTF placement. Its bounds land bottom-centred on `pos`, scaled to `h` and turned `yaw` degrees. The model’s +z axis turns to `(sin yaw, cos yaw)` on the floor; if +z is the chair’s front, a seat faces the same way at `yawDeg = 180 - yaw`. Set `node` to use that node’s bounds instead of the model’s. `collide` adds the placed bounds as a collider unless the prop is over 4 m across. |
| `models` | `WorldModel{dir, castShadow}`: the glTF folders under `assets/models/`, by index. A light's own fixture should not cast (`castShadow = false`) |
| `lights`, `nlights` | Filled through `dessendre::add_light(world, light)`, which returns the slot or `std::nullopt` when full. `Light` (`scene.h`) has position, colour, radius, intensity, flicker, shadow slot (−1 = none; 0–3), `directional` + `dir` for the moon, `sideways` for a wall fire, and a name. |
| `zones`, `nZones` | `Zone{mn, mx, label, key, probeSpacing}`: index 0 is the outdoors. A zone is the unit the light is baked in (light never leaks through a wall from one zone into the next); its `key` names its ambient bed, its suggested questions and its enter line |

### The content

| field | meaning |
|---|---|
| `entries` | `std::vector<MdEntry>`: the library. Each is a markdown file: `file` (the id), `title`, `kind`, `date`, `description`, `dir` (where its images are), `body`. **AC_JOURNAL** opens one by index |
| `shelves` | `{kind, label}` in display order: how **AC_INDEX** groups the entries |
| `readEntries` | the ledger, kept across visits (the runtime loads and saves it) |
| `exhibits` | `Exhibit`: an object examined full-screen — title, subtitle, image (a path under `/assets/`), caption, markdown body, links, `speak` (what the guide reads aloud when it opens), `lineKey` (a line from the persona, said but not read) |
| `persona` | the guide: see the next section |

### The hooks

| hook | called | must |
|---|---|---|
| `init(assetRoot)` | once, before anything is built | register materials, load content, fill `entries`, `exhibits`, `persona`. Return false to stop. The runtime loads the textures after it. The content root is in `DESSENDRE_CONTENT` (`/content` in the browser, `content` for the native tools) |
| `buildStatic(mb)` | once | build the house into one `MeshBuilder`: walls, floors, furniture made of boxes and lathes, backdrops. Colliders, interactables and seats are pushed here too. Props are listed before or during this |
| `buildDetails(groups, pass)` | once, after `buildStatic` | optional opaque scenery. Display uses `near` and `far` meshes, crossfaded around `switchDistance` over `fadeWidth`, and a separate `shadow` silhouette. For `DetailPass::Bake`, emit only the silhouettes that contribute to baked light. An empty `far` mesh fades into the underlying scenery. |
| `buildDynamic(mb, t, camYaw, st, ranges)` | every frame | what moves: flames, figures, flags, snow. Clear `mb` first (the runtime does), fill `ranges` as the mesh is laid out: `[0, cast)` opaque and shadow-casting · `[cast, cards)` alpha-tested · `[cards, blend)` alpha-blended · `[blend, …)` smoke, drawn last. `st` holds the player, the eye, the look direction and the zone |
| `dynReserve()` | once, before `buildStatic` | optional: reserve the dynamic mesh's capacity |
| `prepareActors(mb)` | once, after `buildStatic`, before prop placement | optional: derive actor-specific data from the static mesh. Do not retain a reference to the temporary mesh. |
| `stepActors(dt, st)` | every frame, after visitor movement and before drawing | optional: advance character motion, update `actors`, and choose a pose. The world owns routing, ground following and sight tests. |
| `groundY(x, z)` | every frame | the floor's height under a point (the camp's slope, a step) |
| `zoneAt(p)` | every frame | which zone a point is in; 0 for the outdoors. Boxes are the bake's volumes — let doorways count as the room they lead to |
| `footstep(x, z, zone)` | at each stride | one of `marble`, `wood`, `carpet`, `grass`, `stone` |
| `onAction(arg, host)` | **E** on an `AC_CUSTOM` box | the world's own verbs, numbered as the world likes |
| `onSeatKey(seatId, digit, host)` | 1–8 while seated at a named seat (`Seat::id >= 0`) | an instrument's notes, a desk's drawers |
| `tick(dt, host)` | every frame, after the move | optional: anything the world keeps between frames (a candle that begins unlit, a figure that keeps to his desk) |
| `camera(dt)` | every frame, instead of walking | optional: own the view outright, as a presentation does. Return the `Camera {pos, at, fov}` for this frame (`fov` in radians, vertical). While set, the visitor neither walks nor steers the view, and `pos` is the eye that is drawn and shadowed. Unset it to give the view back. |

### `Host`: what the hooks may call

`say(text, speak)` — the guide's subtitle, spoken when `speak` · `toast(text)` · `bell()`, `pageTurn()`,
`pianoNote(midi)`, `musicToggle()` · `sit(seatId)`, `stand()` · `openJournal(i)`, `openIndex()`,
`openExhibit(i)`, `openCurator()`, `endCard()` · `line(key, fallback)` — a line from the persona ·
`refreshPrompt()` after changing an `Interact`'s label · `setLightBase(index, intensity)` for a light the
world switches or dims · `lite()`, `setLite(on)`.
`openPanel(id)` opens a world-owned HTML `<dialog>` and suspends game input until it closes. World scripts and styles in `ui/` are inlined after the engine's UI.

Use `dessendre::set_action_label(world, host, action_id, label)` to update the prompt for all boxes using a
custom action. Use literal or correctly escaped HTML for labels.

Worlds can include `<dessendre/browser.h>` to opt into [HTTP, local storage, SSE, or WebSockets](BROWSER.md).
Receive messages in `tick`, where the world owns its state and can update lights, props, or other live data.
Do not depend on a browser call from `init` or `buildStatic`: those hooks also run in native tools.

### The actions

`AC_JOURNAL` (arg = an entry) · `AC_INDEX` · `AC_EXAMINE` (arg = an exhibit) · `AC_CURATOR` · `AC_SIT` (the
nearest unnamed seat within 2.6 m) · `AC_SLEEP` (the end card; **Esc** returns the visitor to the spawn) ·
`AC_PHONOGRAPH` · `AC_CUSTOM` (arg = the world's). All are the runtime's; a world only writes the boxes.

## The persona file

One markdown page, read with `personaParse(md, world.persona)`. The title is the guide's name. The optional
`## Character` section sets the guide's voice and role for the local model; it is not indexed as a house
record. Other prose outside the engine's named sections forms the searchable brief.

```markdown
# The Curator
## Character
Warm, dry and brief. You mind the house while the keeper is away.
## The house
Four rooms and a camp. …                           ← the brief: prose, any headings not listed below
## Spoken lines
welcome = "Welcome to the Atelier. …"              ← said each time a visit starts; takes precedence over greeting
greeting = "You found the door. …"                 ← optional first-visit-only alternative
sleep = "Sleep now. …"                             ← other lines are used by key, e.g. read, ask, and end_card
## Enter lines
salon = "Three frames. …"                          ← by zone key: said once, on first entry
## Suggestions
camp = "What is this place?", "Who is…", "Read me…" ← by zone key: the three chips offered with the conversation
## From the brief
- all of: justin, who → "call him the keeper" — the keeper     ← answered from the brief before any search:
- any of: place, where am i → "four rooms and a camp" — the house   every word / one word, in a paragraph holding
                                                                   the needle, quoted in its first two sentences;
                                                                   the same paragraph leads the model's records
## The card tray
- [GitHub](https://github.com/…)                   ← the links on the end card
```

`persona.endName` (the end card's name), `clerkName`, `visitorName` and `askPlaceholder` are the world's to
set in code after the parse. Lines `read`, `opened`, `ask`, `unknown`, `read_all`, `cv_link`, `doi_link` are
what the runtime says at those moments; a world without them hears the fallbacks.

## The page

`src/shell.html` is the world's own: the fonts, the hud (the brand, the room's name, the crosshair, the
prompt, the toast), the menu over the live scene and the boot veil. `tools/make_shell.py` fills three
placeholders in place and leaves the fourth to em++:

| placeholder | filled with |
|---|---|
| `{{{ CONFIG }}}` | a script setting `window.DessendreWorld` from `world.yaml` before the UI loads |
| `{{{ CSS }}}` | `ui/*.css` |
| `{{{ JS }}}` | `ui/*.js`, `00_core.js` first, `90_page.js` last |
| `{{{ SCRIPT }}}` | em++'s own: the wasm and its glue. Put it after the JS |

Elements the UI looks for by id: `canvas`, `zone`, `crosshair`, `prompt`, `toast`, `menu`, `enterBtn`,
`tglVoice`, `tglMusic`, `tglLite`, `boot`, `bootSub`. The HUD and the menu are laid out in the engine's
`panels.css`; the look is the template's to change.

### `world.yaml`

```yaml
id: atelier
guide:
  name: The Curator
  clerk: The Clerk
  visitor: Visitor
  ask: Ask the Curator…
  endName: Justin Woodring
  returnLabel: Return to the fire
voice:
  tts: Perform TTS in American English using a female voice.
audio:
  default: camp
  beds:
    camp: { wind: 1, fire: 1, clock: 0, insects: 0.8, room: 0.1, bright: 1 }
```

- `id` must equal `World::id`; quote an all-numeric ID. Values must be JSON-compatible (quote dates and other
  scalars intended as literal strings). This file ships to the browser: never put a secret here.
- `voice.tts` selects the local LFM3-Omni narration voice. See [Liquid AI’s supported languages and voices](https://docs.liquid.ai/lfm/models/lfm3-omni-2b).
  `voice.model` defaults to the official GGUF. The model answers questions even if narration is muted.
- `audio.beds`: by zone key, the level of each layer (wind, fire, clock, insects, room) and how bright the
  hearth's pops are; `default` is the bed for a zone without one.
- `audio.steps`: optional recordings, by surface key. Use `clips`, `lowpass` (Hz), `gain`, and optionally
  `bank` to reuse another surface’s samples. Geometry, collision, lights and actions remain in C++.
- `loading` controls packaging: `entry` (wait for Enter before the loader requests the engine),
  `bootModels` (model directories that must be in the boot pack; the rest stream in `deferred.data`),
  `direct` (globs served as individual URLs), and `deferred` (globs packed into `deferred.data` rather
  than booting; their materials draw once the deferred pack lands). See [Tools](TOOLS.md#toolsbuildsh-world-dir---bake).

## Conventions the runtime keeps

- **Coordinates.** Metres, y up, the visitor's eye 1.62 m above `groundY`. Yaw 0 faces −z (north); +π/2
  faces +x. A seat's `yawDeg` is a look direction in the same sense.
- **Controls.** Click to take the view · `W A S D`/arrows walk (`Shift` run) · `E`/`Space`/click use what is
  faced, or rise from a seat · `C` the guide · `T` voice · `M` lo-fi music · `L` lite mode · `1–9` open an entry ·
  `Esc` close, or rise. A world adds keys only through `onSeatKey`.
  On entry the browser HUD briefly describes mouse and keyboard movement, or the touch controls.
- **Interactables.** The box the ray reaches first within 2.8 m wins; among boxes at the same distance, the
  one whose centre lies nearest the ray. A box the eye is inside still counts.
- **Colliders.** The visitor is a 0.3 m disc; a move is refused if the disc would enter a box. Props add
  their bounds (from the node's when one is instanced) unless `collide` is false.
- **Light.** Static lights are baked and also drawn analytically (so their pools stay crisp); `flicker` adds
  the fires' breathing; `dynamic` is set by the world to mark the ones the bake should treat as live.
  Shadow slots 0–3 are the four maps; a directional light's map follows the eye.
- **Reflections.** Set `MatDef::reflection` (0–1) on an opaque static material to catch nearby objects
  that are visible on screen. The effect fades at screen edges and leaves the baked and environment
  reflections in place; `Grade::reflections` can disable it for a world.
- **Lite mode** turns shadows, the brush, shafts, occlusion and screen-space reflections off and draws
  at 60 %; the state is kept in the page's storage and survives a reload.

## The console's handle

`window.__dessendre` (ui/90_page.js), for development:

```js
__dessendre.teleport(x, z, yawDeg, pitch)   __dessendre.look(pitch, yaw)        __dessendre.info()       // fps, zone, eye
__dessendre.openJournal(i)  .openFile(id)  .archive()  .examine(i)  .curator()  .close()  .start()
__dessendre.view(n)         // 0 lit · 1 raw · 2 depth · 3 occlusion · 4 shafts · 5 bloom · 6–13 the surface shader's views
__dessendre.view(19)        // screen-space reflections alone
__dessendre.grade(kuwahara, ao, shafts, bloom, grain)
__dessendre.lite()          // toggles; lite(true | false) sets; returns the state
__dessendre.gramophone()  .speech()  .audio()  .conjure()  .state  .world
```

Exported C functions, for the page: `start_game`, `chat_submit`, `open_journal_index`, `open_journal_file`,
`open_archive`, `curator_open`, `examine_exhibit`, `mark_read`, `close_overlay`, `debug_*`.
