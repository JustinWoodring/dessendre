#pragma once

#include <fstream>
#include <string>
#include <utility>

// Read a packaged asset as bytes. An empty string means empty or unreadable.
[[nodiscard]] inline std::string readFileStr(const std::string& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        return {};
    }
    const std::streamoff byte_count = file.tellg();
    if (byte_count <= 0 || !std::in_range<std::string::size_type>(byte_count) ||
        !std::in_range<std::streamsize>(byte_count) ||
        static_cast<std::string::size_type>(byte_count) > std::string{}.max_size()) {
        return {};
    }
    if (!file.seekg(0)) {
        return {};
    }
    std::string contents(static_cast<std::string::size_type>(byte_count), '\0');
    if (!file.read(contents.data(), static_cast<std::streamsize>(byte_count))) {
        return {};
    }
    return contents;
}
