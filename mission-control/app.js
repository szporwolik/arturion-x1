'use strict';

/* ARTURION-X1 mission control
 * Talks to the rover core over WebSocket (JSON), renders telemetry, drives the
 * rover from gamepad / keyboard / touch and links an optional MJPEG camera.
 * Without a rover link the panel keeps running in a clearly labelled
 * simulation so the UI can be developed offline.
 */

const WS_PORT = 81;
const SEND_PERIOD_MS = 40;        // 25 Hz commands (rover times out at 300 ms)
const UI_PERIOD_MS = 100;         // 10 Hz local animation / telemetry refresh
const TELEMETRY_STALE_MS = 3000;
const DEADZONE = 0.14;

const el = (id) => document.getElementById(id);

const els = {
  link: el('pill-link'),
  mode: el('pill-mode'),
  signal: el('pill-signal'),
  uptime: el('pill-uptime'),
  padPill: el('pill-pad'),
  armPill: el('pill-arm'),
  driveSource: el('drive-source'),
  barLeft: el('bar-left'),
  valLeft: el('val-left'),
  barRight: el('bar-right'),
  valRight: el('val-right'),
  barThrottle: el('bar-throttle'),
  valThrottle: el('val-throttle'),
  barSteer: el('bar-steer'),
  valSteer: el('val-steer'),
  arm: el('btn-arm'),
  arm2: el('btn-arm-2'),
  stop: el('btn-stop'),
  stop2: el('btn-stop-2'),
  clear: el('btn-clear'),
  camState: el('cam-state'),
  cam: el('cam'),
  camEmpty: el('cam-empty'),
  camForm: el('cam-form'),
  camAddr: el('cam-addr'),
  camUnlink: el('cam-unlink'),
  servoPan: el('servo-pan'),
  servoTilt: el('servo-tilt'),
  telemSource: el('telemetry-source'),
  tIp: el('t-ip'),
  tSsid: el('t-ssid'),
  tRssi: el('t-rssi'),
  tHeap: el('t-heap'),
  tClients: el('t-clients'),
  tControl: el('t-control'),
  tDistance: el('t-distance'),
  tBump: el('t-bump'),
  tFw: el('t-fw'),
  faultBanner: el('fault-banner'),
  faultText: el('fault-text'),
  faultClear: el('fault-clear'),
  log: el('log'),
  pad: el('pad'),
  padKnob: el('pad-knob'),
  connectBtn: el('btn-connect'),
  dialog: el('connect-dialog'),
  connectForm: el('connect-form'),
  roverHost: el('rover-host'),
  lightChips: Array.from(document.querySelectorAll('[data-light]')),
};

const store = {
  get(key, fallback) {
    try {
      const raw = localStorage.getItem(key);
      return raw === null ? fallback : JSON.parse(raw);
    } catch {
      return fallback;
    }
  },
  set(key, value) {
    try {
      localStorage.setItem(key, JSON.stringify(value));
    } catch {
      /* storage may be blocked; run without persistence */
    }
  },
};

function autoHost() {
  const { protocol, hostname } = location;
  if ((protocol === 'http:' || protocol === 'https:') && hostname) return hostname;
  return '';
}

const state = {
  ws: null,
  host: store.get('rover.host', '') || autoHost(),
  status: 'offline',           // offline | connecting | online
  claimed: false,
  armed: false,
  fault: '',
  telemetry: null,
  lastTelemetryMs: 0,
  pad: null,
  padIndex: -1,
  padName: '',
  lights: { front: false, rear: false, beacon: false },
  input: { t: 0, s: 0, source: 'none' },
  simDuty: { left: 0, right: 0 },
  camUrl: store.get('cam.url', '') || '',
  camLive: false,
  seq: 0,
  lastDriveMs: 0,
};

const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
const applyDeadzone = (v) => (Math.abs(v) < DEADZONE ? 0 : (v - Math.sign(v) * DEADZONE) / (1 - DEADZONE));
const pct = (v) => `${Math.round(v * 100)}%`;
const signed = (v) => `${v > 0 ? '+' : ''}${Math.round(v * 100)}%`;

/* ------------------------------------------------------------------ logging */

function log(message, kind = '') {
  const li = document.createElement('li');
  const time = document.createElement('time');
  time.textContent = new Date().toLocaleTimeString([], { hour12: false });
  const text = document.createElement('span');
  text.textContent = message;
  if (kind) li.className = kind;
  li.append(time, text);
  els.log.prepend(li);
  while (els.log.children.length > 40) els.log.lastElementChild.remove();
}

