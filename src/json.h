// json.h — a tiny, bounds-checked JSON reader (every lookup on a missing index returns a static null).
// Shared by the glTF loader, the light baker and the content manifests.
#pragma once
#include <string>
#include <vector>
#include <utility>
#include <cstring>
#include <cstdlib>
#include <cstdio>

struct J {
    struct Member;
    int t = 0; // 0 null 1 num 2 str 3 arr 4 obj 5 bool
    double num = 0; bool b = false; std::string s;
    std::vector<J> a; std::vector<Member> o;
    J* find(const char* k);
    const J* find(const char* k) const;
    J& at(size_t i);
    const J& at(size_t i) const;
    size_t size() const { return a.size(); }
    double numOr(const char* k, double d) const { const J* v = find(k); return (v && v->t == 1) ? v->num : d; }
    std::string strOr(const char* k, const char* d) const { const J* v = find(k); return (v && v->t == 2) ? v->s : d; }
};

// vector supports an incomplete element type; pair<string, J> instead needs J to be complete.
struct J::Member { std::string key; J value; };
inline J* J::find(const char* k){ for (auto& m : o) if (m.key == k) return &m.value; return nullptr; }
inline const J* J::find(const char* k) const { for (const auto& m : o) if (m.key == k) return &m.value; return nullptr; }
inline J& J::at(size_t i){ static J nullv; if (i >= a.size()) return nullv; return a[i]; }
inline const J& J::at(size_t i) const { static J nullv; if (i >= a.size()) return nullv; return a[i]; }

struct JParser {
    const char* p; const char* e;
    explicit JParser(const std::string& s) : p(s.data()), e(s.data() + s.size()) {}
    void ws(){ while (p < e && (*p==' '||*p=='\t'||*p=='\n'||*p=='\r')) p++; }
    bool lit(const char* l){ size_t n = std::strlen(l); if ((size_t)(e-p) < n || std::strncmp(p,l,n)) return false; p += n; return true; }
    J str(){ J v; v.t = 2; if (p < e && *p=='\"') p++;
        while (p < e && *p != '\"'){ if (*p=='\\'){ p++; if (p < e){ char c = *p; if (c=='n') v.s += '\n'; else if (c=='t') v.s += '\t'; else if (c=='u'){ p += 4; } else v.s += c; p++; } }
                                   else v.s += *p++; }
        if (p < e) p++; return v; }
    J num(){ J v; v.t = 1; char* q = nullptr; v.num = std::strtod(p, &q); p = q; return v; }
    J val(){
        J v; ws();
        if (p >= e) return v;
        if (*p=='{'){ v.t = 4; p++; ws(); if (p<e && *p=='}'){ p++; return v; }
            while (p < e){ ws(); J k = str(); ws(); if (p<e && *p==':') p++; v.o.push_back({std::move(k.s), val()}); ws();
                if (p<e && *p==',') p++; else break; }
            ws(); if (p<e && *p=='}') p++; return v; }
        if (*p=='['){ v.t = 3; p++; ws(); if (p<e && *p==']'){ p++; return v; }
            while (p < e){ v.a.push_back(val()); ws(); if (p<e && *p==',') p++; else break; }
            ws(); if (p<e && *p==']') p++; return v; }
        if (*p=='\"'){ v = str(); return v; }
        if (lit("true")){ v.t = 5; v.b = true; return v; }
        if (lit("false")){ v.t = 5; return v; }
        if (lit("null")) return v;
        return num();
    }
};
inline std::string readFileStr(const std::string& path){
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return {};
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    std::string s((size_t)n, 0);
    if (n) fread(s.data(), 1, (size_t)n, f);
    fclose(f); return s;
}
inline bool jsonParseFile(const std::string& path, J& out){
    std::string src = readFileStr(path);
    if (src.empty()) return false;
    JParser jp(src); out = jp.val(); return true;
}
