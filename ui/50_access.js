// One owner for movement gestures, Back, and navigation to authored arrival points.
(() => {
  'use strict';
  const A = window.Dessendre, JB = window.JBridge, { el, ccall, storage } = A.util;
  const nav = window.DessendreWorld.navigation;
  const canvas = document.getElementById('canvas'), hud = document.getElementById('hud');
  const motion = matchMedia('(prefers-reduced-motion: reduce)'), coarse = matchMedia('(pointer: coarse)');
  const action = el('button', { type: 'button', disabled: '' }, 'Interact');
  const back = el('button', { type: 'button' }, 'Back');
  const guide = el('button', { type: 'button' }, window.DessendreWorld.guide.name);
  const rooms = el('button', { type: 'button' }, 'Rooms & settings');
  const notebook = nav?.notebook ? el('button', { type: 'button' }, 'Rune journal') : null;
  const bar = el('nav', { class: 'visit-controls', 'aria-label': 'Visit controls', hidden: '' }, action,
    rooms, guide, notebook, back);
  const stick = el('div', { class: 'visit-stick', 'aria-hidden': 'true', hidden: '' }, el('span'));
  const arrivalHint = el('p', { class: 'visit-arrival-hint', role: 'status' });
  hud.after(bar, stick, arrivalHint);
  canvas.tabIndex = -1;
  canvas.setAttribute('aria-label', '3D view');
  const panel = el('dialog', { id: 'visit-rooms', class: 'visit-room-index', 'aria-labelledby': 'visit-room-title' });
  const close = el('button', { type: 'button', autofocus: '' }, 'Back to the visit');
  const list = el('ul');
  const status = el('p', { role: 'status' });
  const quality = el('select', { id: 'visit-quality' }, ...['Auto', 'High', 'Low'].map((name, i) =>
    el('option', { value: i }, name)));
  quality.value = String(Math.max(0, ['auto', 'high', 'low'].indexOf(storage.get('quality', 'auto'))));
  const lite = el('button', { type: 'button' });
  const voice = el('button', { type: 'button' });
  const music = el('button', { type: 'button' });
  panel.append(el('h2', { id: 'visit-room-title' }, 'Rooms & settings'), close, list, status,
    el('label', { for: 'visit-quality' }, 'Rendering quality '), quality,
    el('div', { class: 'visit-settings' }, lite, voice, music));
  document.body.append(panel);

  let started = false, overlay = false, seated = false, target = '', actionable = false, steer, look, changingRoom = false;
  let touch = coarse.matches;
  let restorePointer = false;
  const isLocked = () => document.pointerLockElement === canvas;
  const focusView = () => canvas.focus({ preventScroll: true });
  function lockView(){
    if (!touch && !isLocked()) canvas.requestPointerLock?.()?.catch(() => {});
  }
  const controlFocus = () => !!document.activeElement?.closest('button, a, input, textarea, select, [contenteditable]');
  const describeControls = () => {
    arrivalHint.textContent = touch
      ? 'Drag the view to look around. Drag the movement pad to walk.'
      : 'Click the scene to look with the mouse. Walk with WASD or the arrow keys.';
  };
  function sync(){
    bar.hidden = !started || overlay || !touch;
    stick.hidden = bar.hidden || seated;
    document.body.classList.toggle('visit-touch', touch);
    action.disabled = !seated && !actionable;
    action.textContent = seated ? 'Stand' : target || 'Interact';
    action.setAttribute('aria-label', seated ? 'Stand' : target || 'Interact');
    back.hidden = !seated && !isLocked();
  }
  new ResizeObserver(() => {
    document.documentElement.style.setProperty('--visit-clearance', `${bar.hidden ? 0 : innerHeight - bar.getBoundingClientRect().top + 12}px`);
  }).observe(bar);
  function cancelTouch(){
    if (steer){ if (stick.hasPointerCapture(steer)) stick.releasePointerCapture(steer); steer = null; }
    if (look){ if (canvas.hasPointerCapture(look.id)) canvas.releasePointerCapture(look.id); look = null; }
    stick.firstElementChild.style.transform = '';
  }
  function reset(){ cancelTouch(); if (A.state.ready) ccall('visit_reset_input'); }
  const open = id => ccall('open_control_panel', 'number', ['string'], [id]);
  function settings(){
    lite.textContent = `Lite mode: ${A.state.lite ? 'on' : 'off'}`;
    voice.textContent = `Curator voice: ${A.state.voice ? 'on' : 'off'}`;
    music.textContent = `Lo-fi music: ${A.state.music ? 'on' : 'off'}`;
  }
  function openRooms(){
    settings(); status.textContent = '';
    open(panel.id);
  }
  function go(pose){
    return ccall('visit_arrive', 'number', ['string', 'number', 'number', 'number', 'number'], pose);
  }
  for (const { label, pose } of nav?.rooms || []){
    const button = el('button', { type: 'button' }, label);
    list.append(el('li', {}, button));
    button.onclick = async () => {
      if (changingRoom) return;
      status.textContent = 'Opening the way…';
      changingRoom = true;
      if (ccall('visit_needs_deferred', 'number', ['string'], [pose[0]]) && !await A.loadDeferred()){
        changingRoom = false;
        status.textContent = 'Deferred assets did not load. Choose the room again to retry.';
        return;
      }
      if (panel.open){
        ccall('close_overlay');
        if (go(pose) === 1) canvas.focus({ preventScroll: true });
        else { openRooms(); status.textContent = 'This arrival point is blocked. Try again, or walk there.'; }
      }
      changingRoom = false;
    };
  }
  window.addEventListener('dessendre:entered', async () => {
    const id = new URLSearchParams(location.search).get('exhibit');
    if (!id || !Object.hasOwn(nav?.exhibits || {}, id)) return;
    const pose = nav.exhibits[id];
    const ready = await A.loadDeferred();
    if (!ready){ JB.toast('The exhibit requires deferred assets. Open Rooms & settings to retry.'); return; }
    if (overlay || go(pose) !== 1) JB.toast('Use Rooms & settings to reach the exhibit.');
    else focusView();
  }, { once: true });
  action.onclick = () => { ccall('visit_action'); if (!overlay) focusView(); };
  guide.onclick = () => ccall('curator_open');
  rooms.onclick = openRooms;
  if (notebook) notebook.onclick = () => open(nav.notebook);
  back.onclick = () => { if (!ccall('visit_back', 'number') && isLocked()) document.exitPointerLock(); };
  close.onclick = () => ccall('close_overlay');
  quality.onchange = () => {
    storage.set('quality', ['auto', 'high', 'low'][+quality.value]);
    ccall('visit_quality', null, ['number'], [+quality.value]);
  };
  lite.onclick = () => { JB.liteToggle(); settings(); };
  voice.onclick = () => { JB.voiceToggle(); settings(); };
  music.onclick = () => { JB.musicToggle(); settings(); };

  JB.reducedMotion = () => motion.matches;
  JB.touchControls = () => touch;
  JB.controlHasFocus = controlFocus;
  JB.touchCancel = cancelTouch;
  JB.accessState = (nextStarted, nextOverlay, nextSeated) => {
    if (nextStarted && !started){
      describeControls();
      setTimeout(() => { arrivalHint.textContent = ''; }, 10_000);
    }
    const takingView = nextStarted && !nextOverlay && (!started || overlay);
    if (nextOverlay && !overlay){
      arrivalHint.textContent = '';
      restorePointer = isLocked();
      if (restorePointer) document.exitPointerLock();
    }
    started = nextStarted; overlay = nextOverlay; seated = nextSeated;
    canvas.tabIndex = started && !overlay ? 0 : -1;
    hud.hidden = !started;
    sync();
    if (takingView){
      focusView();
      if (restorePointer) lockView();
      restorePointer = false;
    }
  };
  const promptText = document.createElement('template');
  JB.accessPrompt = (verb, label, enabled) => {
    promptText.innerHTML = label;
    const text = promptText.content.textContent.trim();
    actionable = !!text && enabled;
    target = /^E\s*·/.test(text) ? text.replace(/^E\s*·\s*/, '') : text && enabled ? `${verb} ${text}`.trim() : text;
    JB.prompt(target ? (actionable ? '<b>E</b> · ' : '') + A.util.esc(target) : '');
    sync();
  };
  motion.addEventListener('change', () => { if (A.state.ready) ccall('visit_reduced_motion', null, ['number'], [+motion.matches]); });
  coarse.addEventListener('change', () => {
    touch = coarse.matches;
    if (arrivalHint.textContent) describeControls();
    reset(); sync();
  });
  document.addEventListener('pointerlockchange', () => { reset(); sync(); });
  window.addEventListener('blur', reset);
  document.addEventListener('visibilitychange', reset);
  document.addEventListener('focusin', () => { if (started && controlFocus()) reset(); });
  window.addEventListener('keydown', event => {
    if (!started || event.defaultPrevented || event.repeat || event.ctrlKey || event.altKey || event.metaKey) return;
    if (event.key === 'Escape'){
      if (ccall('visit_back', 'number')) event.preventDefault();
      else if (isLocked()) document.exitPointerLock();
    } else if (!overlay && !controlFocus() && event.code === 'KeyR'){
      event.preventDefault(); openRooms();
    } else if (!overlay && !controlFocus() && event.code === 'KeyN' && notebook){
      event.preventDefault(); open(nav.notebook);
    }
  }, true);

  canvas.addEventListener('click', event => {
    if (!started || overlay || event.pointerType === 'touch') return;
    lockView();
  });
  canvas.addEventListener('pointerdown', event => {
    if (!started || overlay || event.pointerType !== 'touch' || look) return;
    if (!touch){
      touch = true;
      if (arrivalHint.textContent) describeControls();
      sync();
    }
    look = { id: event.pointerId, x: event.clientX, y: event.clientY };
    canvas.setPointerCapture(look.id);
  });
  canvas.addEventListener('pointermove', event => {
    if (look?.id !== event.pointerId) return;
    ccall('visit_look', null, ['number', 'number'], [event.clientX - look.x, event.clientY - look.y]);
    look.x = event.clientX; look.y = event.clientY;
  });
  canvas.addEventListener('lostpointercapture', event => { if (look?.id === event.pointerId) look = null; });
  function steerAt(event){
    const bounds = stick.getBoundingClientRect(), radius = bounds.width * .35;
    const x = event.clientX - bounds.left - bounds.width / 2, y = event.clientY - bounds.top - bounds.height / 2;
    const limit = Math.max(radius, Math.hypot(x, y));
    stick.firstElementChild.style.transform = `translate(${radius*x/limit}px,${radius*y/limit}px)`;
    ccall('visit_steer', null, ['number', 'number'], [x/limit, -y/limit]);
  }
  stick.addEventListener('pointerdown', event => {
    if (steer || !started || overlay || seated) return;
    steer = event.pointerId;
    stick.setPointerCapture(steer);
    steerAt(event);
  });
  stick.addEventListener('pointermove', event => { if (steer === event.pointerId) steerAt(event); });
  stick.addEventListener('lostpointercapture', event => {
    if (steer !== event.pointerId) return;
    steer = null;
    stick.firstElementChild.style.transform = '';
    ccall('visit_steer', null, ['number', 'number'], [0, 0]);
  });
})();
