// persona.cpp — the guide's file: one markdown page holding the brief, the spoken lines, the card tray, the
// suggested questions, the enter lines and the questions the house answers from its brief (world.h: Persona).
// No GL, no emscripten: the page, the bake and the lint all read the same file.
#include "world.h"
#include <sstream>

// ------------------------------------------------------------------ the persona file
bool personaParse(const std::string& md, Persona& p, std::string* why){
    std::istringstream in(md); std::string ln, section, brief; int lineNo = 0;
    auto fail = [&](const char* what){ if (why) *why = std::string("line ") + std::to_string(lineNo) + ": " + what; return false; };
    while (std::getline(in, ln)){
        lineNo++;
        if (!ln.empty() && ln.back() == '\r') ln.pop_back();
        if (!ln.empty() && ln[0] == '#'){ section = ln; if (section.rfind("# ", 0) == 0 && p.name == "The Guide") p.name = trimStr(ln.substr(2)); continue; }
        if (section == "## Character"){ p.character += ln; p.character += '\n'; continue; }
        if (section == "## Current work"){ p.currentWork += ln; p.currentWork += '\n'; continue; }
        if (section == "## Archived work"){ p.archivedWork += ln; p.archivedWork += '\n'; continue; }
        const bool own = section.rfind("## Spoken lines", 0) == 0 || section.rfind("## The card tray", 0) == 0 || section.rfind("## Suggestions", 0) == 0
                      || section.rfind("## Enter lines", 0) == 0 || section.rfind("## From the brief", 0) == 0;
        if (!own){ brief += ln; brief += '\n'; continue; }
        const std::string t = trimStr(ln); if (t.empty()) continue;
        if (section.rfind("## Spoken lines", 0) == 0 || section.rfind("## Enter lines", 0) == 0){
            if (t.find(" = ") == std::string::npos && t[0] != '-') continue;          // prose between the entries
            size_t eq = t.find(" = \"");
            if (eq == std::string::npos || t.size() < eq + 5 || t.back() != '"') return fail("expected  key = \"text\"");
            std::string key = trimStr(t.substr(0, eq)), text = t.substr(eq + 4, t.size() - eq - 5);
            if (section.rfind("## Enter", 0) == 0) p.enterLine[key] = text; else p.lines[key] = text;
        } else if (section.rfind("## The card tray", 0) == 0){
            if (t[0] != '-') continue;                                                 // prose between the cards
            if (t.rfind("- [", 0) != 0) return fail("expected  - [label](href)");
            size_t rb = t.find("]("), cb = rb == std::string::npos ? rb : t.find(')', rb);
            if (cb == std::string::npos) return fail("expected  - [label](href)");
            p.cards.push_back({t.substr(3, rb - 3), t.substr(rb + 2, cb - rb - 2)});
        } else if (section.rfind("## Suggestions", 0) == 0){
            size_t eq = t.find('='); if (eq == std::string::npos) continue;           // prose
            if (eq == std::string::npos) return fail("expected  zone = \"a\", \"b\", \"c\"");
            std::vector<std::string> q = quotedStrs(t.substr(eq + 1)); if (q.size() != 3) return fail("three quoted questions, separated by commas");
            p.suggestions[trimStr(t.substr(0, eq))] = {q[0], q[1], q[2]};
        } else if (section.rfind("## From the brief", 0) == 0){
            if (t[0] != '-') continue;                                                 // prose
            bool all = t.rfind("- all of:", 0) == 0; if (!all && t.rfind("- any of:", 0) != 0) return fail("expected  - all of: … or  - any of: …");
            size_t arrow = t.find("→"); if (arrow == std::string::npos) return fail("expected  → \"needle\" — credit");
            Persona::Faq f; std::vector<std::string> ws = splitStr(t.substr(10, arrow - 10), ',');   // the words follow "- all of: " or "- any of: "
            if (all) f.allOf = ws; else f.anyOf = ws;
            size_t q0 = t.find('"', arrow), q1 = q0 == std::string::npos ? q0 : t.find('"', q0 + 1); if (q1 == std::string::npos) return fail("the needle goes in quotes");
            f.needle = t.substr(q0 + 1, q1 - q0 - 1);
            size_t dash = t.find("—", q1); f.credit = dash == std::string::npos ? "the house" : trimStr(t.substr(dash + 3));   // the em dash is three bytes
            p.faqs.push_back(f);
        }
    }
    // the brief without its title, trimmed
    size_t a = brief.find_first_not_of("\n "); p.brief = a == std::string::npos ? "" : brief.substr(a);
    p.character = trimStr(p.character);
    p.currentWork = trimStr(p.currentWork);
    return true;
}
