// runtime.cpp — Dessendre's host: the WebGL2 context, the player, the loop, the overlays, the guide's
// voice and the clerk. A world supplies dessendreWorld() (world.h); everything about the place is its own.
#include <emscripten.h>
#include <emscripten/html5.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>
#include <dessendre/dessendre.h>
#include "render.h"
#include "gltf_gl.h"
#include "bridge.h"

extern "C" void close_overlay();

static World& W = dessendreWorld();
static Renderer R;
static std::vector<GModel> g_models;
static std::vector<GInstance> g_ginst;
static std::vector<int> g_deferredModels;
static size_t g_staticColliders = 0;
static bool g_deferredPending = false, g_aniso = false;
static bool deferredAssetsPending(){ return g_deferredPending; }
static MeshBuilder g_dyn;
static Grade g_grade, g_gradeHi;
static ProbeAtlas g_atlas;
static int g_dynVerts = 0;                 // the last frame's dynamic mesh, for debug_info

struct Player {
    V3 pos, eye;
    float yaw = 0, pitch = 0, stepPhase = .45f;
    int seat = -1;
    bool seated() const { return seat >= 0; }
};
static Player P;
enum Overlay { OV_NONE = 0, OV_JOURNAL, OV_INDEX, OV_EXAMINE, OV_CURATOR, OV_END, OV_PANEL };
static int g_overlay = OV_NONE;
static bool g_started = false, g_lite = false, g_reducedMotion = false, g_readAllSaid = false;
static double g_last = 0, g_now = 0, g_greetAt = -1, g_fpsT = 0, g_audioListenerAt = 0, g_lastRender = 0;
static const char* g_arrival_line = nullptr; // points into the world's loaded persona
static float g_visualTime = 0.f;
enum Quality { QUALITY_AUTO, QUALITY_HIGH, QUALITY_LOW };
static Quality g_quality = QUALITY_AUTO;
static constexpr double QUALITY_SCALE[] = {1.0, .85, .72, .60};
static constexpr int LOW_TIER = (int)std::size(QUALITY_SCALE) - 1;
static int g_autoTier = 0, g_autoFrames = 0, g_autoSlow = 0, g_autoFast = 0;
static double g_autoTime = 0;
static double g_guideReplyAt = -1;
static int g_zone = -1, g_hover = -1, g_frames = 0, g_fps = 0;
static int g_skippedFrames = 0;
static bool g_forceRedraw = true;
static float g_lastFrameMs = 0.f, g_lastTickMs = 0.f, g_lastDynMs = 0.f;
static float g_baseIntensity[MAX_LIGHTS];
static std::set<std::string> g_enterSaid;
static Host& g_host();
static void setLiteOn(bool on);
static void onResizeNow();
static void clearInput();
static void syncAccess(){ jb_access_state(g_started, g_overlay != OV_NONE, P.seated()); }

// ------------------------------------------------------------------ text
static std::string jstr(const std::string& s){
    std::string o = "\"";
    for (unsigned char c : s){
        switch (c){
            case '"': o += "\\\""; break; case '\\': o += "\\\\"; break; case '\n': o += "\\n"; break; case '\r': break; case '\t': o += "\\t"; break;
            default: if (c < 0x20){ char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; } else o += (char)c;
        }
    }
    return o + "\"";
}
static std::string kv(const char* k, const std::string& v){ return jstr(k) + ":" + jstr(v) + ","; }
static std::string lower(std::string s){ for (auto& c : s) c = (char)std::tolower((unsigned char)c); return s; }
static std::string stripMd(std::string s){
    auto eraseAll = [&](const std::string& a, const std::string& b){ size_t p; while ((p = s.find(a)) != std::string::npos) s.replace(p, a.size(), b); };
    eraseAll("**", ""); eraseAll("`", "");
    for (size_t p; (p = s.find("[")) != std::string::npos;){ size_t q = s.find(']', p); if (q == std::string::npos) break; s.erase(q); s.erase(p); }
    for (size_t p; (p = s.find("](")) != std::string::npos;){ size_t q = s.find(')', p); if (q == std::string::npos) break; s.erase(p, q - p + 1); }
    return trimStr(s);
}
static std::vector<std::string> words(const std::string& s){
    static const std::set<std::string> STOP = {"the","a","an","of","to","in","on","is","am","are","was","and","or","it","he","his","for","with","that","this","what","how","why","who",
        "do","does","you","me","i","about","can","tell","please","some","any","at","by","as","be","from","but","not","have","has","one","all","your","my","we","they","there","which",
        "when","where","read","something","writing","say","much","more","than","then","so","if","into","just","also","up","out","no","yes","it's","its","their","them","has","had","will","would"};
    std::vector<std::string> out; std::string cur;
    // a stop word is dropped before its plural "s" comes off as well, so "this" and "does" never become terms
    auto push = [&]{ if (cur.size() >= 2){ std::string w = lower(cur); if (!STOP.count(w)){ if (w.size() > 3 && w.back() == 's' && !w.ends_with("us")) w.pop_back(); if (!STOP.count(w)) out.push_back(w); } } cur.clear(); };
    for (unsigned char c : s){ if (std::isalnum(c)) cur += (char)c; else push(); }
    push(); return out;
}
// every "…" inside a line, in order

static const char* line(const char* key, const char* fallback){
    auto it = W.persona.lines.find(key); const char* s = it == W.persona.lines.end() ? fallback : it->second.c_str();
    return s ? s : "";
}

// ------------------------------------------------------------------ overlays
static void openOverlay(int kind){
    g_overlay = kind;
    g_forceRedraw = true;
    clearInput(); g_hover = -1; jb_prompt(nullptr, nullptr, 0);
    syncAccess();
}
static bool openPanel(const char* id){
    if (g_overlay != OV_NONE || !id || !jb_panel_open(id)) return false;
    openOverlay(OV_PANEL);
    return true;
}
static void say(const std::string& text, bool speak){
    if (g_overlay == OV_CURATOR && !text.empty()) g_guideReplyAt = g_now;
    std::string j = std::string("{") + kv("who", "curator") + kv("text", text) + (speak ? "\"speak\":true}" : "\"speak\":false}");
    jb_curator_say(j.c_str());
}
static void openJournal(int i){
    if (i < 0 || i >= (int)W.entries.size()) return;
    const MdEntry& e = W.entries[i];
    std::string j = "{" + kv("file", e.file) + kv("title", e.title) + kv("kind", e.kind) + kv("date", e.date) + kv("description", e.description) + kv("md", e.body) + kv("dir", e.dir)
                  + std::string("\"read\":") + (W.readEntries[i] ? "true" : "false") + "}";
    if (g_overlay == OV_CURATOR) jb_curator_close();
    openOverlay(OV_JOURNAL); jb_page_turn(); jb_open_journal(j.c_str());
}
static void openArchive(){
    std::string j = "[";
    for (auto& sh : W.shelves){
        j += std::string("{\"label\":") + jstr(sh.second) + ",\"kind\":" + jstr(sh.first) + ",\"entries\":[";
        bool first = true;
        for (size_t i = 0; i < W.entries.size(); i++){ const MdEntry& e = W.entries[i]; if (e.kind != sh.first) continue;
            if (!first) j += ","; first = false;
            j += "{" + kv("file", e.file) + kv("title", e.title) + kv("date", e.date) + std::string("\"read\":") + (W.readEntries[i] ? "true" : "false") + "}"; }
        j += "]},";
    }
    if (!j.empty() && j.back() == ',') j.pop_back();
    j += "]";
    openOverlay(OV_INDEX); jb_page_turn(); jb_open_index(j.c_str());
}
static void examine(int h){
    if (h < 0 || h >= (int)W.exhibits.size()) return;
    const Exhibit& E = W.exhibits[h];
    std::string links = "[";
    for (size_t i = 0; i < E.links.size(); i++){ if (i) links += ","; links += std::string("{\"label\":") + jstr(E.links[i].first) + ",\"href\":" + jstr(E.links[i].second) + "}"; }
    links += "]";
    std::string j = "{" + kv("title", E.title) + kv("subtitle", E.subtitle) + kv("image", E.image) + kv("caption", E.caption) + kv("md", E.md) + "\"links\":" + links + "}";
    openOverlay(OV_EXAMINE); jb_page_turn(); jb_examine(j.c_str());
    if (!E.speak.empty()) say(E.speak, true);
    else if (!E.lineKey.empty()) say(line(E.lineKey.c_str(), ""), false);
}
static std::string zoneKey(int z){ return z >= 0 && z < W.nZones ? W.zones[z].key : (W.nZones > 0 ? W.zones[0].key : ""); }
static void openCurator(){
    auto it = W.persona.suggestions.find(zoneKey(g_zone)); if (it == W.persona.suggestions.end() && !W.persona.suggestions.empty()) it = W.persona.suggestions.begin();
    std::string s = it == W.persona.suggestions.end() ? "" : std::string(jstr(it->second[0]) + "," + jstr(it->second[1]) + "," + jstr(it->second[2]));
    std::string j = "{\"suggestions\":[" + s + "],\"hint\":\"Back or Esc closes the conversation\"}";
    if (g_overlay != OV_CURATOR) g_guideReplyAt = -1;
    openOverlay(OV_CURATOR); jb_curator_open(j.c_str());
}
static void sleepCard(){
    std::string links = "[";
    for (size_t i = 0; i < W.persona.cards.size(); i++){ if (i) links += ","; links += std::string("{\"label\":") + jstr(W.persona.cards[i].first) + ",\"href\":" + jstr(W.persona.cards[i].second) + "}"; }
    links += "]";
    std::string j = "{" + kv("name", W.persona.endName) + kv("thesis", line("thesis", "")) + kv("html", std::string("<p>") + line("end_card", "") + "</p>") + "\"links\":" + links + "}";
    openOverlay(OV_END); jb_end_card(j.c_str()); say(line("sleep", "Sleep now."), true);
}

