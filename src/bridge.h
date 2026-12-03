// bridge.h — the runtime's handle on the page. Every function here is a call into the UI modules (ui/);
// the runtime never touches the DOM itself. Objects cross as JSON strings. A world's page template need
// only set window.DessendreWorld (see docs/WORLD_CONTRACT.md); make_shell.py inlines the rest.
#pragma once
#include <emscripten.h>

// the journal: {file,title,kind,date,description,md,dir,read} · shelves: [{label,kind,entries:[{file,title,date,read}]}]
EM_JS(void, jb_open_journal, (const char* json), { window.JournalUI.open(JSON.parse(UTF8ToString(json))); });
EM_JS(void, jb_open_index, (const char* json), { window.JournalUI.openIndex(JSON.parse(UTF8ToString(json))); });
EM_JS(void, jb_page_turn, (), { window.JBridge.pageTurn(); });
// {title,subtitle,image,caption,html,links:[{label,href}]} — md is rendered by the page's markdown
EM_JS(void, jb_examine, (const char* json), {
  var o = JSON.parse(UTF8ToString(json));
  o.html = window.DessendreMarkdown.render(o.md || "", { link: href => ({ href: href, attrs: "target=\"_blank\" rel=\"noopener noreferrer\"" }) });
  delete o.md; window.JBridge.examineOpen(o); });
EM_JS(void, jb_examine_close, (), { window.JBridge.examineClose(); });
EM_JS(void, jb_end_card, (const char* json), { window.JBridge.endCard(JSON.parse(UTF8ToString(json))); });
EM_JS(void, jb_end_card_close, (), { window.JBridge.endCardClose(); });
EM_JS(int, jb_panel_open, (const char* id), { return window.JBridge.panelOpen(UTF8ToString(id)); });
EM_JS(void, jb_panel_close, (), { window.JBridge.panelClose(); });
// the guide: {who:'curator'|'clerk', text, speak} · open: {suggestions:[...], hint}
EM_JS(void, jb_curator_say, (const char* json), { window.JBridge.curatorSay(JSON.parse(UTF8ToString(json))); });
EM_JS(void, jb_curator_open, (const char* json), { window.JBridge.curatorOpen(JSON.parse(UTF8ToString(json))); });
EM_JS(void, jb_curator_close, (), { window.JBridge.curatorClose(); });
EM_JS(void, jb_curator_typing, (int on), { window.JBridge.curatorTyping(!!on); });
EM_JS(void, jb_conjure, (), { window.JBridge.conjure(); });
// the familiar's state: 'sleep' (never woken) · 'loading' · 'ready' · 'offline' (no WebGPU, or it failed)
EM_JS(int, jb_llm_state, (const char* want), { return window.JBridge.llmState === UTF8ToString(want) ? 1 : 0; });
// a preference kept in the page's storage, under the world's namespace; null when unset
EM_JS(char*, jb_pref_get, (const char* key), { const v = window.Dessendre.util.storage.get(UTF8ToString(key), null); return v == null ? 0 : stringToNewUTF8(String(v)); });
EM_JS(void, jb_pref_set, (const char* key, const char* value), { window.Dessendre.util.storage.set(UTF8ToString(key), UTF8ToString(value)); });
// the familiar: the question goes to the page and the runtime carries on; the reply, when it comes, enters through chat_answer(id, reply).
// Returns the question's id. (No sleeping the runtime for it: under Asyncify its own next frame would trap.)
EM_JS(int, jb_ask_llm, (const char* sys, const char* usr), {
  var id = window.__dessendreChatId = (window.__dessendreChatId | 0) + 1, s = UTF8ToString(sys), u = UTF8ToString(usr);
  var back = ans => Module.ccall('chat_answer', null, ['number', 'string'], [id, ans == null ? "" : String(ans)]);
  Promise.resolve().then(() => window.JBridge.askLLM(s, u)).then(back, () => back(null));
  return id;
});
// the read ledger, as a JSON array of file ids
EM_JS(char*, jb_read_list, (), { return stringToNewUTF8(window.JournalUI.readListJSON()); });
// the hud
EM_JS(void, jb_prompt, (const char* verb, const char* label, int enabled), {
    window.JBridge.accessPrompt(verb ? UTF8ToString(verb) : "", label ? UTF8ToString(label) : "", !!enabled);
});
EM_JS(void, jb_access_state, (int started, int overlay, int seated), {
    window.JBridge.accessState(!!started, !!overlay, !!seated);
});
EM_JS(int, jb_reduced_motion, (), { return window.JBridge.reducedMotion() ? 1 : 0; });
EM_JS(int, jb_touch_controls, (), { return window.JBridge.touchControls() ? 1 : 0; });
EM_JS(int, jb_control_has_focus, (), { return window.JBridge.controlHasFocus() ? 1 : 0; });
EM_JS(void, jb_toast, (const char* text), { window.JBridge.toast(UTF8ToString(text)); });
EM_JS(void, jb_zone, (const char* text), { window.JBridge.zone(UTF8ToString(text)); });
EM_JS(void, jb_touch_cancel, (), { window.JBridge.touchCancel(); });
EM_JS(int, jb_unlocked, (), { return window.JBridge.unlocked() ? 1 : 0; });
EM_JS(int, jb_music_toggle, (), { return window.JBridge.musicToggle() ? 1 : 0; });
EM_JS(int, jb_voice_toggle, (), { return window.JBridge.voiceToggle() ? 1 : 0; });
EM_JS(void, jb_lite_state, (int on), { window.JBridge.liteState(!!on); });   // the page's toggle follows the key
// sound
EM_JS(void, jb_audio_init, (), { window.DessendreAudio.init(); });
EM_JS(void, jb_footstep, (const char* surface), { window.JBridge.footstep(UTF8ToString(surface)); });
EM_JS(void, jb_audio_listener, (float x, float y, float z, float dx, float dz), {
    window.JBridge.audioListener?.(x, y, z, dx, dz);
});
EM_JS(void, jb_piano, (int midi), { window.JBridge.piano(midi); });
EM_JS(void, jb_bell, (), { window.JBridge.bell(); });
EM_JS(void, jb_ambient, (const char* zone), { window.JBridge.ambient(UTF8ToString(zone)); });
EM_JS(void, jb_world_ready, (), { window.JBridge.worldReady(); });
EM_JS(void, jb_world_unavailable, (const char* message), { window.JBridge.worldUnavailable(UTF8ToString(message)); });
// a debug hook for the page's console
EM_JS(void, jb_debug, (const char* text), { console.log(UTF8ToString(text)); });
