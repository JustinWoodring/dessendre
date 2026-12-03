// 05_markdown.js — DessendreMarkdown.render(md, opts) → safe HTML string.
// CommonMark written from scratch (block structure + delimiter-stack emphasis) with the GFM subset the
// journals use: tables, strikethrough, bare URLs. Raw HTML is escaped, never passed through as markup.
//   opts.link(href)   → {href, attrs} | null (render the link text as plain text)
//   opts.image(src)   → url | Promise<url> | null (a null or a failed load becomes a framed placeholder)
(function(){
'use strict';

/* ------------------------------------------------------------------ text helpers */
const esc = s => String(s).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/"/g,'&quot;');
const attr = s => esc(s).replace(/'/g,'&#39;');
const ASCII_PUNCT = /[!-/:-@[-`{-~]/;
const UNICODE_PUNCT = /^[\p{P}\p{S}]$/u;
const isWs = c => c === undefined || /\s/.test(c);
const isPunct = c => c !== undefined && (ASCII_PUNCT.test(c) || UNICODE_PUNCT.test(c));
const rstrip = s => s.replace(/[ \t]+$/, '');

const ENTITIES = {
  amp:'&', lt:'<', gt:'>', quot:'"', apos:"'", nbsp:'\u00a0', iexcl:'\u00a1', cent:'\u00a2', pound:'\u00a3', curren:'\u00a4', yen:'\u00a5',
  brvbar:'\u00a6', sect:'\u00a7', uml:'\u00a8', copy:'\u00a9', ordf:'\u00aa', laquo:'\u00ab', not:'\u00ac', shy:'\u00ad', reg:'\u00ae', macr:'\u00af',
  deg:'\u00b0', plusmn:'\u00b1', sup2:'\u00b2', sup3:'\u00b3', acute:'\u00b4', micro:'\u00b5', para:'\u00b6', middot:'\u00b7', cedil:'\u00b8', sup1:'\u00b9',
  ordm:'\u00ba', raquo:'\u00bb', frac14:'\u00bc', frac12:'\u00bd', frac34:'\u00be', iquest:'\u00bf', times:'\u00d7', divide:'\u00f7',
  Agrave:'\u00c0', Aacute:'\u00c1', Acirc:'\u00c2', Atilde:'\u00c3', Auml:'\u00c4', Aring:'\u00c5', AElig:'\u00c6', Ccedil:'\u00c7', Egrave:'\u00c8', Eacute:'\u00c9',
  Ecirc:'\u00ca', Euml:'\u00cb', Igrave:'\u00cc', Iacute:'\u00cd', Icirc:'\u00ce', Iuml:'\u00cf', ETH:'\u00d0', Ntilde:'\u00d1', Ograve:'\u00d2', Oacute:'\u00d3',
  Ocirc:'\u00d4', Otilde:'\u00d5', Ouml:'\u00d6', Oslash:'\u00d8', Ugrave:'\u00d9', Uacute:'\u00da', Ucirc:'\u00db', Uuml:'\u00dc', Yacute:'\u00dd', THORN:'\u00de', szlig:'\u00df',
  agrave:'\u00e0', aacute:'\u00e1', acirc:'\u00e2', atilde:'\u00e3', auml:'\u00e4', aring:'\u00e5', aelig:'\u00e6', ccedil:'\u00e7', egrave:'\u00e8', eacute:'\u00e9',
  ecirc:'\u00ea', euml:'\u00eb', igrave:'\u00ec', iacute:'\u00ed', icirc:'\u00ee', iuml:'\u00ef', eth:'\u00f0', ntilde:'\u00f1', ograve:'\u00f2', oacute:'\u00f3',
  ocirc:'\u00f4', otilde:'\u00f5', ouml:'\u00f6', oslash:'\u00f8', ugrave:'\u00f9', uacute:'\u00fa', ucirc:'\u00fb', uuml:'\u00fc', yacute:'\u00fd', thorn:'\u00fe', yuml:'\u00ff',
  OElig:'\u0152', oelig:'\u0153', Scaron:'\u0160', scaron:'\u0161', Yuml:'\u0178', fnof:'\u0192', circ:'\u02c6', tilde:'\u02dc',
  ensp:'\u2002', emsp:'\u2003', thinsp:'\u2009', zwnj:'\u200c', zwj:'\u200d', lrm:'\u200e', rlm:'\u200f', ndash:'\u2013', mdash:'\u2014',
  lsquo:'\u2018', rsquo:'\u2019', sbquo:'\u201a', ldquo:'\u201c', rdquo:'\u201d', bdquo:'\u201e', dagger:'\u2020', Dagger:'\u2021', bull:'\u2022', hellip:'\u2026',
  permil:'\u2030', prime:'\u2032', Prime:'\u2033', lsaquo:'\u2039', rsaquo:'\u203a', oline:'\u203e', frasl:'\u2044', euro:'\u20ac',
  image:'\u2111', weierp:'\u2118', real:'\u211c', trade:'\u2122', alefsym:'\u2135', larr:'\u2190', uarr:'\u2191', rarr:'\u2192', darr:'\u2193', harr:'\u2194', crarr:'\u21b5',
  lArr:'\u21d0', uArr:'\u21d1', rArr:'\u21d2', dArr:'\u21d3', hArr:'\u21d4', forall:'\u2200', part:'\u2202', exist:'\u2203', empty:'\u2205', nabla:'\u2207', isin:'\u2208',
  notin:'\u2209', ni:'\u220b', prod:'\u220f', sum:'\u2211', minus:'\u2212', lowast:'\u2217', radic:'\u221a', prop:'\u221d', infin:'\u221e', ang:'\u2220', and:'\u2227',
  or:'\u2228', cap:'\u2229', cup:'\u222a', int:'\u222b', there4:'\u2234', sim:'\u223c', cong:'\u2245', asymp:'\u2248', ne:'\u2260', equiv:'\u2261', le:'\u2264', ge:'\u2265',
  sub:'\u2282', sup:'\u2283', nsub:'\u2284', sube:'\u2286', supe:'\u2287', oplus:'\u2295', otimes:'\u2297', perp:'\u22a5', sdot:'\u22c5',
  lceil:'\u2308', rceil:'\u2309', lfloor:'\u230a', rfloor:'\u230b', lang:'\u27e8', rang:'\u27e9', loz:'\u25ca', spades:'\u2660', clubs:'\u2663', hearts:'\u2665', diams:'\u2666',
  alpha:'\u03b1', beta:'\u03b2', gamma:'\u03b3', delta:'\u03b4', epsilon:'\u03b5', zeta:'\u03b6', eta:'\u03b7', theta:'\u03b8', iota:'\u03b9', kappa:'\u03ba', lambda:'\u03bb',
  mu:'\u03bc', nu:'\u03bd', xi:'\u03be', omicron:'\u03bf', pi:'\u03c0', rho:'\u03c1', sigmaf:'\u03c2', sigma:'\u03c3', tau:'\u03c4', upsilon:'\u03c5', phi:'\u03c6', chi:'\u03c7',
  psi:'\u03c8', omega:'\u03c9', Alpha:'\u0391', Beta:'\u0392', Gamma:'\u0393', Delta:'\u0394', Epsilon:'\u0395', Zeta:'\u0396', Eta:'\u0397', Theta:'\u0398', Iota:'\u0399',
  Kappa:'\u039a', Lambda:'\u039b', Mu:'\u039c', Nu:'\u039d', Xi:'\u039e', Omicron:'\u039f', Pi:'\u03a0', Rho:'\u03a1', Sigma:'\u03a3', Tau:'\u03a4', Upsilon:'\u03a5',
  Phi:'\u03a6', Chi:'\u03a7', Psi:'\u03a8', Omega:'\u03a9'
};
function decodeEntity(m){
  const body = m.slice(1, -1);
  if (body[0] !== '#') return Object.prototype.hasOwnProperty.call(ENTITIES, body) ? ENTITIES[body] : null;
  const hex = body[1] === 'x' || body[1] === 'X';
  const cp = parseInt(body.slice(hex ? 2 : 1), hex ? 16 : 10);
  if (!(cp > 0) || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return '\uFFFD';
  return String.fromCodePoint(cp);
}
const decodeEntities = s => s.replace(/&(?:#[xX][0-9a-fA-F]{1,6}|#[0-9]{1,7}|[a-zA-Z][a-zA-Z0-9]{1,47});/g, m => { const d = decodeEntity(m); return d === null ? m : d; });
// label = plain text (escapes and entities resolved), whitespace collapsed, case-folded
const normalizeLabel = s => decodeEntities(s).replace(/\s+/g, ' ').trim().toLowerCase();

/* ------------------------------------------------------------------ links: what may be an href at all */
function safeHref(h){
  if (h == null) return null;
  h = String(h).replace(/[\t\n\r\u0000-\u001f\x7f]/g, '').trim();
  const m = /^([a-zA-Z][a-zA-Z0-9+.\-]*):/.exec(h);
  if (m && !/^(?:https?|mailto|blob)$/i.test(m[1])) return null;   // blob: a file the pack carries
  return h;
}
function resolveLink(href, opts){
  let r;
  if (typeof opts.link === 'function'){ r = opts.link(href); if (r == null) return null; }
  else r = { href, attrs: /^(?:https?|mailto):/i.test(String(href).trim()) ? 'target="_blank" rel="noopener noreferrer"' : '' };
  if (typeof r === 'string') r = { href: r };
  const href2 = safeHref(r.href);
  if (href2 == null) return null;
  return { href: href2, attrs: typeof r.attrs === 'string' ? r.attrs.trim() : '' };
}

/* ------------------------------------------------------------------ block structure */
const HTML_BLOCK_TAGS = new Set(('address article aside base basefont blockquote body caption center col colgroup dd details dialog dir div dl dt fieldset figcaption figure footer form frame frameset h1 h2 h3 h4 h5 h6 head header hr html iframe legend li link main menu menuitem nav noframes ol optgroup option p param search section summary table tbody td tfoot th thead title tr track ul').split(' '));

const isBlank = l => !l.trim();
const indent = l => /^ */.exec(l)[0].length;
// leading tabs expand to the next tab stop of four; tabs inside the text are kept
function detab(l){ let i = 0, col = 0; while (i < l.length){ const c = l[i]; if (c === ' ') col++; else if (c === '\t') col += 4 - col % 4; else break; i++; } return i ? ' '.repeat(col) + l.slice(i) : l; }
const isThematic = t => /^(?:\*[ \t]*){3,}$/.test(t) || /^(?:_[ \t]*){3,}$/.test(t) || /^(?:-[ \t]*){3,}$/.test(t);
const isSetext = t => /^(?:=+|-+)[ \t]*$/.test(t);

function atx(t, used){
  const s = t.slice(used);
  if (/^[ \t]*#+[ \t]*$/.test(s)) return '';
  return s.replace(/[ \t]+#+[ \t]*$/, '').replace(/[ \t]+$/, '');
}

function matchItem(t, ind){
  let m = /^([-+*])([ \t]+|$)(.*)$/.exec(t);
  if (m) return itemInfo(ind || 0, false, m[1], 0, 1, m[2], m[3]);
  m = /^(\d{1,9})([.)])([ \t]+|$)(.*)$/.exec(t);
  if (m) return itemInfo(ind || 0, true, m[2], parseInt(m[1], 10), m[1].length + 1, m[3], m[4]);
  return null;
}
// width: marker width; sp: columns between the marker and the text (a tab runs to its tab stop)
function itemInfo(ind, ordered, delim, num, width, ws, rest){
  let sp = 0;
  for (const ch of ws){ const col = ind + width + sp; sp += ch === '\t' ? 4 - col % 4 : 1; }
  return { ordered, delim, num, width, sp, rest, empty: !rest.trim() };
}
const sameList = (a, b) => a.ordered === b.ordered && a.delim === b.delim;

// a line that starts a block which may interrupt a paragraph (lazy-continuation test); only lines indented ≤ 3 qualify
function canInterrupt(t, ind){
  if (ind > 3) return false;
  if (t[0] === '>' || /^#{1,6}(?:[ \t]+|$)/.test(t) || isThematic(t)) return true;
  const f = /^(`{3,}|~{3,})(.*)$/.exec(t);
  if (f && !(f[1][0] === '`' && f[2].includes('`'))) return true;
  const it = matchItem(t, ind);
  if (it && !it.empty && (!it.ordered || it.num === 1)) return true;
  return htmlType(t, true) > 0;
}
// would the inner parser hold a paragraph open after this line? `prev`: whether one was open before it
function paraOpen(s, prev){
  if (!s.trim()) return false;
  const ind = indent(s); const t = s.slice(ind);
  if (ind > 3) return !!prev;
  if (t[0] === '>') return paraOpen(t.slice(1).replace(/^[ \t]/, ''), prev);
  if (/^(`{3,}|~{3,})/.test(t) || /^#{1,6}(?:[ \t]+|$)/.test(t) || isThematic(t) || isSetext(t) || htmlType(t, true)) return false;
  const it = matchItem(t, ind);
  if (it) return !it.empty;
  return true;
}

function htmlType(t, inPara){
  if (t[0] !== '<') return 0;
  const l = t.toLowerCase();
  if (/^<(?:pre|script|style|textarea)(?:[ \t]|>|$)/.test(l)) return 1;
  if (l.startsWith('<!--')) return 2;
  if (l.startsWith('<?')) return 3;
  if (/^<![a-z]/.test(l)) return 4;
  if (l.startsWith('<![cdata[')) return 5;
  const m = /^<\/?([a-z][a-z0-9-]*)(?=[\s/>]|$)/i.exec(t);
  if (m && HTML_BLOCK_TAGS.has(m[1].toLowerCase())) return 6;
  if (inPara) return 0;
  if (/^<[a-z][a-z0-9-]*(?:[ \t\n]+[a-z_:][a-z0-9_:.-]*(?:[ \t\n]*=[ \t\n]*(?:[^\s"'<>]+|'[^']*'|"[^"]*"))?)*[ \t\n]*\/?>[ \t]*$/i.test(t)) return 7;
  if (/^<\/[a-z][a-z0-9-]*[ \t\n]*>[ \t]*$/i.test(t)) return 7;
  return 0;
}

function parseBlocks(L, refs, lazy){
  const out = []; const n = L.length; let i = 0; let para = null;
  const flush = () => { if (para){ out.push(...finishParagraph(para, refs)); para = null; } };
  while (i < n){
    const line = detab(L[i]);
    if (!line.trim()){ flush(); i++; continue; }
    const ind = indent(line); const t = line.slice(ind);
    // a lazy continuation line is paragraph text, whatever else it might look like
    if (para && lazy && lazy.has(i)){ para.lines.push(t); i++; continue; }
    // indented code cannot interrupt a paragraph
    if (!para && ind >= 4){
      const buf = [];
      while (i < n && (isBlank(L[i]) || indent(detab(L[i])) >= 4)){ const l = detab(L[i]); buf.push(indent(l) >= 4 ? l.slice(4) : ''); i++; }
      while (buf.length && !buf[buf.length-1].trim()) buf.pop();
      out.push({t:'code', text: buf.join('\n') + (buf.length ? '\n' : ''), lang: ''});
      continue;
    }
    if (ind <= 3){
      let m = /^(`{3,}|~{3,})(.*)$/.exec(t);
      if (m && !(m[1][0] === '`' && m[2].includes('`'))){
        flush(); const fence = m[1]; const buf = []; i++;
        for (; i < n; i++){
          const l = detab(L[i]); const li = indent(l); const lt = l.slice(li);
          if (li <= 3 && lt[0] === fence[0] && /^(?:`+|~+)[ \t]*$/.test(lt) && lt.trim().length >= fence.length){ i++; break; }
          buf.push(l.slice(Math.min(li, ind)));
        }
        out.push({t:'code', text: buf.join('\n') + (buf.length ? '\n' : ''), lang: rstrip(m[2]).trim().split(/\s+/)[0]});
        continue;
      }
      if ((m = /^#{1,6}(?:[ \t]+|$)/.exec(t))){ flush(); out.push({t:'h', level: m[0].trim().length, text: atx(t, m[0].length)}); i++; continue; }
      if (t[0] === '>'){ flush(); const q = parseQuote(L, i, refs); out.push(q.node); i = q.next; continue; }
      if (para && isDelimRow(t)){
        const head = splitRow(para.lines[para.lines.length-1]); const del = splitRow(t);
        if (head.length === del.length){
          const rows = []; para.lines.pop(); if (para.lines.length) flush(); else para = null; i++;
          for (; i < n; i++){
            const l = detab(L[i]); if (!l.trim()) break;
            const li = indent(l); if (li <= 3 && canInterrupt(l.slice(li), li)) break;
            rows.push(padRow(splitRow(l.trim()), head.length));
          }
          out.push({t:'table', align: del.map(alignOf), head, rows});
          continue;
        }
      }
      if (para && isSetext(t)){
        const lines = stripDefs(para.lines, refs);
        para = null; i++;
        if (lines.length){ lines[lines.length-1] = rstrip(lines[lines.length-1]); out.push({t:'h', level: t[0] === '=' ? 1 : 2, text: lines.join('\n')}); }
        else para = {lines: [t]};   // definitions took the whole paragraph: the underline stands alone
        continue;
      }
      if (isThematic(t)){ flush(); out.push({t:'hr'}); i++; continue; }
      const item = matchItem(t, ind);
      if (item && !(para && item.empty) && !(para && item.ordered && item.num !== 1)){
        flush(); const r = parseList(L, i, item, refs); out.push(r.node); i = r.next; continue;
      }
      const ht = htmlType(t, !!para);
      if (ht){ flush(); const r = parseHtml(L, i, ht); out.push({t:'html', text: r.text}); i = r.next; continue; }
    }
    if (!para) para = {lines: []};
    para.lines.push(t);
    i++;
  }
  flush();
  return out;
}

// link reference definitions can only open a paragraph: strip them from its first lines
function stripDefs(lines, refs){
  let text = lines.join('\n');
  for (;;){ const d = matchRefDef(text); if (!d) break; const key = normalizeLabel(d.label); if (!(key in refs)) refs[key] = {dest: d.dest, title: d.title}; text = text.slice(d.end); }
  return text.trim() ? text.replace(/^[ \t\n]+/, '').split('\n') : [];
}
function finishParagraph(para, refs){
  const lines = para.lines.slice(); if (!lines.length) return [];
  lines[lines.length-1] = rstrip(lines[lines.length-1]);
  const rest = stripDefs(lines, refs);
  return rest.length ? [{t:'p', lines: rest}] : [];
}

const WS_CTRL = /[\u0000-\x20\x7f]/;   // CommonMark whitespace: space, tabs, line ends, controls — not U+00A0
// [label]: destination "title"   — destination and title may each sit on the following line
function matchRefDef(s){
  let i = 0; while (s[i] === ' ' && i < 3) i++;
  if (s[i] !== '[') return null;
  let j = i + 1; let label = '';
  for (; j < s.length; j++){
    const c = s[j];
    if (c === '\\' && j + 1 < s.length && ASCII_PUNCT.test(s[j+1])){ label += s[j] + s[j+1]; j++; continue; }
    if (c === '[') return null;
    if (c === ']') break;
    label += c;
  }
  if (s[j] !== ']' || s[j+1] !== ':' || !label.trim() || label.length > 999) return null;
  const skipSpaces = k => { while (s[k] === ' ' || s[k] === '\t') k++; return k; };
  // at most one line end between the parts
  let k = skipSpaces(j + 2); let nl = 0;
  if (s[k] === '\n'){ nl++; k = skipSpaces(k + 1); }
  if (nl > 1 || k >= s.length || s[k] === '[') return null;
  let dest = '';
  if (s[k] === '<'){
    let e = k + 1;
    for (; e < s.length; e++){
      const c = s[e];
      if (c === '\n' || c === '<') return null;
      if (c === '>') break;
      if (c === '\\' && ASCII_PUNCT.test(s[e+1])){ dest += s[e+1]; e++; continue; }
      if (/[\u0000-\u001f]/.test(c)) return null;
      dest += c;
    }
    if (s[e] !== '>') return null;
    k = e + 1;
  } else {
    let depth = 0;
    for (; k < s.length; k++){
      const c = s[k];
      if (c === '\\' && ASCII_PUNCT.test(s[k+1])){ dest += s[k+1]; k++; continue; }
      if (c === '(') depth++;
      else if (c === ')'){ if (depth === 0) break; depth--; }
      else if (WS_CTRL.test(c)) break;
      dest += c;
    }
    if (!dest) return null;
  }
  // a title needs whitespace before it; it may sit on the next line, which then must be the definition's last
  let title = ''; let end = -1;
  const k2 = skipSpaces(k);
  if (k2 > k && /["'(]/.test(s[k2] || '')){
    const p = matchTitle(s, k2);
    if (p){ const e = skipSpaces(p.end); if (s[e] === '\n' || e >= s.length){ title = p.title; end = e; } }
  }
  if (end < 0 && s[k2] === '\n'){
    const e = skipSpaces(k2 + 1);
    if (/["'(]/.test(s[e] || '')){
      const p = matchTitle(s, e);
      if (p){ const e2 = skipSpaces(p.end); if (s[e2] === '\n' || e2 >= s.length){ title = p.title; end = e2; } }
    }
    if (end < 0) end = k2;   // no title on the next line: the definition ends with the destination's line
  }
  if (end < 0 && k2 >= s.length) end = k2;
  if (end < 0) return null;
  return { label, dest: decodeEntities(dest), title: decodeEntities(title), end: end < s.length ? end + 1 : end };
}
// "title", 'title' or (title) starting at s[k]; returns the title and the index after its closing quote
function matchTitle(s, k){
  const q = s[k] === '(' ? ')' : s[k];
  let title = '';
  for (let e = k + 1; e < s.length; e++){
    const c = s[e];
    if (c === '\\' && ASCII_PUNCT.test(s[e+1])){ title += s[e+1]; e++; continue; }
    if (c === q) return { title, end: e + 1 };
    if (c === '(' && q === ')') return null;
    title += c;
  }
  return null;
}

function parseQuote(L, i, refs){
  const inner = []; const lazy = new Set(); let open = false; const n = L.length;
  while (i < n){
    const line = detab(L[i]); const ind = indent(line); const t = line.slice(ind);
    if (ind <= 3 && t[0] === '>'){
      // the marker drops one space; tabs expand by their true column so a partial tab keeps the rest of its tab stop
      const rest = t.slice(1); const ws = /^[ \t]*/.exec(rest)[0]; let col = ind + 1;
      for (const ch of ws) col += ch === '\t' ? 4 - col % 4 : 1;
      inner.push(' '.repeat(Math.max(0, col - ind - 2)) + rest.slice(ws.length));
      open = paraOpen(inner[inner.length-1], open); i++; continue;
    }
    if (!line.trim()) break;
    if (open && !canInterrupt(t, ind)){ lazy.add(inner.length); inner.push(t); i++; continue; }
    break;
  }
  return { node: {t:'quote', children: parseBlocks(inner, refs, lazy)}, next: i };
}

const FENCE_RE = /^(`{3,}|~{3,})(.*)$/;
const fenceStart = cl => { const ind = indent(cl); if (ind > 3) return null; const m = FENCE_RE.exec(cl.slice(ind)); return m && !(m[1][0] === '`' && m[2].includes('`')) ? {ch: m[1][0], len: m[1].length} : null; };
const fenceEnd = (f, cl) => { const s = cl.trim(); return s.length >= f.len && [...s].every(c => c === f.ch); };

function parseList(L, i, first, refs){
  const n = L.length; const items = []; let loose = false; let blankBefore = false;
  while (i < n){
    const line = detab(L[i]); const ind = indent(line); const t = line.slice(ind);
    if (!line.trim()){
      // a blank line continues the list only when the next text line opens an item of the same list
      let k = i; while (k < n && isBlank(L[k])) k++;
      const nt = k < n ? detab(L[k]) : ''; const ni = indent(nt);
      const nm = ni <= 3 && !isThematic(nt.slice(ni)) && matchItem(nt.slice(ni), ni);
      if (!nm || !sameList(nm, first)) break;
      blankBefore = true; i = k; continue;
    }
    const m = ind <= 3 && !isThematic(t) && matchItem(t, ind);
    if (!m || !sameList(m, first)) break;
    if (blankBefore) loose = true;
    blankBefore = false;
    const content = []; const lazy = new Set(); const nested = [];    // nested: [indent, W] of items opened inside this one
    let W = ind + m.width + Math.min(m.sp, 4); let pending = m.empty ? 1 : 0; let lastBlank = false; let itemLoose = false; let open = false; let fence = null;
    if (m.sp >= 5){ content.push(' '.repeat(m.sp - 1) + m.rest); W = ind + m.width + 1; pending = 0; }   // the item opens with indented code
    else if (!m.empty){ content.push(m.rest); open = paraOpen(m.rest, false); fence = fenceStart(m.rest); }
    else W = ind + m.width + 1;
    i++;
    if (m.empty && i < n && isBlank(L[i])) lastBlank = true;   // a marker line followed by a blank line: an empty item
    else while (i < n){
      const l = detab(L[i]);
      if (!l.trim()){ if (fence) content.push(''); else { pending++; lastBlank = true; } i++; continue; }
      const li = indent(l); const lt = l.slice(li);
      if (li >= W){
        const top = nested[nested.length-1];
        if (pending && content.length && !(top && li >= top[1])) itemLoose = true;   // a blank line before a block of this very item
        while (pending--) content.push('');
        pending = 0; lastBlank = false;
        const nm = li <= 3 && matchItem(lt, li);
        if (nm && !isThematic(lt)){ while (nested.length && nested[nested.length-1][0] >= li) nested.pop(); nested.push([li, li + nm.width + Math.min(nm.sp, 4)]); }
        else while (nested.length && nested[nested.length-1][1] > li) nested.pop();
        const cl = l.slice(W); const ci = indent(cl);
        if (fence){ if (ci <= 3 && fenceEnd(fence, cl)) fence = null; }
        else if (ci <= 3) fence = fenceStart(cl);
        content.push(cl); open = paraOpen(cl, open); i++; continue;
      }
      if (li <= 3 && (matchItem(lt, li) || isThematic(lt))) break;     // another item (of any list) or a break ends this item
      if (!lastBlank && open && !canInterrupt(lt, li)){ lazy.add(content.length); content.push(lt); i++; continue; }
      break;
    }
    if (lastBlank) blankBefore = true;
    items.push({children: parseBlocks(content, refs, lazy), loose: itemLoose});
  }
  return { node: {t:'list', ordered: first.ordered, start: first.num, loose: loose || items.some(it => it.loose), items}, next: i };
}

function parseHtml(L, i, type){
  const buf = []; const n = L.length;
  for (; i < n; i++){
    const l = rstrip(detab(L[i])); buf.push(l);
    const lt = l.toLowerCase();
    if (type === 1 && /<\/(?:pre|script|style|textarea)>/.test(lt)){ i++; break; }
    if (type === 2 && lt.includes('-->')){ i++; break; }
    if (type === 3 && lt.includes('?>')){ i++; break; }
    if (type === 4 && lt.includes('>')){ i++; break; }
    if (type === 5 && lt.includes(']]>')){ i++; break; }
    if ((type === 6 || type === 7) && (i + 1 >= n || isBlank(L[i+1]))){ i++; break; }
  }
  return { text: buf.join('\n'), next: i };
}

/* ------------------------------------------------------------------ GFM tables */
function splitRow(line){
  const s = line.trim(); const cells = []; let cur = '';
  for (let k = 0; k < s.length; k++){
    const c = s[k];
    if (c === '\\' && s[k+1] === '|'){ cur += '|'; k++; continue; }
    if (c === '|'){ cells.push(cur); cur = ''; continue; }
    cur += c;
  }
  cells.push(cur);
  if (cells.length > 1 && s[0] === '|' && cells[0] === '') cells.shift();
  if (cells.length > 1 && s[s.length-1] === '|' && cells[cells.length-1] === '') cells.pop();
  return cells.map(c => c.trim());
}
function isDelimRow(t){ if (!t.includes('|')) return false; const cells = splitRow(t); return cells.length > 0 && cells.every(c => /^:?-+:?$/.test(c)); }
const alignOf = c => (c[0] === ':' && c[c.length-1] === ':') ? 'center' : c[c.length-1] === ':' ? 'right' : c[0] === ':' ? 'left' : '';
const padRow = (cells, n) => { const r = cells.slice(0, n); while (r.length < n) r.push(''); return r; };

/* ------------------------------------------------------------------ inlines */
const SPECIAL = /[\\`*_~\[\]<!&\nhw]/;
function runInfo(s, i, len, ch){
  const before = i > 0 ? s[i-1] : undefined; const after = i + len < s.length ? s[i+len] : undefined;
  const bWs = isWs(before), aWs = isWs(after), bP = isPunct(before), aP = isPunct(after);
  const left = !aWs && (!aP || bWs || bP);
  const right = !bWs && (!bP || aWs || aP);
  if (ch === '_') return { canOpen: left && (!right || bP), canClose: right && (!left || aP) };
  return { canOpen: left, canClose: right };
}
// raw HTML inline (open/close tag, comment, processing instruction, declaration, CDATA) — matched so it can be escaped whole
function matchHtmlTag(s, i){
  if (s.startsWith('<!--', i)){
    const end = s.indexOf('-->', i + 4); if (end < 0) return 0;
    const body = s.slice(i + 4, end);
    if (body.startsWith('>') || body.startsWith('->') || body.includes('--') || body.endsWith('-')) return 0;
    return end + 3;
  }
  if (s.startsWith('<?', i)){ const end = s.indexOf('?>', i + 2); return end < 0 ? 0 : end + 2; }
  if (/^<![a-zA-Z]/.test(s.slice(i, i + 3))){ const end = s.indexOf('>', i + 2); return end < 0 ? 0 : end + 1; }
  if (/^<!\[CDATA\[/.test(s.slice(i, i + 9))){ const end = s.indexOf(']]>', i + 9); return end < 0 ? 0 : end + 3; }
  const open = /^<[a-zA-Z][a-zA-Z0-9-]*/.exec(s.slice(i));
  if (open){
    let k = i + open[0].length;
    for (;;){
      const a = /^[\t\n\f ]*[a-zA-Z_:][a-zA-Z0-9_:.-]*(?:[\t\n\f ]*=[\t\n\f ]*(?:[^\t\n\f "'<>=]+|'[^']*'|"[^"]*"))?[\t\n\f ]*/.exec(s.slice(k));
      if (!a) break;
      k += a[0].length;
    }
    const close = /^\/?>/.exec(s.slice(k));
    return close ? k + close[0].length : 0;
  }
  const closeTag = /^<\/[a-zA-Z][a-zA-Z0-9-]*[\t\n\f ]*>/.exec(s.slice(i));
  return closeTag ? i + closeTag[0].length : 0;
}
const AUTOLINK = /^<[a-zA-Z][a-zA-Z0-9+.-]{1,31}:[^\u0000-\x20<>]*>/;
const EMAIL = /^<([a-zA-Z0-9.!#$%&'*+/=?^_`{|}~-]+@[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?(?:\.[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?)*)>/;
const BARE_URL = /^(?:https?:\/\/|www\.)[^\s<>"`]+/i;
function trimUrl(u){
  let end = u.length;
  for (;;){
    const last = u[end-1];
    if ('?!.,:*_~\'"'.includes(last)){ end--; continue; }
    if (last === ')'){
      let o = 0, c = 0; for (let k = 0; k < end; k++){ if (u[k] === '(') o++; else if (u[k] === ')') c++; }
      if (c > o){ end--; continue; }
    }
    break;
  }
  return u.slice(0, end);
}
function validHost(u){
  const m = /^(?:https?:\/\/|www\.)([^\s<>/?#]+)/i.exec(u);
  if (!m) return false;
  const host = m[1].replace(/:\d+$/, '');
  const labels = host.split('.');
  if (!labels.every(l => /^[A-Za-z0-9_-]+$/.test(l))) return false;
  if (/^www\./i.test(u)) return labels.length >= 2 && labels[labels.length-1].length >= 2 && !labels[labels.length-1].includes('_');
  return true;
}

function parseInlines(s, refs, opts){
  const nodes = []; const delims = []; const brackets = [];
  const text = str => { const l = nodes[nodes.length-1]; if (l && l.t === 'text') l.s += str; else nodes.push({t:'text', s: str}); };
  let i = 0; const n = s.length;
  while (i < n){
    const c = s[i];
    if (c === '\n'){
      let hard = false;
      const l = nodes[nodes.length-1];
      if (l && l.t === 'text' && / {2,}$/.test(l.s)){ l.s = l.s.replace(/ +$/, ''); if (!l.s) nodes.pop(); hard = true; }
      else if (l && l.t === 'text') l.s = l.s.replace(/[ \t]+$/, '');
      nodes.push({t:'br', hard});
      i++; while (s[i] === ' ' || s[i] === '\t') i++;
      continue;
    }
    if (c === '\\'){
      const nx = s[i+1];
      if (nx === '\n'){ nodes.push({t:'br', hard:true}); i += 2; while (s[i] === ' ' || s[i] === '\t') i++; continue; }
      if (nx !== undefined && ASCII_PUNCT.test(nx)){ text(nx); i += 2; continue; }
      text('\\'); i++; continue;
    }
    if (c === '`'){
      let j = i; while (s[j] === '`') j++;
      const len = j - i; let k = j; let found = -1;
      while (k < n){
        if (s[k] === '`'){ let k2 = k; while (s[k2] === '`') k2++; if (k2 - k === len){ found = k; break; } k = k2; }
        else k++;
      }
      if (found < 0){ text('`'.repeat(len)); i = j; continue; }
      let body = s.slice(j, found).replace(/\n/g, ' ');
      if (body.length >= 2 && body[0] === ' ' && body[body.length-1] === ' ' && body.trim()) body = body.slice(1, -1);
      nodes.push({t:'code', s: body}); i = found + len; continue;
    }
    if (c === '*' || c === '_' || c === '~'){
      let j = i; while (s[j] === c) j++;
      const len = j - i;
      if (c === '~' && len > 2){ text(s.slice(i, j)); i = j; continue; }
      const info = runInfo(s, i, len, c);
      const tok = {t:'delim', ch: c, len, origLen: len, canOpen: info.canOpen, canClose: info.canClose};
      nodes.push(tok); delims.push(tok); i = j; continue;
    }
    if (c === '[' || (c === '!' && s[i+1] === '[')){
      const b = {t:'bracket', image: c === '!', pos: i, dl: delims.length, active: true};
      nodes.push(b); brackets.push(b); i += c === '!' ? 2 : 1; continue;
    }
    if (c === ']'){
      const next = closeLink(s, i, nodes, delims, brackets, refs, opts);
      if (next >= 0){ i = next; continue; }
      text(']'); i++; continue;
    }
    if (c === '<'){
      const rest = s.slice(i);
      const al = AUTOLINK.exec(rest);
      if (al){ const href = al[0].slice(1, -1); nodes.push({t:'link', href, title: '', nodes: [{t:'text', s: href}]}); i += al[0].length; continue; }
      const em = EMAIL.exec(rest);
      if (em){ nodes.push({t:'link', href: 'mailto:' + em[1], title: '', nodes: [{t:'text', s: em[1]}]}); i += em[0].length; continue; }
      const h = matchHtmlTag(s, i);
      if (h > 0){ nodes.push({t:'html', s: s.slice(i, h)}); i = h; continue; }
      text('<'); i++; continue;
    }
    if (c === '&'){
      const m = /^&(?:#[xX][0-9a-fA-F]{1,6}|#[0-9]{1,7}|[a-zA-Z][a-zA-Z0-9]{1,47});/.exec(s.slice(i));
      if (m){ const d = decodeEntity(m[0]); if (d !== null){ text(d); i += m[0].length; continue; } }
      text('&'); i++; continue;
    }
    if ((c === 'h' || c === 'w') && (i === 0 || /[\s*_~(]/.test(s[i-1]))){
      const m = BARE_URL.exec(s.slice(i));
      if (m){
        const url = trimUrl(m[0]);
        if (!validHost(url)){ text(url[0]); i++; continue; }
        nodes.push({t:'link', href: /^www\./i.test(url) ? 'http://' + url : url, title: '', nodes: [{t:'text', s: url}]});
        i += url.length; continue;
      }
    }
    let j = i + 1;
    while (j < n && !SPECIAL.test(s[j])) j++;
    text(s.slice(i, j)); i = j;
  }
  processEmphasis(nodes, delims, null);
  return nodes;
}

// `]` at s[i]: the newest bracket on the stack tries to close a link or image here. Returns the index after
// the link, or -1 (the bracket is then discarded and the `]` stays as text).
function closeLink(s, i, nodes, delims, brackets, refs, opts){
  const open = brackets[brackets.length-1];
  if (!open) return -1;
  let href = null, title = '', end = -1;
  if (open.active){
    const label = normalizeLabel(s.slice(open.pos + (open.image ? 2 : 1), i));
    const use = (def, e) => { if (def){ href = def.dest; title = def.title; end = e; } };
    const inline = s[i+1] === '(' ? parseLinkTail(s, i + 2) : null;
    if (inline){ href = inline.href; title = inline.title; end = inline.end; }
    else if (s[i+1] === '[' && s[i+2] === ']') use(refs[label], i + 3);                       // collapsed reference [text][]
    else if (s[i+1] === '['){ const e = s.indexOf(']', i + 2); if (e > 0) use(refs[normalizeLabel(s.slice(i + 2, e))], e + 1); }   // full reference
    else use(refs[label], i + 1);                                                            // shortcut reference
  }
  if (href === null){ brackets.pop(); return -1; }
  processEmphasis(nodes, delims, open);
  const oi = nodes.indexOf(open);
  const inner = nodes.splice(oi + 1);
  delims.length = open.dl;
  nodes.splice(oi, 1, {t: open.image ? 'image' : 'link', href, title, nodes: inner});
  brackets.pop();
  if (!open.image) for (const k of brackets) if (!k.image) k.active = false;
  return end;
}

function parseLinkTail(s, k){
  let href = '';
  while (s[k] === ' ' || s[k] === '\t' || s[k] === '\n') k++;
  if (s[k] === '<'){
    let e = k + 1;
    for (; e < s.length; e++){
      const ch = s[e];
      if (ch === '\n' || ch === '<') return null;
      if (ch === '>') break;
      if (ch === '\\' && ASCII_PUNCT.test(s[e+1])){ href += s[e+1]; e++; continue; }
      if (/[\u0000-\u001f]/.test(ch)) return null;
      href += ch;
    }
    if (s[e] !== '>') return null;
    k = e + 1;
  } else {
    let depth = 0;
    for (; k < s.length; k++){
      const ch = s[k];
      if (ch === '\\' && ASCII_PUNCT.test(s[k+1])){ href += s[k+1]; k++; continue; }
      if (ch === '(') depth++;
      else if (ch === ')'){ if (depth === 0) break; depth--; }
      else if (WS_CTRL.test(ch)) break;
      href += ch;
    }
  }
  let title = '';
  const afterDest = k;
  while (s[k] === ' ' || s[k] === '\t' || s[k] === '\n') k++;
  if (k > afterDest && /["'(]/.test(s[k] || '')){ const p = matchTitle(s, k); if (!p) return null; title = p.title; k = p.end; }
  while (s[k] === ' ' || s[k] === '\t' || s[k] === '\n') k++;
  if (s[k] !== ')') return null;
  return { href: decodeEntities(href), title: decodeEntities(title), end: k + 1 };
}
// delimiter-stack emphasis (CommonMark §6.2): only delimiters pushed after `bottom` take part
function processEmphasis(nodes, delims, bottom){
  const start = bottom ? bottom.dl : 0;
  const openersBottom = Object.create(null);
  let k = start;
  while (k < delims.length){
    const closer = delims[k];
    if (closer.dead || !closer.canClose){ k++; continue; }
    const key = closer.ch + ':' + closer.origLen + ':' + (closer.canOpen ? 1 : 0);
    const floor = key in openersBottom ? openersBottom[key] : start;
    let oi = -1;
    for (let j = k - 1; j >= floor; j--){
      const d = delims[j];
      if (d.dead || d.ch !== closer.ch || !d.canOpen) continue;
      else if ((d.canClose || closer.canOpen) && (d.origLen + closer.origLen) % 3 === 0 && !(d.origLen % 3 === 0 && closer.origLen % 3 === 0)) continue;
      oi = j; break;
    }
    if (oi < 0){
      if (!(key in openersBottom)) openersBottom[key] = k;
      if (!closer.canOpen) closer.dead = true;
      k++; continue;
    }
    const opener = delims[oi];
    const whole = closer.ch === '~';   // a strikethrough pair consumes both runs, whatever their lengths
    const use = whole ? closer.len : closer.len >= 2 && opener.len >= 2 ? 2 : 1;
    const ci = nodes.indexOf(closer); const on = nodes.indexOf(opener);
    const inner = nodes.splice(on + 1, ci - on - 1);
    for (let j = oi + 1; j < k; j++) delims[j].dead = true;   // delimiters now inside the node leave the stack
    nodes.splice(on + 1, 0, {t: whole ? 'del' : use === 2 ? 'strong' : 'em', nodes: inner});
    opener.len -= whole ? opener.len : use; closer.len -= use;
    if (opener.len <= 0){ opener.dead = true; nodes.splice(on, 1); }
    if (closer.len <= 0){ closer.dead = true; nodes.splice(nodes.indexOf(closer), 1); k++; }
  }
}

function plainText(nodes){
  let o = '';
  for (const nd of nodes){
    if (nd.t === 'text' || nd.t === 'code') o += nd.s;
    else if (nd.t === 'br') o += ' ';
    else if (nd.t === 'delim') o += nd.ch.repeat(nd.len);
    else if (nd.t === 'bracket') o += nd.image ? '![' : '[';
    else if (nd.t === 'html') o += nd.s;
    else if (nd.t === 'em' || nd.t === 'strong' || nd.t === 'del' || nd.t === 'link' || nd.t === 'image') o += plainText(nd.nodes);
  }
  return o;
}

/* ------------------------------------------------------------------ images: resolve, hydrate, break */
let imgSeq = 0;
const settled = new Map();     // token → outcome, for images resolved before their markup reached the DOM
let observer = null;
function watchImages(){
  if (observer || typeof document === 'undefined' || !document.documentElement || typeof MutationObserver === 'undefined') return;
  observer = new MutationObserver(list => { for (const m of list) for (const node of m.addedNodes) if (node.nodeType === 1) hydrate(node); });
  observer.observe(document.documentElement, {childList: true, subtree: true});
}
function hydrate(node){
  const imgs = [];
  if (node.nodeName === 'IMG' && node.hasAttribute('data-img')) imgs.push(node);
  if (node.querySelectorAll) for (const img of node.querySelectorAll('img[data-img]')) imgs.push(img);
  for (const img of imgs){
    img.addEventListener('error', () => replaceBroken(img));
    const outcome = settled.get(img.getAttribute('data-img'));
    if (outcome){ settled.delete(img.getAttribute('data-img')); if (outcome.url) img.src = outcome.url; else replaceBroken(img); }
    else if (img.hasAttribute('src') && img.complete && !img.naturalWidth) replaceBroken(img);
  }
}
function settleImg(tok, url){
  const live = typeof document !== 'undefined' && document.querySelectorAll ? document.querySelectorAll('img[data-img="' + tok + '"]') : [];
  if (!live.length){ settled.set(tok, {url: url || null}); return; }
  for (const img of live){ if (url) img.src = url; else replaceBroken(img); }
}
const baseName = src => String(src).split(/[\\/]/).pop().split(/[?#]/)[0] || 'image';
function brokenMarkup(src, alt){
  const name = baseName(src);
  return '<span class="md-broken" role="img" aria-label="' + attr(alt || name) + '" data-nospeak><span class="md-broken-frame">' + esc(name) + '</span></span>';
}
function replaceBroken(img){
  const fig = img.closest('figure');
  const span = document.createElement('span');
  span.innerHTML = brokenMarkup(img.getAttribute('data-src') || img.getAttribute('src') || '', img.getAttribute('alt') || '');
  const ph = span.firstChild;
  img.replaceWith(ph);
  if (fig) fig.classList.add('md-missing');
}
function imgMarkup(src, res, alt, title){
  const t = title ? ' title="' + attr(title) + '"' : '';
  if (res && typeof res.then === 'function'){
    const tok = ++imgSeq; watchImages();
    res.then(u => settleImg(tok, u), () => settleImg(tok, null));
    return '<img data-img="' + tok + '" data-src="' + attr(src) + '" alt="' + attr(alt) + '"' + t + '>';
  }
  if (typeof res === 'string' && res){
    const tok = ++imgSeq; watchImages();
    return '<img data-img="' + tok + '" src="' + attr(res) + '" data-src="' + attr(src) + '" alt="' + attr(alt) + '"' + t + '>';
  }
  return brokenMarkup(src, alt);
}
function renderImage(nd, opts, figure){
  const alt = plainText(nd.nodes);
  let res = null;
  if (typeof opts.image === 'function') res = opts.image(nd.href);
  else if (safeHref(nd.href) !== null) res = nd.href;
  const inner = imgMarkup(nd.href, res, alt, nd.title);
  if (!figure) return inner;
  const cap = nd.title || alt;
  return '<figure class="md-fig' + (inner.indexOf('<img') === 0 ? '' : ' md-missing') + '">' + inner + (cap ? '<figcaption>' + esc(cap) + '</figcaption>' : '') + '</figure>\n';
}

/* ------------------------------------------------------------------ HTML */
const langClass = l => l.replace(/[^A-Za-z0-9_+#.-]/g, '');
function renderInline(nodes, opts){
  let o = '';
  for (const nd of nodes){
    switch (nd.t){
      case 'text': o += esc(nd.s); break;
      case 'code': o += '<code>' + esc(nd.s) + '</code>'; break;
      case 'br': o += nd.hard ? '<br>\n' : '\n'; break;
      case 'delim': o += esc(nd.ch.repeat(nd.len)); break;
      case 'bracket': o += nd.image ? '![' : '['; break;
      case 'html': o += esc(nd.s); break;
      case 'em': o += '<em>' + renderInline(nd.nodes, opts) + '</em>'; break;
      case 'strong': o += '<strong>' + renderInline(nd.nodes, opts) + '</strong>'; break;
      case 'del': o += '<del>' + renderInline(nd.nodes, opts) + '</del>'; break;
      case 'link': {
        const a = resolveLink(nd.href, opts);
        if (!a){ o += renderInline(nd.nodes, opts); break; }
        o += '<a href="' + attr(a.href) + '"' + (a.attrs ? ' ' + a.attrs : '') + (nd.title ? ' title="' + attr(nd.title) + '"' : '') + '>' + renderInline(nd.nodes, opts) + '</a>';
        break;
      }
      case 'image': o += renderImage(nd, opts, false); break;
    }
  }
  return o;
}
// a paragraph that is only an image becomes a figure with a caption
const solitaryImage = nodes => { const ns = nodes.filter(nd => !(nd.t === 'text' && !nd.s.trim()) && !(nd.t === 'br')); return ns.length === 1 && ns[0].t === 'image' ? ns[0] : null; };

function renderBlocks(blocks, refs, opts, tight){
  let o = '';
  const inline = s => renderInline(parseInlines(s, refs, opts), opts);
  for (const b of blocks){
    switch (b.t){
      case 'p': {
        const nodes = parseInlines(b.lines.join('\n'), refs, opts);
        const img = solitaryImage(nodes);
        if (img){ o += renderImage(img, opts, true); break; }
        o += tight ? renderInline(nodes, opts) + (b === blocks[blocks.length-1] ? '' : '\n') : '<p>' + renderInline(nodes, opts) + '</p>\n';
        break;
      }
      case 'h': o += '<h' + b.level + '>' + inline(b.text) + '</h' + b.level + '>\n'; break;
      case 'code': o += '<pre><code' + (b.lang ? ' class="lang-' + attr(langClass(b.lang)) + '"' : '') + '>' + esc(b.text) + '</code></pre>\n'; break;
      case 'quote': o += '<blockquote>\n' + renderBlocks(b.children, refs, opts, false) + '</blockquote>\n'; break;
      case 'hr': o += '<hr>\n'; break;
      case 'list': {
        const tag = b.ordered ? 'ol' : 'ul';
        o += '<' + tag + (b.ordered && b.start !== 1 ? ' start="' + b.start + '"' : '') + '>\n';
        for (const it of b.items) o += '<li>' + renderBlocks(it.children, refs, opts, !(b.loose || it.loose)) + '</li>\n';
        o += '</' + tag + '>\n';
        break;
      }
      case 'table': {
        const cell = (tag, k) => '<' + tag + (b.align[k] ? ' style="text-align:' + b.align[k] + '"' : '') + '>';
        o += '<table>\n<thead>\n<tr>' + b.head.map((c, k) => cell('th', k) + inline(c) + '</th>').join('') + '</tr>\n</thead>\n';
        if (b.rows.length){ o += '<tbody>\n'; for (const row of b.rows) o += '<tr>' + row.map((c, k) => cell('td', k) + inline(c) + '</td>').join('') + '</tr>\n'; o += '</tbody>\n'; }
        o += '</table>\n';
        break;
      }
      case 'html': o += '<pre class="md-raw">' + esc(b.text) + '</pre>\n'; break;
    }
  }
  return o;
}

/* ------------------------------------------------------------------ entry */
function render(md, opts){
  opts = opts || {};
  let src = String(md == null ? '' : md).replace(/\r\n?/g, '\n').replace(/\u0000/g, '\uFFFD');
  if (src.charAt(src.length - 1) !== '\n') src += '\n';
  const lines = src.split('\n'); lines.pop();
  const refs = Object.create(null);
  return renderBlocks(parseBlocks(lines, refs), refs, opts, false);
}

window.DessendreMarkdown = { render };
})();