// ------------------------------------------------------------------ the clerk: retrieval over the world's text
struct ClerkDoc {
    std::string id, title, text;
    int entry, exhibit;
    enum Kind { Record, Current, Archived } kind = Record;
    std::vector<std::string> titleWords, textWords;
};
static std::vector<ClerkDoc> g_docs;
static void buildDocs(){
    g_docs.clear();
    for (size_t i = 0; i < W.entries.size(); i++){ const MdEntry& e = W.entries[i]; ClerkDoc d; d.id = e.file; d.title = e.title; d.entry = (int)i; d.exhibit = -1;
        d.text = e.title + ". " + e.description + ". " + e.body; g_docs.push_back(d); }
    for (size_t i = 0; i < W.exhibits.size(); i++){ const Exhibit& E = W.exhibits[i]; ClerkDoc d; d.id = E.id; d.title = E.title; d.entry = -1; d.exhibit = (int)i;
        d.text = E.title + ". " + E.subtitle + " " + E.caption + " " + stripMd(E.md); g_docs.push_back(d); }
    // the brief's prose paragraphs: the house, the keeper, the work
    std::istringstream in(W.persona.brief); std::string ln, para;
    auto flush = [&]{ if (para.size() > 40){ ClerkDoc d; d.id = "house"; d.title = "the house"; d.entry = -1; d.exhibit = -1; d.text = stripMd(para); g_docs.push_back(d); } para.clear(); };
    while (std::getline(in, ln)){ if (ln.empty()){ flush(); continue; } if (ln[0] == '#'){ flush(); continue; } para += ln; para += ' '; }
    flush();
    auto projects = [&](ClerkDoc::Kind kind, const std::string& source){
        std::istringstream items(source);
        while (std::getline(items,ln)){
            if (ln.rfind("- ",0) != 0) continue;
            const size_t sep = ln.find(" — ");
            if (sep == std::string::npos) continue;
            g_docs.push_back({"",trimStr(ln.substr(2,sep-2)),stripMd(ln.substr(sep+5)),-1,-1,kind});
        }
    };
    projects(ClerkDoc::Current,W.persona.currentWork);
    projects(ClerkDoc::Archived,W.persona.archivedWork);
    for (auto& d : g_docs){
        d.titleWords = words(d.title);
        d.textWords = words(d.text);
    }
}
static std::vector<std::string> sentences(const std::string& text){
    std::vector<std::string> sent; std::string cur;
    for (size_t k = 0; k < text.size(); k++){ cur += text[k]; if ((text[k] == '.' || text[k] == '?' || text[k] == '!') && (k + 1 == text.size() || text[k+1] == ' ') && cur.size() > 20){ sent.push_back(cur); cur.clear(); } }
    if (cur.size() > 20) sent.push_back(cur);
    return sent;
}
// the first paragraph of the brief holding the needle, or -1
static int brief_paragraph(const std::string& needle){
    for (size_t i = 0; i < g_docs.size(); i++) if (g_docs[i].id == "house" && lower(g_docs[i].text).find(lower(needle)) != std::string::npos) return (int)i;
    return -1;
}
// a "From the brief" rule takes a question holding every word of its all-of list, or one word of its any-of list
static bool faq_matches(const Persona::Faq& f, const std::string& lq){
    bool ok = true; for (auto& w : f.allOf) ok = ok && lq.find(w) != std::string::npos;
    bool any = f.anyOf.empty(); for (auto& w : f.anyOf) any = any || lq.find(w) != std::string::npos;
    return ok && any;
}
// the paragraph a "From the brief" rule sends this question to, or -1
static int briefed_paragraph(const std::string& question){
    const std::string lq = lower(question);
    for (auto& f : W.persona.faqs){
        if (!faq_matches(f, lq)) continue;
        const int i = brief_paragraph(f.needle);
        if (i >= 0) return i;
    }
    return -1;
}
// a paragraph's opening sentence, with the one after it while both fit a record's length
static std::string lead_quote(const ClerkDoc& d){
    const std::vector<std::string> s = sentences(d.text);
    if (s.empty()) return d.text;
    return s.size() > 1 && s[0].size() + 1 + s[1].size() <= 420 ? s[0] + " " + s[1] : s[0];
}
// the brief's opening paragraph, where the house introduces itself, or -1
static int opening_paragraph(){
    for (size_t i = 0; i < g_docs.size(); i++) if (g_docs[i].id == "house") return (int)i;
    return -1;
}
// whether the question uses this word on its own
static bool says_word(const std::string& lq, const char* word){
    const size_t n = std::strlen(word);
    for (size_t i = lq.find(word); i != std::string::npos; i = lq.find(word, i + n)){
        const bool left = i == 0 || !std::isalnum(static_cast<unsigned char>(lq[i - 1]));
        const bool right = i + n >= lq.size() || !std::isalnum(static_cast<unsigned char>(lq[i + n]));
        if (left && right) return true;
    }
    return false;
}
// a question about whatever is in view: "What is this?" has no words of its own, "What am I looking at?" says so
static bool asks_in_view(const std::string& lq, const std::vector<std::string>& terms){
    return terms.empty() || lq.find("looking") != std::string::npos;
}
// a question that points at something: "Who wrote this?"
static bool points_at_view(const std::string& lq){
    return says_word(lq, "this") || says_word(lq, "that") || says_word(lq, "it") || says_word(lq, "here");
}
// a paragraph of the brief quoted in its first two sentences and credited
static bool quote_paragraph(int i, const std::string& credit){
    if (i < 0) return false;
    const std::vector<std::string> s = sentences(g_docs[i].text); const std::string quote = s.size() > 1 ? s[0] + " " + s[1] : (s.empty() ? g_docs[i].text : s[0]);
    say("“" + quote + "” — " + credit + ".", true); return true;
}
// a paragraph of the brief holding the needle, quoted in its first two sentences and credited
static bool fromBrief(const std::string& needle, const std::string& credit){
    return quote_paragraph(brief_paragraph(needle), credit);
}

// Keep source order for equal matches. The clerk needs one hit; the small model gets the best few.
template <size_t count>
static void findSources(const std::vector<std::string>& terms, int (&hits)[count]){
    double scores[count] = {};
    std::fill(hits, hits + count, -1);
    if (terms.empty()) return;
    for (size_t i = 0; i < g_docs.size(); i++){
        const auto& d = g_docs[i];
        double score = 0;
        for (const auto& term : terms){
            const auto inTitle = std::count(d.titleWords.begin(),d.titleWords.end(),term);
            const auto inText = std::count(d.textWords.begin(),d.textWords.end(),term);
            if (inTitle || inText) score += (inTitle ? (d.kind == ClerkDoc::Record ? 5.0 : 8.0) : 0.0) + std::log1p(std::min<double>(inText,3));
        }
        for (size_t j = 0; score >= 0.3 && j < count; j++){
            if (score <= scores[j]) continue;
            for (size_t k = count - 1; k > j; k--){ scores[k] = scores[k-1]; hits[k] = hits[k-1]; }
            scores[j] = score; hits[j] = (int)i; break;
        }
    }
}

static std::string sourceQuote(const ClerkDoc& d, const std::vector<std::string>& terms){
    auto sent = sentences(stripMd(d.text));
    int best = -1; size_t bestScore = 0;
    for (size_t i = 0; i < sent.size(); i++){
        const auto w = words(sent[i]);
        size_t score = 0;
        for (const auto& term : terms) score += std::count(w.begin(), w.end(), term);
        if (score > bestScore){ best = (int)i; bestScore = score; }
    }
    std::string quote = best >= 0 ? std::move(sent[best]) : (sent.empty() ? "" : std::move(sent.front()));
    if (best >= 0 && quote.size() < 100 && (size_t)best + 1 < sent.size()) quote += " " + sent[best+1];
    if (quote.size() > 420){
        size_t cut = 420;
        while ((static_cast<unsigned char>(quote[cut]) & 0xc0) == 0x80) cut--;
        quote.resize(cut);
        quote += "…";
    }
    return trimStr(quote);
}

