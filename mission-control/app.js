'use strict';

/* ARTURION-X1 mission control
 * Rover link (JSON over WebSocket), telemetry, drive input from gamepad /
 * keyboard / touch, optional MJPEG camera. Runs in a labelled simulation mode
 * when no rover is reachable so the panel can be developed offline.
 */

const WS_PORT = 81;
const SEND_PERIOD_MS = 40;
const UI_PERIOD_MS = 100;
const TELEMETRY_STALE_MS = 3000;
const MAX_RECONNECT_ATTEMPTS = 4;

const DEFAULT_MAPPING = {
  steerAxis: 0,
  throttleAxis: 1,
  invertSteer: false,
  invertThrottle: true,
  deadzone: 0.14,
  buttons: { arm: 3, stop: 9, lights: 0, clear: 8 },
};

const el = (id) => document.getElementById(id);

const els = {
  link: el('pill-link'),
  net: el('pill-net'),
  signal: el('pill-signal'),
  uptime: el('pill-uptime'),
  padPill: el('pill-pad'),
  armPill: el('pill-arm'),
  mascot: el('mascot'),
  missionText: el('mission-text'),
  missionHint: el('mission-hint'),
  driveSource: el('drive-source'),
  barLeft: el('bar-left'), valLeft: el('val-left'),
  barRight: el('bar-right'), valRight: el('val-right'),
  barThrottle: el('bar-throttle'), valThrottle: el('val-throttle'),
  barSteer: el('bar-steer'), valSteer: el('val-steer'),
  arm: el('btn-arm'), arm2: el('btn-arm-2'),
  stop: el('btn-stop'), stop2: el('btn-stop-2'),
  clear: el('btn-clear'),
  camState: el('cam-state'), cam: el('cam'), camEmpty: el('cam-empty'),
  camForm: el('cam-form'), camAddr: el('cam-addr'), camUnlink: el('cam-unlink'),
  servoPan: el('servo-pan'), servoTilt: el('servo-tilt'),
  telemSource: el('telemetry-source'),
  tIp: el('t-ip'), tSsid: el('t-ssid'), tRssi: el('t-rssi'), tHeap: el('t-heap'),
  tClients: el('t-clients'), tControl: el('t-control'), tDistance: el('t-distance'),
  tBump: el('t-bump'), tFw: el('t-fw'),
  faultBanner: el('fault-banner'), faultText: el('fault-text'), faultClear: el('fault-clear'),
  log: el('log'),
  pad: el('pad'), padKnob: el('pad-knob'),
  settingsBtn: el('btn-settings'), settingsDialog: el('settings-dialog'),
  settingsClose: el('settings-close'),
  roverHost: el('rover-host'), roverDetected: el('rover-detected'),
  roverConnect: el('rover-connect'), roverAutodetect: el('rover-autodetect'),
  padDevice: el('pad-device'), padNote: el('pad-note'), padLive: el('pad-live'),
  padSteerAxis: el('pad-steer-axis'), padThrottleAxis: el('pad-throttle-axis'),
  padInvertSteer: el('pad-invert-steer'), padInvertThrottle: el('pad-invert-throttle'),
  padDeadzone: el('pad-deadzone'), padDeadzoneVal: el('pad-deadzone-val'),
  padReset: el('pad-reset'),
  lightChips: Array.from(document.querySelectorAll('[data-light]')),
  bindChips: Array.from(document.querySelectorAll('[data-bind]')),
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
      /* storage may be blocked; the panel then simply forgets settings */
    }
  },
};

function autoHost() {
  const { protocol, hostname } = location;
  if ((protocol === 'http:' || protocol === 'https:') && hostname) return hostname;
  return '';
}

function loadMapping() {
  const saved = store.get('pad.mapping', null);
  if (!saved || typeof saved !== 'object') return JSON.parse(JSON.stringify(DEFAULT_MAPPING));
  return {
    ...DEFAULT_MAPPING,
    ...saved,
    buttons: { ...DEFAULT_MAPPING.buttons, ...(saved.buttons || {}) },
  };
}

