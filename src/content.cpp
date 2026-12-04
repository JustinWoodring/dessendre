// content.cpp
#include "content.h"
#include <algorithm>
#include <filesystem>
#include <set>
#include <utility>

namespace {

namespace fs = std::filesystem;

// Use relative paths for ordering and IDs. Do not follow directory symlinks: content
// packs may include links, but a loop or an outside directory must not grow the scan.
std::vector<fs::path> markdown_files(const fs::path& directory, bool recursive,
                                     bool include_section_indexes) {
    std::vector<fs::path> files;
    const auto collect = [&](auto iterator) {
        std::error_code error;
        for (; !error && iterator != decltype(iterator){}; iterator.increment(error)) {
            const fs::path& path = iterator->path();
            if (path.filename().native().size() <= 3 || path.extension() != ".md" ||
                (!include_section_indexes && path.filename() == "_index.md")) {
                continue;
            }
            std::error_code status_error;
            if (iterator->is_regular_file(status_error)) {
                files.push_back(path.lexically_relative(directory));
            }
        }
    };
    constexpr fs::directory_options options = fs::directory_options::skip_permission_denied;
    std::error_code error;
    if (recursive) {
        collect(fs::recursive_directory_iterator(directory, options, error));
    } else {
        collect(fs::directory_iterator(directory, options, error));
    }
    std::ranges::sort(files);
    return files;
}

std::string markdown_body(std::string contents, std::map<std::string, std::string>& metadata) {
    std::size_t body_start = 0;
    if (parseFrontMatter(contents, body_start, metadata)) {
        contents.erase(0, body_start);
    }
    return contents;
}

} // namespace

