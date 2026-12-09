// 90_page.js — the page's own wiring: the UI's events reach the runtime, and the console gets a handle on the
// world. Inlined last, after the UI modules. A world's page sets window.DessendreWorld (make_shell.py inlines
// world.json) and lays out the hud and the menu (shell.html); nothing else is the world's to write here.
(function(){
'use strict';
const A = window.Dessendre, U = A.util, JB = window.JBridge, WORLD = window.DessendreWorld;
/* the room's name fades in on entry and out again; the toast the same way */
let zoneTimer = 0;
JB.zone = text => { const z = document.getElementById('zone'); if (!z) return;
  if (!text){ z.classList.remove('show'); return; }
  z.textContent = text; z.classList.add('show'); clearTimeout(zoneTimer); zoneTimer = setTimeout(() => z.classList.remove('show'), 3600); };
JB.toast = text => { const t = document.getElementById('toast'); if (!t) return; t.textContent = text; t.classList.add('show'); clearTimeout(t._h); t._h = setTimeout(() => t.classList.remove('show'), 3200); };
/* the read ledger: the reader reports a finished entry, the runtime keeps it */
window.addEventListener('load', () => {
  if (window.JournalUI) JournalUI.on('read', file => U.ccall('mark_read', null, ['string'], [file || '']));
});
const cc = (n, types, args) => U.ccall(n, null, types || [], args || []);
/* the console's handle. Every hook is safe to call at any time; the ccall is dropped while the runtime boots. */
window.__dessendre = {
  world: WORLD,
  openJournal: i => cc('open_journal_index', ['number'], [i]),
  openFile: f => cc('open_journal_file', ['string'], [f]),
  archive: () => cc('open_archive'),
  examine: h => cc('examine_exhibit', ['number'], [h]),
  curator: () => cc('curator_open'),
  close: () => cc('close_overlay'),
  teleport: (x, z, yaw, pitch) => { cc('debug_teleport', ['number','number','number'], [x, z, yaw || 0]); if (pitch != null) cc('debug_look', ['number','number'], [pitch, -9999]); },
  look: (pitch, yaw) => cc('debug_look', ['number','number'], [pitch || 0, yaw == null ? -9999 : yaw]),
  info: () => cc('debug_info'),
  profile: () => JSON.parse(U.ccall('debug_profile', 'string') || '{}'),
  view: m => cc('debug_view', ['number'], [m]),
  grade: (kw, ao, sh, bl, gr) => cc('debug_grade', ['number','number','number','number','number'], [kw, ao, sh, bl, gr]),
  /* lite mode: no argument toggles, true/false sets; returns the state */
  lite: on => !!U.ccall('debug_lite', 'number', ['number'], [on == null ? -1 : on ? 1 : 0]),
  conjure: () => JB.conjure(),
  gramophone: () => JB.lofi(),
  speech: () => A.Speech,
  state: A.state,
  audio: () => window.DessendreAudio,
  start: A.start
};
})();