const state = {
  ws: null,
  host: store.get('rover.host', '') || autoHost(),
  status: 'offline',
  claimed: false,
  armed: false,
  fault: '',
  telemetry: null,
  lastTelemetryMs: 0,
  pads: [],
  pad: null,
  padIndex: -1,
  padId: store.get('pad.id', '') || '',
  padName: '',
  padVector: { t: 0, s: 0 },
  mapping: loadMapping(),
  capture: null,
  lights: { front: false, rear: false, beacon: false },
  input: { t: 0, s: 0, source: 'none' },
  simDuty: { left: 0, right: 0 },
  camUrl: store.get('cam.url', '') || '',
  camLive: false,
  seq: 0,
  lastDriveMs: 0,
  lastLiveMs: 0,
};

const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
const applyDeadzone = (v, dz) => (Math.abs(v) < dz ? 0 : (v - Math.sign(v) * dz) / (1 - dz));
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

/* ------------------------------------------------------------- badge helpers */

function setPill(pill, labelKey, value, kind, title) {
  pill.dataset.state = kind;
  pill.textContent = '';
  const b = document.createElement('b');
  b.textContent = value;
  pill.append(document.createElement('i'), `${t(labelKey)} `, b);
  if (title) pill.title = title;
  else pill.removeAttribute('title');
}

/* --------------------------------------------------------------- rover link */

let reconnectTimer = null;
let reconnectAttempt = 0;

function wsUrlFor(host) {
  const scheme = location.protocol === 'https:' ? 'wss' : 'ws';
  return `${scheme}://${host}:${WS_PORT}/`;
}

