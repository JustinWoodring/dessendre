# The Parlour — a Dessendre world

The Parlour is Dessendre’s one-room starter and a small exhibition about the engine. The lectern opens
an introduction; the shelf holds short readings based on the docs. Above the hearth hangs a view of
the Atelier, a larger world built with Dessendre. The engine’s mark hangs beside the door.
Both framed prints demonstrate [image materials](assets/README.md) and the `AC_EXAMINE` interaction.

```bash
./build.sh                                          # bakes on the first run, then builds .build/web
python3 -m http.server 8099 --directory .build/web    # → http://localhost:8099
../tools/lint.sh . --plan        # from the engine's template/ directory
```

Read `src/world.cpp` top to bottom: the room's numbers, the materials, the house as one mesh, the lights,
what moves, the content, the verbs, and the `World` the runtime is handed. `content/curator.md` is the guide;
`content/journals/*.md` holds the readings; `world.yaml` supplies the guide and audio settings.
Replace those readings, prints, and their exhibit text when you make the room your own.

Light the candle and reload: the room remembers it if local storage is available. The action still works
with storage blocked. See `on_action` and `tick` in `src/world.cpp` for the opt-in calls.

To start a world of your own, run `tools/new_world.sh ~/Projects/my-world` from the Dessendre checkout.
