#include <dessendre/browser.h>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstdio>
#include <cstdlib>
#include <utility>

#include <emscripten.h>

namespace {
namespace browser = dessendre::browser;
using namespace std::string_view_literals;

static_assert(std::movable<browser::HttpOperation> &&
              !std::copy_constructible<browser::HttpOperation>);
static_assert(std::movable<browser::EventStream> && !std::copy_constructible<browser::EventStream>);
static_assert(std::movable<browser::WebSocket> && !std::copy_constructible<browser::WebSocket>);

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        EM_ASM({ globalThis.browser_test_result = UTF8ToString($0); }, message);
        std::abort();
    }
}

template <typename Value> Value take(std::expected<Value, browser::Error> result) {
    require(result.has_value(), result ? "" : result.error().message.c_str());
    return std::move(*result);
}

template <typename Value>
void expect_error(const std::expected<Value, browser::Error>& result, browser::ErrorCode code,
                  const char* message) {
    require(!result && result.error().code == code, message);
}

browser::HttpOperation get(std::string_view url) {
    browser::HttpRequest request;
    request.url = url;
    return take(browser::start_http(request));
}

void test_storage() {
    const auto missing = take(browser::storage_get("world:a", "key"));
    require(!missing, "Storage did not distinguish an absent key");
    require(browser::storage_set("world:a", "key", "").has_value(), "Could not store empty text");
    require(take(browser::storage_get("world:a", "key")) == "",
            "Empty stored text was not returned");

    constexpr auto text = "\xEF\xBB\xBFwarm\0lumière"sv;
    require(browser::storage_set("world:a", "key", text).has_value(), "Could not store UTF-8");
    require(browser::storage_set("world", "a:key", "different").has_value(),
            "Second storage key failed");
    require(take(browser::storage_get("world:a", "key")) == text,
            "Storage did not round-trip the value");
    require(browser::storage_erase("world:a", "key").has_value(), "Could not erase storage key");
    require(!take(browser::storage_get("world:a", "key")), "Erased storage key was still present");
    require(take(browser::storage_get("world", "a:key")) == "different",
            "Storage namespaces collided");
    expect_error(browser::storage_set("world", "bad-text", "\xff"),
                 browser::ErrorCode::invalid_argument,
                 "Could not distinguish malformed storage text");
}

struct TestState {
    std::optional<browser::HttpOperation> post;
    std::optional<browser::HttpOperation> pending;
    std::optional<browser::HttpOperation> pending_ready;
    std::optional<browser::HttpOperation> too_large;
    std::optional<browser::HttpOperation> network_error;
    std::optional<browser::EventStream> sse;
    std::optional<browser::EventStream> overflow;
    std::optional<browser::WebSocket> socket;
    std::optional<browser::WebSocket> socket_to_destroy;
    int sse_opens = 0;
    bool saw_default_event = false;
    bool saw_reconnect = false;
    bool saw_first_named_event = false;
    bool echoed_text = false;
    bool echoed_binary = false;
    bool requested_close = false;
};

TestState state;

std::optional<std::expected<browser::HttpResponse, browser::Error>>
poll_http(std::optional<browser::HttpOperation>& operation) {
    if (!operation)
        return std::nullopt;
    auto result = operation->poll();
    if (result) {
        require(!operation->poll(), "HTTP delivered more than one result");
        operation.reset();
    }
    return result;
}

void test_http_events() {
    if (auto response = poll_http(state.post)) {
        require(response->has_value(), "POST failed");
        require((*response)->status == 418, "Non-success HTTP status was not returned");
        const bool has_header =
            std::ranges::any_of((*response)->headers, [](const browser::Header& header) {
                return header.name == "x-browser-test" && header.value == "reply";
            });
        require(has_header, "HTTP response header was not returned");
        require((*response)->body == browser::Bytes{0, 32, 255, 10}, "HTTP response bytes changed");
    }
    if (auto ready = poll_http(state.pending_ready)) {
        require(ready->has_value() && (*ready)->status == 204,
                "Pending HTTP request never reached server");
        *state.pending = get("/no-content"); // Replacing a live handle aborts its previous request.
    }
    if (!state.pending_ready) {
        if (auto replacement = poll_http(state.pending)) {
            require(replacement->has_value() && (*replacement)->status == 204 &&
                        (*replacement)->body.empty(),
                    "Moved-to HTTP handle did not complete with an empty body");
        }
    }
    if (auto too_large = poll_http(state.too_large)) {
        expect_error(*too_large, browser::ErrorCode::limit_exceeded,
                     "Oversized HTTP body was accepted");
    }
    if (auto network_error = poll_http(state.network_error)) {
        expect_error(*network_error, browser::ErrorCode::network, "Fetch failure was not reported");
    }
}

