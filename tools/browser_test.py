"""Run the Wasm consumer against real browser APIs and same-origin test endpoints."""

import asyncio
import os
from pathlib import Path
import shutil
import sys

from aiohttp import WSMsgType, web
from playwright.async_api import async_playwright


INDEX = """<!doctype html>
<meta charset="utf-8">
<title>Dessendre browser API check</title>
<script src="/browser.js"></script>
<script src="/fixture.js"></script>
"""

def chromium_path():
    if path := os.environ.get("DESSENDRE_CHROMIUM"):
        return path
    if sys.platform == "darwin":
        for app in ("Google Chrome", "Chromium"):
            path = Path("/Applications") / f"{app}.app" / "Contents" / "MacOS" / app
            if path.is_file() and os.access(path, os.X_OK):
                return str(path)
    for command in ("chromium", "chromium-browser", "google-chrome"):
        if path := shutil.which(command):
            return path
    return None  # Playwright's installed Chromium.


def fixture(directory):
    app = web.Application()
    pending_ready = asyncio.Event()
    pending_cancelled = asyncio.Event()
    event_stream_closed = asyncio.Event()
    socket_destroyed = asyncio.Event()
    oversized_stream_closed = asyncio.Event()

    async def index(_):
        response = web.Response(text=INDEX, content_type="text/html")
        response.set_cookie("browser-test", "present")
        return response

    async def artifact(request):
        return web.FileResponse(directory / request.match_info["name"])

    async def post(request):
        assert request.headers.get("X-Browser-Test") == "request"
        assert "Cookie" not in request.headers, "omit credentials sent cookies"
        data = await request.read()
        assert data == bytes([0, 32, 255, 10])
        return web.Response(status=418, body=data, headers={"X-Browser-Test": "reply"})

    async def no_content(request):
        assert request.cookies.get("browser-test") == "present", "same-origin credentials lost cookies"
        return web.Response(status=204)

    async def pending(request):
        response = web.StreamResponse()
        await response.prepare(request)
        await response.write(b"not finished")
        pending_ready.set()
        try:
            await asyncio.Future()
        finally:
            pending_cancelled.set()

    async def wait_pending(_):
        await pending_ready.wait()
        return web.Response(status=204)

    async def large_response(_):
        return web.Response(body=b"x" * (8 * 1024 * 1024 + 1))

    async def disconnect(request):
        request.transport.abort()
        return web.Response()

    async def event_stream(request):
        last_id = request.headers.get("Last-Event-ID")
        if last_id not in (None, "first"):
            raise web.HTTPBadRequest(text="Unexpected Last-Event-ID")
        response = web.StreamResponse(headers={"Content-Type": "text/event-stream"})
        await response.prepare(request)
        if last_id is None:
            await response.write(b"retry: 10\nid: first\nevent: candle\ndata: lit\ndata: again\n\n"
                                 b"event: ignored\ndata: unrequested\n\ndata: plain\n\n")
            await response.write_eof()
            return response
        try:
            await response.write(b"id: second\nevent: candle\ndata: reconnected\n\n")
            await asyncio.Future()
        finally:
            event_stream_closed.set()

    async def overflow_events(request):
        response = web.StreamResponse(headers={"Content-Type": "text/event-stream"})
        await response.prepare(request)
        try:
            await response.write(b"data: " + b"x" * (512 * 1024 + 1) + b"\n\n")
            await asyncio.Future()
        finally:
            oversized_stream_closed.set()

    async def socket(request):
        websocket = web.WebSocketResponse(protocols=("world-v1",), autoclose=False)
        await websocket.prepare(request)
        while True:
            message = await websocket.receive()
            if message.type == WSMsgType.TEXT:
                await websocket.send_str(message.data)
            elif message.type == WSMsgType.BINARY:
                await websocket.send_bytes(message.data)
            elif message.type == WSMsgType.CLOSE:
                if "dispose" in request.query:
                    socket_destroyed.set()
                    await websocket.close()
                else:
                    await websocket.close(code=message.data, message=message.extra.encode())
                return websocket
            elif message.type in (WSMsgType.CLOSED, WSMsgType.ERROR):
                return websocket

    app.add_routes([
        web.get("/", index),
        web.get(r"/{name:browser\.js|fixture\.(?:js|wasm)}", artifact),
        web.post("/post", post),
        web.get("/no-content", no_content),
        web.get("/pending", pending),
        web.get("/pending-ready", wait_pending),
        web.get("/large", large_response),
        web.post("/disconnect", disconnect),
        web.get("/events", event_stream),
        web.get("/overflow", overflow_events),
        web.get("/socket", socket),
    ])
    observed_cancellations = {
        "HTTP move assignment": pending_cancelled,
        "SSE close": event_stream_closed,
        "SSE queue overflow": oversized_stream_closed,
        "WebSocket destruction": socket_destroyed,
    }
    return app, observed_cancellations


async def run(directory):
    app, observed_cancellations = fixture(directory)
    runner = web.AppRunner(app, handler_cancellation=True)
    await runner.setup()
    try:
        await web.TCPSite(runner, "127.0.0.1", 0).start()
        port = runner.addresses[0][1]
        async with async_playwright() as playwright:
            browser = await playwright.chromium.launch(executable_path=chromium_path())
            try:
                page = await browser.new_page()
                diagnostics = []
                page.on("pageerror", lambda error: diagnostics.append(str(error)))
                page.on("console", lambda message: diagnostics.append(message.text)
                        if message.type == "error" else None)
                try:
                    await page.goto(f"http://127.0.0.1:{port}/", timeout=10000)
                    await page.wait_for_function("globalThis.browser_test_result !== undefined", timeout=10000)
                    result = await page.evaluate("globalThis.browser_test_result")
                    if result != "passed":
                        raise AssertionError(result)
                    await asyncio.wait_for(asyncio.gather(*(event.wait() for event in observed_cancellations.values())),
                                           timeout=3)
                except Exception as error:
                    missing = [name for name, event in observed_cancellations.items() if not event.is_set()]
                    raise RuntimeError(f"{error or type(error).__name__}\n"
                                       f"Server did not observe: {', '.join(missing) or 'none'}\n"
                                       f"Browser console: {diagnostics}") from error
            finally:
                await browser.close()
    finally:
        await runner.cleanup()
    print("Browser API check passed (HTTP, local storage, SSE, WebSocket, and resource cleanup)")


if __name__ == "__main__":
    asyncio.run(run(Path(sys.argv[1])))
