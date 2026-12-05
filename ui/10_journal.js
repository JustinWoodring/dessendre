// 10_journal.js — JournalUI: the Library's reader. A leather-bound book of two facing pages fed by the site's
// markdown (DessendreMarkdown), the Curator's voice lighting each sentence as it is read. Styles: journal.css.
//   JournalUI.open(entry) · openIndex(shelves) · close() · isOpen() · markRead(file, read) · isRead(file)
//   readListJSON() · on(event, fn) [close | navigate(file) | read(file)] · setVoiceIndicator(on)
(function(){
'use strict';
const A = window.Dessendre, U = A.util, Speech = A.Speech;
const esc = U.esc;
const attr = s => esc(s).replace(/'/g, '&#39;');
const KIND = { notebook: ['N', 'FIELD NOTEBOOK'], journal: ['J', 'JOURNAL'], essay: ['E', 'ESSAY'], research: ['R', 'RESEARCH'], 0: ['J', 'JOURNAL'], 1: ['E', 'ESSAY'], 2: ['R', 'RESEARCH'] };
const SITE = 'https://justinwoodring.com';
const EXT = 'target="_blank" rel="noopener noreferrer"';
const MONTHS = ['January', 'February', 'March', 'April', 'May', 'June', 'July', 'August', 'September', 'October', 'November', 'December'];
const BLOCKS = 'p, li, h1, h2, h3, h4, h5, h6, td, th, dt, dd, figcaption, .j-h1, .j-standfirst, .j-shelf-h';
const ABBREV = /\b(?:e\.g|i\.e|etc|vs|cf|Dr|Mr|Mrs|Ms|St|Sr|Jr|No|Fig|Vol|Inc|Ltd|approx|dept|est|prof|rev|gen|col|capt|lt|sgt)$/i;
const INITIAL = /\b[A-Z]$/;      // a lone capital before the dot: "U.S."
const GRAPHEMES = typeof Intl.Segmenter === 'function' ? new Intl.Segmenter() : null;

/* ------------------------------------------------------------------ state */
let root, book, art, vp, folio, prevBtn, nextBtn, edgeL, edgeR, sealEl, kindEl, dateEl, stampEl;
let current = null;             // {type: 'entry', file, read} | {type: 'index'} | null
let page = 0, pages = 1, tw = 0, gut = 0;
let turnTimers = [], layoutReq = 0;
let sentences = [], speechText = '', lit = null;   // the offset map of the text handed to the voice
let voiceToken = 0, voiceOn = false, voicePoll = null, forcedIndicator = null;
const registry = new Set();     // every file id the shelves have listed
let registryComplete = false;
const listeners = {};
const emit = (ev, arg) => { for (const fn of listeners[ev] || []) { try { fn(arg); } catch (e) { console.error(e); } } };
function on(event, fn){ (listeners[event] = listeners[event] || []).push(fn); }

/* ------------------------------------------------------------------ read ledger (localStorage: an object keyed by file id) */
const readMap = () => { const m = U.storage.get('read', {}); return m && typeof m === 'object' && !Array.isArray(m) ? m : {}; };
function markRead(file, read){
  if (!file) return;
  const m = readMap();
  if (!!m[file] !== !!read){ if (read) m[file] = true; else delete m[file]; U.storage.set('read', m); emit('read', file); }
  if (current && current.type === 'entry' && current.file === file){ current.read = !!read; stamp(!!read, true); }
}
function isRead(file){ return !!readMap()[file]; }
function readListJSON(){ const m = readMap(); return JSON.stringify(Object.keys(m).filter(k => m[k])); }

/* ------------------------------------------------------------------ the book's furniture, built once */
function ensureDom(){
  if (root) return;
  sealEl = U.el('span', {class: 'j-seal', 'aria-hidden': 'true'}, 'J');
  kindEl = U.el('span', {class: 'j-head-kind'});
  dateEl = U.el('span', {class: 'j-head-date'});
  stampEl = U.el('span', {class: 'j-stamp', 'aria-hidden': 'true'}, 'READ');
  art = U.el('div', {class: 'j-art', lang: 'en-US'});
  vp = U.el('div', {class: 'j-viewport'}, art);
  folio = U.el('div', {class: 'j-folio'}, '1 / 1');
  prevBtn = U.el('button', {class: 'j-nav j-prev', type: 'button', 'aria-label': 'Previous page', onclick: () => turn(-1)}, '‹');
  nextBtn = U.el('button', {class: 'j-nav j-next', type: 'button', 'aria-label': 'Next page', onclick: () => turn(1)}, '›');
  edgeL = U.el('div', {class: 'j-edge j-edge-l', 'aria-hidden': 'true', onclick: () => turn(-1)});
  edgeR = U.el('div', {class: 'j-edge j-edge-r', 'aria-hidden': 'true', onclick: () => turn(1)});
  book = U.el('div', {class: 'j-book', role: 'dialog', 'aria-modal': 'true', 'aria-label': 'Journal'},
    U.el('div', {class: 'j-leaves', 'aria-hidden': 'true'}),
    U.el('div', {class: 'j-page j-page-l', 'aria-hidden': 'true'}), U.el('div', {class: 'j-page j-page-r', 'aria-hidden': 'true'}),
    vp, U.el('div', {class: 'j-gutter', 'aria-hidden': 'true'}), U.el('div', {class: 'j-ribbon', 'aria-hidden': 'true'}),
    U.el('div', {class: 'j-head j-head-l'}, sealEl, kindEl, dateEl),
    U.el('div', {class: 'j-head j-head-r'}, stampEl),
    U.el('button', {class: 'j-close', type: 'button', 'aria-label': 'Close', onclick: requestClose}, '✕'),
    prevBtn, nextBtn, edgeL, edgeR, folio,
    U.el('div', {class: 'j-voice', 'aria-hidden': 'true'}, U.el('i', {class: 'j-dot'}), 'THE CURATOR IS READING'));
  root = U.el('div', {class: 'journal-ui', id: 'journalUI', 'aria-hidden': 'true'}, book);
  root.addEventListener('click', e => { if (e.target === root) requestClose(); });   // clicking outside the book closes it
  art.addEventListener('click', onArtClick);
  // pages turn by transform only: the clipped viewport never scrolls (focus or anchoring may try), and a focused link is kept in view
  vp.addEventListener('scroll', () => { if (vp.scrollLeft || vp.scrollTop){ vp.scrollLeft = 0; vp.scrollTop = 0; } }, { passive: true });
  art.addEventListener('focusin', e => {
    const rect = e.target.getBoundingClientRect();
    if (!rect.width || !current) return;
    const spread = spreadFor(rect);
    if (spread !== page) go(spread, false);
  });
  const relayout = e => { if (e.target && e.target.tagName === 'IMG') scheduleLayout(); };
  art.addEventListener('load', relayout, true);
  art.addEventListener('error', relayout, true);
  window.addEventListener('keydown', onKey);
  window.addEventListener('resize', scheduleLayout);
  if (document.fonts) document.fonts.addEventListener('loadingdone', scheduleLayout);
  document.body.appendChild(root);
}

function onKey(e){
  if (!current || e.target.closest('input, textarea, [contenteditable]')) return;   // someone is typing
  if (e.key === 'ArrowRight'){ e.preventDefault(); turn(1); }
  else if (e.key === 'ArrowLeft'){ e.preventDefault(); turn(-1); }
}
function requestClose(){ U.ccall('close_overlay'); close(); }
function close(){
  if (!current) return;
  stopVoice();
  turnTimers.forEach(clearTimeout); turnTimers = [];
  current = null;
  root.classList.remove('open', 'reading'); root.setAttribute('aria-hidden', 'true');
  emit('close');
}
const isOpen = () => !!current;

function onArtClick(e){
  const a = e.target.closest('a');
  if (!a) return;
  const file = a.getAttribute('data-j');
  if (file){ e.preventDefault(); U.ccall('open_journal_file', null, ['string'], [file]); emit('navigate', file); return; }
  if (a.target === '_blank'){
    const href = a.getAttribute('href') || '';
    let host = '';
    try { host = href.startsWith('blob:') ? (a.getAttribute('data-name') || 'the file') : new URL(href, location.href).hostname; } catch (err) { host = ''; }
    JBridge.toast(host ? (href.startsWith('blob:') ? 'Opening ' + host : 'Leaving the house — opening ' + host) : 'Leaving the house');
  }
}

/* ------------------------------------------------------------------ pages: the article in CSS columns, one per page, two visible */
const lastSpread = () => pages - 1 - ((pages - 1) % 2);
function spreadFor(rect){
  // Use the strip's actual position, even if a page turn is still fading out.
  const col = Math.max(0, Math.floor((rect.left - art.getBoundingClientRect().left + 1) / (tw + gut)));
  return col - (col % 2);
}
function turn(dir){
  const target = page + 2 * dir;
  if (target < 0 || target > lastSpread()) return;
  stopVoice();                                   // the reader has taken the book; the Curator falls silent
  go(target, false);
}
function go(p, instant){
  p = Math.max(0, Math.min(p - (p % 2), lastSpread()));
  const changed = p !== page;
  page = p;
  folio.textContent = (page + 1) + ' / ' + pages;
  prevBtn.disabled = edgeL.disabled = page <= 0;
  nextBtn.disabled = edgeR.disabled = page >= lastSpread();
  turnTimers.forEach(clearTimeout); turnTimers = [];
  const x = -page * (tw + gut);
  if (instant || !changed){ art.style.transform = 'translateX(' + x + 'px)'; vp.classList.remove('turn-out', 'turn-in'); }
  else {
    // the page turn: 160 ms out, 260 ms back in
    vp.classList.remove('turn-in'); vp.classList.add('turn-out');
    turnTimers.push(setTimeout(() => {
      art.style.transform = 'translateX(' + x + 'px)'; vp.classList.replace('turn-out', 'turn-in');
      turnTimers.push(setTimeout(() => vp.classList.remove('turn-in'), 280));
    }, 160));
  }
  if (current && current.type === 'entry' && page >= lastSpread()) markRead(current.file, true);
}
function fade(){                                   // new content in an open book: the same soft cross-fade
  vp.classList.remove('turn-in'); vp.classList.add('turn-out');
  turnTimers.push(setTimeout(() => { vp.classList.replace('turn-out', 'turn-in'); turnTimers.push(setTimeout(() => vp.classList.remove('turn-in'), 280)); }, 160));
}
function scheduleLayout(){
  if (!current || layoutReq) return;
  layoutReq = requestAnimationFrame(() => { layoutReq = 0; layout(); });
}
function layout(){
  const vr = vp.getBoundingClientRect();
  const cs = getComputedStyle(book); const v = name => parseFloat(cs.getPropertyValue(name));
  gut = v('--gut') + 2 * v('--padx');                                      // the fold between two columns of type: the gutter plus both inner margins
  if (!(gut >= 0)){ const l = book.querySelector('.j-page-l').getBoundingClientRect(); gut = Math.max(0, book.querySelector('.j-page-r').getBoundingClientRect().left - l.right); }
  tw = (vr.width - gut) / 2;                                               // one page's measure
  art.style.transform = 'none'; vp.scrollLeft = 0; vp.scrollTop = 0;
  // one column wide, the overflowing columns count the pages; then the strip is laid out to its full width
  art.style.columnCount = 'auto'; art.style.columnWidth = tw + 'px'; art.style.width = tw + 'px';
  art.querySelectorAll('pre').forEach(pre => pre.classList.toggle('slip', pre.offsetHeight < vr.height * 0.5));
  pages = Math.max(1, Math.round((art.scrollWidth + gut) / (tw + gut)));
  art.style.columnCount = pages; art.style.columnWidth = 'auto';
  art.style.width = (pages * (tw + gut) - gut + 1) + 'px';
  const reading = lit && lit.range.getClientRects()[0];
  go(reading ? spreadFor(reading) : page, true);
}

/* ------------------------------------------------------------------ link and image policy for the entry being rendered */
const joinPath = (dir, rel) => {
  const out = [];
  for (const part of (String(dir || '').replace(/\/+$/, '') + '/' + String(rel).split(/[?#]/)[0]).split('/')){ if (part === '..') out.pop(); else if (part && part !== '.') out.push(part); }
  return '/' + out.join('/');
};
// `/blog/<slug>`, `blog/<slug>/index.md`, `/now` → the file id the engine knows (`blog/<slug>`, `now`).
// The site's URLs are slugs of its file names (introducing_slatron.md → /blog/introducing-slatron), so ids are compared as slugs.
const slug = s => String(s).toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '');
function entryIdFromHref(href){
  if (/^[a-z][a-z0-9+.-]*:/i.test(href) && !/^https?:/i.test(href)) return null;
  let path = href;
  if (/^https?:/i.test(href)){ try { const u = new URL(href); if (!/(^|\.)justinwoodring\.com$/i.test(u.hostname)) return null; path = u.pathname; } catch (e) { return null; } }
  path = path.split(/[?#]/)[0].replace(/^\/+/, '').replace(/\/index\.md$/i, '').replace(/\.md$/i, '').replace(/\/+$/, '');
  if (!/^(?:now|workshop|blog\/[^/]+|research\/[^/]+)$/i.test(path)) return null;
  if (registryComplete){ const want = slug(path); for (const id of registry) if (slug(id) === want) return id; return null; }
  return path;
}
function linkPolicy(href, entry){
  const id = entryIdFromHref(href);
  if (id && (!/^https?:/i.test(href) || slug(id) !== slug(entry.file))) {
    return { href: '#', attrs: 'data-j="' + attr(id) + '"' };
  }
  if (/^(?:mailto|https?):/i.test(href)) return { href, attrs: EXT };
  if (/:/.test(href) || href.startsWith('//')) return null;      // anything else with a scheme stays plain text
  const local = entry.dir ? U.memfsUrl(joinPath(entry.dir, href)) : null;     // a file beside the entry (a poster, a pdf)
  if (local) return { href: local, attrs: EXT + ' data-name="' + attr(href.split('/').pop()) + '"' };
  const slash = String(entry.file || '').lastIndexOf('/');
  const dir = slash >= 0 && !href.startsWith('/') ? String(entry.file).slice(0, slash) + '/' : '';   // a relative link resolves against the entry's own folder
  return { href: SITE + '/' + dir + href.replace(/^\.?\//, '').replace(/\/+$/, ''), attrs: EXT };
}
const imagePolicy = (src, entry) => /^(https?:)?\/\//i.test(src) ? src : U.memfsUrl(joinPath(entry.dir, src));
const stripFrontMatter = md => String(md || '').replace(/^\uFEFF?\+\+\+[\s\S]*?\n\+\+\+[ \t]*\n?/, '');
const fmtDate = d => { const m = /^(\d{4})-(\d{2})-(\d{2})/.exec(String(d || '')); return m ? (+m[3]) + ' ' + MONTHS[+m[2] - 1] + ' ' + m[1] : String(d || ''); };
function stamp(on, animate){
  stampEl.style.display = on ? '' : 'none';
  if (on && animate){ stampEl.style.animation = 'none'; void stampEl.offsetWidth; stampEl.style.animation = ''; }
}

/* ------------------------------------------------------------------ open: an entry, or the index */
function open(entry){
  if (!entry) return;
  ensureDom();
  const wasOpen = !!current;
  stopVoice();
  current = { type: 'entry', file: entry.file || '', read: !!(entry.read || isRead(entry.file)) };
  registry.add(entry.file || '');
  const kind = KIND[entry.kind] || KIND.essay;
  sealEl.textContent = kind[0]; kindEl.textContent = kind[1]; dateEl.textContent = fmtDate(entry.date);
  stamp(current.read, false);
  const body = DessendreMarkdown.render(stripFrontMatter(entry.md), { link: href => linkPolicy(href, entry), image: src => imagePolicy(src, entry) });
  const title = String(entry.title || '');
  art.innerHTML = '<header class="j-entry-head"><h1 class="j-h1' + (title.length > 60 ? ' long' : '') + '">' + esc(title) + '</h1><div class="j-orn" aria-hidden="true"><i></i><span>❦</span><i></i></div>'
    + (entry.description ? '<p class="j-standfirst">' + esc(entry.description) + '</p>' : '') + '</header>' + (body ? '<div class="j-body">' + body + '</div>' : '');
  page = 0;
  if (!wasOpen) show();                 // shown before the speech map is built: closed, the book is aria-hidden
  decorateInitial();
  buildSpeechMap();
  layout(); if (wasOpen) fade();
  startVoice();
}
function openIndex(shelves){
  ensureDom();
  const wasOpen = !!current;
  stopVoice();
  shelves = Array.isArray(shelves) ? shelves : [];
  let total = 0, readCount = 0;
  const html = shelves.map(shelf => {
    const entries = Array.isArray(shelf.entries) ? shelf.entries : [];
    const label = shelf.label || (KIND[shelf.kind] || KIND.essay)[1];
    const rows = entries.map(en => {
      registry.add(en.file || ''); total++;
      const done = !!(en.read || isRead(en.file)); if (done) readCount++;
      return '<li><a href="#" data-j="' + attr(en.file || '') + '"><span class="j-toc-title">' + esc(en.title || en.file || '') + '</span><span class="j-toc-dots" aria-hidden="true"></span>'
        + (en.date ? '<span class="j-toc-date">' + esc(fmtDate(en.date)) + '</span>' : '') + '<span class="j-wax' + (done ? ' read' : '') + '" role="img" aria-label="' + (done ? 'read' : 'not read yet') + '"></span></a></li>';
    }).join('');
    return '<section class="j-shelf"><h2 class="j-shelf-h"><span>' + esc(label) + '</span><i aria-hidden="true"></i><span class="j-shelf-n" data-nospeak>' + entries.length + '</span></h2><ul class="j-toc">' + rows + '</ul></section>';
  }).join('');
  registryComplete = true;
  current = { type: 'index' };
  sealEl.textContent = '❦'; kindEl.textContent = 'INDEX'; dateEl.textContent = total + ' entries · ' + readCount + ' read';
  stamp(false, false);
  art.innerHTML = '<header class="j-entry-head"><h1 class="j-h1">The Writing Archive</h1><div class="j-orn" aria-hidden="true"><i></i><span>❦</span><i></i></div></header><div class="j-body j-toc-body">' + html + '</div>';
  page = 0;
  if (!wasOpen) show();
  buildSpeechMap();
  layout(); if (wasOpen) fade();
  startVoice();
}
function show(){
  root.classList.add('open'); root.setAttribute('aria-hidden', 'false'); applyIndicator();
  root.querySelector('.j-close').focus({ preventScroll: true });
}

// Raise a real grapheme in place; a float takes it out of its word and can fragment into the wrong column.
function decorateInitial(){
  const p = art.querySelector('.j-body > p');
  if (!p) return;
  const walker = document.createTreeWalker(p, NodeFilter.SHOW_TEXT);
  for (let node = walker.nextNode(); node; node = walker.nextNode()){
    const raw = node.data;
    const start = raw.search(/[^\s\p{P}]/u);
    if (start < 0) continue;   // opening punctuation (even in a separate inline element) stays in place
    const letter = /^\p{L}\p{M}*/u.exec(raw.slice(start));
    if (!letter || node.parentElement.closest('code, [data-nospeak], [aria-hidden="true"]')) return;
    const initial = GRAPHEMES ? GRAPHEMES.segment(raw).containing(start).segment : letter[0];
    const span = document.createElement('span'); span.className = 'j-drop';
    const range = document.createRange();
    range.setStart(node, start); range.setEnd(node, start + initial.length);
    range.surroundContents(span);
    return;
  }
}

/* ------------------------------------------------------------------ the Curator's voice */
// the spoken text is built from the text nodes themselves (code and placeholders left out), whitespace collapsed
// to single spaces exactly as DessendreSpeech.chunk does, so its charIndex offsets land on these sentences
function buildSpeechMap(){
  sentences = []; speechText = '';
  const walker = document.createTreeWalker(art, NodeFilter.SHOW_TEXT, { acceptNode: n => n.parentElement.closest('pre, [data-nospeak], [aria-hidden="true"], script, style') ? NodeFilter.FILTER_REJECT : NodeFilter.FILTER_ACCEPT });
  const groups = []; let last = null;
  for (let n = walker.nextNode(); n; n = walker.nextNode()){
    const block = n.parentElement.closest(BLOCKS) || art;
    if (block !== last){ groups.push({ block, nodes: [] }); last = block; }
    groups[groups.length - 1].nodes.push(n);
  }
  for (const g of groups){
    let text = ''; const segs = []; let pendingSpace = false;
    for (const node of g.nodes){
      const prev = node.previousSibling;
      if (text && prev && prev.nodeName === 'BR') pendingSpace = true;
      const raw = node.nodeValue; let i = 0;
      while (i < raw.length){
        if (/\s/.test(raw[i])){ pendingSpace = true; i++; continue; }
        let j = i; while (j < raw.length && !/\s/.test(raw[j])) j++;
        if (text && pendingSpace) text += ' ';
        pendingSpace = false;
        segs.push({ start: text.length, end: text.length + j - i, node, off: i });
        text += raw.slice(i, j); i = j;
      }
    }
    if (!text) continue;
    const base = speechText.length ? speechText.length + 1 : 0;
    speechText += (speechText ? ' ' : '') + text;
    for (const [s, e] of sentenceBounds(g.block, text)) sentences.push({ start: base + s, end: base + e, segs: segs.filter(x => x.start >= s && x.end <= e) });
  }
}
function sentenceBounds(block, text){
  if (/^H[1-6]$/.test(block.tagName) || block.classList.contains('j-h1') || block.classList.contains('j-standfirst') || block.classList.contains('j-shelf-h')) return [[0, text.length]];
  const out = []; let s = 0; const re = /[.!?…]+[”’"')\]]*/g; let m;
  while ((m = re.exec(text))){
    const end = m.index + m[0].length;
    let k = end; while (text[k] === ' ') k++;
    if (k >= text.length) break;                                   // the end of the block
    if (k === end) continue;                                        // "3.14": the dot is inside a word
    const before = text.slice(0, m.index);
    if (!/[A-Z0-9"“‘'(\[]/.test(text[k]) || ABBREV.test(before) || INITIAL.test(before)) continue;   // an abbreviation, or no capital follows
    out.push([s, end]); s = end; re.lastIndex = k;
  }
  out.push([s, text.length]);
  return out;
}
function rangeOf(sent){
  const first = sent.segs[0]; const last = sent.segs[sent.segs.length - 1];
  const r = document.createRange();
  r.setStart(first.node, first.off); r.setEnd(last.node, last.off + last.end - last.start);
  return r;
}
const highlightApi = (typeof CSS !== 'undefined' && CSS.highlights && typeof Highlight !== 'undefined') ? CSS.highlights : null;
function highlightAt(idx){
  if (!sentences.length) return;
  let lo = 0, hi = sentences.length - 1;
  while (lo < hi){ const mid = (lo + hi + 1) >> 1; if (sentences[mid].start <= idx) lo = mid; else hi = mid - 1; }
  const sent = sentences[lo];
  if (sent === lit) return;
  clearHighlight(); lit = sent;
  const range = sent.range || (sent.range = rangeOf(sent));
  if (highlightApi) highlightApi.set('j-saying', new Highlight(range));
  else { const b = range.startContainer.parentElement.closest(BLOCKS); if (b) b.classList.add('j-saying'); }
  // kept in view: the sentence's column decides the spread
  const rect = range.getClientRects()[0];
  if (rect){
    const spread = spreadFor(rect);
    if (spread !== page) go(spread, false);
  }
}
function clearHighlight(){
  if (highlightApi) highlightApi.delete('j-saying');
  art.querySelectorAll('.j-saying').forEach(el => el.classList.remove('j-saying'));
  lit = null;
}

function startVoice(){
  forcedIndicator = null;
  if (!Speech || !Speech.enabled || !speechText){ applyIndicator(); return; }
  const token = ++voiceToken; let reached = -1;    // the furthest boundary the voice has spoken to
  Speech.speak(speechText, {
    onBoundary: idx => { if (token === voiceToken){ reached = Math.max(reached, idx); highlightAt(idx); } },
    // the speech engine reports an error the same way as an end: only a voice that reached the last lines has finished
    onEnd: () => { if (token === voiceToken) endVoice(reached >= speechText.length - 200); }
  });
  if (!Speech.speaking()){ voiceToken++; applyIndicator(); return; }    // no voice on this machine: nothing was read
  voiceOn = true; applyIndicator();
  clearInterval(voicePoll);
  voicePoll = setInterval(() => { if (token === voiceToken && !Speech.speaking()) endVoice(false); }, 300);   // stopped from outside (the voice was toggled off)
}
function endVoice(finished){
  voiceToken++; voiceOn = false; forcedIndicator = null;
  clearInterval(voicePoll); voicePoll = null;
  clearHighlight(); applyIndicator();
  if (finished && current && current.type === 'entry') markRead(current.file, true);   // the Curator read it to the end
}
function stopVoice(){ if (voiceOn && Speech) Speech.stop(); endVoice(false); }
function setVoiceIndicator(on){ forcedIndicator = !!on; applyIndicator(); }
function applyIndicator(){ if (root) root.classList.toggle('reading', !!current && (voiceOn || !!forcedIndicator)); }

window.JournalUI = { open, openIndex, close, isOpen, markRead, isRead, readListJSON, on, setVoiceIndicator };
})();
