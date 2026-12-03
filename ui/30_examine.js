// 30_examine.js — the lightbox that reads a document at full size, and the end card.
(function(){
'use strict';
var U = window.Dessendre.util;
var WORLD = window.DessendreWorld;
const JB = window.JBridge = window.JBridge || {};

/* ------------------------------------------------------------------ the lightbox: the object on the left, the Curator's text on the right */
let ex = null, img = null, title = null, sub = null, cap = null, head = null, body = null, links = null;

function mount(){
  if (ex) return;
  const x = U.el('button', { class: 'lb-x', type: 'button', 'aria-label': 'Close' }, '✕');
  x.addEventListener('click', close);
  img = U.el('img', { class: 'ex-img', alt: '' });
  img.addEventListener('error', noImage);                  // the pack carried no such plate
  ex = U.el('div', { id: 'examine', class: 'lightbox', role: 'dialog', 'aria-modal': 'true' },
    U.el('div', { class: 'lb-plate ex-plate' },
      x,
      U.el('figure', { class: 'ex-fig' },
        U.el('div', { class: 'ex-frame' }, U.el('div', { class: 'ex-velvet' }, img, U.el('div', { class: 'ex-void' }))),
        U.el('div', { class: 'ex-brass' }, title = U.el('div', { class: 'ex-title' }), sub = U.el('div', { class: 'ex-sub' })),
        cap = U.el('figcaption', { class: 'ex-cap' })),
      U.el('article', { class: 'ex-art' },
        head = U.el('h2', { class: 'ex-h' }),
        body = U.el('div', { class: 'ex-body' }),
        links = U.el('div', { class: 'ex-links' }))));
  ex.addEventListener('click', e => { if (e.target === ex) close(); });   // the backdrop
  document.body.appendChild(ex);
}
function noImage(){ if (ex) ex.classList.add('noimg'); }

/* a MEMFS path from the pack; a URL the engine already holds is used as is */
function plateUrl(src){
  if (/^(https?:|data:|blob:)/.test(src)) return src;
  const url = U.memfsUrl(src);
  return url || '';
}

/* [{ label, href }] as gilded buttons that leave the house in a new tab */
function linkButtons(box, list){
  box.textContent = '';
  for (const l of (Array.isArray(list) ? list : [])){
    if (!l || !l.href) continue;
    box.appendChild(U.el('a', { class: 'gilt-btn', href: String(l.href), target: '_blank', rel: 'noopener noreferrer' }, String(l.label || l.href)));
  }
}

/* { title, subtitle, image, caption, html, links } — html is already rendered */
JB.examineOpen = (o) => {
  o = o || {};
  mount();
  const t = String(o.title || ''), s = String(o.subtitle || '');
  title.textContent = t; title.style.display = t ? '' : 'none';
  sub.textContent = s;   sub.style.display = s ? '' : 'none';
  cap.textContent = String(o.caption || '');
  head.textContent = t;
  body.innerHTML = String(o.html || '');
  linkButtons(links, o.links);
  ex.classList.remove('noimg');
  const url = o.image ? plateUrl(String(o.image)) : '';
  if (url) img.src = url; else noImage();
  void ex.offsetWidth;                                   // a freshly built lightbox must be styled once before it can fade in
  ex.classList.add('open');
  body.scrollTop = 0;
};
JB.examineClose = () => { if (ex) ex.classList.remove('open'); };
function close(){ JB.examineClose(); U.ccall('close_overlay'); }

/* ------------------------------------------------------------------ the end card: the keeper's name, the thesis, the card tray */
let ec = null, ecHtml = null, ecLinks = null, ecName = null, ecThesis = null;

function mountCard(){
  if (ec) return;
  const back = U.el('button', { class: 'ec-return', type: 'button' }, WORLD.guide.returnLabel);
  back.addEventListener('click', returnToFire);
  ec = U.el('div', { id: 'endcard', role: 'dialog', 'aria-modal': 'true' },
    U.el('div', { class: 'ec-inner' },
      U.el('div', { class: 'ec-rule' }),
      ecName = U.el('h1', { class: 'ec-name' }, WORLD.guide.endName),
      ecThesis = U.el('div', { class: 'ec-thesis' }),
      ecHtml = U.el('div', { class: 'ec-html' }),
      ecLinks = U.el('div', { class: 'ec-links' }),
      back));
  document.body.appendChild(ec);
}

/* { html, links, name?, thesis? } — fades in over 1.2 s; the name and the thesis line under it are the world's */
JB.endCard = (o) => {
  o = o || {};
  mountCard();
  if (o.name) ecName.textContent = String(o.name);
  ecThesis.textContent = String(o.thesis || ''); ecThesis.style.display = o.thesis ? '' : 'none';
  ecHtml.innerHTML = String(o.html || '');
  linkButtons(ecLinks, o.links);
  void ec.offsetWidth;                                   // as above: the card's first showing fades in too
  ec.classList.add('open');
};
JB.endCardClose = () => { if (ec) ec.classList.remove('open'); };
function returnToFire(){ U.ccall('return_to_spawn'); }
})();
