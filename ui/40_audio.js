// 40_audio.js — recorded footfalls, procedural piano and small sounds, and the room beds.
(function(){
'use strict';
const JB = window.JBridge = window.JBridge || {};
var WORLD = window.DessendreWorld;   // the world's page config (a var: it is read at load, and em++'s shell minifier may move consts)

/* each zone's bed (from the world's page config, by zone key): the level of every layer, and how bright the hearth
   is — outdoors it cracks, indoors it is muffled by the walls. A zone without a bed of its own gets the default one. */
var MIX = WORLD.audio.beds || {};
var ZONES = Object.keys(MIX);
var SPACE = WORLD.audio.spatial || {};
const SILENCE = { wind: 0, fire: 0, clock: 0, insects: 0, room: 0, bright: 0 };
const LAYERS = ['wind', 'fire', 'clock', 'insects', 'room'];
/* each layer's source level before its zone gain, tuned offline: the camp bed lands near −24 dBFS, the hearth rooms a few dB under */
const D = { wind: 8, rumble: 3, room: 3.5 };
const BED = 0.063;                     // −24 dBFS: the beds sit under the gramophone and the voice
const FADE = 1.5;                      // seconds between zones

let ctx = null, G = null, zone = '', muted = false, ducked = false, timer = null, warned = false;
const ear = { x: 0, y: 0, z: 0, dx: 0, dz: -1, placed: false };
const Speech = () => window.DessendreSpeech || (window.Dessendre && window.Dessendre.Speech);
const rnd = (a, b) => a + Math.random() * (b - a);
const jit = () => rnd(.92, 1.08);      // ± 8 %, so no two steps sound alike
const mf = m => 440 * Math.pow(2, (m - 69) / 12);
const warn = e => { if (!warned){ warned = true; console.warn('DessendreAudio:', e); } };

/* ------------------------------------------------------------------ the graph */
function noiseBuffer(c, seconds, pink){
  const n = Math.round(c.sampleRate * seconds), b = c.createBuffer(1, n, c.sampleRate), d = b.getChannelData(0);
  let s = 33;
  const r = () => { s |= 0; s = s + 0x6D2B79F5 | 0; let t = Math.imul(s ^ s >>> 15, 1 | s); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 2147483648 - 1; };
  if (!pink){ for (let i = 0; i < n; i++) d[i] = r(); return b; }
  let b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;        // Paul Kellet's economy pink filter
  for (let i = 0; i < n; i++){
    const w = r();
    b0 = .99886 * b0 + w * .0555179; b1 = .99332 * b1 + w * .0750759; b2 = .969 * b2 + w * .153852;
    b3 = .8665 * b3 + w * .3104856; b4 = .55 * b4 + w * .5329522; b5 = -.7616 * b5 - w * .016898;
    d[i] = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * .5362) * .11; b6 = w * .115926;
  }
  return b;
}
const loop = (c, buf) => { const s = c.createBufferSource(); s.buffer = buf; s.loop = true; s.start(0, Math.random() * buf.duration); return s; };
function lfo(c, rate, amount, param){ const o = c.createOscillator(), g = c.createGain(); o.frequency.value = rate; g.gain.value = amount; o.connect(g); g.connect(param); o.start(); }
/* a linear move to a value that holds wherever an interrupted move had got to */
function ramp(c, p, v, dur){
  const t = c.currentTime;
  if (!dur){ p.value = v; return; }
  const v0 = p.value;
  if (p.cancelAndHoldAtTime) p.cancelAndHoldAtTime(t); else { p.cancelScheduledValues(t); p.setValueAtTime(v0, t); }
  p.linearRampToValueAtTime(v, t + dur);
}
/* nodes let go of the graph once their source has ended */
function release(src, ...nodes){ src.onended = () => { for (const n of nodes){ try { n.disconnect(); } catch (e) {} } }; }

/* Both fires use the same foley, but only the campfire is heard through the porch. */
function fireBed(c, pink, out){
  const level = c.createGain(), tone = c.createBiquadFilter(), pops = c.createGain();
  level.gain.value = 0; level.connect(out);
  const rf = c.createBiquadFilter(); rf.type = 'lowpass'; rf.frequency.value = 110; rf.Q.value = .4;
  const rg = c.createGain(); rg.gain.value = D.rumble;
  loop(c, pink).connect(rf); rf.connect(rg); rg.connect(level);
  lfo(c, .13, D.rumble * .3, rg.gain); lfo(c, .31, D.rumble * .15, rg.gain);
  tone.type = 'lowpass'; tone.Q.value = .5; pops.connect(tone); tone.connect(level);
  return { level, tone, pops };
}

function pianoRoom(c, out, decay){
  const input = c.createGain(), direct = c.createGain(), wet = c.createGain();
  const tone = c.createBiquadFilter(), pan = c.createStereoPanner(), tail = c.createConvolver();
  // A short, diffuse room response: no delay line or reverb is allocated per note.
  const ir = c.createBuffer(2, Math.ceil(decay * c.sampleRate), c.sampleRate);
  let seed = 23;
  for (let ch = 0; ch < 2; ch++){
    const d = ir.getChannelData(ch);
    for (let i = Math.round(c.sampleRate * .018); i < d.length; i++){
      seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0;
      const t = i / d.length;
      d[i] = (seed / 2147483648 - 1) * Math.min(1, (t - .018 / decay) * 25) * Math.exp(-7 * t);
    }
  }
  tail.buffer = ir;
  tone.type = 'lowpass'; tone.Q.value = .5;
  input.connect(direct); direct.connect(tone);
  input.connect(tail); tail.connect(wet); wet.connect(tone);
  tone.connect(pan); pan.connect(out);
  return { input, direct, wet, tone, pan };
}

function build(c){
  const white = noiseBuffer(c, 2, false), pink = noiseBuffer(c, 4, true);
  const master = c.createGain(); master.gain.value = muted ? 0 : 1; master.connect(c.destination);
  const bedBus = c.createGain(); bedBus.gain.value = ducked ? BED * .5 : BED; bedBus.connect(master);
  const sfx = c.createGain(); sfx.connect(master);
  const g = { c, noise: { white, pink }, master, bedBus, sfx, beds: {}, next: {}, steps: {} };
  const bed = name => { const level = c.createGain(); level.gain.value = 0; level.connect(bedBus); return (g.beds[name] = { level }); };

  /* wind: pink noise through a band-pass, a slow LFO on the filter and a slower one on the breath */
  const wind = bed('wind');
  const wf = c.createBiquadFilter(); wf.type = 'bandpass'; wf.frequency.value = 420; wf.Q.value = .8;
  const wb = c.createGain(); wb.gain.value = D.wind;
  loop(c, pink).connect(wf); wf.connect(wb); wb.connect(wind.level);
  lfo(c, .07, 240, wf.frequency); lfo(c, .043, D.wind * .45, wb.gain);

  g.beds.fire = fireBed(c, pink, bedBus);
  if (SPACE.campfire){
    const pan = c.createStereoPanner(); pan.connect(bedBus);
    g.campfire = { ...fireBed(c, pink, pan), pan, audible: false };
  }
  if (SPACE.piano) g.piano = pianoRoom(c, sfx, SPACE.piano.decay);

  /* the clock and the insects are events only; the room tone is a faint low wash */
  bed('clock'); bed('insects');
  const room = bed('room');
  const tf = c.createBiquadFilter(); tf.type = 'lowpass'; tf.frequency.value = 320;
  const tg = c.createGain(); tg.gain.value = D.room;
  loop(c, pink).connect(tf); tf.connect(tg); tg.connect(room.level);

  apply(g, zone, 0);
  return g;
}
function apply(g, z, fade){
  const mix = MIX[z] || (z && MIX[WORLD.audio.default]) || SILENCE;
  for (const k of LAYERS) ramp(g.c, g.beds[k].level.gain, mix[k], fade);
  ramp(g.c, g.beds.fire.tone.frequency, 1300 + mix.bright * 10700, fade);
  applySpatial(g, z, fade ? .10 : 0);
}

const clamp = (x, a, b) => Math.max(a, Math.min(b, x));
const smooth = (a, b, x) => { const f = clamp((x - a) / (b - a), 0, 1); return f * f * (3 - 2 * f); };
const lerp = (a, b, t) => a + (b - a) * t;
const panAt = (x, z) => (-ear.dz * x + ear.dx * z) / Math.max(1, Math.hypot(x, z));
function spaceParam(g, p, value, time){
  if (time) p.setTargetAtTime(value, g.c.currentTime, time);
  else p.value = value;
}
function applySpatial(g, z, time){
  if (g.campfire){
    const f = SPACE.campfire;
    let gain = 0, cutoff = 12000, pan = 0;
    if (ear.placed && (z === f.outdoors || z === f.entry)){
      const [x, y, fireZ] = f.position, [doorX, doorZ] = f.doorway;
      const dx = x - ear.x, dz = fireZ - ear.z, px = doorX - ear.x, pz = doorZ - ear.z;
      const distance = Math.hypot(dx, y - ear.y, dz) / f.reach;
      const open = 1 / (1 + distance * distance);
      // The portal crossfades on both sides of the wall, rather than jumping on the zone boundary.
      const occluded = 1 - smooth(doorZ - 1.0, doorZ + 1.5, ear.z);
      const throughDoor = 1 - smooth(.5, f.carry, Math.hypot(px * 1.6, pz));
      gain = lerp(open, open * .38 * throughDoor, occluded);
      cutoff = lerp(12000 - 4800 * smooth(2, 13, distance * f.reach), 1250 + 2150 * throughDoor, occluded);
      // Carry bends around the doorframe: inside, the apparent source is the opening.
      pan = .72 * lerp(panAt(dx, dz), panAt(px, pz), occluded);
    } else if (!ear.placed && z === f.outdoors) gain = .55;
    g.campfire.audible = gain > .002;
    spaceParam(g, g.campfire.level.gain, gain, time);
    spaceParam(g, g.campfire.tone.frequency, cutoff, time);
    spaceParam(g, g.campfire.pan.pan, pan, time);
  }
  if (g.piano){
    const p = SPACE.piano, [x, y, sourceZ] = p.position;
    const dx = x - ear.x, dz = sourceZ - ear.z;
    const d = ear.placed ? Math.hypot(dx, y - ear.y, dz) / p.reach : 0;
    const near = 1 / (1 + d * d);
    const transmission = z === p.room || !z ? 1 : (p.adjacent || {})[z] || 0;
    spaceParam(g, g.piano.direct.gain, .88 * near * transmission, time);
    spaceParam(g, g.piano.wet.gain, .28 * Math.sqrt(near) * transmission, time);
    spaceParam(g, g.piano.tone.frequency, lerp(1250, 10000, near * transmission), time);
    spaceParam(g, g.piano.pan.pan, ear.placed ? .55 * panAt(dx, dz) : 0, time);
  }
}

/* ------------------------------------------------------------------ voices */
/* a noise burst through a filter: a fast attack, an exponential decay */
function burst(g, t, dur, type, f, q, peak, dest, attack){
  const c = g.c, s = c.createBufferSource(); s.buffer = g.noise.white; s.loop = true;
  const flt = c.createBiquadFilter(); flt.type = type; flt.frequency.value = f; flt.Q.value = q;
  const env = c.createGain();
  env.gain.setValueAtTime(0, t); env.gain.linearRampToValueAtTime(peak, t + (attack || .0015)); env.gain.exponentialRampToValueAtTime(.0006, t + dur);
  s.connect(flt); flt.connect(env); env.connect(dest);
  s.start(t, Math.random() * 1.5); s.stop(t + dur + .02);
  release(s, s, flt, env);
}
function tone(g, t, type, f, dur, peak, attack, dest){
  const c = g.c, o = c.createOscillator(); o.type = type; o.frequency.setValueAtTime(f, t);
  const env = c.createGain();
  env.gain.setValueAtTime(0, t); env.gain.linearRampToValueAtTime(peak, t + attack); env.gain.exponentialRampToValueAtTime(.0006, t + dur);
  o.connect(env); env.connect(dest); o.start(t); o.stop(t + dur + .02);
  release(o, o, env);
}
/* Predecode recorded foley once. Rooms may share a bank but use their own filter and gain. */
async function loadSteps(g){
  const banks = new Map();
  await Promise.all(Object.entries(WORLD.audio.steps || {}).map(async ([surface, profile]) => {
    const { bank = surface, clips, lowpass, gain } = profile;
    if (!banks.has(bank)){
      banks.set(bank, Promise.all(Array.from({ length: clips }, (_, i) => {
        const wav = Module.FS.readFile(`/assets/audio/steps/${bank}-${i+1}.wav`);
        return g.c.decodeAudioData(wav.buffer);
      })));
    }
    g.steps[surface] = { buffers: await banks.get(bank), lowpass, gain, last: -1 };
  }));
}
function footstep(g, surface, t){
  const step = g.steps[surface];
  if (!step || !step.buffers.length){
    const damp = surface === 'carpet' || surface === 'grass' || surface === 'soil';
    burst(g,t,.14,'lowpass',(damp ? 310 : 490)*jit(),.54,.8,g.sfx,.004);
    if (!damp) burst(g,t+.012,.052,'bandpass',surface === 'wood' ? 590 : 1250,.8,.36,g.sfx,.003);
    return;
  }
  const c = g.c, s = c.createBufferSource(), f = c.createBiquadFilter(), gain = c.createGain();
  const n = step.buffers.length;
  const i = n === 1 ? 0 : step.last < 0 ? Math.random()*n | 0 : (step.last+1+(Math.random()*(n-1)|0))%n;
  step.last = i;
  s.buffer = step.buffers[i]; s.playbackRate.value = rnd(.96,1.06);
  f.type = 'lowpass'; f.frequency.value = step.lowpass*jit(); f.Q.value = .57;
  gain.gain.value = step.gain*rnd(.92,1.08);
  s.connect(f); f.connect(gain); gain.connect(g.sfx);
  s.start(t);
  release(s,s,f,gain);
}
/* a plucked string: three detuned oscillators through a low-pass that closes, a fast attack, a 1.6 s decay */
function piano(g, midi, t){
  if (!(midi >= 21 && midi <= 108)) return;
  const c = g.c, f = mf(midi);
  const flt = c.createBiquadFilter(); flt.type = 'lowpass'; flt.Q.value = .7;
  flt.frequency.setValueAtTime(Math.min(f * 7, 12000), t); flt.frequency.exponentialRampToValueAtTime(f * 1.4, t + 1.2);
  const env = c.createGain();
  env.gain.setValueAtTime(0, t); env.gain.linearRampToValueAtTime(.3, t + .004); env.gain.exponentialRampToValueAtTime(.0006, t + 1.6);
  flt.connect(env); env.connect(g.piano ? g.piano.input : g.sfx);
  const nodes = [flt, env], oscs = [['triangle', 0, .8], ['sawtooth', -7, .18], ['sawtooth', 6, .18]].map(([type, cents, amp]) => {
    const o = c.createOscillator(); o.type = type; o.frequency.value = f; o.detune.value = cents;
    const a = c.createGain(); a.gain.value = amp; o.connect(a); a.connect(flt); o.start(t); o.stop(t + 1.65);
    nodes.push(o, a); return o;
  });
  release(oscs[0], ...nodes);
}
/* paper: the page lifts in a sweep up, settles in a sweep down */
function swish(g, t, dur, f0, f1, peak){
  const c = g.c, s = c.createBufferSource(); s.buffer = g.noise.white; s.loop = true;
  const flt = c.createBiquadFilter(); flt.type = 'bandpass'; flt.Q.value = .9;
  flt.frequency.setValueAtTime(f0, t); flt.frequency.exponentialRampToValueAtTime(f1, t + dur);
  const env = c.createGain();
  env.gain.setValueAtTime(0, t); env.gain.linearRampToValueAtTime(peak, t + dur * .35); env.gain.exponentialRampToValueAtTime(.0006, t + dur);
  s.connect(flt); flt.connect(env); env.connect(g.sfx); s.start(t, Math.random()); s.stop(t + dur + .02);
  release(s, s, flt, env);
}
function pageTurn(g, t){
  const p = jit();
  swish(g, t, .13 * p, 700 * p, 4200 * p, .65);
  swish(g, t + .15 * p, .09 * p, 3000 * p, 1100 * p, .45);
}
/* a brass desk bell: inharmonic partials over a tiny strike */
function bell(g, t){
  const f = 1760 * rnd(.99, 1.01);
  [[1, .24, 1.3], [2, .13, .9], [2.76, .09, .7], [3.77, .055, .5], [5.4, .03, .35]].forEach(([r, a, d]) => tone(g, t, 'sine', f * r, d, a, .002, g.sfx));
  burst(g, t, .006, 'highpass', 3000, .7, .12, g.sfx);
}

/* ------------------------------------------------------------------ the beds' events: one clock tick a second, fire pops arriving at random, sparse chirps */
function clockTick(g, t, flip){
  const out = g.beds.clock.level;
  burst(g, t, .012, 'bandpass', flip ? 3600 : 4300, 8, 1.2, out);
  tone(g, t, 'sine', flip ? 1900 : 2400, .022, 1, .001, out);
}
function pop(g, t, out){
  const big = Math.random() < .08;
  burst(g, t, big ? rnd(.03, .06) : rnd(.008, .02), 'bandpass', rnd(700, 3400), 1.5, big ? rnd(.3, .5) : rnd(.06, .3), out);
}
function chirp(g, t){
  const f = rnd(4200, 5600), n = 3 + (Math.random() * 3 | 0), per = rnd(.042, .06);
  for (let i = 0; i < n; i++) tone(g, t + i * per, 'sine', f, .022, rnd(.5, .65), .006, g.beds.insects.level);
}
/* scheduled a little ahead of time; the live context and the offline measurement walk the same path */
function schedule(g, mix, now, until){
  const n = g.next;
  const keep = (k, floor) => { if (n[k] === undefined || n[k] < now - .05) n[k] = now + floor; };
  if (mix.fire > 0){
    keep('pop', .05);
    while (n.pop < until){ pop(g, n.pop, g.beds.fire.pops); n.pop += -Math.log(1 - Math.random()) * .20; }
  }
  if (g.campfire && g.campfire.audible){
    keep('campPop', .05);
    while (n.campPop < until){ pop(g, n.campPop, g.campfire.pops); n.campPop += -Math.log(1 - Math.random()) * .17; }
  }
  if (mix.clock > 0){ keep('tick', .3); while (n.tick < until){ n.flip = !n.flip; clockTick(g, n.tick, n.flip); n.tick += 1; } }
  if (mix.insects > 0){ keep('chirp', .1); while (n.chirp < until){ chirp(g, n.chirp); n.chirp += rnd(.3, 1.6); } }
}
function tick(){
  if (!ctx || ctx.state !== 'running') return;
  const now = ctx.currentTime;
  const s = Speech(), sp = !!(s && s.speaking && s.speaking());
  if (sp !== ducked){ ducked = sp; ramp(ctx, G.bedBus.gain, sp ? BED * .5 : BED, .12); }
  schedule(G, MIX[zone] || MIX[WORLD.audio.default] || SILENCE, now, now + .45);
}

/* ------------------------------------------------------------------ the context */
function resume(){ const p = ctx.resume(); if (p && p.catch) p.catch(() => {}); }
function unlock(){
  if (ctx){ if (ctx.state === 'suspended') resume(); return; }
  const AC = window.AudioContext || window.webkitAudioContext;
  if (!AC) return;
  try { ctx = new AC({ latencyHint: 'interactive' }); } catch (e) { try { ctx = new AC(); } catch (e2) { ctx = null; return; } }
  if (ctx.state === 'suspended') resume();
}
function init(){
  unlock();
  if (!ctx || G) return;
  try { G = build(ctx); } catch (e) { warn(e); ctx = null; G = null; return; }
  loadSteps(G).catch(warn);
  timer = setInterval(tick, 125);
}
/* Guest interaction unlocks audio, but the live scene builds it only on entry. */
function onGesture(){
  if (window.Dessendre.state.started || !window.DessendreBundle.entry) unlock();
  if (!(window.AudioContext || window.webkitAudioContext) || (ctx && ctx.state === 'running')){
    window.removeEventListener('pointerdown', onGesture, true);
    window.removeEventListener('keydown', onGesture, true);
  }
}
window.addEventListener('pointerdown', onGesture, true);
window.addEventListener('keydown', onGesture, true);

/* ------------------------------------------------------------------ the handle */
const ONE = {
  footstep: (g, t, surface) => footstep(g, surface, t),
  piano: (g, t, midi) => piano(g, +midi, t),
  pageTurn: (g, t) => pageTurn(g, t),
  bell: (g, t) => bell(g, t)
};
/* one-shots need a running context; a suspended one is asked to resume and the sound is dropped, never thrown */
function play(name, arg){
  if (!G) return;
  if (ctx.state !== 'running'){ resume(); return; }
  try { ONE[name](G, ctx.currentTime + .005, arg); } catch (e) { warn(e); }
}

const AA = window.DessendreAudio = {
  init,
  unlock,
  mute(on){ muted = on === undefined ? !muted : !!on; if (G) ramp(ctx, G.master.gain, muted ? 0 : 1, .04); return muted; },
  footstep(surface){ if (typeof surface === 'string') play('footstep', surface.toLowerCase()); },
  piano(midi){ play('piano', midi); },
  pageTurn(){ play('pageTurn'); },
  bell(){ play('bell'); },
  /* crossfades (1.5 s) to a zone's bed; the same zone again does nothing */
  setAmbient(z){
    z = z && ZONES.includes(z) ? z : '';
    if (z === zone) return;
    zone = z;
    if (G) apply(G, z, FADE);
  },
  audioListener(x, y, z, dx, dz){
    if (!SPACE.campfire && !SPACE.piano) return;
    if (ear.placed && ear.x === x && ear.y === y && ear.z === z && ear.dx === dx && ear.dz === dz) return;
    ear.x = x; ear.y = y; ear.z = z; ear.dx = dx; ear.dz = dz; ear.placed = true;
    if (G) applySpatial(G, zone, .065);
  },
  state(){ return ctx ? ctx.state : 'none'; },
  zone(){ return zone; },
  /* a test hook for the preview: renders a bed, with optional [name, at, arg] one-shots, and reports how loud it is;
     mix overrides the zone's layers, so one layer can be measured alone */
  async measure(z, seconds, actions, mix){
    const OAC = window.OfflineAudioContext || window.webkitOfflineAudioContext; if (!OAC) return null;
    const sr = 48000, off = new OAC(2, Math.ceil(sr * seconds), sr), g = build(off);
    await loadSteps(g);
    const override = !!mix;
    mix = mix || MIX[z] || MIX[WORLD.audio.default] || SILENCE;
    for (const k of LAYERS) g.beds[k].level.gain.value = mix[k];
    g.beds.fire.tone.frequency.value = 1300 + mix.bright * 10700;
    if (g.campfire){
      g.campfire.audible = !override && z === SPACE.campfire.outdoors;
      g.campfire.level.gain.value = g.campfire.audible ? 1 : 0;
      g.campfire.tone.frequency.value = 12000;
      g.campfire.pan.pan.value = 0;
    }
    if (g.piano){
      g.piano.direct.gain.value = .88; g.piano.wet.gain.value = .28;
      g.piano.tone.frequency.value = 10000; g.piano.pan.pan.value = 0;
    }
    g.master.gain.value = 1; g.bedBus.gain.value = BED;
    for (let t = 0; t < seconds; t += .25) schedule(g, mix, t, t + .45);
    for (const a of (actions || [])) ONE[a[0]](g, a[1], a[2]);
    const d = (await off.startRendering()).getChannelData(0);
    let sum = 0, peak = 0;
    for (let i = 0; i < d.length; i++){ const v = d[i]; sum += v * v; if (Math.abs(v) > peak) peak = Math.abs(v); }
    const rms = Math.sqrt(sum / d.length);
    return { peak: +peak.toFixed(3), rms: +rms.toFixed(4), db: +(20 * Math.log10(rms || 1e-9)).toFixed(1) };
  }
};
JB.footstep = AA.footstep;
JB.piano = AA.piano;
JB.pageTurn = AA.pageTurn;
JB.bell = AA.bell;
JB.ambient = AA.setAmbient;
JB.audioListener = AA.audioListener;
})();
