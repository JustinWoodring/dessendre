# The Parlour — a Dessendre world

The Parlour is Dessendre's one-room starter: a limestone hearth, an upholstered chair, oak furniture,
and a lamp below a window looking out over a moonlit garden. The scene is built in `src/world.cpp`;
the framed Monet shows how to use an [image material](assets/README.md) alongside procedural surfaces.

```bash
./build.sh                                          # bakes on the first run, then builds .build/web
python3 -m http.server 8099 --directory .build/web    # → http://localhost:8099
../tools/lint.sh . --plan        # from the engine's template/ directory
```

Read `src/world.cpp` top to bottom: the room's numbers, the materials, the house as one mesh, the lights,
what moves, the content, the verbs, and the `World` the runtime is handed. `content/curator.md` is the guide;
`content/journals/*.md` is the shelf; `world.yaml` supplies the page's guide and audio settings.

Light the candle and reload: the room remembers it if local storage is available. The action still works
with storage blocked. See `on_action` and `tick` in `src/world.cpp` for the opt-in calls.

To start a world of your own, run `tools/new_world.sh ~/Projects/my-world` from the Dessendre checkout.