// an interaction's label as plain words: the key hint, the tag and the non-breaking spaces it is drawn with removed
static std::string plain_label(const std::string& label){
    std::string out;
    for (size_t i = 0; i < label.size();){
        if (label.compare(i, 8, "<b>E</b>") == 0){ i += 8; continue; }
        if (label.compare(i, 3, "<b>") == 0){ i += 3; continue; }
        if (label.compare(i, 4, "</b>") == 0){ i += 4; continue; }
        if (label.compare(i, 6, "&nbsp;") == 0){ i += 6; if (!out.empty() && out.back() != ' ') out += ' '; continue; }
        if (label[i] == ' ' && (out.empty() || out.back() == ' ')){ i++; continue; }
        out += label[i++];
    }
    if (out.starts_with("· ")) out.erase(0, 2);
    return trimStr(out);
}
// the words of whatever the visitor is looking at, none when nothing is in view
static std::vector<std::string> looked_at_terms(){
    if (g_hover < 0 || g_hover >= (int)W.inters.size()) return {};
    return words(plain_label(W.inters[g_hover].label));
}
// the record that best matches what the visitor is looking at, or -1
static int looked_at_source(const std::vector<std::string>& look_terms){
    if (look_terms.empty()) return -1;
    int hit[1];
    findSources(look_terms, hit);
    return hit[0];
}

static std::string currentOverview(){
    const auto& brief = W.persona.currentWork;
    return trimStr(brief.substr(0,brief.find("\n- ")));
}
static bool asksCurrentOverview(const std::string& s){
    return s.find("working on?") != std::string::npos || s.find("working on right now") != std::string::npos ||
        s.find("building now") != std::string::npos || s.find("current work") != std::string::npos ||
        s.find("doing these days") != std::string::npos || s.find("up to lately") != std::string::npos ||
        s.find("latest project") != std::string::npos || s.ends_with("working on");
}
static std::string projectStatus(const std::vector<std::string>& terms){
    const bool status = std::any_of(terms.begin(),terms.end(),[](const std::string& word){
        return word=="active" || word=="archived" || word=="status" || word=="abandoned" ||
               word=="maintained" || word=="still" || word=="ongoing";
    });
    if (!status) return {};
    std::string answer;
    for (const auto& d : g_docs){
        if (d.kind == ClerkDoc::Record || d.titleWords.size() != 1) continue;
        if (std::find(terms.begin(),terms.end(),d.titleWords.front()) == terms.end()) continue;
        if (!answer.empty()) answer += ' ';
        answer += d.text;
    }
    return answer;
}
static bool wantsEntry(const std::string& q);
static void clerkAnswer(const std::string& q){
    std::vector<std::string> qw = words(q);
    std::string lq = lower(q);
    const auto status = projectStatus(qw);
    if (!status.empty()){ say(status, true); return; }
    if (asksCurrentOverview(lq)){
        const auto overview = currentOverview();
        if (!overview.empty()){ say(overview,true); return; }
    }
    if (qw.empty() && (lq.find("read") != std::string::npos || lq.find("something") != std::string::npos)){   // "Read me something": the first page not yet read
        for (size_t i = 0; i < W.entries.size(); i++) if (!W.readEntries[i]){
            openJournal((int)i); say(std::string(line("read", "")) + " “" + W.entries[i].title + "”.", true); return; }
        say(line("read_all", ""), true); return;
    }
    for (auto& f : W.persona.faqs)                                                       // the questions the house answers from its brief
        if (faq_matches(f, lq) && fromBrief(f.needle, f.credit)) return;
    const bool about_look = asks_in_view(lq, qw);                                           // "What is this?" asks about whatever is in view
    const std::vector<std::string> look_terms = about_look ? looked_at_terms() : std::vector<std::string>();
    const int looked_at = about_look ? looked_at_source(look_terms) : -1;
    if (qw.empty() && looked_at < 0){                                                       // "What is this?" with nothing in view is about the house itself
        if (!points_at_view(lq) || !quote_paragraph(opening_paragraph(), "the house")) say(line("ask", ""), true);
        return;
    }
    int hits[1];
    findSources(qw, hits);
    if (looked_at >= 0) hits[0] = looked_at;
    if (hits[0] < 0){ say(line("unknown", "That, I can't tell you; it isn't in the house."), true); return; }
    const ClerkDoc& d = g_docs[hits[0]];
    std::string ans = "“" + sourceQuote(d, looked_at >= 0 ? look_terms : qw) + "” — " + (d.entry >= 0 || d.exhibit >= 0 ? "from " : "") + d.title + ".";
    if (wantsEntry(q)){
        if (d.entry >= 0){ openJournal(d.entry); ans += std::string(" ") + line("opened", ""); }
        else if (d.exhibit >= 0) examine(d.exhibit);
    }
    say(ans, true);
}

// ------------------------------------------------------------------ the conversation
static std::string roomName(){ return g_zone >= 0 && g_zone < W.nZones ? W.zones[g_zone].label : ""; }
// where the visitor is, and, for a question that is about it, what they are looking at
static std::string contextLine(bool with_look){
    std::string c = "The visitor is in " + roomName() + ".";
    if (with_look && g_hover >= 0 && g_hover < (int)W.inters.size()) c += " They are looking at: " + plain_label(W.inters[g_hover].label) + ".";
    return c;
}

static const char* exhibitRoom(int exhibit){
    if (!W.zoneAt) return nullptr;
    for (const auto& it : W.inters){
        if (it.type != AC_EXAMINE || it.arg != exhibit) continue;
        int z = W.zoneAt({(it.x0 + it.x1)*.5f, (it.y0 + it.y1)*.5f, (it.z0 + it.z1)*.5f});
        if (z >= 0 && z < W.nZones) return W.zones[z].label.c_str();
    }
    return nullptr;
}
struct ChatTurn { std::string question, reply; };
static std::deque<ChatTurn> g_chatHistory;
static std::string g_lastQuestion;

static std::string chat_excerpt(std::string_view text){
    size_t end = std::min<size_t>(text.size(), 480);
    while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xc0) == 0x80) --end;
    return std::string(text.substr(0, end));
}

static std::string chat_history_json(){
    std::string history = "[";
    for (const auto& turn : g_chatHistory){
        if (history.size() > 1) history += ',';
        history += "{\"role\":\"user\",\"content\":" + jstr(turn.question) +
            "},{\"role\":\"assistant\",\"content\":" + jstr(turn.reply) + "}";
    }
    history += ']';
    return history;
}
static int g_lastChat = 0;
static bool wantsEntry(const std::string& q){
    const std::string s = lower(q);
    auto has = [&](const char* word){
        const size_t n = std::strlen(word);
        for (size_t i = s.find(word); i != std::string::npos; i = s.find(word,i+n)){
            const auto letter = [&](size_t k){ return std::isalnum(static_cast<unsigned char>(s[k])); };
            if ((i == 0 || !letter(i-1)) && (i+n == s.size() || !letter(i+n))) return true;
        }
        return false;
    };
    return !has("where") && !has("which room") &&
        (has("open") || has("read") || has("show me"));
}
// Reframe self-identification as a character introduction, still generated by the model.
static bool asks_guide_identity(const std::string& question){
    const auto last = question.find_last_not_of(" \t\r\n?!.");
    if (last == std::string::npos) return false;
    std::string_view q(question.data(), last + 1);
    if (q == "who are you" || q == "what are you" || q == "who are you really" ||
        q == "what are you really" || q.ends_with("tell me who you are") ||
        q == "what's your name" || q == "what is your name") return true;
    constexpr std::string_view types[] = {"model", "language model", "large language model", "ai model", "llm",
        "lfm", "ai", "bot", "chatbot", "robot", "human", "person", "real person", "software"};
    if (q.starts_with("are you ") || q.starts_with("aren't you ") || q.starts_with("you're ")){
        q.remove_prefix(q.find(' ') + 1);
        if (q.starts_with("you ")) q.remove_prefix(4);
        while (true){
            const auto word = q.substr(0, q.find(' '));
            if (word != "really" && word != "actually" && word != "just" && word != "a" && word != "an") break;
            q.remove_prefix(std::min(q.size(), word.size() + 1));
        }
        q = q.substr(0, q.find(" or "));
        return std::ranges::find(types, q) != std::end(types);
    }
    return q.find("model are you") != q.npos || q.find("llm are you") != q.npos ||
        q.find("ai are you") != q.npos || q.find("model do you use") != q.npos ||
        q.find("model powers you") != q.npos || q == "what is your model" || q == "what's your model";
}

