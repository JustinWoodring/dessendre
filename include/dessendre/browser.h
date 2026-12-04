#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace dessendre::browser {

enum class ErrorCode {
    unavailable,
    invalid_argument,
    invalid_state,
    network,
    storage,
    limit_exceeded,
};

struct Error {
    ErrorCode code;
    std::string message;
};

// True when the browser bridge is loaded, not a guarantee of permissions or connectivity.
[[nodiscard]] bool available();

// Values are UTF-8 text. A successful read of a missing key contains std::nullopt.
[[nodiscard]] std::expected<std::optional<std::string>, Error>
storage_get(std::string_view storage_namespace, std::string_view key);
[[nodiscard]] std::expected<void, Error> storage_set(std::string_view storage_namespace,
                                                     std::string_view key, std::string_view value);
[[nodiscard]] std::expected<void, Error> storage_erase(std::string_view storage_namespace,
                                                       std::string_view key);

using Bytes = std::vector<std::uint8_t>;

// A handle has one owner. Moving transfers pending events; destruction discards them and stops I/O.
// Use handles on the browser's main thread. Polled events own their data and outlive the handle.
namespace detail {
class Handle {
  public:
    explicit Handle(std::uint32_t id) noexcept : id_(id) {}
    ~Handle();
    Handle(Handle&& other) noexcept;
    Handle& operator=(Handle&& other) noexcept;

    [[nodiscard]] std::uint32_t id() const noexcept { return id_; }
    void reset() noexcept;

  private:
    std::uint32_t id_;
};
} // namespace detail

enum class Credentials { omit, same_origin, include };

struct Header {
    std::string name;
    std::string value;
};

struct HttpRequest {
    std::string url;
    std::string method = "GET";
    std::vector<Header> headers;
    std::optional<Bytes> body;
    Credentials credentials = Credentials::same_origin;
};

struct HttpResponse {
    int status;
    std::vector<Header> headers;
    Bytes body;
};

class HttpOperation {
  public:
    // One terminal result. An HTTP error status is still a response; a failed fetch is an Error.
    [[nodiscard]] std::optional<std::expected<HttpResponse, Error>> poll();
    void cancel() noexcept { handle_.reset(); }

  private:
    friend std::expected<HttpOperation, Error> start_http(const HttpRequest& request);
    explicit HttpOperation(std::uint32_t id) noexcept : handle_(id) {}
    detail::Handle handle_;
};

[[nodiscard]] std::expected<HttpOperation, Error> start_http(const HttpRequest& request);

struct SseOpened {};
struct SseMessage {
    std::string name;
    std::string data;
    std::string last_event_id;
};
struct SseDisconnected {
    bool reconnecting;
};
using SseEvent = std::variant<SseOpened, SseMessage, SseDisconnected, Error>;

class EventStream {
  public:
    [[nodiscard]] std::optional<SseEvent> poll();
    void close() noexcept { handle_.reset(); }

  private:
    friend std::expected<EventStream, Error>
    open_event_stream(std::string_view url, std::span<const std::string_view> event_names,
                      bool with_credentials);
    explicit EventStream(std::uint32_t id) noexcept : handle_(id) {}
    detail::Handle handle_;
};

// "message" events are always included. Pass any additional event names to subscribe to.
[[nodiscard]] std::expected<EventStream, Error>
open_event_stream(std::string_view url, std::span<const std::string_view> event_names = {},
                  bool with_credentials = false);

struct WebSocketOpened {
    std::string protocol;
};
struct WebSocketText {
    std::string text;
};
struct WebSocketBinary {
    Bytes bytes;
};
struct WebSocketClosed {
    std::uint16_t code;
    std::string reason;
    bool clean;
};
using WebSocketEvent =
    std::variant<WebSocketOpened, WebSocketText, WebSocketBinary, WebSocketClosed, Error>;

class WebSocket {
  public:
    [[nodiscard]] std::optional<WebSocketEvent> poll();
    [[nodiscard]] std::expected<void, Error> send(std::string_view text);
    [[nodiscard]] std::expected<void, Error> send(std::span<const std::uint8_t> bytes);

    // Request a graceful close. Keep polling this handle to observe the close event.
    [[nodiscard]] std::expected<void, Error> close(std::uint16_t code = 1000,
                                                   std::string_view reason = {});

  private:
    friend std::expected<WebSocket, Error>
    connect_websocket(std::string_view url, std::span<const std::string_view> protocols);
    explicit WebSocket(std::uint32_t id) noexcept : handle_(id) {}
    detail::Handle handle_;
};

[[nodiscard]] std::expected<WebSocket, Error>
connect_websocket(std::string_view url, std::span<const std::string_view> protocols = {});

} // namespace dessendre::browser
