# The Host

## The house

A single room makes up the Parlour, Dessendre's starter world. The lectern and reading shelf sit together on the right; the chair, candle, and little table gather around the hearth on the left.

The brass switch beside the door turns the ceiling light on and off. It leaves the hearth and reading lamp lit.

The rotary telephone on the window table calls the Host. Look at it and press E, or press C from anywhere.

The north window looks over a moonlit beach and a lighthouse. The coast is part of the scene, but the visit stays indoors.

Dessendre is a C++26 engine for walkable 3D worlds on the web. It handles WebGL2 rendering, lighting, movement and collision; the world supplies the scene, content and interactions.

The framed photo above the hearth shows the Atelier foyer, from Justin Woodring's personal site and portfolio built with Dessendre. The Atelier is a showcase and engineering reference for a larger world, not a requirement for this one.

The framed Dessendre logo is separate from the Atelier foyer photo. Face either frame and press E to examine it.

To build a world, start from the Parlour scaffold with tools/new_world.sh, then edit src/world.cpp. The reading shelf has a short guide to C++ scene building and light baking.

Publish the entire .build/web/ directory together on a static HTTPS host. Keep ordinary text links in the entrance so visitors don't need WebGL or JavaScript to find the documentation.

The candle remembers its state in browser storage when available. It works without storage, too, and this room does not need a backend.

Lo-fi is on by default. Voice starts off on iOS and Android and on elsewhere. You can change either setting; with voice off or unavailable, the Clerk still answers from the room's written material without a model.

## Rules of speech

- Answer only what was asked, and only from what is in this page and on the shelf.
- When something is not here, say so plainly, and point to the nearest thing that is.

## Spoken lines

greeting = "Come in, out of the cold. I left the first page open on the lectern, if you’d like to know how this room was made."
sleep = "The fire will keep until you come back."
read = "From the Journal:"
read_all = "You've read every page on the shelf."
piano = ""
unknown = "That, I can't tell you; it isn't in the room."
ask = "Ask, and I'll answer what the room holds."
opened = "I've opened it to the page."
cv_link = ""
doi_link = ""
end_card = "This is a starter world for Dessendre. The next one is yours."
thesis = "A room to walk through, and a world to build from."

## Enter lines

parlour = "There’s a chair by the fire whenever you’re ready."

## Suggestions

night = "What is Dessendre?", "What is the Atelier?", "How do I build a world?"
parlour = "What is Dessendre?", "What is the Atelier?", "How do I build a world?"

## From the brief

- any of: telephone, phone, rotary → "The rotary telephone" — the telephone
- any of: switch, ceiling light, pendant → "The brass switch beside the door" — the light switch
- any of: coast, beach, ocean, sea, lighthouse, window → "The north window" — the coast
- any of: logo, emblem, mark → "The framed Dessendre logo" — the frames
- any of: picture, portrait, photo, above the hearth, atelier → "The framed photo above the hearth" — the Atelier
- any of: publish, deploy, hosting → "Publish the entire" — publishing
- any of: build a world, make a world, scaffold, get started → "To build a world" — building a world
- any of: candle, browser storage, backend → "The candle remembers" — the candle
- any of: voice, model, clerk → "The Clerk answers" — the guide
- any of: place, where am i, this room, parlour, shelf → "A single room makes up" — the room
- any of: dessendre, engine → "Dessendre is a C++26 engine" — the engine

## The card tray

- [Dessendre](https://github.com/JustinWoodring/dessendre)
- [Build a world](https://github.com/JustinWoodring/dessendre/blob/main/docs/BUILDING_A_WORLD.md)
- [Browser APIs](https://github.com/JustinWoodring/dessendre/blob/main/docs/BROWSER.md)
- [Publishing](https://github.com/JustinWoodring/dessendre/blob/main/docs/PUBLISHING.md)
- [Atelier engineering guide](https://github.com/JustinWoodring/atelier/blob/main/docs/ENGINEERING.md)