extern "C" void chat_submit(const char* text){
    if (!text) return;
    std::string q(text);
    const std::string lq = lower(q);
    const bool about_guide = asks_guide_identity(lq);
    const bool open = !about_guide && wantsEntry(q);
    std::string sys = "You are "+W.persona.name+", keeper of this house. Stay in character. "
        "For questions about yourself, speak as the guide: give your name and what you do here. "
        "Answer the latest question in English, usually in one or two short sentences, at most 45 words. "
        "Use the conversation to follow the visitor's meaning, and the house records for facts about the house and keeper. "
        "Current and archived project notes take precedence over older writing. If the records don't answer a factual question, say so. "
        "For directions, use the destination in the records, not the visitor's current room or a file id.\n";
    if (!W.persona.character.empty()) sys += "Your character: " + W.persona.character + "\n";
    if (open) sys += "End with [read: exact file id] for the requested journal entry, only if it is among the journal file ids.\n";
    if (asksCurrentOverview(lq)){
        const auto overview = currentOverview();
        if (!overview.empty()) sys += "Current work overview: " + overview + "\n";
    }
    if (!about_guide){
        auto terms = words(q);
        const bool points_back = !g_chatHistory.empty() && (lq.starts_with("and ") || lq.starts_with("tell me more") ||
            (terms.size() <= 4 && (says_word(lq, "it") || says_word(lq, "its") || says_word(lq, "that"))));
        if (points_back){
            for (auto& term : words(g_chatHistory.back().question))
                if (std::ranges::find(terms, term) == terms.end()) terms.push_back(std::move(term));
        }
        const auto look_terms = looked_at_terms();
        const int looked_at = looked_at_source(look_terms);
        const bool about_view = !points_back && asks_in_view(lq, terms);
        const bool points_at = !points_back && points_at_view(lq);
        sys += contextLine(about_view || points_at)+"\n";
        const std::vector<std::string>& query = about_view && looked_at >= 0 ? look_terms : terms;
        int briefed = briefed_paragraph(q);                      // the author's routing: a "From the brief" paragraph leads
        int hits[3];
        findSources(query, hits);
        int shown[3] = {-1, -1, -1};
        int count = 0;
        const auto listed = [&](int hit){ return std::find(shown, shown + count, hit) != shown + count; };
        const auto add = [&](int hit){ if (hit >= 0 && count < 3 && !listed(hit)) shown[count++] = hit; };
        if (about_view) add(looked_at);
        add(briefed);
        if (!about_view && points_at) add(looked_at);              // "Who wrote this?": the thing pointed at, after the author's routing
        for (int hit : hits) add(hit);
        if (count == 0 && !points_back && terms.empty() && points_at){ briefed = opening_paragraph(); add(briefed); }   // with nothing in view, "What is this?" is about the house
        std::string ids;                                         // the journal entries among the records, for a [read: …] tag
        for (int k = 0; k < count; k++){
            const ClerkDoc& d = g_docs[shown[k]];
            sys += d.kind == ClerkDoc::Current ? "- Current work: " : d.kind == ClerkDoc::Archived ? "- Archived work: " : "- House record: ";
            sys += d.title;
            if (open && d.entry >= 0) ids += (ids.empty() ? "" : "; ") + d.id + " (" + d.title + ")";
            if (d.exhibit >= 0){ if (const char* room = exhibitRoom(d.exhibit)) sys += std::string(" (physical exhibit in ")+room+")"; }
            std::string quote = d.text;
            if (d.kind == ClerkDoc::Record) quote = shown[k] == briefed ? lead_quote(d) : sourceQuote(d, query);
            sys += ": "+quote+"\n";
        }
        if (open) sys += ids.empty() ? "Journal file ids: none\n" : "Journal file ids: " + ids + "\n";
    }
    g_lastQuestion = std::move(q);
    jb_curator_typing(1);
    const auto history = chat_history_json();
    const char* prompt = about_guide ? "Who are you, and what do you do in this house?" : g_lastQuestion.c_str();
    g_lastChat = jb_ask_llm(sys.c_str(), prompt, history.c_str());
}
/* the familiar's reply to the latest question — "" when it has none, and the clerk answers then. A reply to a question
   that a newer one has replaced is dropped */
extern "C" EMSCRIPTEN_KEEPALIVE void chat_answer(int id, const char* reply){
    if (id != g_lastChat) return;
    jb_curator_typing(0);
    std::string a(reply ? trimStr(std::string(reply)) : std::string());
    if (a.empty()){ clerkAnswer(g_lastQuestion); return; }
    std::string toOpen;
    size_t tag = a.find("[read:");
    if (tag != std::string::npos){ size_t end = a.find(']', tag); if (end != std::string::npos){ toOpen = a.substr(tag + 6, end - tag - 6); a.erase(tag, end - tag + 1); } }
    a = trimStr(a);
    if (!a.empty()){
        if (g_chatHistory.size() == 3) g_chatHistory.pop_front();
        g_chatHistory.push_back({chat_excerpt(g_lastQuestion), chat_excerpt(a)});
    }
    if (!toOpen.empty() && wantsEntry(g_lastQuestion)){
        toOpen = trimStr(toOpen);
        for (size_t i = 0; i < W.entries.size(); i++){
            if (W.entries[i].file != toOpen) continue;
            say(a, false);
            openJournal((int)i);
            return;
        }
    }
    say(a, true);
}

// ------------------------------------------------------------------ the player
enum WalkKey { WALK_W, WALK_UP, WALK_S, WALK_DOWN, WALK_A, WALK_LEFT, WALK_D, WALK_RIGHT,
               WALK_SHIFT_LEFT, WALK_SHIFT_RIGHT, LOOK_LEFT, LOOK_RIGHT, LOOK_UP, LOOK_DOWN };
static unsigned g_walkKeys = 0;
static float g_touchX = 0.f, g_touchY = 0.f;
static void clearInput(){
    g_walkKeys = 0;
    g_touchX = g_touchY = 0.f;
    jb_touch_cancel();
}
static V3 viewDirection(){
    const float cosPitch = std::cos(P.pitch);
    return {std::sin(P.yaw)*cosPitch, std::sin(P.pitch), -std::cos(P.yaw)*cosPitch};
}
static void turnView(float yaw, float pitch){
    P.yaw = std::remainder(P.yaw + yaw, 6.2831853f);
    P.pitch = clampf(P.pitch + pitch, -1.25f, 1.25f);
}
static void placePlayer(const V3& feet, float yaw, float pitch){
    P.seat = -1;
    P.pos = feet; P.eye = feet + V3{0, 1.62f, 0};
    P.yaw = yaw; P.pitch = pitch; P.stepPhase = .45f;
    g_hover = -1; jb_prompt(nullptr, nullptr, 0);
    g_audioListenerAt = 0;
}
static bool collide(float x, float z){
    constexpr float r = VISITOR_RADIUS;
    for (const Collider& c : W.cols) if (x + r > c.x0 && x - r < c.x1 && z + r > c.z0 && z - r < c.z1) return true;
    for (const ActorBounds& b : W.actors){
        const float reach = r + b.radius;
        const float dx = x - b.feet.x, dz = z - b.feet.z;
        if (dx*dx + dz*dz < reach*reach) return true;
    }
    return false;
}
static void standUp(){
    if (!P.seated()) return;
    P.seat = -1;
    clearInput();
    syncAccess();
}
static void sitAt(int index){
    P.seat = index;
    clearInput(); g_hover = -1; jb_prompt(nullptr, nullptr, 0);
    syncAccess();
}
static void sitNearest(){
    int best = -1; float bd = 2.6f*2.6f;
    for (size_t i = 0; i < W.seats.size(); i++){ if (W.seats[i].id >= 0) continue; V3 d = W.seats[i].eye - P.pos; d.y = 0; float l = dot(d, d); if (l < bd){ bd = l; best = (int)i; } }
    if (best >= 0) sitAt(best);
}
static void sitNamed(int id){
    for (size_t i = 0; i < W.seats.size(); i++) if (W.seats[i].id == id){ sitAt((int)i); return; }
}
static int pickInteract(V3 o, V3 d, float maxT);
static void interact(){
    if (!g_started || g_overlay != OV_NONE) return;
    if (P.seated()){ standUp(); return; }
    const int hover = pickInteract(P.eye, viewDirection(), 2.8f);
    if (hover < 0 || !W.inters[hover].enabled) return;
    // An action can change the interactive objects, so take the integers before dispatch.
    const int type = W.inters[hover].type, arg = W.inters[hover].arg;
    switch (type){
        case AC_JOURNAL: openJournal(arg); break;
        case AC_INDEX: openArchive(); break;
        case AC_EXAMINE: examine(arg); break;
        case AC_CURATOR: openCurator(); break;
        case AC_SIT: sitNearest(); break;
        case AC_SLEEP: sleepCard(); break;
        case AC_PHONOGRAPH: jb_toast(jb_music_toggle() ? "The gramophone is playing." : "The gramophone falls silent."); break;
        case AC_CUSTOM: if (W.onAction) W.onAction(arg, g_host()); break;
        default: break;
    }
}
static const char* promptVerb(int type){
    switch (type){
        case AC_JOURNAL: case AC_INDEX: case AC_EXAMINE: return "Inspect";
        case AC_CURATOR: return "Speak";
        case AC_SIT: case AC_SLEEP: case AC_PHONOGRAPH: case AC_CUSTOM: return "Use";
        default: return "";
    }
}
static int pickInteract(V3 o, V3 d, float maxT){
    int best = -1; float bt = maxT; int inside = -1;
    static std::vector<std::pair<int, float>> cands;
    cands.clear();
    for (size_t i = 0; i < W.inters.size(); i++){
        const Interact& b = W.inters[i];
        float mn[3] = {b.x0, b.y0, b.z0}, mx[3] = {b.x1, b.y1, b.z1}, oo[3] = {o.x, o.y, o.z}, dd[3] = {d.x, d.y, d.z};
        float t0 = 0.f, t1 = maxT; bool ok = true;
        for (int k = 0; k < 3 && ok; k++){
            if (std::fabs(dd[k]) < 1e-6f){ if (oo[k] < mn[k] || oo[k] > mx[k]) ok = false; }
            else { float a = (mn[k] - oo[k])/dd[k], c = (mx[k] - oo[k])/dd[k]; if (a > c) std::swap(a, c); t0 = std::max(t0, a); t1 = std::min(t1, c); if (t0 > t1) ok = false; }
        }
        if (!ok) continue;
        if (t0 < 0.05f && t1 > 0.f){ inside = (int)i; continue; }
        cands.push_back({(int)i, t0}); if (t0 < bt) bt = t0;
    }
    if (cands.empty()) return inside;
    // among the boxes the ray reaches at about the same distance, the one whose centre lies nearest the ray
    int bi = -1; float bcd = 1e9f;
    for (auto& c : cands){ if (c.second > bt + 0.35f) continue; const Interact& b = W.inters[c.first];
        V3 ce{(b.x0 + b.x1)*0.5f, (b.y0 + b.y1)*0.5f, (b.z0 + b.z1)*0.5f}; V3 v = ce - o; float t = dot(v, d); V3 perp = v - d*t; float dist = dot(perp, perp) + c.second*0.02f;
        if (dist < bcd){ bcd = dist; bi = c.first; } }
    return bi;
}
static void move(double dt){
    if (g_overlay != OV_NONE || !g_started) return;
    const auto held = [](WalkKey k){ return (g_walkKeys & (1u << k)) != 0; };
    const int turn = (int)held(LOOK_RIGHT) - (int)held(LOOK_LEFT);
    const int tilt = (int)held(LOOK_UP) - (int)held(LOOK_DOWN);
    if (turn || tilt) turnView(turn*(float)dt*1.4f, tilt*(float)dt*1.15f);
    if (P.seated()) return;
    const float mf = clampf((held(WALK_W) || held(WALK_UP)) - (held(WALK_S) || held(WALK_DOWN)) + g_touchY, -1.f, 1.f);
    const float ms = clampf((held(WALK_D) || held(WALK_RIGHT)) - (held(WALK_A) || held(WALK_LEFT)) + g_touchX, -1.f, 1.f);
    if (!mf && !ms) return;
    const bool sprint = held(WALK_SHIFT_LEFT) || held(WALK_SHIFT_RIGHT);
    const float sp = sprint ? 3.3f : 1.75f;
    const float fx = std::sin(P.yaw), fz = -std::cos(P.yaw);
    const V3 d = V3{fx*mf - fz*ms, 0.f, fz*mf + fx*ms} *
        (sp*(float)dt/std::max(1.f, std::sqrt(mf*mf + ms*ms)));
    const V3 prev = P.pos;
    const auto canWalk = [](float x, float z){
        if (deferredAssetsPending() && W.zoneAt && W.zoneAt({x, (W.groundY ? W.groundY(x, z) : 0.f) + 1.62f, z}) > 0) return false;
        return !collide(x, z);
    };
    if (canWalk(P.pos.x + d.x, P.pos.z)) P.pos.x += d.x;
    if (canWalk(P.pos.x, P.pos.z + d.z)) P.pos.z += d.z;
    const float travelled = len(P.pos - prev);
    const float stride = sprint ? .99f : .77f;
    P.stepPhase += travelled / stride;
    if (P.stepPhase >= 1.f){
        P.stepPhase -= 1.f;
        const int z = W.zoneAt ? W.zoneAt(P.pos+V3{0,1.f,0}) : 0;  // floors lie on a zone's lower boundary
        const char* s = W.footstep ? W.footstep(P.pos.x, P.pos.z, z) : "stone";
        jb_footstep(s ? s : "stone");
    }
}

