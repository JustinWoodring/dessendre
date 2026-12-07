// 20_curator.js — conversation subtitles, the ask panel, and the local familiar.
(function(){
'use strict';
var A = window.Dessendre, U = A.util;
var WORLD = window.DessendreWorld;   // a var: em++'s shell minifier may move module-level consts
const JB = window.JBridge = window.JBridge || {};
const $ = id => document.getElementById(id);
const Speech = () => A.Speech;

/* ------------------------------------------------------------------ the conversation */
// Cinzel sets its lowercase as small caps, so the names are written in mixed case.
const NAMES = { curator: WORLD.guide.name, clerk: WORLD.guide.clerk, you: WORLD.guide.visitor, sys: '' };
const lines = [];                       // { who, text } — the running transcript, newest last
const MAX_LINES = 60;
let suggestions = [], hint = '', typing = false, subTyping = false;

/* the two elements, built on first use */
let sub = null, subName = null, subText = null, ask = null, log = null, chip = null, hintEl = null, chips = null, input = null, hideTimer = 0;

function mount(){
  if (ask) return;
  sub = U.el('div', { id: 'subtitle', class: 'sub' },
    subName = U.el('div', { class: 'sub-name' }),
    subText = U.el('div', { class: 'sub-text' }),
    U.el('div', { class: 'sub-more' }, 'Read on — the whole line is in the ask panel'));
  sub.addEventListener('click', () => { if (sub.classList.contains('more')) U.ccall('curator_open'); });

  input = U.el('input', { id: 'chatIn', class: 'ask-in', type: 'text', autocomplete: 'off',
    placeholder: WORLD.guide.ask, 'aria-label': WORLD.guide.ask });
  const x = U.el('button', { class: 'ask-x', type: 'button', 'aria-label': 'Close' }, '✕');
  x.addEventListener('click', close);
  ask = U.el('form', { id: 'chat', class: 'ask', novalidate: true },
    U.el('div', { class: 'ask-head' },
      U.el('span', { class: 'ask-title' }, NAMES.curator),
      chip = U.el('span', { class: 'ask-chip' }),
      x),
    hintEl = U.el('div', { class: 'ask-hint' }),
    log = U.el('div', { class: 'ask-log' }),
    chips = U.el('div', { class: 'ask-chips' }),
    input);
  ask.addEventListener('submit', e => { e.preventDefault(); submit(input.value); });

  document.body.appendChild(sub);
  document.body.appendChild(ask);
  renderLog(); renderChips(); renderHint(); renderChip();
}

function lineEl(l){
  const d = U.el('div', { class: 'ask-line ' + l.who });
  if (NAMES[l.who]) d.appendChild(U.el('b', { class: 'ask-who' }, NAMES[l.who]));
  d.appendChild(U.el('span', { class: 'ask-txt' }, l.text));
  return d;
}
function typingEl(){
  return U.el('div', { class: 'ask-line curator typing' },
    U.el('b', { class: 'ask-who' }, NAMES.curator),
    U.el('span', { class: 'ask-txt' }, U.el('i'), U.el('i'), U.el('i')));
}
/* the newest spoken line carries the subtitle styling */
function markLast(){
  const all = log.querySelectorAll('.ask-line:not(.typing)');
  all.forEach(n => n.classList.remove('last'));
  if (all.length) all[all.length - 1].classList.add('last');
}
const scrollLog = () => { log.scrollTop = log.scrollHeight; };
const askOpen = () => !!ask && ask.classList.contains('open');

function renderLog(){
  log.textContent = '';
  for (const l of lines) log.appendChild(lineEl(l));
  if (typing) log.appendChild(typingEl());
  markLast(); scrollLog();
}
function renderChips(){
  chips.textContent = '';
  for (const q of suggestions)
    chips.appendChild(U.el('button', { class: 'ask-sug', type: 'button', onclick: () => { submit(q); input.focus(); } }, q));
}
function renderHint(){ hintEl.textContent = hint; hintEl.style.display = hint ? '' : 'none'; }

/* the subtitle bar: fades in over 300 ms, stays until the next line or close */
function showSubtitle(who, text){
  subTyping = false;
  sub.className = 'sub ' + who;
  subName.textContent = NAMES[who] || '';
  subName.style.display = NAMES[who] ? '' : 'none';
  subText.textContent = text;
  void sub.offsetWidth;                                  // restart the fade for the new line
  sub.classList.add('show');
  clearTimeout(hideTimer);                               // a spoken line stays as long as it takes to read, and a little more
  hideTimer = setTimeout(() => { if (!askOpen() && !subTyping) hideSubtitle(); }, Math.min(14000, Math.max(3500, 4200 + text.length * 55)));
  if (askOpen()) sub.classList.add('hidden');
  fit();
}
/* more than three lines: the first part stays, a click opens the whole line in the ask panel */
function fit(){
  if (!sub || !sub.classList.contains('show')) return;
  sub.classList.toggle('more', subText.scrollHeight > subText.clientHeight + 1);
}
if (document.fonts && document.fonts.ready) document.fonts.ready.then(fit);
function hideSubtitle(){ subTyping = false; clearTimeout(hideTimer); if (sub) sub.classList.remove('show', 'hidden', 'typing'); }

function submit(text){
  text = String(text || '').trim(); if (!text) return;
  input.value = '';
  Speech().stop();                     // a question interrupts the Curator: he listens
  JB.curatorSay({ who: 'you', text, speak: false });
  U.ccall('chat_submit', null, ['string'], [text]);
}
function close(){
  U.ccall('close_overlay');
}

/* ------------------------------------------------------------------ the engine's handle */
JB.curatorSay = (o) => {
  if (typeof o === 'string') o = { text: o };
  o = o || {};
  const who = NAMES[o.who] !== undefined ? o.who : 'curator';
  const text = String(o.text == null ? '' : o.text).replace(/\s+/g, ' ').trim();
  if (!text) return;
  mount();
  lines.push({ who, text });
  if (lines.length > MAX_LINES){ lines.shift(); const old = log.querySelector('.ask-line'); if (old) old.remove(); }
  typing = false;
  const t = log.querySelector('.typing'); if (t) t.remove();
  log.appendChild(lineEl({ who, text }));
  markLast(); scrollLog();
  showSubtitle(who, text);
  if (o.speak) Speech().speak(text);
};

JB.curatorOpen = (o) => {
  o = o || {};
  mount();
  const context = A.guideContext?.open();
  if (Array.isArray(o.suggestions)) suggestions = o.suggestions.map(String).slice(0, 3);
  if (o.hint != null) hint = String(o.hint);
  renderChips(); renderHint();
  void ask.offsetWidth;                                  // a freshly built panel must be styled once before it can fade in
  ask.classList.add('open');
  sub.classList.add('hidden');
  scrollLog();
  input.focus();
  if (context?.line) JB.curatorSay({ text: context.line, speak: true });
  JB.conjure();
};

JB.curatorClose = () => {
  typing = false;
  Speech().stop();                      // the conversation over, the Curator falls silent
  if (!ask) return;
  ask.classList.remove('open');
  const t = log.querySelector('.typing'); if (t) t.remove();
  hideSubtitle();
  input.blur();                        // a closed panel's box must not keep the keyboard: the house's keys come back
};

/* a small “…” line while the answer is prepared; with the panel shut it stands where the line will */
JB.curatorTyping = (on) => {
  typing = !!on;
  mount();
  const t = log.querySelector('.typing');
  if (typing && !t) log.appendChild(typingEl());
  else if (!typing && t) t.remove();
  scrollLog();
  if (askOpen()) return;
  if (typing){ showSubtitle('curator', '…'); subTyping = true; sub.classList.add('typing'); }
  else if (subTyping) hideSubtitle();
};

/* ------------------------------------------------------------------ the familiar: the house's own model */
let question = null;

function renderChip(){
  if (!chip) return;
  const s = A.Voice.state, llmNote = A.Voice.note;
  chip.className = 'ask-chip ' + s;
  chip.textContent = 'FAMILIAR: ' + (s === 'ready' ? 'awake' : s === 'loading' ? (llmNote || 'waking…')
                     : s === 'offline' ? 'offline — the clerk answers' : 'asleep');
}
A.Voice.onChanged(renderChip);
JB.conjure = () => A.Voice.wake();   // gated: without the voice on, or on a phone, the conversation opens and the model stays asleep

/* A new question supplants the last, even while the familiar is loading. */
JB.askLLM = async (sys, usr, history) => {
  question?.abort();
  const abort = question = new AbortController();
  let timer;
  try {
    await A.Voice.wake(true);   // an explicit question is the ask; the clerk answers when it cannot wake
    if (abort.signal.aborted || A.Voice.state !== 'ready') return null;
    timer = setTimeout(() => abort.abort(), 40000);
    const messages = [{ role: 'system', content: sys }, ...history, { role: 'user', content: usr }];
    return await A.Voice.ask(messages, abort.signal);
  } catch (e){ if (!abort.signal.aborted) console.warn('Dessendre familiar:', e); return null; }
  finally { clearTimeout(timer); if (question === abort) question = null; }
};
})();
