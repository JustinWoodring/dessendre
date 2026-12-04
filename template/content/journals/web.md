+++
title = "Publishing a World"
date = "2026-01-04"
description = "Ship a complete static release and keep a text entrance."
+++

The build writes a static site to `.build/web/`. Serve that directory over HTTP for a local preview. For production, publish the whole tree together on an HTTPS static host. Serve WebAssembly as `application/wasm`; no application server is required.

Test the release where visitors will find it, including its final URL path. Open a fresh journal and try a room interaction. A text edit can reuse the light bake, but don't mix files from different builds.

Leave a short introduction and ordinary links in the entrance HTML. Visitors who can't run WebGL2 or JavaScript can still find the text. The Atelier uses this pattern to publish a larger Dessendre world and its articles together.

[Publishing guide](https://github.com/JustinWoodring/dessendre/blob/main/docs/PUBLISHING.md) · [How the Atelier ships](https://github.com/JustinWoodring/atelier/blob/main/docs/ENGINEERING.md#package-and-publish)