// ------------------------------------------------------------------ the host a world's hooks see
struct HostImpl : Host {
    void say(const std::string& text, bool speak) override { ::say(text, speak); }
    void toast(const std::string& text) override { jb_toast(text.c_str()); }
    void bell() override { jb_bell(); }
    void pageTurn() override { jb_page_turn(); }
    void pianoNote(int midi) override { jb_piano(midi); }
    void musicToggle() override { jb_music_toggle(); }
    void sit(int seatId) override { sitNamed(seatId); }
    void stand() override { standUp(); }
    void openJournal(int entry) override { ::openJournal(entry); }
    void openIndex() override { openArchive(); }
    void openExhibit(int exhibit) override { examine(exhibit); }
    void openCurator() override { ::openCurator(); }
    void openPanel(const char* id) override { ::openPanel(id); }
    void endCard() override { sleepCard(); }
    const char* line(const char* key, const char* fallback) override { return ::line(key, fallback); }
    void refreshPrompt() override { g_hover = -2; }                        // the prompt is pushed when the hover changes: make it change
    bool lite() const override { return g_lite; }
    void setLite(bool on) override { setLiteOn(on); }
    void setLightBase(int index, float intensity) override { if (index >= 0 && index < MAX_LIGHTS) g_baseIntensity[index] = intensity; }
};
static HostImpl g_hostImpl;
static Host& g_host(){ return g_hostImpl; }
static int qualityTier(){
    if (g_lite || g_quality == QUALITY_LOW) return LOW_TIER;
    return g_quality == QUALITY_HIGH ? 0 : g_autoTier;
}
static void applyGrade(){
    g_grade = g_gradeHi;
    const int tier = qualityTier();
    if (tier >= 2){
        g_grade.reflections = false;
        g_grade.kuwahara = 0.f;
        g_grade.shafts = 0.f;
    }
    if (tier == LOW_TIER){
        g_grade.aoStrength = 0.f;
        g_grade.bloom = 0.f;
        g_grade.grain = std::min(g_grade.grain, .02f);
    }
    if (g_reducedMotion) g_grade.grain = 0.f;
}
static void resetQualitySample(){
    g_autoTime = 0; g_autoFrames = g_autoSlow = g_autoFast = 0;
}
static void tuneQuality(double dt){
    if (!g_started || g_overlay != OV_NONE || g_lite || g_quality != QUALITY_AUTO || dt > .25){
        if (g_autoFrames || g_autoSlow || g_autoFast) resetQualitySample();
        return;
    }
    g_autoFrames++;
    g_autoTime += dt;
    if (g_autoTime < 1.0) return;
    const double fps = g_autoFrames/g_autoTime;
    g_autoFrames = 0; g_autoTime = 0;
    g_autoSlow = fps < 43 ? g_autoSlow + 1 : 0;
    g_autoFast = fps >= 56 ? g_autoFast + 1 : 0;
    int tier = g_autoTier;
    if (g_autoSlow >= 2) tier = std::min(LOW_TIER, tier + 1);
    if (g_autoFast >= 6) tier = std::max(0, tier - 1);
    if (g_autoSlow >= 2 || g_autoFast >= 6) resetQualitySample();
    if (tier != g_autoTier){
        g_autoTier = tier;
        applyGrade(); onResizeNow();
    }
}
static void setLiteOn(bool on){
    if (on == g_lite) return;
    g_lite = on; g_forceRedraw = true; resetQualitySample(); applyGrade();
    jb_pref_set("lite", on ? "1" : "0"); jb_lite_state(on ? 1 : 0);
    onResizeNow();
}

// ------------------------------------------------------------------ input
static int walkKey(const EmscriptenKeyboardEvent& event){
    const char* code = event.code;
    if (!*code || !std::strcmp(code, "Unidentified")){
        // Some keyboards report a navigation key value without a physical code.
        if (std::strncmp(event.key, "Arrow", 5)) return -1;
        code = event.key;
    }
    static constexpr const char* codes[] = {"KeyW", "ArrowUp", "KeyS", "ArrowDown", "KeyA", "ArrowLeft",
        "KeyD", "ArrowRight", "ShiftLeft", "ShiftRight", "KeyQ", "KeyF", "PageUp", "PageDown"};
    for (unsigned i = 0; i < std::size(codes); i++) if (!std::strcmp(code, codes[i])) return (int)i;
    return -1;
}
static void activateDigit(int digit){
    if (P.seated()){
        const int id = W.seats[P.seat].id;
        if (id >= 0 && W.onSeatKey) W.onSeatKey(id, digit, g_host());
    } else {
        const int n = (int)W.entries.size();
        if (n) openJournal(digit % n);
    }
}
static EM_BOOL onKeyDown(int, const EmscriptenKeyboardEvent* e, void*){
    if (!g_started || g_overlay != OV_NONE || e->ctrlKey || e->altKey || e->metaKey || jb_control_has_focus()) return EM_FALSE;
    const char* c = e->code;
    if (const int key = walkKey(*e); key >= 0){
        g_walkKeys |= 1u << key;
        return EM_TRUE;
    }
    if (e->repeat) return EM_FALSE;
    if (!std::strcmp(c, "KeyE") || !std::strcmp(c, "Space")) interact();
    else if (!std::strcmp(c, "KeyC")) openCurator();
    else if (!std::strcmp(c, "KeyT")) jb_toast(jb_voice_toggle() ? "Voice: on." : "Voice: off.");
    else if (!std::strcmp(c, "KeyM")) jb_toast(jb_music_toggle() ? "Lo-fi music: on." : "Lo-fi music: off.");
    else if (!std::strcmp(c, "KeyL")){ setLiteOn(!g_lite); jb_toast(g_lite ? "Lite: on. Fewer effects, a lighter frame." : "Lite: off."); }
    else if (!std::strncmp(c, "Digit", 5) && c[5] >= '1' && c[5] <= '9') activateDigit(c[5] - '0');
    else return EM_FALSE;
    return EM_TRUE;
}
static EM_BOOL onKeyUp(int, const EmscriptenKeyboardEvent* e, void*){
    if (const int key = walkKey(*e); key >= 0) g_walkKeys &= ~(1u << key);
    return EM_FALSE;
}
static EM_BOOL onMouseMove(int, const EmscriptenMouseEvent* e, void*){
    if (g_started && g_overlay == OV_NONE && !W.camera && !jb_unlocked()) turnView(e->movementX*.0022f, -e->movementY*.0022f);
    return EM_FALSE;
}
static EM_BOOL onResize(int, const EmscriptenUiEvent*, void*);
static void onResizeNow(){ onResize(0, nullptr, nullptr); }