bool parseFrontMatter(const std::string& src, size_t& bodyStart,
                      std::map<std::string, std::string>& kv) {
    kv.clear();
    bodyStart = 0;
    size_t p = 0;
    while (p < src.size() && (src[p] == '\n' || src[p] == '\r' || src[p] == ' ' || src[p] == '\t'))
        p++;
    const char* fence = nullptr;
    if (src.compare(p, 3, "+++") == 0)
        fence = "+++";
    else if (src.compare(p, 3, "---") == 0)
        fence = "---";
    if (!fence)
        return false;
    p += 3;
    size_t end = src.find(fence, p);
    if (end == std::string::npos)
        return false;
    std::string section;
    auto trim = [](std::string s) {
        size_t i = s.find_first_not_of(" \t");
        if (i == std::string::npos)
            return std::string();
        size_t j = s.find_last_not_of(" \t");
        return s.substr(i, j - i + 1);
    };
    size_t q = p;
    while (q < end) {
        size_t e = src.find('\n', q);
        if (e == std::string::npos || e > end)
            e = end;
        std::string line = trim(src.substr(q, e - q));
        q = e + 1;
        if (line.empty() || line[0] == '#')
            continue;
        if (line[0] == '[' && line.back() == ']') {
            section = line.substr(1, line.size() - 2);
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        std::string key = trim(line.substr(0, eq)), val = trim(line.substr(eq + 1));
        if (!section.empty())
            key = section + "." + key;
        if (!val.empty() && val[0] == '"') {
            std::string out;
            bool esc = false;
            for (size_t i = 1; i < val.size(); i++) {
                char c = val[i];
                if (esc) {
                    out += c;
                    esc = false;
                    continue;
                }
                if (c == '\\') {
                    esc = true;
                    continue;
                }
                if (c == '"')
                    break;
                out += c;
            }
            val = out;
        } else if (!val.empty() && val[0] == '[') {
            // an array, possibly across lines: gather until the closing bracket, keep the quoted
            // items
            std::string arr = val;
            while (arr.find(']') == std::string::npos && q < end) {
                size_t e2 = src.find('\n', q);
                if (e2 == std::string::npos || e2 > end)
                    e2 = end;
                arr += " " + src.substr(q, e2 - q);
                q = e2 + 1;
            }
            std::string out, cur;
            bool inq = false;
            for (size_t i = 1; i < arr.size(); i++) {
                char c = arr[i];
                if (c == ']')
                    break;
                if (c == '"') {
                    if (inq) {
                        if (!cur.empty()) {
                            if (!out.empty())
                                out += ", ";
                            out += cur;
                            cur.clear();
                        }
                        inq = false;
                    } else
                        inq = true;
                    continue;
                }
                if (inq)
                    cur += c;
            }
            if (!cur.empty()) {
                if (!out.empty())
                    out += ", ";
                out += cur;
            }
            val = out;
        } else {
            size_t h = val.find('#');
            if (h != std::string::npos)
                val = trim(val.substr(0, h));
            if (val.size() >= 2 && val.front() == '\'' && val.back() == '\'')
                val = val.substr(1, val.size() - 2);
        }
        if (!key.empty())
            kv[key] = val;
    }
    bodyStart = end + 3;
    while (bodyStart < src.size() && (src[bodyStart] == '\n' || src[bodyStart] == '\r'))
        bodyStart++;
    return true;
}

std::string dateLabel(const std::string& iso) {
    static const char* M[] = {"January",   "February", "March",    "April",
                              "May",       "June",     "July",     "August",
                              "September", "October",  "November", "December"};
    if (iso.size() < 10)
        return iso;
    int y = atoi(iso.substr(0, 4).c_str()), m = atoi(iso.substr(5, 2).c_str());
    if (y <= 0 || m < 1 || m > 12)
        return iso;
    return std::string(M[m - 1]) + " " + std::to_string(y);
}

std::size_t loadMarkdown(std::string_view root, std::span<const MdSource> sources,
                         std::vector<MdEntry>& entries) {
    const fs::path root_directory{root};
    std::set<std::string> loaded_ids;
    for (const MdEntry& entry : entries) {
        loaded_ids.insert(entry.file);
    }
    for (const MdSource& source : sources) {
        const fs::path source_directory = root_directory / source.subdir;
        for (const fs::path& relative_path :
             markdown_files(source_directory, source.recursive, false)) {
            const fs::path file = source_directory / relative_path;
            fs::path entry_path = fs::path{source.subdir} / relative_path;
            entry_path.replace_extension();
            if (entry_path.filename() == "index" && entry_path.has_parent_path()) {
                entry_path = entry_path.parent_path();
            }
            std::string id = entry_path.generic_string();
            if (loaded_ids.contains(id)) {
                continue;
            }
            std::string contents = readFileStr(file.string());
            if (contents.empty()) {
                continue;
            }
            loaded_ids.insert(id);
            MdEntry entry;
            entry.file = std::move(id);
            entry.slug = entry_path.filename().string();
            entry.kind = source.kind;
            entry.dir = file.parent_path().string();
            entry.body = markdown_body(std::move(contents), entry.meta);
            const auto field = [&](const char* key, std::string_view fallback = {}) -> std::string {
                const auto metadata = entry.meta.find(key);
                return metadata != entry.meta.end() ? metadata->second : std::string{fallback};
            };
            entry.title = field("title", entry.slug);
            entry.date = field("date");
            entry.dateLabel = dateLabel(entry.date);
            entry.description = field("description");
            entries.push_back(std::move(entry));
        }
    }
    return entries.size();
}

std::size_t loadRecords(std::string_view directory, std::vector<MdRecord>& records) {
    const fs::path root_directory{directory};
    for (const fs::path& relative_path : markdown_files(root_directory, false, true)) {
        std::string contents = readFileStr((root_directory / relative_path).string());
        if (contents.empty()) {
            continue;
        }
        MdRecord record;
        record.file = relative_path.string();
        record.body = markdown_body(std::move(contents), record.meta);
        const auto id = record.meta.find("id");
        record.id = id != record.meta.end() ? id->second : relative_path.stem().string();
        records.push_back(std::move(record));
    }
    return records.size();
}