function normalizeHost(raw) {
  const v = (raw || '').trim();
  if (!v) return '';
  return v.replace(/^[a-z]+:\/\//i, '').replace(/\/.*$/, '');
}

function scheduleReconnect() {
  if (reconnectTimer || !state.host) return;
  if (reconnectAttempt >= MAX_RECONNECT_ATTEMPTS) {
    log(t('log.notReachable'), 'warn');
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
    log(t('log.noAddress'), 'warn');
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

  state.status = 'connecting';
  state.claimed = false;
  renderAll();
  log(t('log.linking', { host: clean }));

  let socket;
  try {
    socket = new WebSocket(wsUrlFor(clean));
  } catch {
    log(t('log.notReachable'), 'bad');
    state.status = 'offline';
    renderAll();
    return;
  }
  state.ws = socket;

  const openTimer = setTimeout(() => {
    if (socket.readyState === WebSocket.CONNECTING) socket.close();
  }, 6000);

  socket.onopen = () => {
    clearTimeout(openTimer);
    reconnectAttempt = 0;
    state.status = 'online';
    state.lastTelemetryMs = Date.now();
    // The core sends its own hello on connect; only claim control here.
    send({ type: 'claim' });
    log(t('log.linkOk'));
    renderAll();
  };

  socket.onmessage = (event) => handleMessage(event.data);
  socket.onerror = () => clearTimeout(openTimer);

  socket.onclose = () => {
    clearTimeout(openTimer);
    if (state.ws !== socket) return;
    state.ws = null;
    state.claimed = false;
    state.armed = false;
    if (state.status !== 'offline') log(t('log.linkLost'), 'bad');
    state.status = 'offline';
    renderAll();
    scheduleReconnect();
  };
}

function send(payload) {
  if (!state.ws || state.ws.readyState !== WebSocket.OPEN) return false;
  state.ws.send(JSON.stringify(payload));
  return true;
}

function faultReason(raw) {
  const key = `fault.${String(raw || '').toLowerCase()}`;
  const text = t(key);
  return text === key ? raw : text;
}

function handleMessage(raw) {
  let msg;
  try {
    msg = JSON.parse(raw);
  } catch {
    log(t('log.badMessage'), 'warn');
    return;
  }

  switch (msg.type) {
    case 'telemetry':
      state.lastTelemetryMs = Date.now();
      applyTelemetry(msg);
      break;
    case 'hello':
      if (msg.fw) els.tFw.textContent = msg.fw;
      log(t('log.fw', { fw: msg.fw || '?' }));
      break;
    case 'claimed':
      state.claimed = true;
      log(t('log.claimed'));
      break;
    case 'ack':
      if (msg.what === 'armed') log(t('log.armed'));
      else if (msg.what === 'disarmed') log(t('log.disarmed'));
      else if (msg.what === 'stopped') log(t('log.stopAck'));
      else if (msg.what === 'cleared') log(t('log.faultCleared'));
      break;
    case 'fault':
      state.fault = msg.reason || 'fault';
      log(t('log.fault', { reason: faultReason(state.fault) }), 'bad');
      renderAll();
      break;
    case 'error':
      log(t('log.roverSays', { message: msg.message }), 'warn');
      break;
    default:
      break;
  }
}

/* ---------------------------------------------------------------- telemetry */

function applyTelemetry(tm) {
  state.telemetry = tm;
  state.armed = !!tm.armed;
  state.fault = tm.fault || '';
  state.lights = tm.lights || state.lights;

  setBar(els.barLeft, els.valLeft, tm.left || 0);
  setBar(els.barRight, els.valRight, tm.right || 0);
  setBar(els.barThrottle, els.valThrottle, tm.throttle || 0);
  setBar(els.barSteer, els.valSteer, tm.steer || 0, true);

  els.tIp.textContent = tm.ip || '—';
  els.tSsid.textContent = tm.ssid || '—';
  els.tRssi.textContent = Number.isFinite(tm.rssi) && tm.rssi !== 0 ? `${tm.rssi} dBm` : '—';
  els.tHeap.textContent = Number.isFinite(tm.heap) ? `${Math.round(tm.heap / 1024)} kB` : '—';
  els.tClients.textContent = Number.isFinite(tm.clients) ? String(tm.clients) : '—';
  els.tControl.textContent = Number.isFinite(tm.control) && tm.control >= 0 ? `#${tm.control}` : t('value.none');
  els.tDistance.textContent = tm.distance == null ? t('value.noSensor') : `${tm.distance} cm`;
  els.tBump.textContent = Array.isArray(tm.bump)
    ? (tm.bump.some(Boolean) ? t('value.contact') : t('value.clear'))
    : t('value.noSensor');
  els.tFw.textContent = tm.fw || '—';

  els.telemSource.textContent = t('tele.live');
  renderAll();
}

function setBar(bar, valueEl, value, bidirectional = false) {
  const v = clamp(value, -1, 1);
  bar.style.width = `${Math.abs(v) * 100}%`;
  bar.style.background = v < -0.01 ? 'linear-gradient(90deg, rgba(120,176,214,0.35), #78b0d6)' : '';
  valueEl.textContent = bidirectional || v < 0 ? signed(v) : pct(v);
}

function formatUptime(seconds) {
  if (!Number.isFinite(seconds)) return '—';
  const total = Math.max(0, Math.floor(seconds));
  const h = Math.floor(total / 3600);
  const m = Math.floor((total % 3600) / 60);
  const s = total % 60;
  if (h > 0) return `${h}h ${m}m`;
  if (m > 0) return `${m}m ${String(s).padStart(2, '0')}s`;
  return `${s}s`;
}

function signalKind(rssi) {
  if (!Number.isFinite(rssi) || rssi === 0) return 'off';
  if (rssi > -67) return 'ok';
  if (rssi > -80) return 'warn';
  return 'bad';
}

/* ---------------------------------------------------------------- rendering */

function renderPills() {
  const tm = state.telemetry || {};
  const online = state.status === 'online';
  const linkKind = online ? 'ok' : state.status === 'connecting' ? 'warn' : (state.host ? 'bad' : 'warn');
  const linkKey = online ? 'value.link.online'
    : state.status === 'connecting' ? 'value.link.linking'
      : (state.host ? 'value.link.offline' : 'value.link.sim');
  setPill(els.link, 'pill.link', t(linkKey), linkKind,
    state.host ? `${t('rover.addrLabel')}: ${state.host}` : t('log.noAddress'));

  if (online && tm.mode) {
    setPill(els.net, 'pill.net', t(tm.mode === 'ap' ? 'value.net.hotspot' : 'value.net.router'),
      'ok', tm.ssid || '');
  } else {
    setPill(els.net, 'pill.net', '—', 'off', '');
  }

  const rssi = online ? tm.rssi : 0;
  setPill(els.signal, 'pill.signal',
    Number.isFinite(rssi) && rssi !== 0 ? `${rssi} dBm` : '—',
    online ? signalKind(rssi) : 'off', '');

  setPill(els.uptime, 'pill.uptime', online ? formatUptime(tm.uptime) : '—', online ? 'ok' : 'off', '');

  setPill(els.padPill, 'pill.pad', state.padName || t('pad.none'), state.pad ? 'ok' : 'off',
    state.pad ? state.pad.id : t('pad.waiting'));

  setPill(els.armPill, 'pill.armed', t(state.armed ? 'value.armed.armed' : 'value.armed.safe'),
    state.armed ? 'warn' : 'off', '');
}

function renderArmed() {
  els.arm.textContent = t(state.armed ? 'drive.disarm' : 'drive.arm');
  els.arm2.textContent = t(state.armed ? 'dock.disarm' : 'dock.arm');
}

function renderFault() {
  els.faultBanner.hidden = !state.fault;
  els.faultText.textContent = state.fault ? faultReason(state.fault) : '—';
}

function renderLights() {
  for (const chip of els.lightChips) chip.classList.toggle('on', !!state.lights[chip.dataset.light]);
}

function renderMission() {
  const input = state.input;
  const moving = Math.abs(input.t) > 0.02 || Math.abs(input.s) > 0.02;
  let text;
  let mood;

  if (state.fault) {
    text = t('mission.fault', { reason: faultReason(state.fault) });
    mood = '🛑';
  } else if (state.status === 'online' && state.armed && moving) {
    text = t('mission.moving');
    mood = '🚀';
  } else if (state.status === 'online' && state.armed) {
    text = t('mission.armed');
    mood = '🚙';
  } else if (state.status === 'online') {
    text = t('mission.safe');
    mood = '🛰️';
  } else if (state.host) {
    text = t('mission.offline');
    mood = '📡';
  } else {
    text = t('mission.sim');
    mood = '🤖';
  }

  if (els.mascot.textContent !== mood) els.mascot.textContent = mood;
  if (els.missionText.textContent !== text) els.missionText.textContent = text;
  els.missionText.dataset.kind = state.fault ? 'bad' : state.armed ? 'armed' : '';

  els.driveSource.textContent = t(`drive.input.${state.armed ? input.source : 'idle'}`);
  els.missionHint.textContent = state.armed && input.source !== 'none'
    ? `${t(`drive.input.${input.source}`)}${state.padName ? ` · ${state.padName}` : ''}`
    : '';
}

function renderAll() {
  renderPills();
  renderArmed();
  renderFault();
  renderLights();
  renderMission();
}

/* --------------------------------------------------------------- input state */

const keys = new Set();
const touch = { active: false, x: 0, y: 0 };

function keyboardVector() {
  const up = keys.has('ArrowUp') || keys.has('KeyW');
  const down = keys.has('ArrowDown') || keys.has('KeyS');
  const left = keys.has('ArrowLeft') || keys.has('KeyA');
  const right = keys.has('ArrowRight') || keys.has('KeyD');
  return { t: (up ? 1 : 0) - (down ? 1 : 0), s: (right ? 1 : 0) - (left ? 1 : 0) };
}

function computeInput() {
  if (Math.hypot(state.padVector.t, state.padVector.s) > 0) {
    return { t: state.padVector.t, s: state.padVector.s, source: 'pad' };
  }
  if (touch.active && Math.hypot(touch.x, touch.y) > 0.12) {
    return { t: -touch.y, s: touch.x, source: 'touch' };
  }
  const kb = keyboardVector();
  if (kb.t || kb.s) return { ...kb, source: 'keyboard' };
  return { t: 0, s: 0, source: 'none' };
}

/* -------------------------------------------------------------------- pads */

const btnPrev = [];
let padsDirty = true;

function listPads() {
  const raw = navigator.getGamepads ? navigator.getGamepads() : [];
  const out = [];
  for (let i = 0; i < raw.length; i += 1) if (raw[i] && raw[i].connected) out.push(raw[i]);
  return out;
}

function shortPadName(id) {
  return (id || 'gamepad').replace(/\s*\(.*?\)\s*/g, ' ').trim().slice(0, 20);
}

function pollPad() {
  const pads = listPads();
  state.pads = pads;

  let pad = state.padId ? pads.find((p) => p.id === state.padId) : null;
  if (!pad && pads.length) pad = pads[0];
  const index = pad ? pads.indexOf(pad) : -1;

  if (index !== state.padIndex) {
    state.padIndex = index;
    state.pad = pad;
    state.padName = pad ? shortPadName(pad.id) : '';
    btnPrev.length = 0;
    state.padVector = { t: 0, s: 0 };
    if (pad) log(t('log.padConnected', { name: state.padName }));
    padsDirty = true;
    renderPills();
  }
  state.pad = pad;

  if (pad) {
    const map = state.mapping;
    const axis = (i) => (typeof pad.axes[i] === 'number' ? pad.axes[i] : 0);
    const rawSteer = axis(map.steerAxis) * (map.invertSteer ? -1 : 1);
    const rawThrottle = axis(map.throttleAxis) * (map.invertThrottle ? -1 : 1);
    state.padVector = {
      s: applyDeadzone(rawSteer, map.deadzone),
      t: applyDeadzone(rawThrottle, map.deadzone),
    };

    const presses = [];
    for (let i = 0; i < pad.buttons.length; i += 1) {
      const b = pad.buttons[i];
      const on = b.pressed || b.value > 0.6;
      if (on && !btnPrev[i]) presses.push(i);
      btnPrev[i] = on;
    }

    if (state.capture) {
      if (presses.length) bindButton(state.capture, presses[0]);
    } else if (presses.length) {
      const bound = state.mapping.buttons;
      if (presses.includes(bound.arm)) toggleArm();
      if (presses.includes(bound.stop)) toggleStop();
      if (presses.includes(bound.lights)) toggleLight('front');
      if (presses.includes(bound.clear)) clearFault();
    }
  }
}

const BIND_LABELS = { arm: 'pad.bindArm', stop: 'pad.bindStop', lights: 'pad.bindLights', clear: 'pad.bindClear' };

function bindButton(action, index) {
  state.mapping.buttons[action] = index;
  state.capture = null;
  store.set('pad.mapping', state.mapping);
  refreshPadUi();
  log(t('log.bound', { action: t(BIND_LABELS[action] || action), button: index }));
}

function startCapture(action) {
  if (state.capture === action) {
    state.capture = null;
  } else if (!state.pad) {
    log(t('pad.waiting'), 'warn');
    state.capture = null;
  } else {
    state.capture = action;
    log(t('log.capture'));
  }
  refreshPadUi();
}

/* --------------------------------------------------------- settings: pad UI */

function refreshPadUi() {
  const map = state.mapping;
  const pad = state.pad;

  els.padDevice.textContent = '';
  const auto = document.createElement('option');
  auto.value = '';
  auto.textContent = state.pads.length ? t('pad.pickFirst') : t('pad.none');
  els.padDevice.append(auto);
  for (const p of state.pads) {
    const opt = document.createElement('option');
    opt.value = p.id;
    opt.textContent = shortPadName(p.id);
    els.padDevice.append(opt);
  }
  els.padDevice.value = state.padId;

  const axisCount = pad ? pad.axes.length : 4;
  for (const [select, current] of [[els.padSteerAxis, map.steerAxis], [els.padThrottleAxis, map.throttleAxis]]) {
    if (select.options.length !== axisCount) {
      select.textContent = '';
      for (let i = 0; i < axisCount; i += 1) {
        const opt = document.createElement('option');
        opt.value = String(i);
        opt.textContent = t('pad.axis', { n: i });
        select.append(opt);
      }
    }
    select.value = String(current);
  }

  els.padInvertSteer.checked = !!map.invertSteer;
  els.padInvertThrottle.checked = !!map.invertThrottle;
  els.padDeadzone.value = String(Math.round(map.deadzone * 100));
  els.padDeadzoneVal.textContent = `${Math.round(map.deadzone * 100)}%`;

  for (const chip of els.bindChips) {
    const action = chip.dataset.bind;
    const value = map.buttons[action];
    if (state.capture === action) {
      chip.textContent = t('pad.press');
      chip.classList.add('on');
    } else {
      chip.textContent = Number.isFinite(value) ? t('pad.button', { n: value }) : '—';
      chip.classList.remove('on');
    }
  }

  els.padNote.textContent = pad ? t('pad.note') : t('pad.waiting');
}

function updatePadLive() {
  const v = state.padVector;
  els.padLive.textContent = state.pad
    ? t('pad.live', { steer: signed(v.s), throttle: signed(v.t) })
    : t('pad.waiting');
}

/* ------------------------------------------------------------------ actions */

function toggleArm() {
  const want = !state.armed;

  if (state.status === 'online') {
    if (!state.claimed) send({ type: 'claim' });
    send({ type: 'arm', armed: want });
  } else {
    state.armed = want;
    if (want) state.fault = '';
    state.simDuty = { left: 0, right: 0 };
    log(t(want ? 'log.simArmed' : 'log.simDisarmed'), want ? 'warn' : '');
  }
  renderAll();
}

function toggleStop() {
  if (state.status === 'online') send({ type: 'stop' });
  else log(t('log.simStop'), 'bad');
  state.armed = false;
  state.input = { t: 0, s: 0, source: 'none' };
  state.padVector = { t: 0, s: 0 };
  renderDuty(0, 0, 0, 0);
  renderAll();
}

function clearFault() {
  if (state.status === 'online') send({ type: 'clear' });
  state.fault = '';
  renderFault();
  log(t('log.faultCleared'));
}

function toggleLight(id) {
  state.lights[id] = !state.lights[id];
  if (state.status === 'online') send({ type: 'light', id, on: state.lights[id] });
  renderLights();
}

function renderDuty(left, right, throttle, steer) {
  setBar(els.barLeft, els.valLeft, left);
  setBar(els.barRight, els.valRight, right);
  setBar(els.barThrottle, els.valThrottle, throttle);
  setBar(els.barSteer, els.valSteer, steer, true);
}

/* ------------------------------------------------------------------ camera */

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

function cameraFailed() {
  clearTimeout(camTimer);
  state.camLive = false;
  els.cam.hidden = true;
  els.camEmpty.hidden = false;
  els.camEmpty.innerHTML = `<strong>${t('cam.unreachableTitle')}</strong><span>${t('cam.unreachableBody')}</span>`;
  els.camState.textContent = t('cam.offline');
  els.camState.removeAttribute('data-i18n');
  log(t('log.cameraFail'), 'warn');
}

function linkCamera(raw) {
  const url = normalizeCamera(raw);
  if (!url) {
    log(t('log.cameraBad'), 'warn');
    return;
  }

  state.camUrl = url;
  state.camLive = false;
  store.set('cam.url', raw.trim());
  els.camAddr.value = raw.trim();
  els.camState.textContent = t('cam.linking');
  els.camState.removeAttribute('data-i18n');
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
    els.camState.textContent = t('cam.live');
    els.camState.removeAttribute('data-i18n');
    log(t('log.cameraLive'));
  };
  els.cam.onerror = () => cameraFailed();
  els.cam.src = url + bust;
}

function unlinkCamera() {
  clearTimeout(camTimer);
  state.camLive = false;
  els.cam.onload = null;
  els.cam.onerror = null;
  els.cam.removeAttribute('src');
  els.cam.hidden = true;
  els.camEmpty.hidden = false;
  els.camEmpty.innerHTML = `<strong>${t('cam.emptyTitle')}</strong><span>${t('cam.emptyBody')}</span>`;
  els.camState.textContent = t('cam.notLinked');
  els.camState.removeAttribute('data-i18n');
  log(t('log.cameraUnlinked'));
}

/* --------------------------------------------------------------- drive loop */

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

  renderMission();
}