// ------------------------------------------------------------------ shadows
static void setShadowMatrices(V3 eye){
    Renderer::Shadow shadows[4]; int count = 0;
    if (qualityTier() == LOW_TIER){ R.setShadows({}); return; }
    for (int i = 0; i < W.nlights && count < 4; i++){
        const Light& L = W.lights[i]; if (L.shadow < 0 || L.shadow >= 4) continue;
        Renderer::Shadow& s = shadows[count++]; s.slot = L.shadow;
        if (L.directional){
            // Align the directional frustum to coarse light-space tiles. A step
            // within a tile leaves both the projection and its cached depth unchanged.
            const V3 forward = norm(L.dir), up = std::fabs(forward.y) > .98f ? V3{0,0,1} : V3{0,1,0};
            M4 v = M4::lookAt(forward*70.f,{0,0,0},up);
            auto snap = [](float x,float step){ return std::round(x/step)*step; };
            const V3 pEye=v.point(eye);
            v.m[12] -= snap(pEye.x,5.5f); v.m[13] -= snap(pEye.y,4.f); v.m[14] -= snap(pEye.z+70.f,8.f);
            const M4 p = M4::ortho(-22.f,22.f,-16.f,16.f,20.f,130.f);
            s.lvp = M4::mul(p, v); s.biasC = 0.004f; s.biasS = 0.006f; continue;   // a 110 m ortho: a tenth of a percent is ten centimetres
        }
        V3 at = L.sideways ? L.pos + V3{1.f, -0.12f, 0.f} : L.pos + V3{0.f, -1.f, 0.f};
        V3 up = L.sideways ? V3(0, 1, 0) : V3(0, 0, -1);
        M4 v = M4::lookAt(L.pos, at, up), p = M4::perspective(2.1f, 1.f, 0.04f, L.radius*3.2f);
        s.lvp = M4::mul(p, v); s.biasC = 0.0012f; s.biasS = 0.005f;
    }
    R.setShadows({shadows, (size_t)count});
}

// ------------------------------------------------------------------ the frame
static void frame(){
    const double now = emscripten_get_now()*.001;
    if (jb_page_hidden()){
        g_last = g_now = now;
        ++g_skippedFrames;
        return;
    }
    if (!g_forceRedraw){
        if (g_overlay == OV_END || (g_overlay != OV_NONE && g_reducedMotion)){
            ++g_skippedFrames;
            return;
        }
        // Cap active play at ~60 Hz on 120+ Hz panels, landing card at ~30 Hz, and overlays at ~10 Hz.
        const double minInterval = g_overlay != OV_NONE ? 0.095 : (!g_started ? 0.030 : 0.0135);
        if (g_lastRender > 0.0 && (now - g_lastRender) < minInterval){
            ++g_skippedFrames;
            return;
        }
    }
    g_forceRedraw = false;
    g_lastRender = now;
    const double frameStart = emscripten_get_now();
    const double frameDt = g_last > 0 ? now - g_last : .016;
    const double dt = std::min(.05, frameDt);
    g_last = g_now = now;
    if (!g_fpsT) g_fpsT = now;
    g_frames++;
    if (now - g_fpsT >= 1.0){ g_fps = (int)std::round(g_frames/(now-g_fpsT)); g_frames = 0; g_fpsT = now; }
    tuneQuality(frameDt);
    if (!g_reducedMotion) g_visualTime += (float)dt;
    const float t = g_visualTime;
    if (!W.camera) move(dt);                                             // a world that owns the view does the moving
    // Reduce camera movement without changing where the visitor is looking.
    const float gy = W.groundY ? W.groundY(P.pos.x, P.pos.z) : 0.f;
    if (!P.seated()) P.pos.y += (gy - P.pos.y)*(g_reducedMotion ? 1.f : std::min(1.f, (float)dt*14.f));
    const V3 eyeTarget = P.seated() ? W.seats[P.seat].eye : P.pos + V3{0, 1.62f, 0};
    const float eyeEase = g_reducedMotion ? 1.f : std::min(1.f, (float)dt*(P.seated() ? 5.f : 18.f));
    P.eye = P.eye + (eyeTarget - P.eye)*eyeEase;
    // the zone
    int z = W.zoneAt ? W.zoneAt(P.eye) : 0;
    if (z != g_zone){
        g_zone = z;
        if (z >= 0 && z < W.nZones){ jb_zone(W.zones[z].label.c_str()); jb_ambient(W.zones[z].key.c_str()); } else { jb_zone(""); jb_ambient(W.nZones > 0 ? W.zones[0].key.c_str() : ""); }
        std::string key = zoneKey(z);
        if (g_started && !key.empty() && !g_enterSaid.count(key)){ auto it = W.persona.enterLine.find(key); if (it != W.persona.enterLine.end() && !it->second.empty()){ g_enterSaid.insert(key); say(it->second, true); } }
    }
    if (W.tick) W.tick((float)dt, g_host());
    // the hover
    const V3 fwd = viewDirection();
    if (g_started && now >= g_audioListenerAt){
        g_audioListenerAt = now + 1.0/12.0;
        jb_audio_listener(P.eye.x, P.eye.y, P.eye.z, std::sin(P.yaw), -std::cos(P.yaw));
    }
    const bool talking = g_overlay == OV_CURATOR;
    const float replyAge = talking && g_guideReplyAt >= 0 ? (float)(now-g_guideReplyAt) : -1.f;
    const DynState st{P.pos, P.eye, fwd, g_zone, talking, replyAge};
    if (W.stepActors && g_started) W.stepActors((float)dt, st);
    int hover = -1;
    if (g_started && g_overlay == OV_NONE && !P.seated()) hover = pickInteract(P.eye, fwd, 2.8f);
    if (hover != g_hover){
        g_hover = hover;
        if (hover < 0) jb_prompt(nullptr, nullptr, 0);
        else {
            const auto& it = W.inters[hover];
            jb_prompt(promptVerb(it.type), it.label.c_str(), it.enabled);
        }
    }
    // the lights: the candle, the flames' breathing
    for (int i = 0; i < W.nlights && i < MAX_LIGHTS; i++){
        Light& L = W.lights[i]; L.intensity = g_baseIntensity[i];
        if (!g_reducedMotion && L.flicker && L.intensity > 0.f){ float ph = (float)i*1.7f; L.intensity *= 1.f + 0.10f*std::sin(t*9.3f + ph) + 0.07f*std::sin(t*21.7f + ph*2.3f) + 0.05f*std::sin(t*43.1f + ph*0.7f); }
    }
    R.setLights(W.lights, W.nlights);
    // the view
    V3 aim = fwd;
    if (!g_started && !g_reducedMotion){
        const float yaw = P.yaw + .04f*std::sin(t*.17f), cp = std::cos(P.pitch);
        aim = {std::sin(yaw)*cp, fwd.y, -std::cos(yaw)*cp};
    }
    Camera cam{P.eye, P.eye+aim, 1.05f};
    if (W.camera) cam = W.camera((float)dt);
    setShadowMatrices(cam.pos);                                          // the moon's map follows whichever eye is drawing
    const double afterTick = emscripten_get_now();
    g_lastTickMs = (float)(afterTick - frameStart);
    // what moves
    g_dyn.v.clear();
    DynRanges r{0, 0, 0, 0};
    if (W.buildDynamic) W.buildDynamic(g_dyn, t, P.yaw, st, r);
    r.total = (int)g_dyn.v.size(); g_dynVerts = r.total;
    const double afterDyn = emscripten_get_now();
    g_lastDynMs = (float)(afterDyn - afterTick);
    R.draw(cam, g_dyn, r, t, g_grade);
    g_lastFrameMs = (float)(emscripten_get_now() - frameStart);
    if (g_arrival_line && now >= g_greetAt && g_overlay == OV_NONE){
        say(g_arrival_line, true);
        g_arrival_line = nullptr;
    }
}

static void placeFurniture(){
    g_ginst.clear();
    g_ginst.reserve(W.props.size());
    W.cols.resize(g_staticColliders);
    W.propBounds.clear();
    for (const Prop& fi : W.props){
        if (fi.model < 0 || fi.model >= (int)g_models.size() || !g_models[fi.model].ok) continue;
        const auto& model = g_models[fi.model];
        GInstance gi; gi.model = fi.model; gi.pos = fi.pos; gi.yaw = fi.yaw; gi.h = fi.h; gi.roll = fi.roll; gi.node = fi.node; gi.dye = fi.dye;
        gi.castShadow = W.models[fi.model].castShadow;
        g_ginst.push_back(gi);
        if (!fi.collide) continue;
        V3 lo, hi; gltfBounds(model.cpu, fi.pos, fi.yaw, fi.h, fi.roll, fi.node, lo, hi);
        if (W.prepareActors) W.propBounds.push_back({lo, hi});
        if (hi.x - lo.x < 4.f && hi.z - lo.z < 4.f) W.cols.push_back({lo.x, lo.z, hi.x, hi.z});
    }
    R.setFurniture(&g_models, &g_ginst);
}

