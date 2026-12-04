// Browser I/O for opt-in C++ worlds. No requests or storage access happen on page load.
(function () {
    'use strict';

    // ErrorCode and EventKind in browser.h/browser.cpp.
    const error_code = Object.freeze({
        unavailable: 0, invalid_argument: 1, invalid_state: 2, network: 3, storage: 4,
        limit_exceeded: 5,
    });
    const event_kind = Object.freeze({
        error: 0, http_response: 1, sse_opened: 2, sse_message: 3, sse_disconnected: 4,
        websocket_opened: 5, websocket_text: 6, websocket_binary: 7, websocket_closed: 8,
    });
    const max_operations = 64;
    const max_events = 64;
    const max_stream_bytes = 1024 * 1024;
    const max_http_bytes = 8 * 1024 * 1024;
    const operations = new Map();
    let next_id = 1;
    const decoder = new TextDecoder('utf-8', { fatal: true, ignoreBOM: true });
    const decode = view => decoder.decode(view);
    const empty_bytes = new Uint8Array(0);

    const success = value => ({ ok: true, value });
    const failure = (code, message) => ({ ok: false, error: { code, message } });
    const error_event = (code, message) => ({ kind: event_kind.error, error: { code, message } });
    const error_message = error => error instanceof Error ? error.message : String(error);

    function attempt(code, action) {
        try {
            return success(action());
        } catch (error) {
            return failure(code, error_message(error));
        }
    }

    function finish(operation) {
        operation.finished = true;
        const stop = operation.stop;
        operation.stop = null;
        operation.socket = null;
        if (stop) stop();
    }

    function discard(operation) {
        finish(operation);
        operation.events.length = 0;
        operation.queued_bytes = 0;
    }

    function start(initialize) {
        if (operations.size >= max_operations || next_id > 0xffffffff) {
            return failure(error_code.limit_exceeded, 'Too many browser operations');
        }
        const operation = { events: [], queued_bytes: 0, finished: false, stop: null, socket: null };
        try {
            initialize(operation);
        } catch (error) {
            discard(operation);
            const code = error.name === 'SecurityError' ? error_code.network : error_code.invalid_argument;
            return failure(code, error_message(error));
        }
        const id = next_id++;
        operations.set(id, operation);
        return success(id);
    }

    function queue(operation, event, bytes = 0) {
        if (operation.finished) return;
        if (operation.events.length >= max_events || bytes > max_stream_bytes - operation.queued_bytes) {
            discard(operation);
            operation.events.push({
                event: error_event(error_code.limit_exceeded, 'Browser event queue limit exceeded'),
                bytes: 0,
            });
            return;
        }
        operation.events.push({ event, bytes });
        operation.queued_bytes += bytes;
    }

    function poll(id) {
        const operation = operations.get(id);
        if (!operation || !operation.events.length) return null;
        const { event, bytes } = operation.events.shift();
        operation.queued_bytes -= bytes;
        if (operation.finished && !operation.events.length) operations.delete(id);
        return event;
    }

    function dispose(id) {
        const operation = operations.get(id);
        if (!operation) return;
        operations.delete(id);
        discard(operation);
    }

    function storage(storage_namespace, key, method, value = null) {
        let args;
        try {
            const storage_key = 'dessendre:browser:' + JSON.stringify([decode(storage_namespace), decode(key)]);
            args = value === null ? [storage_key] : [storage_key, decode(value)];
        } catch (error) {
            return failure(error_code.invalid_argument, error_message(error));
        }
        return attempt(error_code.storage, () => globalThis.localStorage[method](...args));
    }

    async function read_body(response) {
        if (!response.body) return empty_bytes;
        const reader = response.body.getReader();
        let buffer = empty_bytes;
        let size = 0;
        try {
            for (;;) {
                const { done, value } = await reader.read();
                if (done) return buffer.subarray(0, size);
                const required = size + value.byteLength;
                if (required > max_http_bytes) return null;
                if (size === 0) {
                    buffer = value;
                } else {
                    if (required > buffer.byteLength) {
                        const capacity = Math.min(max_http_bytes, Math.max(required, buffer.byteLength * 2));
                        const expanded = new Uint8Array(capacity);
                        expanded.set(buffer.subarray(0, size));
                        buffer = expanded;
                    }
                    buffer.set(value, size);
                }
                size = required;
            }
        } finally {
            reader.releaseLock();
        }
    }

    function complete_http(operation, event) {
        if (operation.finished) return;
        operation.events.push({ event, bytes: 0 });
        finish(operation);
    }

    async function fetch_response(operation, request) {
        try {
            const response = await fetch(request);
            const body = await read_body(response);
            if (operation.finished) return;
            if (body === null) {
                complete_http(operation, error_event(error_code.limit_exceeded, 'HTTP response exceeds 8 MiB'));
                return;
            }
            operation.stop = null;
            complete_http(operation, {
                kind: event_kind.http_response, status: response.status,
                headers: Array.from(response.headers), body,
            });
        } catch (error) {
            complete_http(operation, error_event(error_code.network, error_message(error)));
        }
    }

    function start_http(url, method, header_views, body, credentials) {
        if (typeof globalThis.fetch !== 'function') {
            return failure(error_code.unavailable, 'Fetch is unavailable');
        }
        return start(operation => {
            const controller = new AbortController();
            const headers = new Headers();
            for (const [name, value] of header_views) headers.append(decode(name), decode(value));
            const request = new Request(decode(url), {
                method: decode(method), headers, body, credentials: decode(credentials), signal: controller.signal,
            });
            // Request copies a BufferSource body synchronously, so Wasm can reuse its buffer now.
            operation.stop = () => controller.abort();
            void fetch_response(operation, request);
        });
    }

    function open_event_stream(url, event_names, with_credentials) {
        if (typeof globalThis.EventSource !== 'function') {
            return failure(error_code.unavailable, 'EventSource is unavailable');
        }
        return start(operation => {
            const names = new Set(['message', ...event_names.map(decode)]);
            const source = new EventSource(decode(url), { withCredentials: with_credentials });
            const on_message = event => {
                // A server may call a message "open" or "error"; native notifications are not messages.
                if (!(event instanceof MessageEvent)) return;
                const { type: name, data, lastEventId: last_event_id } = event;
                queue(operation, { kind: event_kind.sse_message, name, data, last_event_id },
                      2 * (name.length + data.length + last_event_id.length));
            };
            operation.stop = () => {
                source.onopen = null;
                source.onerror = null;
                for (const name of names) source.removeEventListener(name, on_message);
                source.close();
            };
            source.onopen = event => {
                if (!(event instanceof MessageEvent)) queue(operation, { kind: event_kind.sse_opened });
            };
            source.onerror = event => {
                if (event instanceof MessageEvent) return;
                const reconnecting = source.readyState === EventSource.CONNECTING;
                queue(operation, { kind: event_kind.sse_disconnected, reconnecting });
                if (!reconnecting) finish(operation);
            };
            for (const name of names) source.addEventListener(name, on_message);
        });
    }

    function connect_websocket(url, protocols) {
        if (typeof globalThis.WebSocket !== 'function') {
            return failure(error_code.unavailable, 'WebSocket is unavailable');
        }
        return start(operation => {
            const socket = new WebSocket(decode(url), protocols.map(decode));
            operation.socket = socket;
            operation.stop = () => {
                socket.onopen = null;
                socket.onmessage = null;
                socket.onerror = null;
                socket.onclose = null;
                if (socket.readyState < WebSocket.CLOSING) socket.close();
            };
            socket.binaryType = 'arraybuffer';
            socket.onopen = () => queue(operation, { kind: event_kind.websocket_opened, protocol: socket.protocol },
                                       2 * socket.protocol.length);
            socket.onmessage = event => {
                if (typeof event.data === 'string') {
                    queue(operation, { kind: event_kind.websocket_text, text: event.data }, 2 * event.data.length);
                } else {
                    const bytes = new Uint8Array(event.data);
                    queue(operation, { kind: event_kind.websocket_binary, bytes }, bytes.byteLength);
                }
            };
            socket.onerror = () => queue(operation, error_event(error_code.network, 'WebSocket connection failed'));
            socket.onclose = event => {
                queue(operation, {
                    kind: event_kind.websocket_closed, code: event.code, reason: event.reason, clean: event.wasClean,
                }, 2 * event.reason.length);
                finish(operation);
            };
        });
    }

    function send_websocket(id, bytes, text) {
        const socket = operations.get(id)?.socket;
        if (!socket || socket.readyState !== WebSocket.OPEN) {
            return failure(error_code.invalid_state, 'WebSocket is not open');
        }
        if (bytes.byteLength > max_stream_bytes - socket.bufferedAmount) {
            return failure(error_code.limit_exceeded, 'WebSocket send buffer limit exceeded');
        }
        // WebSocket.send also copies BufferSource data before returning.
        return attempt(error_code.invalid_argument, () => socket.send(text ? decode(bytes) : bytes));
    }

    function close_websocket(id, code, reason) {
        if (!id) return failure(error_code.invalid_state, 'WebSocket has no connection');
        const socket = operations.get(id)?.socket;
        if (!socket) return success();
        return attempt(error_code.invalid_argument, () => socket.close(code, decode(reason)));
    }

    globalThis.DessendreBrowser = Object.freeze({
        storage_get: (storage_namespace, key) => storage(storage_namespace, key, 'getItem'),
        storage_set: (storage_namespace, key, value) => storage(storage_namespace, key, 'setItem', value),
        storage_erase: (storage_namespace, key) => storage(storage_namespace, key, 'removeItem'),
        start_http,
        open_event_stream,
        connect_websocket,
        send_websocket,
        close_websocket,
        poll,
        dispose,
    });
})();
