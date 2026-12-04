#include <dessendre/browser.h>

#include <utility>

#ifdef __EMSCRIPTEN__
#include <emscripten/val.h>
#endif

namespace dessendre::browser {
namespace {

std::unexpected<Error> unavailable_error() {
    return std::unexpected(
        Error{ErrorCode::unavailable, "Dessendre browser bridge is unavailable"});
}

#ifdef __EMSCRIPTEN__
using emscripten::val;

// These event tags match ui/03_browser.js. They are not part of the public API.
enum class EventKind {
    error,
    http_response,
    sse_opened,
    sse_message,
    sse_disconnected,
    websocket_opened,
    websocket_text,
    websocket_binary,
    websocket_closed,
};

val bridge() { return val::global("DessendreBrowser"); }

bool has_bridge(const val& api) { return !api.isUndefined() && !api.isNull(); }

// JS consumes these views during the call; it must not retain a view of Wasm memory.
val byte_view(std::span<const std::uint8_t> bytes) {
    return val(emscripten::typed_memory_view(bytes.size(), bytes.data()));
}

val text_view(std::string_view text) {
    const auto* data = reinterpret_cast<const std::uint8_t*>(text.data());
    return byte_view({data, text.size()});
}

val text_views(std::span<const std::string_view> values) {
    val array = val::array();
    for (std::size_t index = 0; index < values.size(); ++index) {
        array.set(index, text_view(values[index]));
    }
    return array;
}

Bytes read_bytes(const val& value) {
    Bytes bytes(value["byteLength"].as<std::size_t>());
    if (!bytes.empty()) {
        byte_view(bytes).call<void>("set", value);
    }
    return bytes;
}

Error read_error(const val& value) {
    return {static_cast<ErrorCode>(value["code"].as<int>()), value["message"].as<std::string>()};
}

EventKind event_kind(const val& value) { return static_cast<EventKind>(value["kind"].as<int>()); }

std::expected<void, Error> check_result(const val& result) {
    if (!result["ok"].as<bool>()) {
        return std::unexpected(read_error(result["error"]));
    }
    return {};
}

std::expected<std::uint32_t, Error> read_id(const val& result) {
    if (!result["ok"].as<bool>()) {
        return std::unexpected(read_error(result["error"]));
    }
    return result["value"].as<std::uint32_t>();
}

val poll_event(std::uint32_t id) { return id == 0 ? val::null() : bridge().call<val>("poll", id); }

std::string_view credentials_name(Credentials credentials) {
    switch (credentials) {
    case Credentials::omit:
        return "omit";
    case Credentials::same_origin:
        return "same-origin";
    case Credentials::include:
        return "include";
    }
    return {};
}

HttpResponse read_response(const val& event) {
    const val array = event["headers"];
    HttpResponse response{event["status"].as<int>(), {}, read_bytes(event["body"])};
    const std::size_t length = array["length"].as<std::size_t>();
    response.headers.reserve(length);
    for (std::size_t index = 0; index < length; ++index) {
        const val header = array[index];
        response.headers.push_back({header[0].as<std::string>(), header[1].as<std::string>()});
    }
    return response;
}

Error unexpected_event() {
    return {ErrorCode::invalid_state, "Unexpected event from Dessendre browser bridge"};
}
#endif

} // namespace

namespace detail {

Handle::~Handle() { reset(); }

Handle::Handle(Handle&& other) noexcept : id_(std::exchange(other.id_, 0)) {}

Handle& Handle::operator=(Handle&& other) noexcept {
    if (this != &other) {
        reset();
        id_ = std::exchange(other.id_, 0);
    }
    return *this;
}

void Handle::reset() noexcept {
#ifdef __EMSCRIPTEN__
    if (id_ != 0) {
        bridge().call<void>("dispose", std::exchange(id_, 0));
    }
#else
    id_ = 0;
#endif
}

} // namespace detail

#ifdef __EMSCRIPTEN__

bool available() { return has_bridge(bridge()); }

std::expected<std::optional<std::string>, Error> storage_get(std::string_view storage_namespace,
                                                             std::string_view key) {
    const val api = bridge();
    if (!has_bridge(api)) {
        return unavailable_error();
    }
    const val result = api.call<val>("storage_get", text_view(storage_namespace), text_view(key));
    if (!result["ok"].as<bool>()) {
        return std::unexpected(read_error(result["error"]));
    }
    const val value = result["value"];
    if (value.isNull()) {
        return std::optional<std::string>{};
    }
    return std::optional<std::string>{value.as<std::string>()};
}

std::expected<void, Error> storage_set(std::string_view storage_namespace, std::string_view key,
                                       std::string_view value) {
    const val api = bridge();
    if (!has_bridge(api)) {
        return unavailable_error();
    }
    return check_result(api.call<val>("storage_set", text_view(storage_namespace), text_view(key),
                                      text_view(value)));
}

std::expected<void, Error> storage_erase(std::string_view storage_namespace, std::string_view key) {
    const val api = bridge();
    if (!has_bridge(api)) {
        return unavailable_error();
    }
    return check_result(
        api.call<val>("storage_erase", text_view(storage_namespace), text_view(key)));
}

std::expected<HttpOperation, Error> start_http(const HttpRequest& request) {
    const val api = bridge();
    if (!has_bridge(api)) {
        return unavailable_error();
    }
    val headers = val::array();
    for (std::size_t index = 0; index < request.headers.size(); ++index) {
        const Header& header = request.headers[index];
        val entry = val::array();
        entry.set(0, text_view(header.name));
        entry.set(1, text_view(header.value));
        headers.set(index, entry);
    }
    const val body = request.body ? byte_view(*request.body) : val::null();
    auto id =
        read_id(api.call<val>("start_http", text_view(request.url), text_view(request.method),
                              headers, body, text_view(credentials_name(request.credentials))));
    if (!id) {
        return std::unexpected(std::move(id.error()));
    }
    return HttpOperation{*id};
}

std::optional<std::expected<HttpResponse, Error>> HttpOperation::poll() {
    const val event = poll_event(handle_.id());
    if (event.isNull()) {
        return std::nullopt;
    }
    switch (event_kind(event)) {
    case EventKind::http_response:
        return read_response(event);
    case EventKind::error:
        return std::unexpected(read_error(event["error"]));
    default:
        return std::unexpected(unexpected_event());
    }
}

std::expected<EventStream, Error> open_event_stream(std::string_view url,
                                                    std::span<const std::string_view> event_names,
                                                    bool with_credentials) {
    const val api = bridge();
    if (!has_bridge(api)) {
        return unavailable_error();
    }
    auto id = read_id(api.call<val>("open_event_stream", text_view(url), text_views(event_names),
                                    with_credentials));
    if (!id) {
        return std::unexpected(std::move(id.error()));
    }
    return EventStream{*id};
}

std::optional<SseEvent> EventStream::poll() {
    const val event = poll_event(handle_.id());
    if (event.isNull()) {
        return std::nullopt;
    }
    switch (event_kind(event)) {
    case EventKind::sse_opened:
        return SseOpened{};
    case EventKind::sse_message:
        return SseMessage{event["name"].as<std::string>(), event["data"].as<std::string>(),
                          event["last_event_id"].as<std::string>()};
    case EventKind::sse_disconnected:
        return SseDisconnected{event["reconnecting"].as<bool>()};
    case EventKind::error:
        return read_error(event["error"]);
    default:
        return unexpected_event();
    }
}

std::expected<WebSocket, Error> connect_websocket(std::string_view url,
                                                  std::span<const std::string_view> protocols) {
    const val api = bridge();
    if (!has_bridge(api)) {
        return unavailable_error();
    }
    auto id = read_id(api.call<val>("connect_websocket", text_view(url), text_views(protocols)));
    if (!id) {
        return std::unexpected(std::move(id.error()));
    }
    return WebSocket{*id};
}

std::optional<WebSocketEvent> WebSocket::poll() {
    const val event = poll_event(handle_.id());
    if (event.isNull()) {
        return std::nullopt;
    }
    switch (event_kind(event)) {
    case EventKind::websocket_opened:
        return WebSocketOpened{event["protocol"].as<std::string>()};
    case EventKind::websocket_text:
        return WebSocketText{event["text"].as<std::string>()};
    case EventKind::websocket_binary:
        return WebSocketBinary{read_bytes(event["bytes"])};
    case EventKind::websocket_closed:
        return WebSocketClosed{event["code"].as<std::uint16_t>(), event["reason"].as<std::string>(),
                               event["clean"].as<bool>()};
    case EventKind::error:
        return read_error(event["error"]);
    default:
        return unexpected_event();
    }
}

std::expected<void, Error> WebSocket::send(std::string_view text) {
    return check_result(bridge().call<val>("send_websocket", handle_.id(), text_view(text), true));
}

std::expected<void, Error> WebSocket::send(std::span<const std::uint8_t> bytes) {
    return check_result(
        bridge().call<val>("send_websocket", handle_.id(), byte_view(bytes), false));
}

std::expected<void, Error> WebSocket::close(std::uint16_t code, std::string_view reason) {
    return check_result(
        bridge().call<val>("close_websocket", handle_.id(), code, text_view(reason)));
}

#else

bool available() { return false; }

std::expected<std::optional<std::string>, Error> storage_get(std::string_view, std::string_view) {
    return unavailable_error();
}

std::expected<void, Error> storage_set(std::string_view, std::string_view, std::string_view) {
    return unavailable_error();
}

std::expected<void, Error> storage_erase(std::string_view, std::string_view) {
    return unavailable_error();
}

std::expected<HttpOperation, Error> start_http(const HttpRequest&) { return unavailable_error(); }

std::optional<std::expected<HttpResponse, Error>> HttpOperation::poll() { return std::nullopt; }

std::expected<EventStream, Error> open_event_stream(std::string_view,
                                                    std::span<const std::string_view>, bool) {
    return unavailable_error();
}

std::optional<SseEvent> EventStream::poll() { return std::nullopt; }

std::expected<WebSocket, Error> connect_websocket(std::string_view,
                                                  std::span<const std::string_view>) {
    return unavailable_error();
}

std::optional<WebSocketEvent> WebSocket::poll() { return std::nullopt; }

std::expected<void, Error> WebSocket::send(std::string_view) { return unavailable_error(); }

std::expected<void, Error> WebSocket::send(std::span<const std::uint8_t>) {
    return unavailable_error();
}

std::expected<void, Error> WebSocket::close(std::uint16_t, std::string_view) {
    return unavailable_error();
}

#endif

} // namespace dessendre::browser