// ------------------------------------------------------------------ exports
extern "C" {
EMSCRIPTEN_KEEPALIVE int load_deferred_models(){
    for (int i : g_deferredModels){
        if (g_models[i].ok) continue;
        const auto& def = W.models[i];
        GModel candidate;
        if (!gltfLoadGL(std::string("/assets/models/") + def.dir, def.dir, candidate, g_aniso)){
            gltfFree(candidate);
            return 0;
        }
        g_models[i] = std::move(candidate);
    }
    // the deferred pack can also carry textures that were absent at boot (loading.deferred globs).
    // The world builds framed documents, portraits and paintings only once their material exists,
    // so when any arrive the static mesh is rebuilt before the furniture is placed.
    const int loaded = matLoadPending("/assets/");
    if (loaded > 0){
        R.warmTextures();
        matReleaseCpu();
        if (g_deferredPending && W.buildStatic){
            MeshBuilder house;
            W.buildStatic(house);
            if (W.prepareActors) W.prepareActors(house);
            R.setStatic(house);
            house.v.clear(); house.v.shrink_to_fit();
            g_staticColliders = W.cols.size();
        }
    }
    if (g_deferredPending){
        placeFurniture();
        g_deferredPending = false;
        g_deferredModels.clear();
    }
    return 1;
}
EMSCRIPTEN_KEEPALIVE void start_game(){
    if (g_started) return;
    g_started = true; g_forceRedraw = true; jb_audio_init(); syncAccess();
    const char* arrival = line("welcome", "");
    if (!*arrival){
        if (char* visited = jb_pref_get("visited")) free(visited);
        else {
            jb_pref_set("visited", "1");
            arrival = line("greeting", "");
        }
    }
    if (*arrival){
        g_arrival_line = arrival;
        g_greetAt = emscripten_get_now()*0.001 + 2.6;
    }
}
EMSCRIPTEN_KEEPALIVE void close_overlay(){
    if (g_overlay == OV_NONE) return;
    switch (g_overlay){
        case OV_JOURNAL: case OV_INDEX: EM_ASM({ if (window.JournalUI) window.JournalUI.close(); }); break;
        case OV_EXAMINE: jb_examine_close(); break;
        case OV_CURATOR: jb_curator_close(); break;
        case OV_END: jb_end_card_close(); break;
        case OV_PANEL: jb_panel_close(); break;
    }
    g_overlay = OV_NONE;
    g_forceRedraw = true;
    syncAccess();
}
EMSCRIPTEN_KEEPALIVE void return_to_spawn(){
    if (g_overlay != OV_END) return;
    placePlayer(W.spawn, W.spawnYaw, 0.f);
    close_overlay();
}
EMSCRIPTEN_KEEPALIVE int open_control_panel(const char* id){ return g_started && openPanel(id); }
EMSCRIPTEN_KEEPALIVE void visit_action(){ interact(); }
EMSCRIPTEN_KEEPALIVE int visit_back(){
    if (g_overlay != OV_NONE){ close_overlay(); return 1; }
    if (P.seated()){ standUp(); return 1; }
    return 0;
}
EMSCRIPTEN_KEEPALIVE void visit_reset_input(){
    clearInput();
    resetQualitySample();
}
EMSCRIPTEN_KEEPALIVE void visit_steer(float x, float y){
    if (g_started && g_overlay == OV_NONE && !P.seated()){
        g_touchX = clampf(x, -1.f, 1.f); g_touchY = clampf(y, -1.f, 1.f);
    }
}
EMSCRIPTEN_KEEPALIVE void visit_look(float dx, float dy){
    if (g_started && g_overlay == OV_NONE && !W.camera) turnView(dx*.004f, -dy*.004f);
}
EMSCRIPTEN_KEEPALIVE void visit_reduced_motion(int on){
    g_reducedMotion = on != 0;
    g_forceRedraw = true;
    applyGrade();
}
EMSCRIPTEN_KEEPALIVE void visit_quality(int choice){
    if (choice < QUALITY_AUTO || choice > QUALITY_LOW || choice == g_quality) return;
    g_quality = (Quality)choice;
    g_forceRedraw = true;
    resetQualitySample();
    applyGrade(); onResizeNow();
}
// 0: no safe arrival, 1: arrived, 2: deferred assets not ready, 3: visitor is in an overlay.
EMSCRIPTEN_KEEPALIVE int visit_needs_deferred(const char* key){
    if (!deferredAssetsPending() || !key) return 0;
    for (int i = 0; W.zones && i < W.nZones; i++){
        if (W.zones[i].key == key) return i > 0 ? 1 : 0;
    }
    return 0;
}
EMSCRIPTEN_KEEPALIVE int visit_arrive(const char* key, float x, float z, float yaw, float pitch){
    if (!g_started || g_overlay != OV_NONE) return 3;
    if (!key || !std::isfinite(x) || !std::isfinite(z) || !std::isfinite(yaw) || !std::isfinite(pitch)) return 0;
    int zone = -1;
    for (int i = 0; W.zones && i < W.nZones; i++) if (W.zones[i].key == key){ zone = i; break; }
    if (zone < 0) return 0;
    if (zone > 0 && deferredAssetsPending()) return 2;
    const float gy = W.groundY ? W.groundY(x, z) : 0.f;
    const V3 feet{x, gy, z};
    if (collide(x, z) || (W.zoneAt ? W.zoneAt(feet + V3{0, 1.62f, 0}) : 0) != zone) return 0;
    constexpr float rad = .01745329252f;
    clearInput();
    g_forceRedraw = true;
    placePlayer(feet, yaw*rad, clampf(pitch*rad, -1.25f, 1.25f));
    syncAccess();
    return 1;
}
EMSCRIPTEN_KEEPALIVE void open_journal_index(int i){ openJournal(i); }
EMSCRIPTEN_KEEPALIVE void open_journal_file(const char* file){ if (!file) return; for (size_t i = 0; i < W.entries.size(); i++) if (W.entries[i].file == file){ openJournal((int)i); return; } }
EMSCRIPTEN_KEEPALIVE void open_archive(){ openArchive(); }
EMSCRIPTEN_KEEPALIVE void curator_open(){ if (g_started && g_overlay == OV_NONE) openCurator(); }
EMSCRIPTEN_KEEPALIVE void examine_exhibit(int h){ examine(h); }
EMSCRIPTEN_KEEPALIVE void mark_read(const char* file){
    if (!file) return;
    for (size_t i = 0; i < W.entries.size(); i++) if (W.entries[i].file == file){ if (W.readEntries[i]) return; W.readEntries[i] = true; break; }
    bool all = !W.readEntries.empty(); for (bool r : W.readEntries) all = all && r;
    if (all && !g_readAllSaid){ g_readAllSaid = true; say(line("read_all", ""), true); }
}
EMSCRIPTEN_KEEPALIVE void debug_teleport(float x, float z, float yawDeg){
    clearInput();
    g_forceRedraw = true;
    placePlayer({x, W.groundY ? W.groundY(x, z) : 0.f, z}, yawDeg*.0174533f, 0.f);
    syncAccess();
}
EMSCRIPTEN_KEEPALIVE void debug_look(float pitchDeg, float yawDeg){ g_forceRedraw = true; P.pitch = pitchDeg*.0174533f; if (yawDeg > -1000.f) P.yaw = yawDeg*.0174533f; }
EMSCRIPTEN_KEEPALIVE void debug_eye(float y){ g_forceRedraw = true; P.eye.y = y; }
EMSCRIPTEN_KEEPALIVE void debug_view(int mode){ g_forceRedraw = true; R.setDebug(mode); }
EMSCRIPTEN_KEEPALIVE void debug_grade(float kuwahara, float ao, float shafts, float bloom, float grain){ g_forceRedraw = true; g_gradeHi.kuwahara = kuwahara; g_gradeHi.aoStrength = ao; g_gradeHi.shafts = shafts; g_gradeHi.bloom = bloom; g_gradeHi.grain = grain; applyGrade(); }
EMSCRIPTEN_KEEPALIVE int debug_lite(int want){ if (want < 0) setLiteOn(!g_lite); else setLiteOn(want > 0); return g_lite ? 1 : 0; }   // -1 toggles
EMSCRIPTEN_KEEPALIVE void debug_info(){
    const auto& shadow = R.shadowStats();
    const char* profile = g_lite ? "lite" : g_quality == QUALITY_HIGH ? "high" : g_quality == QUALITY_LOW ? "low" : "auto";
    char b[448]; snprintf(b, sizeof b, "dessendre: %d fps · zone %d · eye (%.2f, %.2f, %.2f) yaw %.0f · overlay %d · %zu entries, %zu exhibits · %s %.0f%% · %d dynamic verts · %dx%d · shadow %d drawn/%d reused, %d draws, %d elements", g_fps, g_zone, P.eye.x, P.eye.y, P.eye.z, P.yaw*57.29578f, g_overlay, W.entries.size(), W.exhibits.size(), profile, QUALITY_SCALE[qualityTier()]*100, g_dynVerts, R.width(), R.height(), shadow.layers, shadow.reused, shadow.draws, shadow.elements);
    jb_debug(b);
}
EMSCRIPTEN_KEEPALIVE const char* debug_profile(){
    static std::string out;
    const auto& fs = R.frameStats();
    const auto& ss = R.shadowStats();
    const char* profile = g_lite ? "lite" : g_quality == QUALITY_HIGH ? "high" : g_quality == QUALITY_LOW ? "low" : "auto";
    char buf[1024];
    snprintf(buf, sizeof buf,
        "{\"fps\":%d,\"skippedFrames\":%d,\"zone\":%d,\"overlay\":%d,\"started\":%s,"
        "\"profile\":\"%s\",\"scalePct\":%.0f,\"width\":%d,\"height\":%d,\"shadowSize\":%d,"
        "\"frameMs\":%.3f,\"tickMs\":%.3f,\"dynMs\":%.3f,\"drawMs\":%.3f,"
        "\"drawCalls\":%d,\"triangles\":%d,\"staticDraws\":%d,\"detailDraws\":%d,"
        "\"furnitureDraws\":%d,\"dynamicDraws\":%d,\"postDraws\":%d,"
        "\"texBinds\":%d,\"vaoBinds\":%d,\"matApplies\":%d,\"progSwitches\":%d,"
        "\"shaftLights\":%d,\"activeLights\":%d,\"reflections\":%s,"
        "\"shadowLayers\":%d,\"shadowReused\":%d,\"shadowDraws\":%d,\"shadowTriangles\":%d,"
        "\"dynVerts\":%d,\"staticBatches\":%d,\"furnitureInstances\":%zu,\"deferredPending\":%s}",
        g_fps, g_skippedFrames, g_zone, g_overlay, g_started ? "true" : "false",
        profile, QUALITY_SCALE[qualityTier()]*100.0, R.width(), R.height(), R.shadowSize(),
        g_lastFrameMs, g_lastTickMs, g_lastDynMs, fs.cpuDrawMs,
        fs.drawCalls, fs.triangles, fs.staticDraws, fs.detailDraws,
        fs.furnitureDraws, fs.dynamicDraws, fs.postDraws,
        fs.texBinds, fs.vaoBinds, fs.matApplies, fs.progSwitches,
        fs.shaftLights, fs.activeLights, fs.reflections ? "true" : "false",
        ss.layers, ss.reused, fs.shadowDraws, fs.shadowTriangles,
        g_dynVerts, R.staticBatchCount(), g_ginst.size(), g_deferredPending ? "true" : "false");
    out = buf;
    return out.c_str();
}
}

