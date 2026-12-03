// content.cpp
#include "content.h"
#include "json.h"
#include <algorithm>
#include <dirent.h>
#include <set>

bool parseFrontMatter(const std::string& src, size_t& bodyStart, std::map<std::string, std::string>& kv){
    kv.clear(); bodyStart = 0;
    size_t p = 0;
    while (p < src.size() && (src[p] == '\n' || src[p] == '\r' || src[p] == ' ' || src[p] == '\t')) p++;
    const char* fence = nullptr;
    if (src.compare(p, 3, "+++") == 0) fence = "+++"; else if (src.compare(p, 3, "---") == 0) fence = "---";
    if (!fence) return false;
    p += 3;
    size_t end = src.find(fence, p);
    if (end == std::string::npos) return false;
    std::string section;
    auto trim = [](std::string s){ size_t i = s.find_first_not_of(" \t"); if (i == std::string::npos) return std::string(); size_t j = s.find_last_not_of(" \t"); return s.substr(i, j - i + 1); };
    size_t q = p;
    while (q < end){
        size_t e = src.find('\n', q); if (e == std::string::npos || e > end) e = end;
        std::string line = trim(src.substr(q, e - q)); q = e + 1;
        if (line.empty() || line[0] == '#') continue;
        if (line[0] == '[' && line.back() == ']'){ section = line.substr(1, line.size() - 2); continue; }
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim(line.substr(0, eq)), val = trim(line.substr(eq + 1));
        if (!section.empty()) key = section + "." + key;
        if (!val.empty() && val[0] == '"'){
            std::string out; bool esc = false;
            for (size_t i = 1; i < val.size(); i++){ char c = val[i]; if (esc){ out += c; esc = false; continue; } if (c == '\\'){ esc = true; continue; } if (c == '"') break; out += c; }
            val = out;
        } else if (!val.empty() && val[0] == '['){
            // an array, possibly across lines: gather until the closing bracket, keep the quoted items
            std::string arr = val;
            while (arr.find(']') == std::string::npos && q < end){ size_t e2 = src.find('\n', q); if (e2 == std::string::npos || e2 > end) e2 = end; arr += " " + src.substr(q, e2 - q); q = e2 + 1; }
            std::string out, cur; bool inq = false;
            for (size_t i = 1; i < arr.size(); i++){ char c = arr[i]; if (c == ']') break;
                if (c == '"'){ if (inq){ if (!cur.empty()){ if (!out.empty()) out += ", "; out += cur; cur.clear(); } inq = false; } else inq = true; continue; }
                if (inq) cur += c; }
            if (!cur.empty()){ if (!out.empty()) out += ", "; out += cur; }
            val = out;
        } else {
            size_t h = val.find('#'); if (h != std::string::npos) val = trim(val.substr(0, h));
            if (val.size() >= 2 && val.front() == '\'' && val.back() == '\'') val = val.substr(1, val.size() - 2);
        }
        if (!key.empty()) kv[key] = val;
    }
    bodyStart = end + 3;
    while (bodyStart < src.size() && (src[bodyStart] == '\n' || src[bodyStart] == '\r')) bodyStart++;
    return true;
}

std::string dateLabel(const std::string& iso){
    static const char* M[] = {"January","February","March","April","May","June","July","August","September","October","November","December"};
    if (iso.size() < 10) return iso;
    int y = atoi(iso.substr(0, 4).c_str()), m = atoi(iso.substr(5, 2).c_str());
    if (y <= 0 || m < 1 || m > 12) return iso;
    return std::string(M[m-1]) + " " + std::to_string(y);
}

static void collectMd(const std::string& dir, const std::string& rel, std::vector<std::string>& out){
    DIR* d = opendir(dir.c_str()); if (!d) return;
    std::vector<std::string> names;
    while (dirent* e = readdir(d)){ std::string n = e->d_name; if (n != "." && n != "..") names.push_back(n); }
    closedir(d);
    std::sort(names.begin(), names.end());
    for (auto& n : names){
        std::string sub = dir + "/" + n, r = rel.empty() ? n : rel + "/" + n;
        DIR* t = opendir(sub.c_str());
        if (t){ closedir(t); collectMd(sub, r, out); }
        else if (n.size() > 3 && n.compare(n.size() - 3, 3, ".md") == 0 && n != "_index.md") out.push_back(r);
    }
}

int loadMarkdown(const char* root, const MdSource* sources, int nsources, std::vector<MdEntry>& out){
    std::string rd(root);
    std::set<std::string> seen;
    for (auto& e : out) seen.insert(e.file);
    for (int s = 0; s < nsources; s++){
        std::vector<std::string> files;
        if (sources[s].recursive) collectMd(rd + "/" + sources[s].subdir, sources[s].subdir, files);
        else {
            DIR* d = opendir(rd.c_str()); if (!d) continue;
            while (dirent* e = readdir(d)){ std::string n = e->d_name; if (n.size() > 3 && n.compare(n.size()-3,3,".md") == 0) files.push_back(n); }
            closedir(d); std::sort(files.begin(), files.end());
        }
        for (auto& f : files){
            std::string src = readFileStr(rd + "/" + f);
            if (src.empty()) continue;
            MdEntry j; size_t body = 0;
            if (parseFrontMatter(src, body, j.meta)) j.body = src.substr(body); else j.body = src;
            std::string stem = f.substr(0, f.size() - 3), folder = stem;
            if (stem.size() > 6 && stem.compare(stem.size() - 6, 6, "/index") == 0) stem = stem.substr(0, stem.size() - 6);   // the entry's id drops /index; its images sit in that folder
            j.file = stem; j.kind = sources[s].kind;
            j.slug = stem.substr(stem.find_last_of('/') + 1);
            size_t ls = folder.find_last_of('/');
            j.dir = rd + (ls == std::string::npos ? "" : "/" + folder.substr(0, ls));
            j.title = j.meta.count("title") ? j.meta["title"] : j.slug;
            j.date = j.meta.count("date") ? j.meta["date"] : "";
            j.dateLabel = dateLabel(j.date);
            j.description = j.meta.count("description") ? j.meta["description"] : "";
            if (!seen.count(j.file)){ out.push_back(j); seen.insert(j.file); }
        }
    }
    return (int)out.size();
}

int loadRecords(const char* dir, std::vector<MdRecord>& out){
    DIR* d = opendir(dir); if (!d) return 0;
    std::vector<std::string> files;
    while (dirent* e = readdir(d)){ std::string n = e->d_name; if (n.size() > 3 && n.compare(n.size()-3,3,".md") == 0) files.push_back(n); }
    closedir(d); std::sort(files.begin(), files.end());
    for (auto& n : files){
        std::string src = readFileStr(std::string(dir) + "/" + n); if (src.empty()) continue;
        MdRecord r; size_t body = 0;
        r.body = parseFrontMatter(src, body, r.meta) ? src.substr(body) : src;
        r.file = n; r.id = r.meta.count("id") ? r.meta["id"] : n.substr(0, n.size() - 3);
        out.push_back(r);
    }
    return (int)out.size();
}