function tickUi() {
  const now = Date.now();
  const tm = state.telemetry;

  if (state.status === 'online') {
    if (now - state.lastTelemetryMs > TELEMETRY_STALE_MS) {
      if (els.telemSource.textContent !== t('tele.stale')) els.telemSource.textContent = t('tele.stale');
    }
    if (!state.armed && tm) renderDuty(tm.left || 0, tm.right || 0, 0, 0);
  } else {
    els.telemSource.textContent = t('tele.sim');
    renderDuty(
      state.simDuty.left,
      state.simDuty.right,
      clamp(state.input.t + state.input.s, -1, 1),
      clamp(state.input.s, -1, 1),
    );
    els.tIp.textContent = '—';
    els.tSsid.textContent = '—';
    els.tRssi.textContent = '—';
    els.tHeap.textContent = '—';
    els.tClients.textContent = '—';
    els.tControl.textContent = '—';
    els.tFw.textContent = '—';
    els.tDistance.textContent = t('value.noSensor');
    els.tBump.textContent = t('value.noSensor');
  }

  if (now - state.lastLiveMs > 120) {
    state.lastLiveMs = now;
    updatePadLive();
    if (padsDirty) {
      padsDirty = false;
      refreshPadUi();
    }
  }
}

/* ------------------------------------------------------------------- setup */