static EM_BOOL onResize(int, const EmscriptenUiEvent*, void*){
    double w = 0, h = 0; emscripten_get_element_css_size("#canvas", &w, &h);
    if (w <= 0 || h <= 0) return EM_FALSE;
    // Bound framebuffer memory by profile, then scale both dimensions together.
    const double pixelCap = g_quality == QUALITY_HIGH ? 2500000.0 : 1650000.0;
    const double dprCap = g_quality == QUALITY_HIGH ? 1.5 : 1.25;
    const double maxDpr = std::min(dprCap, std::sqrt(pixelCap/(w*h)));
    const double dpr = std::min(emscripten_get_device_pixel_ratio(), maxDpr)*QUALITY_SCALE[qualityTier()];
    const int Wd = std::max(1, (int)std::round(w*dpr)), Hd = std::max(1, (int)std::round(h*dpr));
    if (Wd == R.width() && Hd == R.height()) return EM_FALSE;
    g_forceRedraw = true;
    emscripten_set_canvas_element_size("#canvas", Wd, Hd);
    R.resize(Wd, Hd);
    return EM_FALSE;
}

int main(){
    setvbuf(stdout, nullptr, _IONBF, 0);
    P.pos = W.spawn; P.eye = W.spawn + V3{0, 1.62f, 0}; P.yaw = W.spawnYaw;
    g_reducedMotion = jb_reduced_motion() != 0;
    g_autoTier = jb_touch_controls() ? 2 : 0;
    if (char* v = jb_pref_get("quality")){
        if (!std::strcmp(v, "high")) g_quality = QUALITY_HIGH;
        else if (!std::strcmp(v, "low")) g_quality = QUALITY_LOW;
        free(v);
    }
    if (char* v = jb_pref_get("lite")){ g_lite = *v == '1'; free(v); }
    EmscriptenWebGLContextAttributes a; emscripten_webgl_init_context_attributes(&a); a.majorVersion = 2; a.antialias = EM_FALSE; a.alpha = EM_FALSE;
    a.powerPreference = g_quality == QUALITY_HIGH ? EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE : EM_WEBGL_POWER_PREFERENCE_DEFAULT;
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE ctx = emscripten_webgl_create_context("#canvas", &a);
    if (ctx <= 0 || emscripten_webgl_make_context_current(ctx) != EMSCRIPTEN_RESULT_SUCCESS){
        jb_world_unavailable("This device could not open WebGL2."); return 1;
    }
    emscripten_webgl_enable_extension(ctx, "EXT_color_buffer_float");
    g_aniso = emscripten_webgl_enable_extension(ctx,"EXT_texture_filter_anisotropic");
    std::string env = W.envHdr && *W.envHdr ? std::string("/assets/") + W.envHdr : std::string();
    const int shadowSize = g_quality == QUALITY_HIGH ? 2048 : 1024;
    if (!R.init(env.empty() ? nullptr : env.c_str(), shadowSize)){ jb_world_unavailable("The renderer could not start."); return 1; }
    setenv("DESSENDRE_CONTENT", "/content", 1);
    // the page's bundle flags a boot pack that deferred files into its house pack (pack_web.py)
    if (EM_ASM_INT({ return (typeof window.DessendreBundle === 'object' && !!window.DessendreBundle.deferredAssets) ? 1 : 0; }))
        setenv("DESSENDRE_DEFERRED_ASSETS", "1", 1);
    // phones decode into a smaller cap; DESSENDRE_TEXTURE_CAP overrides (a lint hook)
    if (const char* cap = std::getenv("DESSENDRE_TEXTURE_CAP"); cap && *cap) matSetDecodeCap(std::atoi(cap));
    else if (jb_touch_controls()) matSetDecodeCap(1024);
    if (!W.init || !W.init("/assets/")){ jb_world_unavailable("The world could not load."); return 1; }
    matLoadAll("/assets/");
    buildDocs();
    // the read ledger
    if (W.readEntries.size() != W.entries.size()) W.readEntries.assign(W.entries.size(), false);
    if (char* rl = jb_read_list()){ std::string rs(rl); JParser jp(rs); J j = jp.val(); if (j.t == 3) for (auto& f : j.a) for (size_t i = 0; i < W.entries.size(); i++) if (W.entries[i].file == f.s) W.readEntries[i] = true; free(rl); }
    // the house
    static MeshBuilder house;
    if (W.dynReserve) W.dynReserve();
    if (W.buildStatic) W.buildStatic(house);
    if (W.prepareActors) W.prepareActors(house);
    R.setStatic(house);
    R.warmTextures();
    matReleaseCpu();                           // the web never bakes; the GPU holds the pixels from here
    house.v.clear(); house.v.shrink_to_fit();                       // the batches hold their own copies
    if (W.buildDetails){
        std::vector<DetailGroup> details;
        W.buildDetails(details, DetailPass::Display);
        R.setDetails(details);
    }
    if (FILE* marker = fopen("/assets/deferred.pending", "rb")) { g_deferredPending = true; fclose(marker); }
    g_staticColliders = W.cols.size();
    g_models.resize(W.models.size());
    std::vector<bool> attempted(W.models.size());
    for (const Prop& fi : W.props){
        if (fi.model < 0 || fi.model >= (int)g_models.size() || attempted[fi.model]) continue;
        attempted[fi.model] = true;
        const auto& def = W.models[fi.model];
        const std::string dir = std::string("/assets/models/") + def.dir;
        if (g_deferredPending){
            if (FILE* f = fopen((dir + "/" + def.dir + "_1k.gltf").c_str(), "rb")) fclose(f);
            else { g_deferredModels.push_back(fi.model); continue; }
        }
        gltfLoadGL(dir, def.dir, g_models[fi.model], g_aniso);
    }
    placeFurniture();
    // the light
    if (probesLoad("/assets/bake/probes.bin", g_atlas)) printf("dessendre: probes %dx%d, %zu grids\n", g_atlas.w, g_atlas.h, g_atlas.grids.size());
    else printf("dessendre: no probes.bin — the house is lit by its lamps alone (run the bake)\n");
    R.setProbes(g_atlas);
    g_atlas.px.clear(); g_atlas.px.shrink_to_fit();
    R.setZones(W.zones, W.nZones);
    for (int i = 0; i < W.nlights && i < MAX_LIGHTS; i++) g_baseIntensity[i] = W.lights[i].intensity;
    R.setLights(W.lights, W.nlights);
    g_gradeHi = W.grade; g_grade = g_gradeHi;
    // input
    emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, false, onKeyDown);
    emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, false, onKeyUp);
    emscripten_set_mousemove_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, false, onMouseMove);
    emscripten_set_resize_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, false, onResize);
    applyGrade();
    jb_lite_state(g_lite);
    onResizeNow();
    printf("dessendre: %zu furniture, %zu colliders, %d lights\n", g_ginst.size(), W.cols.size(), W.nlights);
    jb_world_ready();
    emscripten_set_main_loop(frame, 0, 0);
    return 0;
}
