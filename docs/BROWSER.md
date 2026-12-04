# Browser I/O for worlds

Include `<dessendre/browser.h>` to use `dessendre::browser`. Nothing is read or connected until a world calls the API. Keep a handle in world state, start it in an action, and poll it from `World::tick` to decide what to do with the result. The browser owns the asynchronous work: it never calls back into your world or retains a C++ reference. Events returned by `poll()` own their data.

The same header works in native tools. `browser::available()` is false there, and start and storage operations return `ErrorCode::unavailable`. In a web world, `available()` means the bridge is loaded, not that storage is permitted or a server is reachable. Treat browser I/O as optional: the world should still make sense when it fails.

## Remember a choice

Local storage is synchronous, per browser profile and origin, and persists across visits until cleared. Use a stable namespace such as your `world.yaml` `id` to keep your keys separate from other worlds on the same origin. Namespacing only avoids collisions; it does not hide your data from other code on the origin. Store small, non-sensitive values on a change, not every tick. Private mode, site settings and quota can make storage unavailable.

```cpp
#include <dessendre/browser.h>
#include <utility>

namespace browser = dessendre::browser;
constexpr std::string_view world_id = "my-world";

std::expected<bool, browser::Error> restore_lamp() {
    auto value = browser::storage_get(world_id, "lamp");
    if (!value) {
        return std::unexpected(std::move(value.error()));
    }
    return value->has_value() && **value == "lit";
}

std::expected<void, browser::Error> remember_lamp(bool lit) {
    return lit ? browser::storage_set(world_id, "lamp", "lit")
               : browser::storage_erase(world_id, "lamp");
}
```

A successful `storage_get` contains `std::nullopt` for a missing key. An empty saved string is a value, not a missing key. Text passed to the interface is UTF-8.

## Make an HTTP request

Set `HttpRequest::url` and optionally `method` (default `GET`), `headers`, `body` and `credentials`. Bodies use `browser::Bytes`, a `std::vector<std::uint8_t>`. `start_http` returns an error if the browser cannot start the request (for instance, a `GET` with a body). `HttpOperation::poll()` is empty until it has a result. That result can be an `HttpResponse` (status, exposed headers, bytes) or an asynchronous transport error. A `404` or `500` is a response, not a failed fetch. A result is delivered once; `cancel()` or destruction discards it and aborts an unfinished request.

```cpp
#include <dessendre/browser.h>
#include <dessendre/dessendre.h>
#include <utility>

namespace browser = dessendre::browser;

struct RemoteLamp {
    int light_index;
    std::optional<browser::HttpOperation> request;

    void refresh(Host& host) {
        browser::HttpRequest options;
        options.url = "./lamp-state";
        auto started = browser::start_http(options);
        if (!started) {
            host.toast(started.error().message);
            return;
        }
        request = std::move(*started);
    }

    void tick(Host& host) {
        if (!request) {
            return;
        }
        auto result = request->poll();
        if (!result) {
            return;
        }
        request.reset();
        if (!*result) {
            host.toast(result->error().message);
            return;
        }
        const browser::HttpResponse& response = **result;
        const browser::Bytes& body = response.body;
        const bool on = body.size() == 2 && body[0] == 'o' && body[1] == 'n';
        const bool off = body.size() == 3 && body[0] == 'o' && body[1] == 'f' && body[2] == 'f';
        if (response.status != 200 || (!on && !off)) {
            host.toast("The lamp's state is unavailable.");
            return;
        }
        host.setLightBase(light_index, on ? 1.0f : 0.0f);
    }
};
```

Keep a `RemoteLamp` in your world state and initialize `light_index` to the lamp's registered light index. Give the refresh control an `AC_CUSTOM` interaction, then call `remote_lamp.refresh(host)` in the branch for its action ID in `World::onAction(int, Host&)`. Call `remote_lamp.tick(host)` from `World::tick(float, Host&)`. Serve `./lamp-state` with status `200` and exactly `on` or `off` (no newline). The lamp keeps its previous setting if the request fails or the server sends an invalid reply. Starting another refresh replaces and cancels any previous request still in flight.

## Follow a live feed

Open a server-sent event feed with `open_event_stream(url, event_names)`. The optional span contains any named events you want in addition to the default `message` events:

```cpp
#include <array>

constexpr std::array<std::string_view, 2> names{"candle", "notice"};
auto stream = browser::open_event_stream("./events", names);
```

Store the successful `EventStream` and poll in order. `SseOpened` marks a connection (including after reconnect), `SseMessage` carries `name`, `data` and `last_event_id`, and `SseDisconnected::reconnecting` says whether the browser is trying again. The browser's `EventSource` handles retry timing and `Last-Event-ID`; the engine doesn't add retries or promise replay. The server controls which events it can replay. A disconnected event with `reconnecting == false` or a queued `Error` is terminal. Call `close()` or drop the handle to stop the stream and discard pending events. The third argument to `open_event_stream` is `with_credentials` (default `false`); same-origin cookies still follow browser rules.

## Speak over a WebSocket

Use `connect_websocket(url, protocols)`. The optional span offers subprotocol names. Wait for `WebSocketOpened` before calling `send`; its `protocol` is the server's selection, or empty. Pass a UTF-8 string view for a text frame or a byte span for a binary frame. `send` returning success means the browser accepted the message for sending, not that the server received it.

Poll for `WebSocketText`, `WebSocketBinary`, `Error` (the browser may subsequently deliver a close event) and `WebSocketClosed` (code, reason, and whether the browser saw a clean handshake). `close()` requests a graceful close with code `1000` by default; keep the handle until you poll the close event if you care about it. Destroying the handle initiates closure and discards its events. There is no automatic WebSocket reconnect.

## Limits and browser policy

- Handles are move-only and intended for the browser main thread. Poll frequently or close streams you no longer use. The bridge tracks at most 64 operations at once. Each live feed/socket can queue up to 64 events and 1 MiB of event data (text counted as UTF-16). If a queue overflows, the bridge disconnects it, discards the old queue and delivers one terminal `ErrorCode::limit_exceeded`. The browser can buffer data before it reaches the bridge.
- Fetch buffers at most 8 MiB of response body. WebSocket sends that would exceed 1 MiB of browser-buffered outgoing bytes return `limit_exceeded`; they are not queued for retry by the engine.
- URLs may be relative to the page. The browser enforces CORS, Content Security Policy (`connect-src`), mixed-content rules, and limits on which headers can be sent or read. Fetch credentials default to `same_origin`; use `omit` or `include` explicitly if appropriate. A cross-origin server must opt in to credentialed requests, and cookie policy still applies. `EventSource` and `WebSocket` do not take custom headers. A WebSocket server should validate the page `Origin` when using credentials; a WebSocket handshake doesn't use Fetch's CORS rules. Prefer HTTPS and secure WebSocket (`wss:`) in production. There is no proxy, permission override, or request-retry layer in Dessendre.

## Check it locally

With `em++` on `PATH`, install `playwright` and `aiohttp` in your Python environment, then run `bash tools/test_browser.sh` from the engine checkout. The check compiles a small C++ consumer and serves its HTTP, SSE and WebSocket fixtures on a temporary localhost port. It uses a system Chromium or Google Chrome if found (`DESSENDRE_CHROMIUM` can specify an executable); otherwise install Playwright's Chromium with `python3 -m playwright install chromium`.