function setLang(lang) {
  currentLang = lang === 'en' ? 'en' : 'pl';
  store.set('ui.lang', currentLang);
  applyTranslations();
  renderAll();
  refreshPadUi();
  updatePadLive();
}

function setupKeyboard() {
  const drivingKeys = new Set(['ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight', 'KeyW', 'KeyA', 'KeyS', 'KeyD']);

  window.addEventListener('keydown', (event) => {
    const tag = event.target instanceof Element ? event.target.tagName : '';
    if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return;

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

function openSettings() {
  els.roverHost.value = state.host || autoHost();
  const detected = autoHost();
  els.roverDetected.textContent = detected
    ? t('rover.detected', { host: detected })
    : t('rover.notDetected');
  refreshPadUi();
  els.settingsDialog.showModal();
}

function setupSettings() {
  els.settingsBtn.addEventListener('click', openSettings);
  els.settingsClose.addEventListener('click', () => els.settingsDialog.close());
  els.settingsDialog.addEventListener('close', () => {
    state.capture = null;
    refreshPadUi();
  });

  document.querySelectorAll('.tab').forEach((tab) => {
    tab.addEventListener('click', () => {
      document.querySelectorAll('.tab').forEach((other) => other.classList.toggle('on', other === tab));
      document.querySelectorAll('.panel').forEach((panel) => {
        panel.classList.toggle('on', panel.dataset.panel === tab.dataset.tab);
      });
    });
  });

  els.roverConnect.addEventListener('click', () => {
    const host = normalizeHost(els.roverHost.value);
    els.settingsDialog.close();
    if (host) connect(host);
    else log(t('log.noAddress'), 'warn');
  });

  els.roverAutodetect.addEventListener('click', () => {
    const detected = autoHost();
    if (!detected) {
      els.roverDetected.textContent = t('rover.notDetected');
      return;
    }
    els.roverHost.value = detected;
    els.settingsDialog.close();
    connect(detected);
  });

  els.padDevice.addEventListener('change', () => {
    state.padId = els.padDevice.value;
    store.set('pad.id', state.padId);
    state.padIndex = -1;
    padsDirty = true;
  });

  els.padSteerAxis.addEventListener('change', () => {
    state.mapping.steerAxis = Number(els.padSteerAxis.value);
    store.set('pad.mapping', state.mapping);
    log(t('log.boundAxis', { steer: state.mapping.steerAxis, throttle: state.mapping.throttleAxis }));
  });

  els.padThrottleAxis.addEventListener('change', () => {
    state.mapping.throttleAxis = Number(els.padThrottleAxis.value);
    store.set('pad.mapping', state.mapping);
    log(t('log.boundAxis', { steer: state.mapping.steerAxis, throttle: state.mapping.throttleAxis }));
  });

  els.padInvertSteer.addEventListener('change', () => {
    state.mapping.invertSteer = els.padInvertSteer.checked;
    store.set('pad.mapping', state.mapping);
  });

  els.padInvertThrottle.addEventListener('change', () => {
    state.mapping.invertThrottle = els.padInvertThrottle.checked;
    store.set('pad.mapping', state.mapping);
  });

  els.padDeadzone.addEventListener('input', () => {
    state.mapping.deadzone = clamp(Number(els.padDeadzone.value) / 100, 0, 0.4);
    els.padDeadzoneVal.textContent = `${Math.round(state.mapping.deadzone * 100)}%`;
    store.set('pad.mapping', state.mapping);
  });

  els.padReset.addEventListener('click', () => {
    state.mapping = JSON.parse(JSON.stringify(DEFAULT_MAPPING));
    store.set('pad.mapping', state.mapping);
    log(t('log.reset'));
    refreshPadUi();
  });

  for (const chip of els.bindChips) {
    chip.addEventListener('click', () => startCapture(chip.dataset.bind));
  }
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
      timer = setTimeout(() => {
        if (state.status === 'online') send({ type: 'servo', id, value: Number(slider.value) / 100 });
      }, 80);
    });
  }

  document.querySelectorAll('.lang').forEach((button) => {
    button.addEventListener('click', () => setLang(button.dataset.lang));
  });

  document.addEventListener('visibilitychange', () => {
    if (!document.hidden) return;
    keys.clear();
    touch.active = false;
    touch.x = touch.y = 0;
    els.padKnob.style.transform = '';
    // Browsers throttle timers in hidden tabs, so the rover would trip its
    // command watchdog anyway; stop deliberately instead of faulting.
    if (state.armed) {
      if (state.status === 'online') send({ type: 'stop' });
      state.armed = false;
      state.input = { t: 0, s: 0, source: 'none' };
      state.padVector = { t: 0, s: 0 };
      renderDuty(0, 0, 0, 0);
      renderAll();
    }
  });
}

function boot() {
  currentLang = detectLang();
  applyTranslations();

  setupKeyboard();
  setupTouchPad();
  setupSettings();
  setupActions();
  refreshPadUi();
  renderAll();

  if (state.camUrl) els.camAddr.value = state.camUrl;

  log(t('log.ready'));
  const mode = new URLSearchParams(location.search).get('mode');
  if (mode === 'demo') {
    log(t('log.noAddress'), 'warn');
  } else if (state.host) {
    connect(state.host);
  } else {
    log(t('log.noAddress'), 'warn');
  }

  // A timer rather than requestAnimationFrame: gamepad polling must keep
  // running in embedded/occluded views where rAF is paused.
  setInterval(pollPad, 16);
  setInterval(sendDriveLoop, SEND_PERIOD_MS);
  setInterval(tickUi, UI_PERIOD_MS);
}

boot();
