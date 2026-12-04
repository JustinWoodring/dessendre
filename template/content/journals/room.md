+++
title = "Building the Room"
date = "2026-01-02"
description = "Where the scene, collision, and light come from."
+++

From a Dessendre checkout with the toolchain and Python requirements installed, run `./tools/new_world.sh ../my-world` to copy and build this starter room under a new name. Start editing in `src/world.cpp`.

Build the static mesh in metres. Give the things visitors can bump into colliders, and define a separate interaction volume for what they can use. A seat has an eye position and a direction: this chair faces the hearth.

The same world code runs in the native tools and in the browser. The native baker writes light probes; the WebGL2 renderer combines their baked light with live light, such as the flickering fire. After changing geometry, furniture, or lighting, run `./build.sh --bake` in the scaffolded world.

[Build a world](https://github.com/JustinWoodring/dessendre/blob/main/docs/BUILDING_A_WORLD.md) · [Engine architecture](https://github.com/JustinWoodring/dessendre/blob/main/docs/ARCHITECTURE.md)