void test_sse_events() {
    while (state.sse) {
        const auto event = state.sse->poll();
        if (!event)
            break;
        if (std::holds_alternative<browser::SseOpened>(*event)) {
            ++state.sse_opens;
        } else if (const auto* disconnected = std::get_if<browser::SseDisconnected>(&*event)) {
            require(disconnected->reconnecting, "EventSource did not reconnect after EOF");
            state.saw_reconnect = true;
        } else if (const auto* message = std::get_if<browser::SseMessage>(&*event)) {
            if (message->name == "message") {
                require(message->data == "plain", "Unexpected default SSE event");
                state.saw_default_event = true;
            } else if (message->last_event_id == "first") {
                require(message->name == "candle" && message->data == "lit\nagain",
                        "Unexpected named SSE event");
                state.saw_first_named_event = true;
            } else {
                require(message->name == "candle" && message->last_event_id == "second" &&
                            message->data == "reconnected" && state.sse_opens == 2 &&
                            state.saw_reconnect && state.saw_default_event &&
                            state.saw_first_named_event,
                        "SSE did not receive the replay after reconnecting with Last-Event-ID");
                state.sse->close();
                require(!state.sse->poll(), "Closed SSE stream kept events");
                state.sse.reset();
            }
        } else {
            require(false, "Unexpected SSE error");
        }
    }
    while (state.overflow) {
        const auto event = state.overflow->poll();
        if (!event)
            break;
        if (std::holds_alternative<browser::SseOpened>(*event))
            continue;
        const auto* error = std::get_if<browser::Error>(&*event);
        require(error && error->code == browser::ErrorCode::limit_exceeded &&
                    !state.overflow->poll(),
                "SSE queue overflow did not terminate the stream with one error");
        state.overflow.reset();
    }
}

void test_socket_events() {
    if (state.socket_to_destroy) {
        if (const auto event = state.socket_to_destroy->poll()) {
            require(std::holds_alternative<browser::WebSocketOpened>(*event),
                    "Disposal socket did not open");
            state.socket_to_destroy.reset();
        }
    }
    while (state.socket) {
        const auto event = state.socket->poll();
        if (!event)
            break;
        if (const auto* opened = std::get_if<browser::WebSocketOpened>(&*event)) {
            require(opened->protocol == "world-v1", "WebSocket subprotocol was not negotiated");
            expect_error(state.socket->close(2000), browser::ErrorCode::invalid_argument,
                         "Invalid WebSocket close code was accepted");
            browser::Bytes large(1024 * 1024 + 1);
            expect_error(state.socket->send(large), browser::ErrorCode::limit_exceeded,
                         "WebSocket send limit was ignored");
            require(state.socket->send("hello\0世界"sv).has_value(), "WebSocket text send failed");
            require(state.socket->send(browser::Bytes{0, 32, 255, 10}).has_value(),
                    "WebSocket binary send failed");
        } else if (const auto* text = std::get_if<browser::WebSocketText>(&*event)) {
            require(text->text == "hello\0世界"sv, "WebSocket text echo changed");
            state.echoed_text = true;
        } else if (const auto* bytes = std::get_if<browser::WebSocketBinary>(&*event)) {
            require(bytes->bytes == browser::Bytes{0, 32, 255, 10},
                    "WebSocket binary echo changed");
            state.echoed_binary = true;
        } else if (const auto* closed = std::get_if<browser::WebSocketClosed>(&*event)) {
            require(state.requested_close && closed->clean && closed->code == 4001 &&
                        closed->reason == "done",
                    "WebSocket close event lost handshake details");
            require(!state.socket->poll(), "WebSocket delivered an event after close");
            state.socket.reset();
        } else {
            require(false, "Unexpected WebSocket error");
        }
    }
    if (state.socket && state.echoed_text && state.echoed_binary && !state.requested_close) {
        require(state.socket->close(4001, "done").has_value(), "WebSocket close request failed");
        state.requested_close = true;
    }
}

void tick() {
    test_http_events();
    test_sse_events();
    test_socket_events();
    if (!state.post && !state.pending && !state.pending_ready && !state.too_large &&
        !state.network_error && !state.sse && !state.overflow && !state.socket &&
        !state.socket_to_destroy) {
        emscripten_cancel_main_loop();
        EM_ASM({ globalThis.browser_test_result = 'passed'; });
    }
}
} // namespace

int main() {
    require(browser::available(), "Browser bridge did not load");
    test_storage();

    browser::HttpRequest request;
    request.url = "/post";
    request.body = browser::Bytes{0, 32, 255, 10};
    expect_error(browser::start_http(request), browser::ErrorCode::invalid_argument,
                 "GET with a body did not fail synchronously");
    request.method = "POST";
    request.headers.push_back({"X-Browser-Test", "request"});
    request.credentials = browser::Credentials::omit;
    auto post = take(browser::start_http(request));
    state.post.emplace(std::move(post));
    require(!post.poll(), "Moved-from HTTP operation could still poll");
    auto cancelled = get("/no-content");
    cancelled.cancel();
    require(!cancelled.poll(), "Cancelled HTTP operation could still poll");
    state.pending.emplace(get("/pending"));
    state.pending_ready.emplace(get("/pending-ready"));
    state.too_large.emplace(get("/large"));
    request.url = "/disconnect";
    (*request.body)[0] = 42; // The already-started POST must keep its original bytes.
    state.network_error.emplace(take(browser::start_http(request)));

    constexpr std::array events{"candle"sv};
    state.sse.emplace(take(browser::open_event_stream("/events", events)));
    state.overflow.emplace(take(browser::open_event_stream("/overflow")));
    constexpr std::array protocols{"world-v1"sv};
    auto socket = take(browser::connect_websocket("/socket", protocols));
    expect_error(socket.send("too soon"), browser::ErrorCode::invalid_state,
                 "Connecting socket could send");
    state.socket.emplace(std::move(socket));
    expect_error(socket.send("moved"), browser::ErrorCode::invalid_state,
                 "Moved-from socket could send");
    state.socket_to_destroy.emplace(take(browser::connect_websocket("/socket?dispose")));
    emscripten_set_main_loop(tick, 0, true);
}
