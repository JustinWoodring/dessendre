// 00_core.js — the world's page config, shared state, the voice, the gramophone, the lite toggle, and the JBridge the
// runtime calls. Loaded first. UI modules (journal, curator, examine, audio) build on window.Dessendre, DessendreSpeech and Dessendre.util.
(function(){
'use strict';

/* the world's page: its id (the storage namespace), the guide's names, the voice it speaks with, the rooms' beds.
   A world sets window.DessendreWorld in its page (make_shell.py inlines world.yaml); defaults live here. */
const DEFAULT_GUIDE = { name: 'The Guide', clerk: 'The Clerk', visitor: 'Visitor', ask: 'Ask the guide…', endName: 'The keeper', returnLabel: 'Return' };
const DEFAULT_VOICE = { model: 'LiquidAI/LFM3-Omni-2B-GGUF', tts: 'Perform TTS in American English using a female voice.' };
const DEFAULT_BEDS = { camp: { wind: .7, fire: .4, clock: 0, insects: .4, room: .2, bright: .6 }, room: { wind: .1, fire: .3, clock: .6, insects: 0, room: .7, bright: .2 } };
const WORLD = window.DessendreWorld = window.DessendreWorld || {};
WORLD.id = WORLD.id || 'world';
WORLD.guide = Object.assign({}, DEFAULT_GUIDE, WORLD.guide || {});
WORLD.voice = Object.assign({}, DEFAULT_VOICE, WORLD.voice || {});
WORLD.audio = Object.assign({ beds: DEFAULT_BEDS, default: 'room' }, WORLD.audio || {});
const A = window.Dessendre = { state: { started: false, lite: false }, util: {} };
const $ = id => document.getElementById(id);

/* ------------------------------------------------------------------ ccall through to the engine (safe before the runtime is up) */
A.util.ccall = (name, ret, types, args) => {
  try { return (window.Module && typeof Module.ccall === 'function') ? Module.ccall(name, ret || null, types || [], args || []) : undefined; }
  catch (e) { console.warn('ccall failed', name, e); return undefined; }
};

const bundle = window.DessendreBundle;
const direct = new Set(bundle.direct);
const bundleUrl = (file) => {
  const url = new URL(file.split('/').map(encodeURIComponent).join('/'), document.baseURI);
  if (bundle.versions[file]) url.searchParams.set('v', bundle.versions[file]);
  return url.href;
};
A.util.assetUrl = path => direct.has(path) ? bundleUrl('world-assets' + path) : null;
let deferredLoad, deferredReady = !bundle.deferred.length;
A.loadDeferred = () => {
  if (deferredReady) return Promise.resolve(true);
  if (!deferredLoad) deferredLoad = (async () => {
    const response = await fetch(bundleUrl('deferred.data'));
    if (!response.ok) throw new Error('Deferred assets are unavailable.');
    const data = await response.arrayBuffer();
    if (data.byteLength !== bundle.deferred.reduce((sum, file) => sum + file[1], 0)) throw new Error('Deferred assets are incomplete.');
    let offset = 0;
    const fs = Module.FS;
    try {
      for (const [path, length] of bundle.deferred){
        const cut = path.lastIndexOf('/'), dir = path.slice(0, cut);
        fs.mkdirTree(dir);
        fs.createDataFile(dir, path.slice(cut + 1), new Uint8Array(data, offset, length), true, false, true);
        offset += length;
      }
      deferredReady = !!A.util.ccall('load_deferred_models', 'number');
    } finally {
      // the engine consumed the model geometry and the material maps, but the overlays (exhibits,
      // journals) may still read the other pack files from the page's filesystem
      for (const [path] of bundle.deferred)
        if (fs.analyzePath(path).exists && (path.startsWith('/assets/models/') || path.startsWith('/assets/tex/'))) fs.unlink(path);
    }
    return deferredReady;
  })().catch(error => { console.warn(error); return false; }).finally(() => { deferredLoad = null; });
  return deferredLoad;
};
/* MEMFS → blob URL, so the DOM can show images the wasm pack carries */
const blobCache = new Map();
A.util.memfsUrl = path => {
  const external = A.util.assetUrl(path);
  if (external) return external;
  if (blobCache.has(path)) return blobCache.get(path);
  let url = null;
  try {
    const FS = (window.Module && Module.FS) || window.FS;      // the runtime publishes FS as a global unless it is listed in EXPORTED_RUNTIME_METHODS
    if (FS){ const bytes = FS.readFile(path); const ext = path.slice(path.lastIndexOf('.') + 1).toLowerCase();
      const type = ext === 'png' ? 'image/png' : ext === 'gif' ? 'image/gif' : ext === 'svg' ? 'image/svg+xml' : ext === 'pdf' ? 'application/pdf' : 'image/jpeg';
      url = URL.createObjectURL(new Blob([bytes], { type })); }
  } catch (e) { url = null; }
  blobCache.set(path, url);
  return url;
};
A.util.memfsText = path => {
  try { const FS = window.Module && Module.FS; return FS ? new TextDecoder().decode(FS.readFile(path)) : null; } catch (e) { return null; }
};
A.util.memfsList = dir => {
  try { const FS = window.Module && Module.FS; if (!FS) return [];
    return FS.readdir(dir).filter(n => n !== '.' && n !== '..'); } catch (e) { return []; }
};

/* ------------------------------------------------------------------ dom helpers */
A.util.esc = s => String(s).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/"/g,'&quot;');
A.util.el = (tag, attrs, ...children) => {
  const e = document.createElement(tag);
  if (attrs) for (const k in attrs){ const v = attrs[k]; if (v == null || v === false) continue;
    if (k === 'class') e.className = v; else if (k === 'style' && typeof v === 'object') Object.assign(e.style, v); else if (k.slice(0,2) === 'on') e.addEventListener(k.slice(2), v); else e.setAttribute(k, v); }
  for (const c of children){ if (c == null) continue; e.appendChild(typeof c === 'string' ? document.createTextNode(c) : c); }
  return e;
};
A.util.storage = {
  get(k, d){ try { const v = localStorage.getItem(WORLD.id + '.' + k); return v == null ? d : JSON.parse(v); } catch (e) { return d; } },
  set(k, v){ try { localStorage.setItem(WORLD.id + '.' + k, JSON.stringify(v)); } catch (e) {} }
};
// iPadOS can send a Mac desktop user agent; Macs do not have a multi-touch screen.
const mobile = A.state.mobile = /Android|iPhone|iPad|iPod/i.test(navigator.userAgent)
  || navigator.userAgentData?.platform === 'Android'
  || (navigator.platform === 'MacIntel' && navigator.maxTouchPoints > 1);
A.state.voice = A.util.storage.get('voice', !mobile && WORLD.voice.enabledByDefault === true);
A.state.music = A.util.storage.get('music', WORLD.audio.lofiByDefault === true);

/* One browser-local LFM3-Omni session handles speech and answers. */
const VOICE_MODULE = 'https://huggingface.co/spaces/LiquidAI/LFM3-Omni-2B-WebGPU/resolve/9c2fb176f4c222da394e8037d3c0d0837f70b978/Lfm3OmniForConditionalGeneration.js';
async function loadVoiceModule(){
  const response = await fetch(VOICE_MODULE, {
    credentials: 'omit', integrity: 'sha256-d4IZSUEvXdbWDjfyJBXw5xRU5l9qc5KFKcb77A8s8ss='
  });
  if (!response.ok) throw new Error('the voice library could not be downloaded');
  // The pinned download is text/plain; import the verified, self-contained module as JavaScript.
  const url = URL.createObjectURL(new Blob([await response.blob()], { type: 'text/javascript' }));
  try { return await import(url); }
  finally { URL.revokeObjectURL(url); }
}
const Voice = A.Voice = {
  state: 'sleep', note: '', ctx: null, session: null, listeners: [], _chain: Promise.resolve(),
  onChanged(f){ this.listeners.push(f); },
  set(state, note){ this.state = state; this.note = note; for (const f of this.listeners){ try { f(state); } catch (e) {} } },
  unlockAudio(){
    if (!this.ctx){
      const AC = window.AudioContext || window.webkitAudioContext;
      if (AC) this.ctx = new AC({ latencyHint: 'interactive' });
    }
    if (this.ctx?.state === 'suspended') this.ctx.resume().catch(() => {});
  },
  /* The model is a big download, so it starts only when the visit has asked for it: voice turned on
     (a toggle is the ask), a question for the familiar, or a spoken line on a machine that can take
     it. A phone never wakes on its own — not at boot, not for a greeting, not when the conversation
     opens — because the weights would be killed there before the ask is even deliberate. */
  wake(force){
    if (this.state !== 'sleep') return this._loading;
    if (!force && (!Speech.enabled || A.state.mobile)) return undefined;
    this._loading = this.load();
    return this._loading;
  },
  async load(){
    this.set('loading', 'waking…');
    try {
      if (!navigator.gpu) throw new Error('no WebGPU in this browser');
      // The weights are about 1.6 GB; browsers that report their memory spare us a crash there.
      if (navigator.deviceMemory && navigator.deviceMemory < 4) throw new Error('this device does not have the memory for the voice model');
      const { Lfm3OmniForConditionalGeneration: Omni } = await loadVoiceModule();
      const check = await Omni.checkAvailability(WORLD.voice.model);
      if (!check?.ok) throw new Error(check?.reason || 'this GPU cannot run the model');
      const model = await Omni.from_pretrained(WORLD.voice.model, { onProgress: c => {
        const note = c?.kind === 'bytes' && c.total > 0 ? Math.min(100, Math.round(c.loaded/c.total*100)) + '%' : c?.message || c?.status || 'getting ready';
        this.set('loading', note);
      } });
      this.session = model.create_session();
      this.set('ready', 'ready');
    } catch (e){ this.set('offline', String(e.message || e).slice(0, 90)); }
  },
  generate(mode, messages, options){
    // Each request has its own voice/locale and must not inherit a prior speaker
    // or a partially generated answer after interruption.
    this.session.reset();
    return this.session.generate(messages, { generation_mode: mode, ...options });
  },
  async text(messages, limit, signal){
    const g = this.generate('text',messages,{ max_new_tokens: limit, signal });
    let text = '';
    try { for await (const c of g) if (c.type === 'text') text += c.text; }
    finally { await g.result.catch(() => null); }
    return text.trim();
  },
  ask(messages, signal){
    return this.serial(async () => {
      if (signal.aborted) return null;
      return await this.text(messages,96,signal) || null;
    });
  },
  serial(job){ const run = this._chain.then(job, job); this._chain = run.then(() => {}, () => {}); return run; }
};
/* Stream 24 kHz mono chunks on a single playback clock. */
function newTurn(){
  const ctx = Voice.ctx, out = ctx.createGain(); out.connect(ctx.destination);
  const sources = new Set(); let playhead = 0, complete = false, ended = false;
  const t = {
    seconds: 0, onended: null,
    push(pcm){                                   // → the context time this chunk starts at
      if (ended) return null;
      if (!playhead) playhead = ctx.currentTime + .16;
      else if (playhead < ctx.currentTime) playhead = ctx.currentTime;
      const buf = ctx.createBuffer(1, pcm.length, 24000); buf.copyToChannel(pcm, 0);
      const s = ctx.createBufferSource(); s.buffer = buf; s.connect(out);
      s.onended = () => { sources.delete(s); if (complete && !sources.size) t.finish(); };
      s.start(playhead); sources.add(s); playhead += buf.duration; t.seconds += buf.duration; return playhead - buf.duration;
    },
    end(){ complete = true; if (!sources.size) t.finish(); },
    stop(){ ended = true; for (const s of sources){ try { s.stop(); } catch (e) {} } sources.clear(); out.disconnect(); },
    finish(){ if (ended) return; ended = true; out.disconnect(); if (t.onended) t.onended(); }
  };
  return t;
}
/* what is marked up is not spoken: tags, emphasis, links (their words are) */
const spoken = text => String(text == null ? '' : text)
  .replace(/<[^>]+>/g, ' ').replace(/!\[[^\]]*\]\([^)]*\)/g, ' ').replace(/\[([^\]]+)\]\([^)]*\)/g, '$1')
  .replace(/[*_`#>|]+/g, ' ').replace(/\s+/g, ' ').trim();

const Speech = A.Speech = {
  enabled: A.state.voice, _speaking: false, _onDuck: null, _onEnd: null, _token: 0, _abort: null, _turn: null, _timers: [], _pending: null,
  ready(){ return Voice.state === 'ready' && !!Voice.ctx; },
  speaking(){ return this._speaking; },
  spoken,
  // text: plain text, its whitespace collapsed (the journal's sentence map is built on the same collapse).
  // opts: { onBoundary(charIndex), onEnd() }
  speak(text, opts){
    this.stop();
    opts = opts || {};
    const s = String(text == null ? '' : text).replace(/\s+/g, ' ').trim();
    if (!this.enabled || !s){ if (opts.onEnd) setTimeout(opts.onEnd, 0); return; }
    if (!this.ready()){                       // not awake yet: the line is remembered, and spoken once the voice arrives
      if (Voice.state === 'sleep' && !A.state.mobile) Voice.wake(true);   // a machine that wants the voice wakes it here; phones wake only by an explicit ask
      if (Voice.state !== 'ready') this._pending = { text: s, t: Date.now() };   // a phone's line is spoken if the model is woken later
      if (opts.onEnd) setTimeout(opts.onEnd, 0); return;
    }
    const token = ++this._token, parts = this.chunk(s), abort = new AbortController();
    this._abort = abort; this._pending = null; this._speaking = true;
    if (this._onDuck) this._onDuck(true);
    const turn = this._turn = newTurn();
    turn.onended = () => { if (token !== this._token) return; this._speaking = false; if (this._onDuck) this._onDuck(false); if (this._onEnd) this._onEnd(); if (opts.onEnd) opts.onEnd(); };
    Voice.serial(() => this._run(parts, opts, token, abort, turn));
  },
  async _run(parts, opts, token, abort, turn){
    let base = 0;
    try {
      for (const part of parts){
        if (token !== this._token) return;
        const text = part.replace(/\bQATT&CK\b/gi, 'Q-attack')
          .replace(/\bSALON D['’]HONNEUR\b/g, "Salon d’honneur");
        const g = Voice.generate('audio', [{ role: 'system', content: WORLD.voice.tts }, { role: 'user', content: text }],
          { max_new_tokens: 65 + 3*text.length, audio_chunk_frames: 6, seed: 17,
            depth_decoder_temperature: .4, depth_decoder_repetition_penalty: 1.2, depth_decoder_repetition_window: 64,
            signal: abort.signal });
        let at = null, seconds = 0;
        try {
          for await (const c of g){
            if (token !== this._token) return;
            if (c.type !== 'audio' || !c.audio?.length) continue;
            const start = turn.push(c.audio);
            if (start === null) continue;
            if (at === null){
              at = start;
              if (opts.onBoundary) this._mark(base, at, token, opts);
            }
            seconds += c.audio.length / 24000;
          }
        } finally { await g.result.catch(() => null); }
        if (at !== null && opts.onBoundary) this._marks(part, base, at, seconds, token, opts);
        base += part.length + 1;
      }
    } catch (e){ if (token === this._token && !(e && e.name === 'AbortError')) console.warn('Dessendre voice:', e); }
    finally { if (token === this._token){ turn.end(); if (!turn.seconds) turn.finish(); } }
  },
  /* the sentence starts of a part, announced as the speech reaches them: each timed by its share of the part's length */
  _marks(part, base, at, seconds, token, opts){
    const marks = []; const re = /(?<=[.!?…])[”’"')\]]*\s+(?=[A-Z“"‘(\d])/g; let m;
    while ((m = re.exec(part))) marks.push(m.index + m[0].length);
    marks.push(part.length);
    for (const k of marks) this._mark(base + k, at + seconds * k / part.length, token, opts);
  },
  _mark(index, at, token, opts){
    this._timers.push(setTimeout(() => { if (token === this._token) opts.onBoundary(index); },
      Math.max(0, (at - Voice.ctx.currentTime) * 1000)));
  },
  stop(){
    this._token++; this._speaking = false; this._pending = null;
    if (this._abort){ this._abort.abort(); this._abort = null; }
    for (const h of this._timers) clearTimeout(h); this._timers = [];
    if (this._turn){ this._turn.stop(); this._turn = null; }
    if (this._onDuck) this._onDuck(false);
  },
  toggle(){ this.enabled = !this.enabled; if (!this.enabled) this.stop(); return this.enabled; },
  // Split long passages at sentence breaks when possible.
  chunk(text){
    const out = []; let s = String(text).replace(/\s+/g,' ').trim();
    while (s.length > 190){ let cut = s.lastIndexOf('.', 190); if (cut < 60) cut = s.lastIndexOf(' ', 190); if (cut < 60) cut = 190; out.push(s.slice(0, cut+1).trim()); s = s.slice(cut+1).trim(); }
    if (s) out.push(s); return out;
  }
};
/* a line at the foot of the screen while the voice wakes, for a moment once it has, for longer when it cannot */
let voiceEl = null, voiceHide = 0;
function voiceStatus(){
  if (!A.state.started) return;
  if (!voiceEl){ voiceEl = A.util.el('div', { id: 'voice', 'aria-live': 'polite' }); (document.getElementById('hud') || document.body).appendChild(voiceEl); }
  clearTimeout(voiceHide);
  if (!Speech.enabled){ voiceEl.classList.remove('show'); return; }
  const name = WORLD.guide.name, s = Voice.state;
  if (s === 'loading'){ voiceEl.textContent = name + '’s voice · ' + (Voice.note || 'waking…'); voiceEl.classList.add('show'); }
  else if (s === 'ready'){ voiceEl.textContent = name + '’s voice · ' + Voice.note; voiceEl.classList.add('show'); voiceHide = setTimeout(() => voiceEl.classList.remove('show'), 3000); }
  else if (s === 'offline'){ voiceEl.textContent = name + ' is silent here · ' + Voice.note; voiceEl.classList.add('show'); voiceHide = setTimeout(() => voiceEl.classList.remove('show'), 8000); }
}
Voice.onChanged(voiceStatus);
Voice.onChanged(s => {                        // the line said while the voice slept is spoken once it wakes, if it is still the last
  if (s !== 'ready' || !Speech._pending || Date.now() - Speech._pending.t > 120000 || !Speech.enabled) return;
  const p = Speech._pending; Speech._pending = null; Speech.speak(p.text);
});

/* ------------------------------------------------------------------ the gramophone (procedural lofi) */
function makeLofi(){
  const AudioCtx = window.AudioContext || window.webkitAudioContext; if (!AudioCtx) return null;
  const ctx = new AudioCtx();
  const master = ctx.createGain(); master.gain.value = 0.0;
  const limiter = ctx.createDynamicsCompressor();
  limiter.threshold.value = -13; limiter.knee.value = 13; limiter.ratio.value = 5;
  limiter.attack.value = .012; limiter.release.value = .19;
  limiter.connect(ctx.destination);
  const warm = ctx.createBiquadFilter(); warm.type = 'lowpass'; warm.frequency.value = 2600; warm.Q.value = .5;
  const tape = ctx.createBiquadFilter(); tape.type = 'highpass'; tape.frequency.value = 45;
  const space = ctx.createDelay(1.0); space.delayTime.value = .31;
  const fb = ctx.createGain(); fb.gain.value = .24; const wet = ctx.createGain(); wet.gain.value = .18;
  master.connect(warm); warm.connect(tape); tape.connect(limiter);
  tape.connect(space); space.connect(fb); fb.connect(space); space.connect(wet); wet.connect(limiter);
  const len = ctx.sampleRate*4, buf = ctx.createBuffer(1,len,ctx.sampleRate), d = buf.getChannelData(0);
  let seed = 7;
  const rnd = () => (seed = (seed*1103515245+12345)>>>0, ((seed>>>16)%1000)/1000);
  for (let i=0;i<len;i++){ d[i] = (rnd()-0.5)*0.012; if (rnd() < 0.00012){ const a = 0.25+rnd()*0.5; for (let j=0;j<90 && i+j<len;j++) d[i+j] += (rnd()-0.5)*a*Math.exp(-j/18); } }
  const vin = ctx.createBufferSource(); vin.buffer = buf; vin.loop = true;
  const vg = ctx.createGain(); vg.gain.value = .5; vin.connect(vg); vg.connect(master); vin.start();
  const mf = m => 440*Math.pow(2,(m-69)/12);
  const CHORDS = [ {pad:[53,57,60,64,67], bass:29}, {pad:[52,55,59,62], bass:28}, {pad:[50,53,57,60,64], bass:26}, {pad:[48,52,55,59,62], bass:24} ];
  const BPM = 74, SPB = 60/BPM, BAR = SPB*4;
  let bar = 0, next = ctx.currentTime + .1, timer = null, ducked = false, level = .84;
  const osc = (f,t0,dur,type,vol,dest,det=0) => { const o=ctx.createOscillator(), g=ctx.createGain();
    o.type = type; o.frequency.value = f; o.detune.value = det + (Math.sin(t0*0.7)*6);
    g.gain.setValueAtTime(0,t0); g.gain.linearRampToValueAtTime(vol,t0+dur*0.28);
    g.gain.setValueAtTime(vol,t0+dur*0.7); g.gain.linearRampToValueAtTime(0,t0+dur);
    o.connect(g); g.connect(dest||master); o.start(t0); o.stop(t0+dur+.05); };
  const kick = t => { const o=ctx.createOscillator(), g=ctx.createGain(); o.type = 'sine';
    o.frequency.setValueAtTime(105,t); o.frequency.exponentialRampToValueAtTime(38,t+.12);
    g.gain.setValueAtTime(.55,t); g.gain.exponentialRampToValueAtTime(.001,t+.26);
    o.connect(g); g.connect(master); o.start(t); o.stop(t+.3); };
  const nz = (t,dur,freq,vol) => { const b=ctx.createBuffer(1,ctx.sampleRate*dur,ctx.sampleRate), dd=b.getChannelData(0);
    for (let i=0;i<dd.length;i++) dd[i] = (Math.random()*2-1)*Math.exp(-i/dd.length*6);
    const s = ctx.createBufferSource(); s.buffer = b; const f = ctx.createBiquadFilter(); f.type = 'bandpass'; f.frequency.value = freq; f.Q.value = 1.2;
    const g = ctx.createGain(); g.gain.value = vol; s.connect(f); f.connect(g); g.connect(master); s.start(t); };
  function scheduleBar(t){
    const ch = CHORDS[bar % CHORDS.length];
    for (const n of ch.pad){ osc(mf(n), t, BAR*.98, 'triangle', .085, master, Math.random()*8-4); osc(mf(n), t, BAR*.98, 'sine', .046, master, 6); }
    osc(mf(ch.bass), t, SPB*1.9, 'sine', .16); osc(mf(ch.bass), t+SPB*2.5, SPB*1.2, 'sine', .12);
    kick(t); kick(t+SPB*2.5+SPB*0.16*0.5);
    nz(t+SPB*1, .16, 1800, .12); nz(t+SPB*3, .16, 1800, .12);
    for (let e=0;e<8;e++){ const sw = (e%2 ? SPB*0.16 : 0); nz(t+e*SPB/2+sw, .05, 8200, .05); }
    bar++;
  }
  function loop(){ while (next < ctx.currentTime + .35){ scheduleBar(next); next += BAR; } }
  return {
    ctx,
    start(){
      if (timer) return;
      ctx.resume().catch(() => {});
      master.gain.cancelScheduledValues(ctx.currentTime);
      master.gain.setTargetAtTime(ducked ? level*.32 : level,ctx.currentTime,.14);
      if (next <= ctx.currentTime) next = ctx.currentTime + .035;
      loop(); timer = setInterval(loop,100);
    },
    stop(){
      if (timer){ clearInterval(timer); timer = null; }
      master.gain.setTargetAtTime(0,ctx.currentTime,.08);
    },
    playing(){ return !!timer; },
    duck(on){ ducked = on; if (timer) master.gain.setTargetAtTime(on ? level*0.32 : level, ctx.currentTime, .25); },
    setLevel(v){ level = Math.max(0, Math.min(1, v)); if (timer) master.gain.setTargetAtTime(ducked ? level*0.32 : level, ctx.currentTime, .25); }
  };
}
let lofi = null;
const getLofi = () => (lofi || (lofi = makeLofi()));
Speech._onDuck = on => { if (lofi) lofi.duck(on); };

/* ------------------------------------------------------------------ JBridge: the engine's handle on the page */
let activePanel = null;
let enterRequested = false, engineRequested = !bundle.entry;
const boot = $('boot'), bootFill = $('bootFill'), menu = $('menu');
const bootErrors = new AbortController();
let bootTimer, bootFailed = false;
function armBootTimer(){
  clearTimeout(bootTimer);
  bootTimer = setTimeout(() => JBridge.worldUnavailable('The world stopped loading. Reload to try again.'), 30_000);
}
function beginBoot(){
  if (boot){
    boot.hidden = false;
    if (menu) menu.inert = true;
  }
  armBootTimer();
}
function stopBootMonitoring(){
  clearTimeout(bootTimer);
  bootErrors.abort();
}
function dismissBoot(){
  boot?.remove();
  if (menu) menu.inert = false;
}
window.JBridge = {
  show(id){ $(id) && $(id).classList.add('open'); },
  hide(id){ $(id) && $(id).classList.remove('open'); },
  setRaw(id, html){ if ($(id)) $(id).innerHTML = html; },
  prompt(text){ const p = $('prompt'); if (!p) return;
    if (text){ p.innerHTML = text; p.style.display = 'block'; $('crosshair') && $('crosshair').classList.add('hot'); }
    else { p.style.display = 'none'; $('crosshair') && $('crosshair').classList.remove('hot'); } },
  toast(text){ const t = $('toast'); if (!t) return; t.textContent = text; t.style.opacity = 1; clearTimeout(t._h); t._h = setTimeout(() => t.style.opacity = 0, 3200); },
  zone(text){
    const z = $('zone'); if (!z) return;
    z.textContent = text;
    clearTimeout(z._hide);
    z.classList.toggle('show', !!text);
    if (text) z._hide = setTimeout(() => z.classList.remove('show'), 2600);
  },
  speak(text){ Speech.speak(spoken(text)); },
  stopSpeak(){ Speech.stop(); },
  worldReady(){
    if (bootFailed || A.state.ready) return;
    stopBootMonitoring();
    A.state.ready = true;
    const controls = $('gameControls'), enter = $('enterBtn');
    if (controls) controls.hidden = false;
    if (enter) enter.disabled = false;
    if (boot && !boot.hidden){
      const sub = $('bootSub'); if (sub) sub.textContent = 'the house is lit.';
      boot.classList.add('ready');
      if (bootFill) bootFill.style.width = '100%';
      const finish = () => { dismissBoot(); if (enterRequested) A.start(); };
      requestAnimationFrame(() => {
        if (matchMedia('(prefers-reduced-motion: reduce)').matches) finish();
        else {
          boot.style.transition = 'opacity .9s'; boot.style.opacity = 0;
          setTimeout(finish, 950);
        }
      });
    } else if (enterRequested) A.start();
  },
  worldUnavailable(message = 'The world did not load. Reload to try again.'){
    if (bootFailed || A.state.ready) return;
    bootFailed = true;
    stopBootMonitoring();
    Module.noInitialRun = true;
    const fallback = $('bootError'), enter = $('enterBtn');
    if (enter) { enter.disabled = true; enter.textContent = 'WORLD UNAVAILABLE'; }
    if (fallback){
      const controls = $('gameControls'); if (controls) controls.hidden = true;
      fallback.textContent = message;
      fallback.hidden = false;
      dismissBoot();
    } else {
      const sub = $('bootSub'); if (sub) sub.textContent = message;
    }
  },
  unlocked(){ return document.pointerLockElement !== $('canvas'); },
  panelOpen(id){
    const panel = $(id);
    if (!(panel instanceof HTMLDialogElement) || panel.open || activePanel) return false;
    panel.showModal();
    activePanel = panel;
    panel.addEventListener('close', () => {
      if (activePanel !== panel) return;
      activePanel = null;
      A.util.ccall('close_overlay');
    }, { once: true });
    return true;
  },
  panelClose(){
    const panel = activePanel;
    activePanel = null;
    panel?.close();
  },
  musicToggle(){
    A.state.music = !A.state.music;
    A.util.storage.set('music', A.state.music);
    if (A.state.started){ const l = getLofi(); if (l) A.state.music ? l.start() : l.stop(); }
    syncToggles(); return A.state.music;
  },
  voiceToggle(){
    A.state.voice = Speech.toggle();
    A.util.storage.set('voice', A.state.voice);
    // Turning the voice on is itself the ask, on a phone too: the download starts here, with the
    // status line to show it and the switch to undo it.
    if (A.state.started && Speech.enabled){ Voice.unlockAudio(); Voice.wake(true); }
    voiceStatus(); syncToggles(); return A.state.voice;
  },
  lofi(){ return getLofi(); },
  /* lite mode: fewer effects and a lighter frame for a slow machine. The runtime keeps the state (it survives a reload) */
  liteToggle(){
    A.state.lite = A.state.ready ? !!A.util.ccall('debug_lite', 'number', ['number'], [-1]) : !A.state.lite;
    if (!A.state.ready) A.util.storage.set('lite', A.state.lite ? '1' : '0');
    syncToggles(); return A.state.lite;
  },
  liteState(on){ A.state.lite = !!on; syncToggles(); }
};

A.start = () => {
  if (A.state.started || bootFailed) return;
  if (!A.state.ready){
    enterRequested = true;
    if (engineRequested) return;
    engineRequested = true;
    window.DessendreAudio.unlock();
    if (Speech.enabled) Voice.unlockAudio();
    beginBoot();
    if (boot){
      boot.tabIndex = -1;
      boot.focus({ preventScroll: true });
    }
    const script = document.createElement('script');
    script.src = bundleUrl('index.js');
    script.onerror = () => JBridge.worldUnavailable();
    document.body.append(script);
    return;
  }
  if (menu) menu.style.display = 'none';
  A.state.started = true;
  if (A.state.music) getLofi()?.start();
  if (Speech.enabled){
    Voice.unlockAudio();
    // A phone that once turned the voice on still boots without the model's download; it wakes at
    // the first spoken line (Speech.speak), where the visit can survive without the memory.
    if (!A.state.mobile) Voice.wake(true);
  }
  A.util.ccall('start_game');
  requestAnimationFrame(() => requestAnimationFrame(async () => {
    window.dispatchEvent(new Event('dessendre:entered'));
    if (!deferredReady && !await A.loadDeferred()) JBridge.toast('Deferred assets did not load. Open Rooms & settings to retry.');
  }));
};

/* the menu's toggles and the enter button */
function syncToggles(){
  const v = $('tglVoice'), m = $('tglMusic'), l = $('tglLite');
  if (v){ v.textContent = 'VOICE: ' + (Speech.enabled ? 'ON' : 'OFF'); v.classList.toggle('on', Speech.enabled); }
  if (m){ m.textContent = 'LO-FI MUSIC: ' + (A.state.music ? 'ON' : 'OFF'); m.classList.toggle('on', A.state.music); }
  if (l){ l.textContent = 'LITE MODE: ' + (A.state.lite ? 'ON' : 'OFF'); l.classList.toggle('on', A.state.lite); }
}
A.syncToggles = syncToggles;
document.addEventListener('DOMContentLoaded', () => {
  const v = $('tglVoice'), m = $('tglMusic'), l = $('tglLite'), e = $('enterBtn');
  if (v) v.onclick = () => JBridge.voiceToggle();
  if (m) m.onclick = () => JBridge.musicToggle();
  if (l) l.onclick = () => JBridge.liteToggle();
  if (!A.state.ready) A.state.lite = A.util.storage.get('lite', '0') === '1';
  if (e) e.onclick = A.start;
  syncToggles();
});

/* The runtime and data request exactly the companions named in this release. */
window.Module = window.Module || {};
Module.locateFile = f => bundleUrl(f);
Module.onAbort = () => JBridge.worldUnavailable('The world could not load. Reload to try again.');
const packageUrl = bundleUrl('index.data'), loaderUrl = bundleUrl('index.js');
Module.setStatus = () => {
  if (!engineRequested || bootFailed || A.state.ready) return;
  armBootTimer();
  const progress = Module.dataFileDownloads?.[packageUrl];
  // The download is only the first part of startup; finish the bar when the world is ready.
  if (bootFill && progress?.total > 0) bootFill.style.width = `${90 * Math.min(1, progress.loaded / progress.total)}%`;
};
// Emscripten's async data preloader rejects outside Module.onAbort.
window.addEventListener('unhandledrejection', () => {
  if (engineRequested) JBridge.worldUnavailable();
}, { signal: bootErrors.signal });
window.addEventListener('error', event => {
  if (event.filename === loaderUrl) JBridge.worldUnavailable();
}, { signal: bootErrors.signal });
if (bundle.entry){ if (boot) boot.hidden = true; }
else beginBoot();
})();
