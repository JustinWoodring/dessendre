// content.h — markdown with front matter, and the loader that turns a folder of .md files into
// entries. Nothing here knows what the files are about; a world decides which subfolder is which
// kind.
#pragma once
#include "json.h"
#include <span>
#include <string_view>
#include <sstream>
#include <string>
#include <cctype>
#include <vector>
#include <map>

// Zola/Hugo-style front matter ("key = \"value\"", [sections], ["a", "b"] arrays) between +++ or
// --- fences. On success bodyStart is the offset of the body and kv holds the keys (section keys as
// "section.key").
bool parseFrontMatter(const std::string& src, size_t& bodyStart,
                      std::map<std::string, std::string>& kv);
// "2026-05-23" → "May 2026"
std::string dateLabel(const std::string& iso);

struct MdEntry {
    std::string file; // id: the path under the source folder without ".md" (a folder's index.md is
                      // the folder)
    std::string slug, kind, title, date, dateLabel, description, dir, body;
    std::map<std::string, std::string> meta;
};
struct MdSource {
    const char* subdir;
    const char* kind;
    bool recursive;
};
// Append .md entries under each root/subdir, sorted by path within the source. First ID wins.
std::size_t loadMarkdown(std::string_view root, std::span<const MdSource> sources,
                         std::vector<MdEntry>& entries);

struct MdRecord {
    std::string id, file, body;
    std::map<std::string, std::string> meta;
};
// every .md in a folder as a front-matter record (id = the file name without .md)
std::size_t loadRecords(std::string_view directory, std::vector<MdRecord>& records);

// ---------------- small text helpers (shared by the persona parser and the runtime)
inline std::string trimStr(std::string s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a]))
        a++;
    while (b > a && std::isspace((unsigned char)s[b - 1]))
        b--;
    return s.substr(a, b - a);
}
inline std::vector<std::string> splitStr(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    std::istringstream in(s);
    while (std::getline(in, cur, sep))
        out.push_back(trimStr(cur));
    return out;
}
// every "…" inside a line, in order
inline std::vector<std::string> quotedStrs(const std::string& s) {
    std::vector<std::string> out;
    size_t p = 0;
    while ((p = s.find('"', p)) != std::string::npos) {
        size_t q = s.find('"', p + 1);
        if (q == std::string::npos)
            break;
        out.push_back(s.substr(p + 1, q - p - 1));
        p = q + 1;
    }
    return out;
}
