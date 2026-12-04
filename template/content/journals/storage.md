+++
title = "What the Browser Remembers"
date = "2026-01-03"
description = "A candle, local storage, and optional network services."
+++

Light the candle and revisit the room. When browser storage is available, the room remembers your choice. It saves when you toggle the candle and restores on startup. If storage is blocked or empty, the candle starts unlit and still works.

From C++, `<dessendre/browser.h>` also lets a world start HTTP requests, subscribe to server-sent events, or exchange WebSocket messages. The browser does the asynchronous work. Keep the operation handle in world state and poll it from `World::tick`; no browser callback holds a reference to your C++ world.

Use browser services only where they add something. The Parlour does not need a backend.

[Browser APIs](https://github.com/JustinWoodring/dessendre/blob/main/docs/BROWSER.md)