/* --------------------------------------------------------------- rover link */

function wsUrlFor(host) {
  const scheme = location.protocol === 'https:' ? 'wss' : 'ws';
  return `${scheme}://${host}:${WS_PORT}/`;
}

function normalizeHost(raw) {
  let v = (raw || '').trim();
  if (!v) return '';
  v = v.replace(/^[a-z]+:\/\//i, '').replace(/\/.*$/, '');
  return v;
}

function setStatus(status) {
  state.status = status;
  renderPills();
}

let reconnectTimer = null;
let reconnectAttempt = 0;
const MAX_RECONNECT_ATTEMPTS = 4;

function scheduleReconnect() {
  if (reconnectTimer || !state.host) return;
  if (reconnectAttempt >= MAX_RECONNECT_ATTEMPTS) {
    log('rover not reachable — simulation mode, use "Rover link"', 'warn');
    return;
  }
  const delay = Math.min(10000, 1500 * Math.pow(1.6, reconnectAttempt));
  reconnectAttempt += 1;
  reconnectTimer = setTimeout(() => {
    reconnectTimer = null;
    if (state.status === 'offline' && state.host && !document.hidden) connect(state.host);
  }, delay);
}

function connect(host) {
  const clean = normalizeHost(host);
  if (!clean) {
    log('no rover address set', 'warn');
    return;
  }
  state.host = clean;
  store.set('rover.host', clean);
  clearTimeout(reconnectTimer);
  reconnectTimer = null;

  if (state.ws) {
    state.ws.onclose = null;
    state.ws.close();
    state.ws = null;
  }

  setStatus('connecting');
  state.claimed = false;
  log(`linking to ${clean}:${WS_PORT}`);

  let socket;
  try {
    socket = new WebSocket(wsUrlFor(clean));
  } catch (err) {
    log(`bad rover address: ${err.message}`, 'bad');
    setStatus('offline');
    return;
  }
  state.ws = socket;

  const openTimer = setTimeout(() => {
    if (socket.readyState === WebSocket.CONNECTING) {
      log('link timeout', 'warn');
      socket.close();
    }
  }, 6000);

  socket.onopen = () => {
    clearTimeout(openTimer);
    reconnectAttempt = 0;
    setStatus('online');
    state.lastTelemetryMs = Date.now();
    send({ type: 'hello' });
    send({ type: 'claim' });
    log('link established', '');
  };

  socket.onmessage = (event) => handleMessage(event.data);

  socket.onerror = () => {
    clearTimeout(openTimer);
  };

  socket.onclose = () => {
    clearTimeout(openTimer);
    if (state.ws !== socket) return;
    state.ws = null;
    state.claimed = false;
    state.armed = false;
    if (state.status !== 'offline') log('link lost', 'bad');
    setStatus('offline');
    scheduleReconnect();
  };
}

function send(payload) {
  if (!state.ws || state.ws.readyState !== WebSocket.OPEN) return false;
  state.ws.send(JSON.stringify(payload));
  return true;
}

function handleMessage(raw) {
  let msg;
  try {
    msg = JSON.parse(raw);
  } catch {
    log('malformed message from rover', 'warn');
    return;
  }

  switch (msg.type) {
    case 'telemetry':
      state.lastTelemetryMs = Date.now();
      applyTelemetry(msg);
      break;
    case 'hello':
      els.tFw.textContent = msg.fw || '—';
      log(`rover reports firmware ${msg.fw || '?'}`);
      break;
    case 'claimed':
      state.claimed = true;
      log('control ownership claimed');
      break;
    case 'ack':
      if (msg.what === 'armed') log('drive armed', '');
      else if (msg.what === 'disarmed') log('drive disarmed');
      else if (msg.what === 'stopped') log('stop acknowledged');
      else if (msg.what === 'cleared') log('fault cleared');
      break;
    case 'fault':
      state.fault = msg.reason || 'fault';
      log(`FAULT: ${state.fault}`, 'bad');
      renderFault();
      break;
    case 'error':
      log(`rover: ${msg.message}`, 'warn');
      break;
    case 'pong':
      break;
    default:
      break;
  }
}

/* ---------------------------------------------------------------- telemetry */

function applyTelemetry(t) {
  state.telemetry = t;
  state.armed = !!t.armed;
  state.fault = t.fault || '';
  state.lights = t.lights || state.lights;

  setBar(els.barLeft, els.valLeft, t.left || 0);
  setBar(els.barRight, els.valRight, t.right || 0);
  setBar(els.barThrottle, els.valThrottle, t.throttle || 0);
  setBar(els.barSteer, els.valSteer, t.steer || 0, true);

  els.tIp.textContent = t.ip || '—';
  els.tSsid.textContent = t.ssid || '—';
  els.tRssi.textContent = Number.isFinite(t.rssi) && t.rssi !== 0 ? `${t.rssi} dBm` : '—';
  els.tHeap.textContent = Number.isFinite(t.heap) ? `${Math.round(t.heap / 1024)} kB free` : '—';
  els.tClients.textContent = Number.isFinite(t.clients) ? String(t.clients) : '—';
  els.tControl.textContent = Number.isFinite(t.control) && t.control >= 0 ? `client ${t.control}` : 'none';
  els.tDistance.textContent = t.distance == null ? 'no sensor' : `${t.distance} cm`;
  els.tBump.textContent = Array.isArray(t.bump) ? (t.bump.some(Boolean) ? 'contact' : 'clear') : 'no sensor';
  els.tFw.textContent = t.fw || '—';

  setPill(els.mode, 'MODE', (t.mode || '—').toUpperCase(), t.mode ? 'ok' : 'off');
  setPill(els.uptime, 'UPTIME', formatUptime(t.uptime), Number.isFinite(t.uptime) ? 'ok' : 'off');
  setPill(els.signal, 'SIGNAL',
    Number.isFinite(t.rssi) && t.rssi !== 0 ? `${t.rssi} dBm` : '—',
    signalState(t.rssi));

  els.telemSource.textContent = 'live link';
  renderArmed();
  renderFault();
  renderLights();
}

function bold(text) {
  const b = document.createElement('b');
  b.textContent = text;
  return b;
}

function setPill(pill, label, value, kind) {
  pill.dataset.state = kind;
  pill.textContent = '';
  pill.append(document.createElement('i'), `${label} `, bold(value));
}

function signalState(rssi) {
  if (!Number.isFinite(rssi) || rssi === 0) return 'off';
  if (rssi > -67) return 'ok';
  if (rssi > -80) return 'warn';
  return 'bad';
}

function formatUptime(seconds) {
  if (!Number.isFinite(seconds)) return '—';
  const s = Math.max(0, Math.floor(seconds));
  const h = Math.floor(s / 3600);
  const m = Math.floor((s % 3600) / 60);
  const sec = s % 60;
  return h > 0 ? `${h}h ${m}m` : m > 0 ? `${m}m ${String(sec).padStart(2, '0')}s` : `${sec}s`;
}

function setBar(bar, valueEl, value, bidirectional = false) {
  const v = clamp(value, -1, 1);
  bar.style.width = `${Math.abs(v) * 100}%`;
  bar.style.background = v < -0.01
    ? 'linear-gradient(90deg, rgba(120,176,214,0.35), #78b0d6)'
    : '';
  valueEl.textContent = bidirectional || v < 0 ? signed(v) : pct(v);
}

/* ---------------------------------------------------------------- rendering */

function renderPills() {
  const map = {
    online: ['ok', 'ONLINE'],
    connecting: ['warn', 'LINKING'],
    offline: [state.host ? 'bad' : 'warn', state.host ? 'OFFLINE' : 'SIM'],
  };
  const [kind, text] = map[state.status] || ['off', '—'];
  setPill(els.link, 'LINK', text, kind);
  setPill(els.padPill, 'PAD', state.padName || 'none', state.pad ? 'ok' : 'off');

  if (state.status !== 'online') {
    els.mode.dataset.state = 'off';
    els.signal.dataset.state = 'off';
    els.uptime.dataset.state = 'off';
  }
}

function renderArmed() {
  const armed = state.armed;
  setPill(els.armPill, 'ARMED', armed ? 'YES' : 'NO', armed ? 'warn' : 'off');
  els.arm.textContent = armed ? 'Disarm drive' : 'Arm drive';
  els.arm2.textContent = armed ? 'Disarm' : 'Arm';
}

function renderFault() {
  const fault = state.fault;
  els.faultBanner.hidden = !fault;
  els.faultText.textContent = fault || '—';
}

function renderLights() {
  for (const chip of els.lightChips) {
    const id = chip.dataset.light;
    chip.classList.toggle('on', !!state.lights[id]);
  }
}

/* --------------------------------------------------------------- local input */

const keys = new Set();
const touch = { active: false, x: 0, y: 0 };
let padVector = { t: 0, s: 0 };

function keyboardVector() {
  const up = keys.has('ArrowUp') || keys.has('KeyW');
  const down = keys.has('ArrowDown') || keys.has('KeyS');
  const left = keys.has('ArrowLeft') || keys.has('KeyA');
  const right = keys.has('ArrowRight') || keys.has('KeyD');
  return {
    t: (up ? 1 : 0) - (down ? 1 : 0),
    s: (right ? 1 : 0) - (left ? 1 : 0),
  };
}

function computeInput() {
  if (Math.hypot(padVector.t, padVector.s) > DEADZONE) {
    return { t: padVector.t, s: padVector.s, source: 'gamepad' };
  }
  if (touch.active && Math.hypot(touch.x, touch.y) > 0.12) {
    return { t: -touch.y, s: touch.x, source: 'touch' };
  }
  const kb = keyboardVector();
  if (kb.t || kb.s) return { ...kb, source: 'keyboard' };
  return { t: 0, s: 0, source: 'none' };
}

function pollGamepad() {
  const pads = navigator.getGamepads ? navigator.getGamepads() : [];
  let active = null;
  let activeIndex = -1;
  for (let i = 0; i < pads.length; i += 1) {
    if (pads[i] && pads[i].connected) {
      active = pads[i];
      activeIndex = i;
      break;
    }
  }

  if (activeIndex !== state.padIndex) {
    state.padIndex = activeIndex;
    state.pad = active;
    state.padName = active ? (active.id || 'gamepad').replace(/\s*\(.*?\)\s*/g, ' ').trim().slice(0, 22) : '';
    padVector = { t: 0, s: 0 };
    if (active) log(`gamepad connected: ${state.padName}`, '');
    renderPills();
  }

  if (active) {
    const s = applyDeadzone(active.axes[0] || 0);
    const t = -applyDeadzone(active.axes[1] || 0);
    padVector = { t, s };
    handleGamepadButtons(active.buttons);
  }

  requestAnimationFrame(pollGamepad);
}

const buttonState = {};
function pressed(buttons, index) {
  const value = buttons[index] ? buttons[index].pressed : false;
  const changed = value && !buttonState[index];
  buttonState[index] = value;
  return changed;
}

function handleGamepadButtons(buttons) {
  if (pressed(buttons, 9)) toggleStop();
  if (pressed(buttons, 8)) clearFault();
  if (pressed(buttons, 3)) toggleArm();
  if (pressed(buttons, 0)) toggleLight('front');
}

function setupKeyboard() {
  const drivingKeys = new Set(['ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight', 'KeyW', 'KeyA', 'KeyS', 'KeyD']);

  window.addEventListener('keydown', (event) => {
    if (event.target instanceof HTMLInputElement || event.target instanceof HTMLTextAreaElement) return;

    if (event.code === 'Space') {
      event.preventDefault();
      toggleStop();
      return;
    }
    if (event.code === 'KeyR') {
      toggleArm();
      return;
    }
    if (event.code === 'KeyL') {
      toggleLight('front');
      return;
    }
    if (drivingKeys.has(event.code)) {
      event.preventDefault();
      keys.add(event.code);
    }
  });

  window.addEventListener('keyup', (event) => keys.delete(event.code));
  window.addEventListener('blur', () => keys.clear());
}

function setupTouchPad() {
  const pad = els.pad;
  const knob = els.padKnob;
  const radius = 38;

  const move = (event) => {
    const rect = pad.getBoundingClientRect();
    const cx = rect.left + rect.width / 2;
    const cy = rect.top + rect.height / 2;
    let dx = (event.clientX - cx) / (rect.width / 2);
    let dy = (event.clientY - cy) / (rect.height / 2);
    const length = Math.hypot(dx, dy);
    if (length > 1) {
      dx /= length;
      dy /= length;
    }
    touch.x = dx;
    touch.y = dy;
    knob.style.transform = `translate(${dx * radius}px, ${dy * radius}px)`;
  };

  const release = () => {
    touch.active = false;
    touch.x = touch.y = 0;
    knob.style.transform = '';
  };

  pad.addEventListener('pointerdown', (event) => {
    touch.active = true;
    pad.setPointerCapture(event.pointerId);
    move(event);
  });
  pad.addEventListener('pointermove', (event) => {
    if (touch.active) move(event);
  });
  pad.addEventListener('pointerup', release);
  pad.addEventListener('pointercancel', release);
  pad.addEventListener('lostpointercapture', release);
}

/* ------------------------------------------------------------------- actions */

function toggleArm() {
  const want = !state.armed;

  if (state.status === 'online') {
    if (!state.claimed) send({ type: 'claim' });
    send({ type: 'arm', armed: want });
    log(want ? 'arm requested' : 'disarm requested');
  } else {
    state.armed = want;
    state.fault = want ? '' : state.fault;
    log(want ? 'ARMED (simulation)' : 'disarmed (simulation)', want ? 'warn' : '');
    renderArmed();
    renderFault();
  }
}

function toggleStop() {
  if (state.status === 'online') {
    send({ type: 'stop' });
  }
  state.armed = false;
  state.input = { t: 0, s: 0, source: 'none' };
  if (state.status !== 'online') {
    state.fault = 'operator stop (simulation)';
    log('STOP (simulation)', 'bad');
  }
  renderArmed();
  renderFault();
  renderDuty(0, 0, 0, 0);
}

function clearFault() {
  if (state.status === 'online') send({ type: 'clear' });
  state.fault = '';
  renderFault();
  log('fault cleared');
}

function toggleLight(id) {
  state.lights[id] = !state.lights[id];
  if (state.status === 'online') send({ type: 'light', id, on: state.lights[id] });
  renderLights();
  log(`${id} light ${state.lights[id] ? 'on' : 'off'}`);
}

function sendServo(id, slider) {
  const value = Number(slider.value) / 100;
  if (state.status === 'online') send({ type: 'servo', id, value });
}

function renderDuty(left, right, throttle, steer) {
  setBar(els.barLeft, els.valLeft, left);
  setBar(els.barRight, els.valRight, right);
  setBar(els.barThrottle, els.valThrottle, throttle);
  setBar(els.barSteer, els.valSteer, steer, true);
}

/* -------------------------------------------------------------------- camera */

let camTimer = null;

function normalizeCamera(raw) {
  let value = (raw || '').trim();
  if (!value) return '';
  if (!/^[a-z]+:\/\//i.test(value)) value = `http://${value}`;
  try {
    const url = new URL(value);
    if (!url.pathname || url.pathname === '/') url.pathname = '/stream';
    return url.toString();
  } catch {
    return '';
  }
}

function linkCamera(raw) {
  const url = normalizeCamera(raw);
  if (!url) {
    log('camera address is not valid', 'warn');
    return;
  }

  state.camUrl = url;
  state.camLive = false;
  store.set('cam.url', raw.trim());
  els.camAddr.value = raw.trim();
  els.camState.textContent = 'linking…';
  els.camEmpty.hidden = true;
  els.cam.hidden = false;

  clearTimeout(camTimer);
  camTimer = setTimeout(() => {
    if (!state.camLive) cameraFailed();
  }, 7000);

  const bust = `${url.includes('?') ? '&' : '?'}t=${Date.now()}`;
  els.cam.onload = () => {
    state.camLive = true;
    clearTimeout(camTimer);
    els.camState.textContent = 'live';
    log(`camera live: ${url}`);
  };
  els.cam.onerror = () => cameraFailed();
  els.cam.src = url + bust;
}

function cameraFailed() {
  clearTimeout(camTimer);
  state.camLive = false;
  els.cam.hidden = true;
  els.camEmpty.hidden = false;
  els.camEmpty.innerHTML = '<strong>CAMERA UNREACHABLE</strong><span>Telemetry and driving are unaffected. Check the address, port or the camera power.</span>';
  els.camState.textContent = 'offline';
  log('camera stream not reachable', 'warn');
}

function unlinkCamera() {
  clearTimeout(camTimer);
  state.camLive = false;
  els.cam.onload = null;
  els.cam.onerror = null;
  els.cam.removeAttribute('src');
  els.cam.hidden = true;
  els.camEmpty.hidden = false;
  els.camEmpty.innerHTML = '<strong>NO CAMERA FEED</strong><span>Enter the camera module address below. Everything else keeps working without it.</span>';
  els.camState.textContent = 'not linked';
  log('camera unlinked');
}

/* ----------------------------------------------------------------- drive loop */

function sendDriveLoop() {
  const input = computeInput();
  state.input = input;

  if (state.status === 'online') {
    if (state.armed) {
      const now = Date.now();
      if (now - state.lastDriveMs >= 100 || input.t !== 0 || input.s !== 0) {
        state.seq += 1;
        send({ type: 'drive', t: input.t, s: input.s, seq: state.seq });
        state.lastDriveMs = now;
      }
    }
  } else if (state.armed) {
    const dt = SEND_PERIOD_MS / 1000;
    const ramp = (current, target) => {
      const step = 3 * dt;
      const delta = target - current;
      return Math.abs(delta) <= step ? target : current + Math.sign(delta) * step;
    };
    state.simDuty.left = ramp(state.simDuty.left, clamp(input.t + input.s, -1, 1));
    state.simDuty.right = ramp(state.simDuty.right, clamp(input.t - input.s, -1, 1));
  }

  const sourceLabel = {
    gamepad: 'input: gamepad',
    keyboard: 'input: keyboard',
    touch: 'input: touch',
    none: 'input: none',
  }[input.source];
  els.driveSource.textContent = state.armed ? sourceLabel : 'input: idle';
}

function tickUi() {
  const source = state.status === 'online' ? state.telemetry : null;

  if (state.status === 'online') {
    const stale = Date.now() - state.lastTelemetryMs > TELEMETRY_STALE_MS;
    if (stale && els.telemSource.textContent !== 'stale') {
      els.telemSource.textContent = 'stale';
      log('telemetry stale', 'warn');
    }
    if (!state.armed) renderDuty(source?.left || 0, source?.right || 0, 0, 0);
  } else {
    els.telemSource.textContent = 'simulation';
    renderArmed();
    renderDuty(
      state.simDuty.left,
      state.simDuty.right,
      clamp(state.input.t + state.input.s, -1, 1),
      clamp(state.input.s, -1, 1),
    );
    els.tIp.textContent = '— (sim)';
    els.tSsid.textContent = '—';
    els.tRssi.textContent = '—';
    els.tHeap.textContent = '—';
    els.tClients.textContent = '—';
    els.tControl.textContent = '—';
    els.tFw.textContent = '—';
  }
}

/* --------------------------------------------------------------------- setup */

function setupDialog() {
  els.connectBtn.addEventListener('click', () => {
    els.roverHost.value = state.host || autoHost();
    els.dialog.showModal();
  });

  els.connectForm.addEventListener('submit', (event) => {
    const choice = event.submitter ? event.submitter.value : 'connect';
    if (choice !== 'connect') return;
    event.preventDefault();
    const host = normalizeHost(els.roverHost.value);
    els.dialog.close();
    if (!host) {
      log('enter a rover address', 'warn');
      return;
    }
    connect(host);
  });
}

function setupActions() {
  els.arm.addEventListener('click', toggleArm);
  els.arm2.addEventListener('click', toggleArm);
  els.stop.addEventListener('click', toggleStop);
  els.stop2.addEventListener('click', toggleStop);
  els.clear.addEventListener('click', clearFault);
  els.faultClear.addEventListener('click', clearFault);

  for (const chip of els.lightChips) {
    chip.addEventListener('click', () => toggleLight(chip.dataset.light));
  }

  els.camForm.addEventListener('submit', (event) => {
    event.preventDefault();
    linkCamera(els.camAddr.value);
  });
  els.camUnlink.addEventListener('click', unlinkCamera);

  for (const [id, slider] of [[4, els.servoPan], [5, els.servoTilt]]) {
    let timer = null;
    slider.addEventListener('input', () => {
      clearTimeout(timer);
      timer = setTimeout(() => sendServo(id, slider), 80);
    });
  }

  document.addEventListener('visibilitychange', () => {
    if (document.hidden) {
      keys.clear();
      touch.active = false;
      touch.x = touch.y = 0;
      els.padKnob.style.transform = '';
    }
  });
}

function boot() {
  setupKeyboard();
  setupTouchPad();
  setupDialog();
  setupActions();
  renderPills();
  renderArmed();
  renderFault();
  renderLights();

  if (state.camUrl) els.camAddr.value = state.camUrl;

  log('mission control ready');
  if (state.host) {
    connect(state.host);
  } else {
    log('no rover address yet — running local simulation, use "Rover link"', 'warn');
  }

  requestAnimationFrame(pollGamepad);
  setInterval(sendDriveLoop, SEND_PERIOD_MS);
  setInterval(tickUi, UI_PERIOD_MS);
}

boot();
