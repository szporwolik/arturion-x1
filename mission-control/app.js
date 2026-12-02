'use strict';

/* ARTURION-X1 mission control
 * Rover link (JSON over WebSocket), telemetry, drive and manipulator input from
 * gamepad / keyboard, optional MJPEG camera and a schematic top view of the
 * rover. Runs in a labelled simulation mode when no rover is reachable.
 *
 * Control contract: the drive is only armed while the deadman input is held
 * (LB on a gamepad, Shift on the keyboard). Releasing it disarms immediately;
 * STOP latches a fault that has to be cleared before arming again.
 */

const WS_PORT = 81;
const SEND_PERIOD_MS = 40;
const UI_PERIOD_MS = 100;
const TELEMETRY_STALE_MS = 3000;
const MAX_RECONNECT_ATTEMPTS = 4;

const SERVO_COUNT = 6;
const SERVO_BASE = 0;
const SERVO_SHOULDER = 1;
const SERVO_ELBOW = 2;
const SERVO_GRIPPER = 3;
const SERVO_PAN = 4;
const SERVO_TILT = 5;

const JOINT_RATE = 0.55;      // units per second for arm joints
const CAMERA_RATE = 0.7;      // units per second for camera pan/tilt
const GRIPPER_RATE = 0.9;     // units per second for the gripper
const SERVO_SEND_MS = 60;
const SERVO_EPSILON = 0.004;

const MAPPING_VERSION = 2;

const DEFAULT_MAPPING = {
  version: MAPPING_VERSION,
  deadzone: 0.14,
  axes: { steer: 0, throttle: 1, pan: 2, tilt: 3 },
  invert: { steer: false, throttle: true, pan: false, tilt: true },
  // Y is the emergency stop and B clears it: both under the right thumb, no
  // mode switch, no shoulder button. X keeps the beacon that used to sit on B.
  buttons: { deadman: 4, stop: 3, armMode: 5, lights: 0, beacon: 2, clear: 1 },
};

// v1 shipped B = beacon, Y = clear fault and Start = STOP.
const LEGACY_DEFAULT_BUTTONS = { deadman: 4, stop: 9, armMode: 5, lights: 0, beacon: 1, clear: 3 };

let mappingMigrated = false;

function isLegacyDefaultButtons(buttons) {
  if (!buttons || typeof buttons !== 'object') return false;
  const keys = Object.keys(LEGACY_DEFAULT_BUTTONS);
  return keys.length === Object.keys(buttons).length && keys.every((k) => buttons[k] === LEGACY_DEFAULT_BUTTONS[k]);
}

const el = (id) => document.getElementById(id);

const els = {
  link: el('pill-link'),
  signal: el('pill-signal'),
  padPill: el('pill-pad'),
  statusline: el('statusline'),
  statusText: el('status-text'),
  statusEngines: el('status-engines'),
  cardDrive: el('card-drive'), cardCam: el('card-cam'), cardManip: el('card-manip'), cardRover: el('card-rover'),
  estopBtn: el('btn-estop'),
  simBadge: el('sim-badge'),

  barLeft: el('bar-left'), valLeft: el('val-left'),
  barRight: el('bar-right'), valRight: el('val-right'),
  barThrottle: el('bar-throttle'), valThrottle: el('val-throttle'),
  barSteer: el('bar-steer'), valSteer: el('val-steer'),
  debugBtn: el('btn-debug'), debugDialog: el('debug-dialog'), debugLog: el('debug-log'),
  debugStats: el('debug-stats'), debugPause: el('debug-pause'), debugClear: el('debug-clear'),
  debugCopy: el('debug-copy'), debugExport: el('debug-export'), debugClose: el('debug-close'), debugFilter: el('debug-filter'),
  debugTx: el('debug-tx'), debugRx: el('debug-rx'), debugChanges: el('debug-changes'),
  clear: el('btn-clear'),
  camState: el('cam-state'), cam: el('cam'), camCanvas: el('cam-canvas'), camEmpty: el('cam-empty'),
  camFrame: document.querySelector('.frame'),
  camEmptyTitle: el('cam-empty-title'), camSetup: el('cam-setup'),
  camAddr: el('cam-addr'), camConnect: el('cam-connect'), camUnlink: el('cam-unlink'),
  camSnapshot: el('cam-snapshot'), camAudioUrl: el('cam-audio-url'),
  snapshotBtn: el('btn-snapshot'), audioBtn: el('btn-audio'),
  camPresets: el('cam-presets'), camEffects: el('cam-effects'), camMirror: el('cam-mirror'),
  camViewState: el('cam-view-state'),
  camBrightness: el('cam-brightness'), camContrast: el('cam-contrast'),
  camSaturation: el('cam-saturation'), camSharpness: el('cam-sharpness'),
  valCamBrightness: el('val-cam-brightness'), valCamContrast: el('val-cam-contrast'),
  valCamSaturation: el('val-cam-saturation'), valCamSharpness: el('val-cam-sharpness'),
  audioVolume: el('audio-volume'), audioState: el('audio-state'), audio: el('cam-audio'),
  hudTime: el('hud-time'),
  hudCam: el('hud-cam'),
  scope: el('cam-scope'), scopeImage: el('scope-image'), scopeFft: el('scope-fft'), scopeOsc: el('scope-osc'),
  imgScope: el('img-scope'), scopeHist: el('scope-hist'), scopeMotion: el('scope-motion'),
  capHist: el('cap-hist'), capMotion: el('cap-motion'),
  scopeSignal: el('scope-signal'), capSignal: el('cap-signal'),
  configState: el('config-state'),
  telemSource: el('telemetry-source'),
  tIp: el('t-ip'), tSsid: el('t-ssid'), tRssi: el('t-rssi'), tHeap: el('t-heap'),
  tFs: el('t-fs'), tCpu: el('t-cpu'), tTemp: el('t-temp'),
  tClients: el('t-clients'), tVolt: el('t-volt'), rowVolt: el('row-volt'),
  tFw: el('t-fw'), tUptime: el('t-uptime'),
  faultBanner: el('fault-banner'), faultText: el('fault-text'), faultClear: el('fault-clear'),
  log: el('log'),
  roverState: null,
  armLine: el('arm-line'), gripper: el('gripper'), gripperJaw: el('gripper-jaw'),
  armSideLine: el('arm-side-line'), armElbowDot: el('arm-elbow-dot'),
  armSideGripper: el('arm-side-gripper'), armSideJaw: el('arm-side-jaw'),
  camSide: el('cam-side'),
  cameraMarker: el('camera-marker'),
  wheelRlFill: el('wheel-rl-fill'), wheelRrFill: el('wheel-rr-fill'),
  sonarCone: el('sonar-cone'), sonarLabel: el('sonar-label'),
  bumpers: ['bump-fl', 'bump-fr', 'bump-rl', 'bump-rr'].map((id) => el(id)),
  settingsBtn: el('btn-settings'), settingsDialog: el('settings-dialog'),
  settingsClose: el('settings-close'),
  roverHost: el('rover-host'), roverDetected: el('rover-detected'),
  roverConnect: el('rover-connect'), roverAutodetect: el('rover-autodetect'),
  padDevice: el('pad-device'), padNote: el('pad-note'),
  padAxes: el('pad-axes'), padButtons: el('pad-buttons'),
  padSteerAxis: el('pad-steer-axis'), padThrottleAxis: el('pad-throttle-axis'),
  padPanAxis: el('pad-pan-axis'), padTiltAxis: el('pad-tilt-axis'),
  padInvertSteer: el('pad-invert-steer'), padInvertThrottle: el('pad-invert-throttle'),
  padInvertPan: el('pad-invert-pan'), padInvertTilt: el('pad-invert-tilt'),
  padDeadzone: el('pad-deadzone'), padDeadzoneVal: el('pad-deadzone-val'),
  padReset: el('pad-reset'),
  lightChips: Array.from(document.querySelectorAll('[data-light]')),
  bindChips: Array.from(document.querySelectorAll('[data-bind]')),
  servos: Array.from({ length: SERVO_COUNT }, (_, i) => el(`servo-${i}`)),
  servoVals: Array.from({ length: SERVO_COUNT }, (_, i) => el(`servo-${i}-val`)),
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
      /* storage can be blocked; the panel then forgets settings */
    }
  },
};

function autoHost() {
  const { protocol, hostname } = location;
  if ((protocol === 'http:' || protocol === 'https:') && hostname) return hostname;
  return '';
}

function loadMappingFrom(raw) {
  if (!raw || typeof raw !== 'object') return JSON.parse(JSON.stringify(DEFAULT_MAPPING));

  let buttons = { ...DEFAULT_MAPPING.buttons, ...(raw.buttons || {}) };
  // A mapping stored before v2 that still carries the factory bindings is
  // upgraded; a hand-tuned one keeps whatever the operator chose.
  if (!raw.version && isLegacyDefaultButtons(raw.buttons)) {
    buttons = { ...DEFAULT_MAPPING.buttons };
    mappingMigrated = true;
  }

  return {
    version: MAPPING_VERSION,
    deadzone: Number.isFinite(raw.deadzone) ? raw.deadzone : DEFAULT_MAPPING.deadzone,
    axes: { ...DEFAULT_MAPPING.axes, ...(raw.axes || {}) },
    invert: { ...DEFAULT_MAPPING.invert, ...(raw.invert || {}) },
    buttons,
  };
}

function loadMapping() {
  const mapping = loadMappingFrom(store.get('pad.mapping', null));
  if (mappingMigrated) store.set('pad.mapping', mapping);
  return mapping;
}

const state = {
  ws: null,
  host: store.get('rover.host', '') || autoHost(),
  status: 'offline',
  claimed: false,
  claimRetryMs: 0,
  lastHeartbeatMs: 0,
  armed: false,
  fault: '',
  telemetry: null,
  lastTelemetryMs: 0,
  suspended: false,
  pads: [],
  pad: null,
  padIndex: -1,
  padId: store.get('pad.id', '') || '',
  padName: '',
  mapping: loadMapping(),
  capture: null,
  deadman: { pad: false, key: false },
  padVector: { t: 0, s: 0 },
  lights: { front: false, rear: false, beacon: false },
  input: { t: 0, s: 0, source: 'none' },
  simDuty: { left: 0, right: 0 },
  servos: [0.5, 0.5, 0.5, 0.5, 0.5, 0.5],
  servoSent: [0.5, 0.5, 0.5, 0.5, 0.5, 0.5],
  lastServoSendMs: 0,
  servoReleased: true,
  camUrl: store.get('cam.url', '') || '',
  snapshotUrl: store.get('cam.snapshot', '') || '',
  audioUrl: store.get('cam.audio', '') || '',
  camSrc: '',
  camHost: '',
  camView: camViewDefaults(),
  camViewFromConfig: false,
  audioPlaying: false,
  camLive: false,
  seq: 0,
  lastDriveMs: 0,
  lastLiveMs: 0,
};

const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
const applyDeadzone = (v, dz) => (Math.abs(v) < dz ? 0 : (v - Math.sign(v) * dz) / (1 - dz));
const pct = (v) => `${Math.round(v * 100)}%`;
const signed = (v) => `${v > 0 ? '+' : ''}${Math.round(v * 100)}%`;

// The camera is a device of its own. It tries the home network first and falls
// back to the rover's access point, so the panel addresses it by name — the
// same name resolves at home and in the yard. If the name does not resolve
// (no mDNS on this device), the address the camera keeps on the rover's access
// point is the fallback. Anything typed into the camera settings overrides all
// of this.
const CAM_HOST_NAME = 'arturion-x1-navcam.local';
const CAM_AP_ADDRESS = '192.168.4.2';

function camCandidateUrls() {
  const proto = location.protocol === 'https:' ? 'https:' : 'http:';
  return [
    { host: CAM_HOST_NAME, stream: `${proto}//${CAM_HOST_NAME}:81/stream`, still: `${proto}//${CAM_HOST_NAME}/capture`, audio: `${proto}//${CAM_HOST_NAME}:82/audio.wav` },
    { host: CAM_AP_ADDRESS, stream: `${proto}//${CAM_AP_ADDRESS}:81/stream`, still: `${proto}//${CAM_AP_ADDRESS}/capture`, audio: `${proto}//${CAM_AP_ADDRESS}:82/audio.wav` }
  ];
}

function autoCamUrl(kind) {
  if (state.camHost) {
    const pick = camCandidateUrls().find((c) => c.host === state.camHost) || camCandidateUrls()[0];
    return pick[kind];
  }
  return camCandidateUrls()[0][kind];
}

const camStreamUrl = () => state.camUrl || autoCamUrl('stream');
const camStillUrl = () => state.snapshotUrl || autoCamUrl('still');
const camAudioUrl = () => state.audioUrl || autoCamUrl('audio');

// Short pan/tilt readout: it sits in the corner of the video and inside every
// saved snapshot, so it has to stay one line.
function cameraPoseText() {
  return `${t('cam.posePan', { value: pct(state.servos[SERVO_PAN]) })}`
    + ` · ${t('cam.poseTilt', { value: pct(state.servos[SERVO_TILT]) })}`;
}

/* ------------------------------------------------------------------ logging */

function log(message, kind = '') {
  // Repeated messages (a flapping link, a flood of identical errors) collapse
  // into the previous row with a counter instead of filling the list.
  const first = els.log.firstElementChild;
  if (first && first.dataset.text === message) {
    const repeats = Number(first.dataset.repeats || 1) + 1;
    first.dataset.repeats = String(repeats);
    first.querySelector('time').textContent = new Date().toLocaleTimeString([], { hour12: false });
    let badge = first.querySelector('.log-count');
    if (!badge) {
      badge = document.createElement('span');
      badge.className = 'log-count';
      first.append(badge);
    }
    badge.textContent = `×${repeats}`;
    return;
  }

  const li = document.createElement('li');
  li.dataset.text = message;
  const time = document.createElement('time');
  time.textContent = new Date().toLocaleTimeString([], { hour12: false });
  const text = document.createElement('span');
  text.textContent = message;
  if (kind) li.className = kind;
  li.append(time, text);
  els.log.prepend(li);
  while (els.log.children.length > 40) els.log.lastElementChild.remove();
}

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

/* ------------------------------------------------------------- rover config
 * The panel keeps its settings on the rover (LittleFS, /api/config) so a new
 * device on the same network starts fully configured: gamepad mapping, camera
 * address and language come from the rover instead of a manual setup.
 */

const CONFIG_PATH = '/api/config';

function configUrl() {
  return state.host ? `http://${state.host}${CONFIG_PATH}` : '';
}

async function fetchConfig() {
  const url = configUrl();
  if (!url) return null;
  try {
    const res = await fetch(url, { cache: 'no-store' });
    if (!res.ok) return null;
    const text = (await res.text()).trim();
    return text ? JSON.parse(text) : null;
  } catch {
    return null;
  }
}

function applyServerConfig(cfg) {
  if (!cfg || typeof cfg !== 'object') return false;
  let changed = false;

  if (cfg.pad && cfg.pad.mapping) {
    state.mapping = loadMappingFrom(cfg.pad.mapping);
    store.set('pad.mapping', state.mapping);
    changed = true;
  }
  if (cfg.pad && typeof cfg.pad.id === 'string') {
    state.padId = cfg.pad.id;
    store.set('pad.id', state.padId);
    changed = true;
  }
  if (cfg.cam && typeof cfg.cam.url === 'string') {
    state.camUrl = cfg.cam.url;
    store.set('cam.url', cfg.cam.url);
    els.camAddr.value = cfg.cam.url;
    changed = true;
  }
  if (cfg.cam && cfg.cam.view && typeof cfg.cam.view === 'object') {
    const view = { ...camViewDefaults(), ...cfg.cam.view };
    state.camView = view;
    // The rover remembers what the operator chose; push it to the camera once
    // the camera answers, otherwise a fresh browser would show one setting and
    // the camera would run another.
    state.camViewFromConfig = true;
    changed = true;
  }
  if (cfg.cam && typeof cfg.cam.snapshot === 'string') {
    state.snapshotUrl = cfg.cam.snapshot;
    store.set('cam.snapshot', cfg.cam.snapshot);
    els.camSnapshot.value = cfg.cam.snapshot;
    changed = true;
  }
  if (cfg.cam && typeof cfg.cam.audio === 'string') {
    state.audioUrl = cfg.cam.audio;
    store.set('cam.audio', cfg.cam.audio);
    els.camAudioUrl.value = cfg.cam.audio;
    changed = true;
  }
  if (cfg.ui && (cfg.ui.lang === 'pl' || cfg.ui.lang === 'en') && cfg.ui.lang !== currentLang) {
    setLang(cfg.ui.lang, { persist: false, push: false });
    changed = true;
  }
  return changed;
}

let configTimer = null;

function pushConfig(delay = 900) {
  if (!state.host) return;
  clearTimeout(configTimer);
  configTimer = setTimeout(async () => {
    const payload = {
      cam: {
        url: state.camUrl,
        snapshot: state.snapshotUrl,
        audio: state.audioUrl,
        view: state.camView,
      },
      pad: { id: state.padId, mapping: state.mapping },
      ui: { lang: currentLang },
    };
    try {
      const res = await fetch(configUrl(), {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(payload),
      });
      els.configState.textContent = res.ok ? t('config.stored') : t('config.local');
    } catch {
      els.configState.textContent = t('config.local');
    }
  }, delay);
}

async function syncConfig() {
  const cfg = await fetchConfig();
  if (!cfg || Object.keys(cfg).length === 0) {
    // Nothing stored yet: seed the rover with what this browser already has.
    pushConfig(200);
    els.configState.textContent = t('config.local');
    return;
  }

  if (applyServerConfig(cfg)) {
    refreshPadUi();
    if (!state.camLive) linkCamera(camStreamUrl(), false);
  }
  // A default mapping upgraded by loadMappingFrom has to reach the rover too,
  // otherwise the next sync would hand the old bindings back.
  if (mappingMigrated) {
    store.set('pad.mapping', state.mapping);
    if (state.host) {
      mappingMigrated = false;
      pushConfig(200);
    }
  }
  els.configState.textContent = t('config.stored');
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
    send({ type: 'claim' });
    log(t('log.linkOk'));
    renderAll();
    syncImgStats();
    syncConfig();
  };

  socket.onmessage = (event) => handleMessage(event.data);
  socket.onerror = () => clearTimeout(openTimer);

  socket.onclose = () => {
    clearTimeout(openTimer);
    if (state.ws !== socket) return;
    state.ws = null;
    state.claimed = false;
    state.armed = false;
    state.deadman.pad = false;
    state.deadman.key = false;
    // A socket we closed ourselves because the tab went away is not a fault.
    const suspended = state.suspended;
    state.suspended = false;
    if (state.status !== 'offline' && !suspended) log(t('log.linkLost'), 'bad');
    if (state.status !== 'offline' && suspended) log(t('log.suspended'), 'warn');
    state.status = 'offline';
    releaseServos();
    renderAll();
    syncImgStats();
    if (!suspended) scheduleReconnect();
  };
}

function send(payload) {
  if (!state.ws || state.ws.readyState !== WebSocket.OPEN) return false;
  const type = payload && payload.type ? String(payload.type) : '?';
  if (!wireAllow(type)) return false;
  const raw = JSON.stringify(payload);
  state.ws.send(raw);
  wireTap('tx', raw, type);
  return true;
}

/* ---------------------------------------------------------------- wire tap
 * Every frame in both directions is recorded here; the debug panel renders the
 * same buffer, so the panel and the log can never disagree about what was sent.
 */

const WIRE_LIMIT = 1000;   // frames kept in memory
const WIRE_ROWS = 300;     // rows kept in the DOM
const WIRE_MAX_HZ = 90;    // safety net against a runaway sender

const wire = {
  frames: [],
  dropped: 0,
  paused: false,
  pending: 0,
  filter: '',
  showTx: true,
  showRx: true,
  onlyChanges: false,
  txTimes: [],
  rxTimes: [],
  lastRow: null,
  lastSignature: '',
};

// Types that must never be dropped by the outgoing rate limit.
const WIRE_CRITICAL = new Set(['stop', 'arm', 'claim', 'release', 'clear']);

const WIRE_TYPES = {
  hello: 'rover greeting, firmware version',
  claim: 'ask for control ownership',
  claimed: 'ownership granted',
  release: 'give control back',
  arm: 'arm or disarm the drive',
  drive: 'throttle and steering setpoint',
  stop: 'latched stop',
  clear: 'clear the latched fault',
  servo: 'one servo target (future: pid block)',
  pid: 'reserved: per-servo PID gains',
  light: 'lamp states',
  ping: 'keepalive',
  pong: 'keepalive answer',
  ack: 'command accepted',
  error: 'command rejected',
  fault: 'latched fault state',
  telemetry: 'status at 10 Hz',
};

function wireAllow(type) {
  const now = performance.now();
  while (wire.txTimes.length && now - wire.txTimes[0] > 1000) wire.txTimes.shift();
  if (wire.txTimes.length < WIRE_MAX_HZ || WIRE_CRITICAL.has(type)) {
    wire.txTimes.push(now);
    return true;
  }
  wire.dropped += 1;
  wireTap('drop', `{"type":"${type}"}`, type);
  return false;
}

function wireTap(dir, raw, knownType) {
  let type = knownType;
  if (!type) {
    try {
      type = String(JSON.parse(raw).type || '?');
    } catch {
      type = 'invalid';
    }
  }
  const frame = {
    dir,
    type,
    at: new Date(),
    raw,
    bytes: raw.length,
    repeats: 1,
  };
  wire.frames.push(frame);
  if (wire.frames.length > WIRE_LIMIT) wire.frames.shift();

  const bucket = dir === 'rx' ? wire.rxTimes : null;
  if (bucket) {
    const now = performance.now();
    bucket.push(now);
    while (bucket.length && now - bucket[0] > 1000) bucket.shift();
  }
  wireAppend(frame);
}

function wireSignature(frame) {
  return `${frame.dir}|${frame.type}|${frame.raw}`;
}

function wireAppend(frame) {
  if (!els.debugLog) return;
  const signature = wireSignature(frame);
  const collapsed = wire.onlyChanges && signature === wire.lastSignature && wire.lastRow;
  wire.lastSignature = signature;
  if (collapsed) {
    frame.repeats = Number(wire.lastRow.dataset.repeats || 1) + 1;
    wire.lastRow.dataset.repeats = String(frame.repeats);
    wire.lastRow.querySelector('.dbg-size').textContent = `×${frame.repeats}`;
    return;
  }

  if (wire.paused) {
    wire.pending += 1;
    wireRenderStats();
    return;
  }

  const row = wireRow(frame);
  const atBottom = els.debugLog.scrollTop + els.debugLog.clientHeight >= els.debugLog.scrollHeight - 24;
  els.debugLog.append(row);
  while (els.debugLog.children.length > WIRE_ROWS) els.debugLog.firstElementChild.remove();
  wire.lastRow = row;
  if (atBottom) els.debugLog.scrollTop = els.debugLog.scrollHeight;
  wireRenderStats();
}

function wireRow(frame) {
  const row = document.createElement('li');
  row.className = 'dbg-row';
  row.dataset.dir = frame.dir;
  row.dataset.type = frame.type;
  row.dataset.repeats = String(frame.repeats);

  const time = document.createElement('time');
  time.textContent = frame.at.toLocaleTimeString([], { hour12: false })
    + `.${String(frame.at.getMilliseconds()).padStart(3, '0')}`;

  const arrow = document.createElement('span');
  arrow.className = 'dbg-dir';
  arrow.textContent = frame.dir === 'tx' ? '↑' : frame.dir === 'rx' ? '↓' : '✕';

  const type = document.createElement('span');
  type.className = 'dbg-type';
  type.textContent = frame.type;
  type.title = WIRE_TYPES[frame.type] || t('debug.unknownType');

  const size = document.createElement('span');
  size.className = 'dbg-size';
  size.textContent = `${frame.bytes} B`;

  const body = document.createElement('pre');
  body.className = 'dbg-body';
  body.textContent = frame.raw;

  row.append(time, arrow, type, size, body);
  row.hidden = !wireMatches(frame);
  row.addEventListener('click', () => {
    row.classList.toggle('open');
    if (row.classList.contains('open')) {
      try {
        body.textContent = JSON.stringify(JSON.parse(frame.raw), null, 2);
      } catch {
        body.textContent = frame.raw;
      }
    } else {
      body.textContent = row.dataset.raw || frame.raw;
    }
  });
  row.dataset.raw = frame.raw;
  return row;
}

function wireMatches(frame) {
  if (frame.dir === 'tx' && !wire.showTx) return false;
  if (frame.dir === 'rx' && !wire.showRx) return false;
  if (!wire.filter) return true;
  const needle = wire.filter.toLowerCase();
  return frame.type.toLowerCase().includes(needle) || frame.raw.toLowerCase().includes(needle);
}

function wireRenderStats() {
  if (!els.debugStats) return;
  const parts = [
    `${t('debug.tx')} ${wire.txTimes.length}/s`,
    `${t('debug.rx')} ${wire.rxTimes.length}/s`,
    `${wire.frames.length} ${t('debug.frames')}`,
  ];
  if (wire.dropped) parts.push(`${wire.dropped} ${t('debug.dropped')}`);
  if (wire.paused && wire.pending) parts.push(`+${wire.pending} ${t('debug.pending')}`);
  els.debugStats.textContent = parts.join(' · ');
}

function wireRefilter() {
  if (!els.debugLog) return;
  for (const row of els.debugLog.children) {
    row.hidden = !wireMatches({
      dir: row.dataset.dir,
      type: row.dataset.type,
      raw: row.dataset.raw || '',
    });
  }
}

function wireClear() {
  wire.frames.length = 0;
  wire.dropped = 0;
  wire.pending = 0;
  wire.lastRow = null;
  wire.lastSignature = '';
  if (els.debugLog) els.debugLog.textContent = '';
  wireRenderStats();
}

// One line per frame, exactly what the frame log shows and filters. Both copy
// and export use this, so the two never drift apart.
function wireText() {
  return wire.frames
    .filter((frame) => wireMatches(frame))
    .map((frame) => `${frame.at.toISOString()} ${frame.dir === 'tx' ? '→' : frame.dir === 'rx' ? '←' : '×'} ${frame.raw}`)
    .join('\n');
}

function wireFileText() {
  const head = `ARTURION-X1 frame log · ${isoStamp()} · ${state.host || 'no host'}`
    + ` · ${wire.frames.length} frames (${wire.dropped} dropped)`;
  return `${head}\n\n${wireText()}\n`;
}

// The rover serves this panel over plain HTTP, where navigator.clipboard does
// not exist at all (it needs a secure context), so fall back to the selection
// trick: a temporary textarea, select, execCommand('copy'), clean up.
async function copyText(text) {
  if (!text) return false;
  if (window.isSecureContext && navigator.clipboard && navigator.clipboard.writeText) {
    try {
      await navigator.clipboard.writeText(text);
      return true;
    } catch {
      /* permissions or a headless browser: try the old way */
    }
  }
  const area = document.createElement('textarea');
  area.value = text;
  area.setAttribute('readonly', '');
  area.style.cssText = 'position:fixed;top:0;left:-9999px;opacity:0';
  const selection = document.getSelection();
  let previous = null;
  if (selection && selection.rangeCount) previous = selection.getRangeAt(0);
  document.body.append(area);
  area.focus();
  area.select();
  area.setSelectionRange(0, text.length);
  let ok = false;
  try {
    ok = document.execCommand('copy');
  } catch {
    ok = false;
  }
  area.remove();
  if (previous && selection) {
    selection.removeAllRanges();
    selection.addRange(previous);
  }
  return ok;
}

async function wireCopy() {
  const count = wire.frames.filter((frame) => wireMatches(frame)).length;
  const ok = await copyText(wireText());
  if (ok) log(t('debug.copied', { count }));
  else log(t('debug.copyFailed'), 'warn');
}

function wireExport() {
  const count = wire.frames.filter((frame) => wireMatches(frame)).length;
  const name = `arturion-frames-${isoStamp().replace('T', '-').replace(/:/g, '')}.txt`;
  saveBlob(new Blob([wireFileText()], { type: 'text/plain;charset=utf-8' }), name);
  log(t('debug.exported', { count, file: name }));
}

function renderDebugLabels() {
  if (!els.debugPause) return;
  els.debugPause.textContent = t(wire.paused ? 'debug.resume' : 'debug.pause');
  els.debugPause.classList.toggle('on', wire.paused);
}

function renderDebugLog() {
  if (!els.debugLog) return;
  els.debugLog.textContent = '';
  wire.lastRow = null;
  wire.lastSignature = '';
  wire.pending = 0;
  for (const frame of wire.frames) wireAppend(frame);
  els.debugLog.scrollTop = els.debugLog.scrollHeight;
  wireRenderStats();
}

function setupDebug() {
  if (!els.debugBtn || !els.debugDialog) return;
  renderDebugLabels();
  wireRenderStats();

  // Console handle for hands-on debugging: arturion.send({type:'ping'}) etc.
  window.arturion = { state, wire, send, connect, setServo, adjustServo, isoStamp };


  els.debugBtn.addEventListener('click', () => {
    if (els.debugDialog.open) {
      els.debugDialog.close();
      return;
    }
    els.debugDialog.show();
    placeSavedDebugPos();
    renderDebugLog();
  });
  els.debugClose.addEventListener('click', () => els.debugDialog.close());
  els.debugPause.addEventListener('click', () => {
    wire.paused = !wire.paused;
    renderDebugLabels();
    if (!wire.paused) renderDebugLog();
    else wireRenderStats();
  });
  els.debugClear.addEventListener('click', wireClear);
  els.debugCopy.addEventListener('click', wireCopy);
  els.debugExport.addEventListener('click', wireExport);
  els.debugFilter.addEventListener('input', () => {
    wire.filter = els.debugFilter.value.trim();
    wireRefilter();
  });
  els.debugTx.addEventListener('change', () => {
    wire.showTx = els.debugTx.checked;
    wireRefilter();
  });
  els.debugRx.addEventListener('change', () => {
    wire.showRx = els.debugRx.checked;
    wireRefilter();
  });
  els.debugChanges.addEventListener('change', () => {
    wire.onlyChanges = els.debugChanges.checked;
    wire.lastSignature = '';
  });
}

/* -------------------------------------------------------- debug window drag */

// The frame log is dragged by its title bar. The position is remembered per
// browser and clamped so the title bar always stays reachable.
function clampDebugPos(x, y) {
  const rect = els.debugDialog.getBoundingClientRect();
  const maxX = Math.max(0, window.innerWidth - rect.width);
  const maxY = Math.max(0, window.innerHeight - 44);
  return { x: Math.min(Math.max(0, x), maxX), y: Math.min(Math.max(0, y), maxY) };
}

function moveDebugDialog(x, y) {
  const pos = clampDebugPos(x, y);
  els.debugDialog.style.left = `${pos.x}px`;
  els.debugDialog.style.top = `${pos.y}px`;
  els.debugDialog.style.right = 'auto';
}

function placeSavedDebugPos() {
  const saved = store.get('debug.pos', null);
  if (saved && Number.isFinite(saved.x) && Number.isFinite(saved.y)) moveDebugDialog(saved.x, saved.y);
}

function setupDebugDrag() {
  const bar = els.debugDialog.querySelector('.debug-head');
  if (!bar) return;
  let drag = null;

  bar.addEventListener('pointerdown', (event) => {
    if (event.button !== 0 || event.target.closest('button, input, a')) return;
    const rect = els.debugDialog.getBoundingClientRect();
    drag = { dx: event.clientX - rect.left, dy: event.clientY - rect.top };
    bar.setPointerCapture(event.pointerId);
    els.debugDialog.classList.add('dragging');
    event.preventDefault();
  });

  bar.addEventListener('pointermove', (event) => {
    if (!drag) return;
    moveDebugDialog(event.clientX - drag.dx, event.clientY - drag.dy);
  });

  const stop = (event) => {
    if (!drag) return;
    drag = null;
    els.debugDialog.classList.remove('dragging');
    if (bar.hasPointerCapture(event.pointerId)) bar.releasePointerCapture(event.pointerId);
    const rect = els.debugDialog.getBoundingClientRect();
    store.set('debug.pos', { x: Math.round(rect.left), y: Math.round(rect.top) });
  };
  bar.addEventListener('pointerup', stop);
  bar.addEventListener('pointercancel', stop);

  window.addEventListener('resize', () => {
    if (!els.debugDialog.open || !els.debugDialog.style.left) return;
    const rect = els.debugDialog.getBoundingClientRect();
    moveDebugDialog(rect.left, rect.top);
  });
}

function faultReason(raw) {
  const key = `fault.${String(raw || '').toLowerCase()}`;
  const text = t(key);
  return text === key ? raw : text;
}

function handleMessage(raw) {
  wireTap('rx', raw);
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
      state.claimRetryMs = 0;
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
      if (msg.message === 'another client owns control') {
        state.claimed = false;
        state.claimRetryMs = Date.now() + 4000;
      }
      break;
    default:
      break;
  }
}

/* ---------------------------------------------------------------- telemetry */

// Accepts {used,total}, {free,total} or a bare free-byte count (older firmware).
function usageText(value) {
  if (!value) return '—';
  if (Number.isFinite(value)) return `${Math.round(value / 1024)} kB`;
  const total = Number(value.total);
  let used = Number(value.used);
  if (!Number.isFinite(used) && Number.isFinite(value.free)) used = total - Number(value.free);
  if (!Number.isFinite(total) || !Number.isFinite(used) || total <= 0) return '—';
  const pct = Math.round((used / total) * 100);
  return `${Math.round(used / 1024)}/${Math.round(total / 1024)} kB (${pct}%)`;
}

function applyTelemetry(tm) {
  const first = state.telemetry === null;
  state.telemetry = tm;
  state.armed = !!tm.armed;
  state.fault = tm.fault || '';
  state.lights = tm.lights || state.lights;

  if (first && Array.isArray(tm.servos) && tm.servos.length === SERVO_COUNT) {
    // Adopt the rover's positions once so a reload does not reset the arm.
    state.servos = tm.servos.map((v) => clamp(Number(v) || 0, 0, 1));
    state.servoSent = state.servos.slice();
    syncSliders();
  }

  setBar(els.barLeft, els.valLeft, tm.left || 0);
  setBar(els.barRight, els.valRight, tm.right || 0);
  setBar(els.barThrottle, els.valThrottle, tm.throttle || 0);
  setBar(els.barSteer, els.valSteer, tm.steer || 0, true);

  els.tIp.textContent = tm.ip || '—';
  els.tSsid.textContent = tm.ssid || '—';
  const level = signalLevel(Number(tm.rssi));
  els.tRssi.textContent = level ? `${t(level.key)} · ${tm.rssi} dBm` : '—';
  els.tHeap.textContent = usageText(tm.heap);
  els.tFs.textContent = usageText(tm.fs);
  els.tCpu.textContent = Number.isFinite(tm.cpu) ? `${Math.round(tm.cpu)}%` : '—';
  els.tUptime.textContent = Number.isFinite(tm.uptime) ? formatUptime(tm.uptime) : '—';
  els.tTemp.textContent = Number.isFinite(tm.temp) ? `${tm.temp.toFixed(1)} °C` : t('value.noSensor');
  els.tClients.textContent = Number.isFinite(tm.clients) ? String(tm.clients) : '—';
  // Voltage only shows up once the rover has a divider on an ADC pin; until
  // then the firmware sends null and the row stays out of the card.
  const volt = Number(tm.volt);
  const hasVolt = tm.volt !== null && tm.volt !== undefined && Number.isFinite(volt);
  els.rowVolt.hidden = !hasVolt;
  els.tVolt.textContent = hasVolt ? `${volt.toFixed(2)} V` : '—';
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

// Five plain-language steps instead of a decibel number: a child understands
// "słaby" and the colour long before they understand -85 dBm.
const SIGNAL_LEVELS = [
  { lo: -55, hi: -30, key: 'signal.veryGood', kind: 'ok', colour: '#3ecf8e', tint: 'rgba(62, 207, 142, 0.09)' },
  { lo: -65, hi: -55, key: 'signal.good', kind: 'ok', colour: '#9ecb4a', tint: 'rgba(158, 203, 74, 0.08)' },
  { lo: -75, hi: -65, key: 'signal.mid', kind: 'warn', colour: '#f2c14e', tint: 'rgba(242, 193, 78, 0.08)' },
  { lo: -85, hi: -75, key: 'signal.bad', kind: 'warn', colour: '#ef8a3c', tint: 'rgba(239, 138, 60, 0.08)' },
  { lo: -95, hi: -85, key: 'signal.veryBad', kind: 'bad', colour: '#ef5350', tint: 'rgba(239, 83, 80, 0.09)' },
];

function signalLevel(rssi) {
  if (!Number.isFinite(rssi) || rssi === 0) return null;
  return SIGNAL_LEVELS.find((level) => rssi >= level.lo) || SIGNAL_LEVELS[SIGNAL_LEVELS.length - 1];
}

function signalKind(rssi) {
  const level = signalLevel(rssi);
  return level ? level.kind : 'off';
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

  const rssi = online ? tm.rssi : 0;
  const level = signalLevel(rssi);
  setPill(els.signal, 'pill.signal', level ? t(level.key) : '—',
    level ? level.kind : 'off', level ? `${rssi} dBm` : '');

  setPill(els.padPill, 'pill.pad', state.padName || t('pad.none'), state.pad ? 'ok' : 'off',
    state.pad ? state.pad.id : t('pad.waiting'));
}

function renderFault() {
  els.faultBanner.hidden = !state.fault;
  els.faultText.textContent = state.fault ? faultReason(state.fault) : '—';
}

function renderLights() {
  for (const chip of els.lightChips) chip.classList.toggle('on', !!state.lights[chip.dataset.light]);
}

function renderStatus() {
  let key;
  let kind = '';
  let vars;

  // Anything that is not the live rover is a simulation: the drive, the arm and
  // the readouts all come from the panel itself, so say it out loud.
  const sim = state.status !== 'online';
  document.body.dataset.sim = sim ? 'true' : 'false';
  els.simBadge.hidden = !sim;

  const faulted = !!state.fault;
  els.estopBtn.dataset.state = faulted ? 'clear' : 'stop';
  const estopLabel = faulted ? t('drive.clear') : t('estop.label');
  if (els.estopBtn.textContent !== estopLabel) els.estopBtn.textContent = estopLabel;
  els.estopBtn.title = t(faulted ? 'estop.hintClear' : 'estop.hint');

  if (faulted) {
    key = 'status.fault';
    kind = 'bad';
    vars = { reason: faultReason(state.fault) };
  } else if (state.status === 'connecting') {
    key = 'status.linking';
    kind = 'warn';
  } else if (state.status !== 'online') {
    key = state.host ? 'status.offline' : 'status.sim';
    kind = 'warn';
  } else if (state.armed && (Math.abs(state.input.t) > 0.02 || Math.abs(state.input.s) > 0.02)) {
    key = 'status.moving';
    kind = 'active';
  } else if (state.armed) {
    key = 'status.armed';
    kind = 'active';
  } else {
    key = 'status.safe';
    kind = '';
  }

  els.statusline.dataset.kind = kind;
  const text = t(key, vars);
  if (els.statusText.textContent !== text) els.statusText.textContent = text;

  // LB unlocks drive and camera (left stick drives, right stick aims), RB
  // unlocks the arm. One flag drives the strip, the three card dots and the
  // highlights on the rover drawings, so they can never disagree.
  const driveLive = activeDeadman();
  const armLive = isArmModeHeld();
  const enginesLive = driveLive || armLive;
  const enginesText = t(enginesLive ? 'status.enginesOn' : 'status.enginesOff');
  if (els.statusEngines.textContent !== enginesText) els.statusEngines.textContent = enginesText;
  els.statusEngines.dataset.live = enginesLive ? 'true' : 'false';
  els.cardDrive.dataset.live = driveLive ? 'true' : 'false';
  els.cardCam.dataset.live = driveLive ? 'true' : 'false';
  els.cardManip.dataset.live = armLive ? 'true' : 'false';
  els.cardRover.dataset.live = armLive ? 'arm' : (driveLive ? 'drive' : 'none');
}

function setWheelFill(fillEl, duty) {
  const magnitude = Math.abs(clamp(duty, -1, 1));
  const height = Math.max(0.5, magnitude * 17);
  if (duty >= 0) {
    fillEl.setAttribute('y', String(225 - height));
    fillEl.setAttribute('height', String(height));
    fillEl.setAttribute('fill', '#e07a3f');
  } else {
    fillEl.setAttribute('y', '225');
    fillEl.setAttribute('height', String(height));
    fillEl.setAttribute('fill', '#78b0d6');
  }
  fillEl.style.opacity = magnitude > 0.01 ? '0.95' : '0.25';
}

function renderSensors(tm) {
  const distance = tm && typeof tm.distance === 'number' && tm.distance >= 0 ? tm.distance : null;
  if (els.sonarLabel) {
    els.sonarLabel.textContent = distance == null ? '' : `${Math.round(distance)} cm`;
    els.sonarLabel.setAttribute('opacity', distance == null ? '0' : '1');
  }
  if (els.sonarCone) {
    if (distance == null) {
      els.sonarCone.setAttribute('opacity', '0');
      els.sonarCone.classList.remove('near');
    } else {
      const reach = clamp(distance / 150, 0.08, 1);
      els.sonarCone.setAttribute('opacity', String((0.3 + 0.55 * reach).toFixed(2)));
      els.sonarCone.setAttribute('d', sonarCone(reach));
      els.sonarCone.classList.toggle('near', distance < 30);
    }
  }

  // Four bumper switches in the order front-left, front-right, rear-left,
  // rear-right; the firmware sends an array of booleans.
  const bump = tm && Array.isArray(tm.bump) ? tm.bump : [];
  els.bumpers.forEach((node, index) => {
    if (!node) return;
    node.dataset.state = bump[index] ? 'hit' : 'idle';
  });
}

function sonarCone(reach) {
  // The HC-SR04 listens in a cone roughly 15 degrees off its axis, so the far
  // edge is barely wider than the two transducers: a narrow beam, not a fan.
  const length = 10 + 18 * reach;
  const back = 80 - length;
  const spread = 0.27 * length;
  return `M149 80 L171 80 L${(160 + spread).toFixed(1)} ${back.toFixed(1)} `
    + `L${(160 - spread).toFixed(1)} ${back.toFixed(1)} Z`;
}

// The side view is the one that explains the arm: the top view shows where it
// points, this one shows how the joints bend, which is what the sliders do.
// The turret sits forward (the arm is in front on this rover) and the camera
// hangs on a mast at the back, so pan stays a top-view thing and only tilt is
// drawn here.
const ARM_SIDE = { x: 128, y: 56, upper: 40, fore: 30 };

function renderArmSide() {
  const shoulder = state.servos[SERVO_SHOULDER];
  const elbow = state.servos[SERVO_ELBOW];
  const grip = state.servos[SERVO_GRIPPER];

  // Angles are measured from "straight up" and grow clockwise, matching the
  // step() helper used by the top view: 90 deg points to the right. The
  // shoulder stops before the arm can swing through the deck, and the forearm
  // is drawn resting on the deck instead of passing through it - the drawing
  // shows a real mechanical limit, not an idealised robot.
  const DECK_Y = 76;
  const a1 = 20 + shoulder * 90;
  const a2 = a1 + (elbow - 0.5) * 140;
  const rad = (deg) => (deg * Math.PI) / 180;
  const step = (point, angle, length) => ({
    x: point.x + Math.sin(rad(angle)) * length,
    y: point.y - Math.cos(rad(angle)) * length,
  });

  const p1 = step(ARM_SIDE, a1, ARM_SIDE.upper);
  const fore = step(p1, a2, ARM_SIDE.fore);
  const p2 = fore.y > DECK_Y
    ? { x: p1.x + (fore.x - p1.x) * ((DECK_Y - p1.y) / (fore.y - p1.y)), y: DECK_Y }
    : fore;
  const foreDeg = (Math.atan2(p2.x - p1.x, -(p2.y - p1.y)) * 180) / Math.PI;

  els.armSideLine.setAttribute('points', `${ARM_SIDE.x},${ARM_SIDE.y} `
    + `${p1.x.toFixed(1)},${p1.y.toFixed(1)} ${p2.x.toFixed(1)},${p2.y.toFixed(1)}`);
  els.armElbowDot.setAttribute('cx', p1.x.toFixed(1));
  els.armElbowDot.setAttribute('cy', p1.y.toFixed(1));
  els.armSideGripper.setAttribute('transform',
    `translate(${p2.x.toFixed(1)} ${p2.y.toFixed(1)}) rotate(${(foreDeg - 90).toFixed(1)})`);
  els.armSideJaw.setAttribute('y', String((2 + (1 - grip) * 5).toFixed(1)));
  // The camera hangs on a mast behind the arm; its tilt is the one thing only
  // the side view can show.
  if (els.camSide) {
    const tiltDeg = (state.servos[SERVO_TILT] - 0.5) * 100;
    els.camSide.setAttribute('transform', `rotate(${tiltDeg.toFixed(1)} 64 44)`);
  }
}

function renderRover() {
  const tm = state.telemetry;
  const armed = state.armed;
  const online = state.status === 'online';
  const left = armed ? (online && tm ? tm.left || 0 : state.simDuty.left) : 0;
  const right = armed ? (online && tm ? tm.right || 0 : state.simDuty.right) : 0;

  setWheelFill(els.wheelRlFill, left);
  setWheelFill(els.wheelRrFill, right);

  renderSensors(online ? tm : null);

  const pan = state.servos[SERVO_PAN];
  const tilt = state.servos[SERVO_TILT];
  const panDeg = (pan - 0.5) * 120;                 // -60..60 deg, front is up
  els.cameraMarker.setAttribute('transform', `rotate(${panDeg.toFixed(1)} 160 218)`);
  if (els.hudCam) els.hudCam.textContent = cameraPoseText();

  const base = state.servos[SERVO_BASE];
  const shoulder = state.servos[SERVO_SHOULDER];
  const elbow = state.servos[SERVO_ELBOW];
  const grip = state.servos[SERVO_GRIPPER];

  // Seen from above the arm is a plan projection: only the base servo swings
  // it sideways, while the shoulder and elbow merely shorten the outline (a
  // raised joint hides part of its own length). The angles match the side view
  // so both drawings tell the same story.
  const azimuth = (base - 0.5) * 180;
  const elevUpper = 70 - 110 * shoulder;                    // degrees above the floor
  const elevFore = elevUpper - (elbow - 0.5) * 140;
  const rad = (deg) => (deg * Math.PI) / 180;
  const flat = (deg) => Math.max(0, Math.cos(rad(deg)));
  const p0 = { x: 160, y: 152 };
  const step = (point, angle, length) => ({
    x: point.x + Math.sin(rad(angle)) * length,
    y: point.y - Math.cos(rad(angle)) * length,
  });
  const p1 = step(p0, azimuth, 27 * flat(elevUpper));
  const p2 = step(p1, azimuth, 21 * flat(elevFore));
  const p3 = step(p2, azimuth, 13 * flat(elevFore));

  els.armLine.setAttribute('points',
    `${p0.x.toFixed(1)},${p0.y.toFixed(1)} ${p1.x.toFixed(1)},${p1.y.toFixed(1)} `
    + `${p2.x.toFixed(1)},${p2.y.toFixed(1)} ${p3.x.toFixed(1)},${p3.y.toFixed(1)}`);
  els.gripper.setAttribute('transform', `translate(${p3.x.toFixed(1)} ${p3.y.toFixed(1)}) rotate(${azimuth.toFixed(1)})`);
  els.gripperJaw.setAttribute('y', String(-1 - (1 - grip) * 5));

  renderArmSide();
}

function renderAll() {
  renderPills();
  renderFault();
  renderLights();
  renderStatus();
  renderRover();
}

/* --------------------------------------------------------------- deadman */

function activeDeadman() {
  return state.deadman.pad || state.deadman.key;
}

function setDeadman(source, held) {
  if (state.deadman[source] === held) return;
  // A latched fault blocks the drive until it is cleared on purpose; the rover
  // refuses `arm` in that state and the panel refuses to pretend otherwise.
  if (held && state.fault) {
    log(t('log.faultBlocks'), 'warn');
    renderStatus();
    return;
  }
  state.deadman[source] = held;
  const active = activeDeadman();

  if (active) {
    if (state.status === 'online') send({ type: 'arm', armed: true });
    else log(t('log.simArmed'), 'warn');
    state.armed = true;
  } else {
    if (state.status === 'online') send({ type: 'arm', armed: false });
    state.armed = false;
    state.padVector = { t: 0, s: 0 };
    state.input = { t: 0, s: 0, source: 'none' };
    state.simDuty = { left: 0, right: 0 };
    renderDuty(0, 0, 0, 0);
  }
  renderAll();
}

/* --------------------------------------------------------------- input state */

const keys = new Set();

function keyboardVector() {
  const up = keys.has('ArrowUp') || keys.has('KeyW');
  const down = keys.has('ArrowDown') || keys.has('KeyS');
  const left = keys.has('ArrowLeft') || keys.has('KeyA');
  const right = keys.has('ArrowRight') || keys.has('KeyD');
  return { t: (up ? 1 : 0) - (down ? 1 : 0), s: (right ? 1 : 0) - (left ? 1 : 0) };
}

function computeInput(armModeHeld) {
  if (armModeHeld) return { t: 0, s: 0, source: 'none' };
  if (Math.hypot(state.padVector.t, state.padVector.s) > 0) {
    return { t: state.padVector.t, s: state.padVector.s, source: 'pad' };
  }
  const kb = keyboardVector();
  if (kb.t || kb.s) return { ...kb, source: 'keyboard' };
  return { t: 0, s: 0, source: 'none' };
}

/* -------------------------------------------------------------------- pads */

const btnPrev = [];
let padsDirty = true;
let lastPadTickMs = 0;
const monitorCache = { axes: -1, buttons: -1 };

function listPads() {
  const raw = navigator.getGamepads ? navigator.getGamepads() : [];
  const out = [];
  for (let i = 0; i < raw.length; i += 1) if (raw[i] && raw[i].connected) out.push(raw[i]);
  return out;
}

function shortPadName(id) {
  return (id || 'gamepad').replace(/\s*\(.*?\)\s*/g, ' ').trim().slice(0, 20);
}

function axisValue(pad, index) {
  const v = pad.axes[index];
  return typeof v === 'number' ? v : 0;
}

function buttonValue(pad, index) {
  const b = pad.buttons[index];
  if (!b) return 0;
  return b.pressed ? 1 : b.value || 0;
}

function triggers(pad) {
  // Standard mapping exposes analog triggers as buttons 6/7 (0..1) and, on some
  // pads, as axes 4/5 (-1 released .. 1 pressed). Take whichever reports more.
  let lt = buttonValue(pad, 6);
  let rt = buttonValue(pad, 7);
  if (pad.axes.length > 4) lt = Math.max(lt, (axisValue(pad, 4) + 1) / 2);
  if (pad.axes.length > 5) rt = Math.max(rt, (axisValue(pad, 5) + 1) / 2);
  return { lt: clamp(lt, 0, 1), rt: clamp(rt, 0, 1) };
}

function dpad(pad) {
  return {
    up: buttonValue(pad, 12) > 0.5,
    down: buttonValue(pad, 13) > 0.5,
    left: buttonValue(pad, 14) > 0.5,
    right: buttonValue(pad, 15) > 0.5,
  };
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
    if (!pad && activeDeadman()) setDeadman('pad', false);
    if (pad) log(t('log.padConnected', { name: state.padName }));
    padsDirty = true;
    renderPills();
  }
  state.pad = pad;

  const now = performance.now();
  const dt = lastPadTickMs ? Math.min(0.1, (now - lastPadTickMs) / 1000) : 0;
  lastPadTickMs = now;

  if (!pad) return;

  const map = state.mapping;
  const steerRaw = axisValue(pad, map.axes.steer) * (map.invert.steer ? -1 : 1);
  const throttleRaw = axisValue(pad, map.axes.throttle) * (map.invert.throttle ? -1 : 1);
  const steer = applyDeadzone(steerRaw, map.deadzone);
  const throttle = applyDeadzone(throttleRaw, map.deadzone);

  const presses = [];
  for (let i = 0; i < pad.buttons.length; i += 1) {
    const on = buttonValue(pad, i) > 0.5;
    if (on && !btnPrev[i]) presses.push(i);
    btnPrev[i] = on;
  }

  if (state.capture) {
    if (presses.length) bindButton(state.capture, presses[0]);
    return;
  }

  const bound = map.buttons;
  const held = (index_) => Number.isFinite(index_) && buttonValue(pad, index_) > 0.5;

  // RB selects the arm, LB the drive plus camera; that is the deadman contract:
  // without LB the rover is disarmed and the sticks do nothing.
  const armMode = held(bound.armMode);
  const driveMode = held(bound.deadman);
  setDeadman('pad', driveMode);

  // Buttons keep working in every mode, including with a latched fault.
  if (presses.includes(bound.stop)) toggleStop();
  if (presses.includes(bound.clear)) clearFault();
  if (presses.includes(bound.lights)) toggleLight('front');
  if (presses.includes(bound.beacon)) toggleLight('beacon');

  state.padVector = driveMode && !armMode ? { s: steer, t: throttle } : { t: 0, s: 0 };

  if (state.fault || dt <= 0) return;

  const rx = applyDeadzone(axisValue(pad, map.axes.pan) * (map.invert.pan ? -1 : 1), map.deadzone);
  const ry = applyDeadzone(axisValue(pad, map.axes.tilt) * (map.invert.tilt ? -1 : 1), map.deadzone);

  if (armMode) {
    // Both sticks drive the arm: left X base, left Y shoulder, right X elbow,
    // right Y gripper. LT/RT stay as fine gripper control, the D-pad as a
    // second base axis.
    const lx = applyDeadzone(axisValue(pad, map.axes.steer), map.deadzone);
    const ly = applyDeadzone(axisValue(pad, map.axes.throttle), map.deadzone);
    if (Math.abs(lx) > 0) adjustServo(SERVO_BASE, lx * JOINT_RATE * dt);
    if (Math.abs(ly) > 0) adjustServo(SERVO_SHOULDER, -ly * JOINT_RATE * dt);
    if (Math.abs(rx) > 0) adjustServo(SERVO_ELBOW, rx * JOINT_RATE * dt);
    if (Math.abs(ry) > 0) adjustServo(SERVO_GRIPPER, -ry * GRIPPER_RATE * dt);
    const d = dpad(pad);
    if (d.left) adjustServo(SERVO_BASE, -JOINT_RATE * dt);
    if (d.right) adjustServo(SERVO_BASE, JOINT_RATE * dt);
    const { lt, rt } = triggers(pad);
    const grip = rt - lt;
    if (Math.abs(grip) > 0.05) adjustServo(SERVO_GRIPPER, grip * GRIPPER_RATE * dt);
    return;
  }

  if (!driveMode) return;

  if (Math.abs(rx) > 0) adjustServo(SERVO_PAN, rx * CAMERA_RATE * dt);
  if (Math.abs(ry) > 0) adjustServo(SERVO_TILT, -ry * CAMERA_RATE * dt);
}

/* ------------------------------------------------------------------ servos */

function adjustServo(id, delta) {
  if (!Number.isFinite(delta) || delta === 0) return;
  setServo(id, clamp(state.servos[id] + delta, 0, 1));
}

function setServo(id, value, { fromSlider = false } = {}) {
  // Servos are part of "everything" that an emergency stop blocks.
  if (state.fault) {
    log(t('log.faultBlocks'), 'warn');
    syncSlider(id, true);          // snap the control back to the real position
    return;
  }
  const v = clamp(value, 0, 1);
  if (Math.abs(v - state.servos[id]) < 0.0005) return;
  if (state.servoReleased) {
    state.servoReleased = false;
    log(t('log.servoActive'));
  }
  state.servos[id] = v;
  if (!fromSlider) syncSlider(id);
  renderRover();
  flushServos();
}

function flushServos(force = false) {
  if (state.status !== 'online' || state.fault) {
    // While a fault stands the rover refuses servo frames; do not queue them.
    state.servoSent = state.servos.slice();
    return;
  }
  const now = performance.now();
  if (!force && now - state.lastServoSendMs < SERVO_SEND_MS) return;
  for (let id = 0; id < SERVO_COUNT; id += 1) {
    if (Math.abs(state.servos[id] - state.servoSent[id]) < SERVO_EPSILON) continue;
    send({ type: 'servo', id, value: Number(state.servos[id].toFixed(3)) });
    state.servoSent[id] = state.servos[id];
  }
  state.lastServoSendMs = now;
}

function syncSlider(id, force = false) {
  const slider = els.servos[id];
  const out = els.servoVals[id];
  if (!slider || !out) return;
  // A focused slider is being dragged, so leave it alone unless the caller
  // insists (a latched fault wins over the pointer).
  if (force || document.activeElement !== slider) slider.value = String(Math.round(state.servos[id] * 100));
  out.textContent = String(Math.round(state.servos[id] * 100));
}

function syncSliders() {
  for (let id = 0; id < SERVO_COUNT; id += 1) syncSlider(id);
}

/* --------------------------------------------------------- settings: pad UI */

function refreshPadUi() {
  const map = state.mapping;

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

  const axisCount = state.pad ? state.pad.axes.length : 4;
  const axisSelects = [
    [els.padSteerAxis, map.axes.steer],
    [els.padThrottleAxis, map.axes.throttle],
    [els.padPanAxis, map.axes.pan],
    [els.padTiltAxis, map.axes.tilt],
  ];
  for (const [select, current] of axisSelects) {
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

  els.padInvertSteer.checked = !!map.invert.steer;
  els.padInvertThrottle.checked = !!map.invert.throttle;
  els.padInvertPan.checked = !!map.invert.pan;
  els.padInvertTilt.checked = !!map.invert.tilt;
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

  els.padNote.textContent = state.pad ? t('pad.note') : t('pad.waiting');
}

function buildMonitor(pad) {
  if (!pad) {
    if (monitorCache.axes !== 0) {
      els.padAxes.innerHTML = `<li class="monitor-empty">${t('pad.waiting')}</li>`;
      els.padButtons.innerHTML = `<li class="monitor-empty">${t('pad.waiting')}</li>`;
      monitorCache.axes = 0;
      monitorCache.buttons = 0;
    }
    return;
  }

  if (monitorCache.axes !== pad.axes.length) {
    els.padAxes.textContent = '';
    for (let i = 0; i < pad.axes.length; i += 1) {
      const li = document.createElement('li');
      li.innerHTML = `<span class="mono-label">${t('pad.axis', { n: i })}</span>`
        + '<span class="mono-bar"><span></span></span><em>0</em>';
      els.padAxes.append(li);
    }
    monitorCache.axes = pad.axes.length;
  }

  if (monitorCache.buttons !== pad.buttons.length) {
    els.padButtons.textContent = '';
    for (let i = 0; i < pad.buttons.length; i += 1) {
      const li = document.createElement('li');
      li.innerHTML = `<span class="mono-label">${t('pad.button', { n: i })}</span><span class="mono-led"></span>`;
      els.padButtons.append(li);
    }
    monitorCache.buttons = pad.buttons.length;
  }
}

function updateMonitor(pad) {
  if (!els.settingsDialog.open) return;
  buildMonitor(pad);
  if (!pad) return;

  const axisRows = els.padAxes.children;
  for (let i = 0; i < pad.axes.length && i < axisRows.length; i += 1) {
    const row = axisRows[i];
    const bar = row.querySelector('.mono-bar > span');
    const em = row.querySelector('em');
    const v = axisValue(pad, i);
    bar.style.left = `${50 + Math.min(0, v) * 50}%`;
    bar.style.width = `${Math.abs(v) * 50}%`;
    em.textContent = v.toFixed(2);
  }

  const buttonRows = els.padButtons.children;
  for (let i = 0; i < pad.buttons.length && i < buttonRows.length; i += 1) {
    buttonRows[i].classList.toggle('on', buttonValue(pad, i) > 0.5);
  }
}

const BIND_LABELS = {
  deadman: 'pad.bindDeadman',
  stop: 'pad.bindStop',
  armMode: 'pad.bindArmMode',
  lights: 'pad.bindLights',
  beacon: 'pad.bindBeacon',
  clear: 'pad.bindClear',
};

function bindButton(action, index) {
  state.mapping.buttons[action] = index;
  state.capture = null;
  store.set('pad.mapping', state.mapping);
  refreshPadUi();
  log(t('log.bound', { action: t(BIND_LABELS[action] || action), button: index }));
  pushConfig();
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

/* ------------------------------------------------------------------ actions */

// Emergency stop: ignore whatever the pad is doing, cut the drive, drop the
// servo torque and latch a fault. Nothing moves again until it is cleared -
// on the rover the `arm` and `servo` commands are refused while a fault stands.
function emergencyStop() {
  const online = state.status === 'online';
  if (online) send({ type: 'stop' });
  state.armed = false;
  state.deadman.pad = false;
  state.deadman.key = false;
  state.padVector = { t: 0, s: 0 };
  state.input = { t: 0, s: 0, source: 'none' };
  state.simDuty = { left: 0, right: 0 };
  state.fault = state.fault || 'operator stop';
  renderDuty(0, 0, 0, 0);
  releaseServos();
  renderAll();
  log(t(online ? 'log.estop' : 'log.simStop'), 'bad');
}

function toggleStop() {
  emergencyStop();
}

// The main STOP also drops servo torque. The firmware stops the drive today;
// releasing the PCA9685 outputs is wired when that driver lands.
function releaseServos() {
  if (state.servoReleased) return;
  state.servoReleased = true;
  log(t('log.servoRelease'), 'warn');
}

function clearFault() {
  if (state.status === 'online') send({ type: 'clear' });
  state.fault = '';
  renderFault();
  renderStatus();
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

function normalizeUrl(raw, defaultPath = '') {
  let value = (raw || '').trim();
  if (!value) return '';
  if (!/^[a-z]+:\/\//i.test(value)) value = `http://${value}`;
  try {
    const url = new URL(value);
    if (defaultPath && (!url.pathname || url.pathname === '/')) url.pathname = defaultPath;
    return url.toString();
  } catch {
    return '';
  }
}

function normalizeCamera(raw) {
  return normalizeUrl(raw, '/stream');
}

function directStillUrl() {
  if (state.snapshotUrl) return state.snapshotUrl;
  if (!state.camUrl) return autoCamUrl('snapshot');
  try {
    return `${new URL(state.camUrl).origin}/capture`;
  } catch {
    return '';
  }
}

// The rover relays the camera still over its own origin, so the panel can read
// the pixels and stamp the frame; a camera still is usually unreadable because
// cameras rarely send CORS headers.
function snapshotSources() {
  const direct = directStillUrl();
  if (!direct) return [];
  const sources = [];
  if (state.status === 'online') sources.push('/api/snapshot');
  sources.push(direct);
  return sources;
}

function snapshotUrl() {
  return snapshotSources()[0] || '';
}

function snapshotName() {
  const now = new Date();
  const pad = (n) => String(n).padStart(2, '0');
  return `arturion-${now.getFullYear()}${pad(now.getMonth() + 1)}${pad(now.getDate())}`
    + `-${pad(now.getHours())}${pad(now.getMinutes())}${pad(now.getSeconds())}.jpg`;
}

const SNAP_FONT = '"JetBrains Mono", "DejaVu Sans Mono", ui-monospace, monospace';

// Local wall-clock time in ISO 8601 shape, deliberately without a zone suffix.
function isoStamp(date = new Date()) {
  const pad = (n) => String(n).padStart(2, '0');
  return `${date.getFullYear()}-${pad(date.getMonth() + 1)}-${pad(date.getDate())}`
    + `T${pad(date.getHours())}:${pad(date.getMinutes())}:${pad(date.getSeconds())}`;
}

// A rounded plate behind a HUD label. The panel draws the same thing in CSS;
// a plain text shadow is eaten by a bright frame, so the label carries its own
// dark background wherever it lands.
function hudPlate(ctx, x, y, w, h, s) {
  const r = Math.max(2, Math.round(3 * s));
  ctx.beginPath();
  ctx.moveTo(x + r, y);
  ctx.arcTo(x + w, y, x + w, y + h, r);
  ctx.arcTo(x + w, y + h, x, y + h, r);
  ctx.arcTo(x, y + h, x, y, r);
  ctx.arcTo(x, y, x + w, y, r);
  ctx.closePath();
  ctx.fillStyle = 'rgba(6, 10, 15, 0.84)';
  ctx.fill();
  ctx.lineWidth = Math.max(1, Math.round(s));
  ctx.strokeStyle = 'rgba(224, 122, 63, 0.5)';
  ctx.stroke();
}

function decorateSnapshot(ctx, w, h, stamp) {
  const s = Math.max(0.5, w / 880);
  const inset = Math.round(11 * s);
  const arm = Math.round(22 * s);

  ctx.save();
  ctx.lineCap = 'square';
  // Corner brackets in two passes: a wide dark edge, then the accent stroke on
  // top, so the frame is still visible against a bright or busy picture.
  const corners = [
    [inset, inset, 1, 1],
    [w - inset, inset, -1, 1],
    [inset, h - inset, 1, -1],
    [w - inset, h - inset, -1, -1],
  ];
  for (const pass of [
    { width: Math.max(3, Math.round(4 * s)), color: 'rgba(0, 0, 0, 0.5)' },
    { width: Math.max(1, Math.round(2 * s)), color: 'rgba(232, 140, 80, 0.95)' },
  ]) {
    ctx.lineWidth = pass.width;
    ctx.strokeStyle = pass.color;
    for (const [x, y, dx, dy] of corners) {
      ctx.beginPath();
      ctx.moveTo(x + dx * arm, y);
      ctx.lineTo(x, y);
      ctx.lineTo(x, y + dy * arm);
      ctx.stroke();
    }
  }

  const cx = w / 2;
  const cy = h / 2;
  const radius = Math.round(17 * s);
  const gap = Math.round(10 * s);
  for (const pass of [
    { width: Math.max(2, Math.round(3 * s)), color: 'rgba(0, 0, 0, 0.45)' },
    { width: Math.max(1, Math.round(s)), color: 'rgba(240, 236, 224, 0.85)' },
  ]) {
    ctx.lineWidth = pass.width;
    ctx.strokeStyle = pass.color;
    ctx.beginPath();
    ctx.moveTo(cx, cy - radius - gap);
    ctx.lineTo(cx, cy + radius + gap);
    ctx.moveTo(cx - radius - gap, cy);
    ctx.lineTo(cx + radius + gap, cy);
    ctx.stroke();
    ctx.beginPath();
    ctx.arc(cx, cy, radius, 0, Math.PI * 2);
    ctx.stroke();
  }

  const tracking = Math.round(1.6 * s);
  try {
    ctx.letterSpacing = `${tracking}px`;
  } catch {
    /* older engines have no letterSpacing on the 2D context */
  }
  // measureText counts the tracking after the last glyph; without the
  // subtraction every plate would end with a phantom gap.
  const textWidth = (text) => Math.max(0, ctx.measureText(text).width - tracking);
  const left = inset + arm + Math.round(6 * s);
  const right = w - left;
  // Every plate is sized from its own font, so no label sits on a border with
  // its ascenders clipped.
  const plateOf = (fontPx) => ({
    h: Math.round(fontPx * 1.7),
    pad: Math.round(fontPx * 0.6),
  });

  const brandFont = Math.round(16 * s);
  const brandPlate = plateOf(brandFont);
  const brandY = inset - Math.round(2 * s);

  // Brand, top-left.
  ctx.font = `700 ${brandFont}px ${SNAP_FONT}`;
  ctx.textAlign = 'left';
  ctx.textBaseline = 'middle';
  const brand = 'ARTURION';
  const brandTail = '-X1';
  const brandW = textWidth(brand) + textWidth(brandTail);
  const brandW2 = brandW + brandPlate.pad * 2;
  hudPlate(ctx, left, brandY, brandW2, brandPlate.h, s);
  ctx.fillStyle = 'rgba(230, 225, 212, 0.96)';
  ctx.fillText(brand, left + brandPlate.pad, brandY + brandPlate.h / 2 + Math.round(s));
  ctx.fillStyle = 'rgba(232, 140, 80, 0.98)';
  ctx.fillText(brandTail, left + brandPlate.pad + textWidth(brand),
    brandY + brandPlate.h / 2 + Math.round(s));

  // Camera pose, top-right, centred on the brand plate so the row reads level.
  const smallFont = Math.round(12 * s);
  const smallPlate = plateOf(smallFont);
  ctx.font = `${smallFont}px ${SNAP_FONT}`;
  ctx.textAlign = 'right';
  const pose = cameraPoseText().toUpperCase();
  const poseW = textWidth(pose);
  const poseY = brandY + Math.round((brandPlate.h - smallPlate.h) / 2);
  hudPlate(ctx, right - poseW - smallPlate.pad * 2, poseY, poseW + smallPlate.pad * 2, smallPlate.h, s);
  ctx.fillStyle = 'rgba(222, 217, 200, 0.92)';
  ctx.fillText(pose, right - smallPlate.pad, poseY + smallPlate.h / 2 + Math.round(s));

  const bottomEdge = h - inset + Math.round(2 * s);

  // Clock, bottom-right.
  const clockW = textWidth(stamp);
  const clockY = bottomEdge - smallPlate.h;
  hudPlate(ctx, right - clockW - smallPlate.pad * 2, clockY, clockW + smallPlate.pad * 2, smallPlate.h, s);
  ctx.fillStyle = 'rgba(222, 217, 200, 0.92)';
  ctx.fillText(stamp, right - smallPlate.pad, clockY + smallPlate.h / 2 + Math.round(s));

  // CAM label with a lit lamp, bottom-left: the same plate the panel shows.
  const camFont = Math.max(9, Math.round(10.5 * s));
  const camPlate = plateOf(camFont);
  ctx.font = `${camFont}px ${SNAP_FONT}`;
  ctx.textAlign = 'left';
  const cam = 'CAM-01 · MJPEG';
  const lamp = Math.max(3, Math.round(4 * s));
  const lampGap = Math.round(5 * s);
  const camW = lamp + lampGap + textWidth(cam);
  const camY = bottomEdge - camPlate.h;
  hudPlate(ctx, left, camY, camW + camPlate.pad * 2, camPlate.h, s);
  ctx.fillStyle = 'rgba(232, 140, 80, 0.95)';
  ctx.fillRect(left + camPlate.pad, camY + camPlate.h / 2 - lamp / 2, lamp, lamp);
  ctx.fillStyle = 'rgba(222, 217, 200, 0.86)';
  ctx.fillText(
    cam,
    left + camPlate.pad + lamp + lampGap,
    camY + camPlate.h / 2 + Math.round(s),
  );
  ctx.restore();
}

function snapshotFrom(source, w, h, name) {
  const canvas = document.createElement('canvas');
  canvas.width = w;
  canvas.height = h;
  const ctx = canvas.getContext('2d');
  if (!ctx) return Promise.resolve(false);
  ctx.drawImage(source, 0, 0, w, h);
  decorateSnapshot(ctx, w, h, isoStamp());
  return new Promise((resolve) => {
    try {
      canvas.toBlob((blob) => {
        if (!blob) {
          resolve(false);
          return;
        }
        saveBlob(blob, name);
        resolve(true);
      }, 'image/jpeg', 0.92);
    } catch {
      resolve(false);
    }
  });
}

async function loadFrame(blob) {
  if (typeof createImageBitmap === 'function') {
    try {
      const bitmap = await createImageBitmap(blob);
      return { source: bitmap, width: bitmap.width, height: bitmap.height };
    } catch {
      /* fall through to the <img> path */
    }
  }
  const url = URL.createObjectURL(blob);
  setTimeout(() => URL.revokeObjectURL(url), 15000);
  const img = new Image();
  const loaded = new Promise((resolve, reject) => {
    img.onload = () => resolve(true);
    img.onerror = () => reject(new Error('decode'));
    img.src = url;
  });
  try {
    await loaded;
    return { source: img, width: img.naturalWidth, height: img.naturalHeight };
  } catch {
    return null;
  }
}

let hudClock = null;

function updateHudClock() {
  if (!els.hudTime) return;
  els.hudTime.textContent = isoStamp();
}

function setCamLive(value) {
  state.camLive = value;
  if (els.camFrame) els.camFrame.dataset.live = value ? 'true' : 'false';
  if (value) {
    updateHudClock();
    if (!hudClock) hudClock = setInterval(updateHudClock, 1000);
  } else if (hudClock) {
    clearInterval(hudClock);
    hudClock = null;
  }
  syncImgStats();
}

function saveBlob(blob, name) {
  const url = URL.createObjectURL(blob);
  const link = document.createElement('a');
  link.href = url;
  link.download = name;
  document.body.append(link);
  link.click();
  link.remove();
  setTimeout(() => URL.revokeObjectURL(url), 10000);
}

async function takeSnapshot() {
  const name = snapshotName();
  const img = els.cam;
  const sources = snapshotSources();

  if (!sources.length) {
    log(t('cam.snapshotOff'), 'warn');
    return;
  }

  // 1. The frame on screen, when the browser allows reading its pixels.
  if (state.camLive && img && img.naturalWidth > 0) {
    if (await snapshotFrom(img, img.naturalWidth, img.naturalHeight, name)) {
      log(t('log.snapshotFrame', { file: name }));
      return;
    }
  }

  // 2. A still served from an origin the browser may read.
  let raw = null;
  for (const url of sources) {
    try {
      const res = await fetch(url, { cache: 'no-store' });
      if (!res.ok) throw new Error(String(res.status));
      const blob = await res.blob();
      const frame = await loadFrame(blob);
      if (frame && (await snapshotFrom(frame.source, frame.width, frame.height, name))) {
        log(t('log.snapshotFetch', { file: name }));
        return;
      }
      if (!raw) raw = blob;
    } catch {
      /* try the next source */
    }
  }
  if (raw) {
    saveBlob(raw, name);
    log(t('log.snapshotFetch', { file: name }));
    return;
  }

  // 3. Last resort: open the still image so the operator can save it.
  const tab = window.open(directStillUrl() || sources[0], '_blank', 'noopener');
  if (tab) log(t('log.snapshotTab'), 'warn');
  else log(t('log.snapshotFail'), 'bad');
}

function updateAudioState() {
  const hasUrl = !!camAudioUrl();
  els.audioBtn.disabled = !hasUrl;
  els.audioBtn.classList.toggle('on', state.audioPlaying);
  els.audioBtn.title = hasUrl ? camAudioUrl() : t('cam.audioNone');
  els.audioState.textContent = !hasUrl
    ? t('cam.audioNone')
    : t(state.audioPlaying ? 'cam.audioOn' : 'cam.audioOff');
  els.audioState.dataset.state = !hasUrl ? 'off' : (state.audioPlaying ? 'ok' : 'warn');
}

async function toggleAudio() {
  const audio = els.audio;
  if (!camAudioUrl()) {
    log(t('cam.audioNone'), 'warn');
    return;
  }
  if (state.audioPlaying) {
    audio.pause();
    state.audioPlaying = false;
    stopScope();
    updateAudioState();
    log(t('log.audioOff'));
    return;
  }
  // The analyser needs readable samples, which a cross-origin camera only
  // provides with CORS; decide before the element starts loading.
  if (!scope.audio) await prepareScopeSource();
  if (audio.src !== camAudioUrl()) audio.src = camAudioUrl();
  if (audio.ended) audio.currentTime = 0;
  audio.volume = Number(els.audioVolume.value) / 100;
  try {
    await audio.play();
    state.audioPlaying = true;
    log(t('log.audioOn'));
  } catch {
    state.audioPlaying = false;
    log(t('log.audioFail'), 'warn');
  }
  updateAudioState();
  if (state.audioPlaying) startScope();
  else stopScope();
}


/* --------------------------------------------------------------- image plots */

// Two plots computed in the browser from the camera picture: how bright the
// scene is, and how much it changes between frames. Both read the same still,
// polled slowly enough that watching them never starves the rover.
const IMGSTAT_W = 64;
const IMGSTAT_H = 48;
const IMGSTAT_BINS = 32;
const IMGSTAT_POINTS = 60;
const IMGSTAT_FONT = '9px "JetBrains Mono", ui-monospace, monospace';
// The camera's own still costs the rover nothing; the relay blocks its loop
// while it copies a frame, so it is polled less often.
const IMGSTAT_DIRECT_MS = 700;
const IMGSTAT_RELAY_MS = 2000;

const imgStats = {
  running: false,
  timer: null,
  busy: false,
  histCtx: null,
  motionCtx: null,
  scratch: null,
  scratchCtx: null,
  previous: null,
  bins: new Array(IMGSTAT_BINS).fill(0),
  mean: null,
  motion: [],
  current: 0,
  source: '',
  misses: 0,
  camUrl: '',
};

function prepareImgStats() {
  imgStats.histCtx = scopeContext(els.scopeHist);
  imgStats.motionCtx = scopeContext(els.scopeMotion);
  if (!imgStats.scratch) {
    imgStats.scratch = document.createElement('canvas');
    imgStats.scratch.width = IMGSTAT_W;
    imgStats.scratch.height = IMGSTAT_H;
    imgStats.scratchCtx = imgStats.scratch.getContext('2d', { willReadFrequently: true });
  }
}

// Cheapest still first: a camera that sends CORS headers is read directly and
// the rover is not involved at all.
function imgStatsSources() {
  const sources = snapshotSources().slice().reverse();
  if (imgStats.source) {
    const index = sources.indexOf(imgStats.source);
    if (index > 0) sources.unshift(sources.splice(index, 1)[0]);
  }
  return sources;
}

async function imgStatsFrame() {
  // While the video runs, its canvas is the cheapest source there is: the
  // pixels are already decoded here, and a still request to the camera would
  // steal a frame from the stream and radio time from the link.
  if (streamWatch.frames > 0 && performance.now() - streamWatch.lastFrameMs < 1500) {
    imgStats.source = 'stream';
    return { source: els.camCanvas };
  }
  for (const url of imgStatsSources()) {
    try {
      const res = await fetch(url, { cache: 'no-store' });
      if (!res.ok) throw new Error(String(res.status));
      const frame = await loadFrame(await res.blob());
      if (!frame) continue;
      imgStats.source = url;
      return frame;
    } catch {
      /* try the next source */
    }
  }
  return null;
}

function sampleImgStats(frame) {
  const ctx = imgStats.scratchCtx;
  if (!ctx) return;
  ctx.drawImage(frame.source, 0, 0, IMGSTAT_W, IMGSTAT_H);
  if (typeof frame.source.close === 'function') frame.source.close();
  const data = ctx.getImageData(0, 0, IMGSTAT_W, IMGSTAT_H).data;
  const pixels = new Float32Array(IMGSTAT_W * IMGSTAT_H);
  const bins = new Array(IMGSTAT_BINS).fill(0);
  const previous = imgStats.previous;
  let sum = 0;
  let delta = 0;
  for (let i = 0, p = 0; i < data.length; i += 4, p += 1) {
    const lum = 0.2126 * data[i] + 0.7152 * data[i + 1] + 0.0722 * data[i + 2];
    pixels[p] = lum;
    sum += lum;
    bins[Math.min(IMGSTAT_BINS - 1, Math.floor((lum / 256) * IMGSTAT_BINS))] += 1;
    if (previous) delta += Math.abs(lum - previous[p]);
  }
  const count = pixels.length;
  imgStats.previous = pixels;
  imgStats.bins = bins;
  imgStats.mean = sum / count;
  // A mean pixel change of 32/255 between two stills is already a busy scene.
  imgStats.current = previous ? Math.min(1, delta / count / 32) : 0;
  imgStats.motion.push(imgStats.current);
  if (imgStats.motion.length > IMGSTAT_POINTS) imgStats.motion.shift();
}

function plotLabel(ctx, text, x, y, align) {
  ctx.font = IMGSTAT_FONT;
  ctx.fillStyle = 'rgba(120, 140, 160, 0.7)';
  ctx.textAlign = align;
  ctx.fillText(text, x, y);
}

function drawBrightnessPlot() {
  const ctx = imgStats.histCtx;
  if (!ctx) return;
  const w = ctx.canvas.width;
  const h = ctx.canvas.height;
  ctx.clearRect(0, 0, w, h);
  if (w < 4 || h < 4) return;

  const base = h - 13;
  const top = 10;
  const peak = Math.max(1, ...imgStats.bins);
  const slot = w / IMGSTAT_BINS;
  for (let i = 0; i < IMGSTAT_BINS; i += 1) {
    const height = Math.round(((base - top) * imgStats.bins[i]) / peak);
    if (height <= 0) continue;
    const shade = 0.25 + 0.5 * (i / (IMGSTAT_BINS - 1));
    ctx.fillStyle = `rgba(224, 122, 63, ${shade.toFixed(2)})`;
    ctx.fillRect(Math.round(i * slot) + 0.5, base - height, Math.max(1, Math.round(slot) - 1), height);
  }
  ctx.strokeStyle = 'rgba(120, 170, 210, 0.18)';
  ctx.lineWidth = 1;
  ctx.beginPath();
  ctx.moveTo(0, base + 0.5);
  ctx.lineTo(w, base + 0.5);
  ctx.stroke();

  ctx.textBaseline = 'bottom';
  plotLabel(ctx, t('imgstat.dark'), 4, h - 3, 'left');
  plotLabel(ctx, t('imgstat.light'), w - 4, h - 3, 'right');
}

function drawMotionPlot() {
  const ctx = imgStats.motionCtx;
  if (!ctx) return;
  const w = ctx.canvas.width;
  const h = ctx.canvas.height;
  ctx.clearRect(0, 0, w, h);
  if (w < 4 || h < 4) return;

  const base = h - 13;
  const top = 10;
  const samples = imgStats.motion;
  const peak = Math.max(0.06, ...samples);
  const step = IMGSTAT_POINTS > 1 ? w / (IMGSTAT_POINTS - 1) : w;
  const offset = IMGSTAT_POINTS - samples.length;
  const points = samples.map((value, index) => {
    const x = (offset + index) * step;
    return [x, base - Math.min(1, value / peak) * (base - top)];
  });

  if (points.length > 1) {
    ctx.beginPath();
    ctx.moveTo(points[0][0], base);
    for (const [x, y] of points) ctx.lineTo(x, y);
    ctx.lineTo(points[points.length - 1][0], base);
    ctx.closePath();
    const fill = ctx.createLinearGradient(0, top, 0, base);
    fill.addColorStop(0, 'rgba(224, 122, 63, 0.34)');
    fill.addColorStop(1, 'rgba(224, 122, 63, 0.03)');
    ctx.fillStyle = fill;
    ctx.fill();

    ctx.beginPath();
    points.forEach(([x, y], index) => (index ? ctx.lineTo(x, y) : ctx.moveTo(x, y)));
    ctx.strokeStyle = 'rgba(240, 169, 110, 0.92)';
    ctx.lineWidth = Math.max(1, window.devicePixelRatio > 1 ? 1.5 : 1);
    ctx.stroke();
  }

  ctx.textBaseline = 'bottom';
  plotLabel(ctx, t('imgstat.older'), 4, h - 3, 'left');
  plotLabel(ctx, t('imgstat.now'), w - 4, h - 3, 'right');
}

// The numbers live in the caption: a percentage printed over the bars would
// fight the data, and the caption is where the label already is.
function setScopeValue(node, label, percent) {
  if (!node) return;
  node.textContent = percent === null ? label : `${label} · ${percent}%`;
}

function drawImgStats() {
  drawBrightnessPlot();
  drawMotionPlot();
  setScopeValue(els.capHist, t('imgstat.brightness'), imgStats.mean === null ? null : Math.round((imgStats.mean / 255) * 100));
  setScopeValue(els.capMotion, t('imgstat.motion'), imgStats.mean === null ? null : Math.round(imgStats.current * 100));
}

function clearImgStats() {
  imgStats.previous = null;
  imgStats.mean = null;
  imgStats.current = 0;
  imgStats.bins = new Array(IMGSTAT_BINS).fill(0);
  imgStats.motion.length = 0;
  for (const ctx of [imgStats.histCtx, imgStats.motionCtx]) {
    if (ctx) ctx.clearRect(0, 0, ctx.canvas.width, ctx.canvas.height);
  }
  setScopeValue(els.capHist, t('imgstat.brightness'), null);
  setScopeValue(els.capMotion, t('imgstat.motion'), null);
}

function scheduleImgStats(ms) {
  clearTimeout(imgStats.timer);
  imgStats.timer = setTimeout(imgStatsTick, ms);
}

async function imgStatsTick() {
  imgStats.timer = null;
  if (!imgStats.running) return;
  if (document.hidden) {
    scheduleImgStats(1000);
    return;
  }
  if (imgStats.busy) {
    scheduleImgStats(300);
    return;
  }
  imgStats.busy = true;
  let frame = null;
  try {
    frame = await imgStatsFrame();
  } finally {
    imgStats.busy = false;
  }
  if (!imgStats.running) return;

  if (frame) {
    imgStats.misses = 0;
    sampleImgStats(frame);
    els.imgScope.dataset.state = 'live';
    drawImgStats();
  } else {
    imgStats.misses += 1;
    if (imgStats.misses === 3) {
      imgStats.source = '';
      els.imgScope.dataset.state = 'idle';
      clearImgStats();
      // Worth one line in the log: without readable frames these plots stay
      // empty and the reason is not obvious from the panel.
      log(t('log.imgstatNoRead'), 'warn');
    }
  }

  const delay = imgStats.source === 'stream'
    ? 350
    : (!imgStats.source
      ? IMGSTAT_RELAY_MS
      : (imgStats.source === '/api/snapshot' ? IMGSTAT_RELAY_MS : IMGSTAT_DIRECT_MS));
  scheduleImgStats(delay);
}

function startImgStats() {
  if (imgStats.running) return;
  imgStats.running = true;
  imgStats.misses = 0;
  imgStats.source = '';
  prepareImgStats();
  imgStatsTick();
}

function stopImgStats() {
  imgStats.running = false;
  clearTimeout(imgStats.timer);
  imgStats.timer = null;
  clearImgStats();
  if (els.imgScope) els.imgScope.dataset.state = 'idle';
}

// Called whenever the camera address or the link state changes: the plots need
// a still to read and at least one source to read it from.
function syncImgStats() {
  if (imgStats.camUrl !== state.camSrc) {
    // A different camera invalidates the still URL and the history behind it.
    imgStats.camUrl = state.camSrc;
    imgStats.source = '';
    imgStats.misses = 0;
    clearImgStats();
    if (els.imgScope) els.imgScope.dataset.state = 'idle';
  }
  const wanted = !document.hidden && snapshotSources().length > 0;
  if (wanted) startImgStats();
  else if (imgStats.running) stopImgStats();
}

/* --------------------------------------------------------------- audio scope */

const SCOPE_FPS = 30;
const SCOPE_MIN_HZ = 60;
const SCOPE_MAX_HZ = 8000;

const scope = {
  audio: null,
  source: null,
  fft: null,
  wave: null,
  fftBytes: null,
  waveBytes: null,
  imageCtx: null,
  fftCtx: null,
  oscCtx: null,
  column: null,
  palette: null,
  timer: null,
};

function scopePalette() {
  if (scope.palette) return scope.palette;
  const stops = [
    [0, [5, 8, 12]],
    [0.22, [16, 30, 46]],
    [0.46, [64, 82, 66]],
    [0.68, [186, 116, 52]],
    [0.86, [230, 172, 90]],
    [1, [246, 233, 200]],
  ];
  const lut = new Uint8ClampedArray(256 * 3);
  for (let i = 0; i < 256; i += 1) {
    const value = i / 255;
    let lower = stops[0];
    let upper = stops[stops.length - 1];
    for (let k = 0; k < stops.length - 1; k += 1) {
      if (value >= stops[k][0] && value <= stops[k + 1][0]) {
        lower = stops[k];
        upper = stops[k + 1];
        break;
      }
    }
    const span = upper[0] - lower[0] || 1;
    const f = (value - lower[0]) / span;
    for (let channel = 0; channel < 3; channel += 1) {
      lut[i * 3 + channel] = lower[1][channel] + (upper[1][channel] - lower[1][channel]) * f;
    }
  }
  scope.palette = lut;
  return lut;
}

function scopeContext(canvas) {
  const rect = canvas.getBoundingClientRect();
  const dpr = Math.min(2, window.devicePixelRatio || 1);
  const width = Math.max(1, Math.round(rect.width * dpr));
  const height = Math.max(1, Math.round(rect.height * dpr));
  if (canvas.width !== width || canvas.height !== height) {
    canvas.width = width;
    canvas.height = height;
  }
  return canvas.getContext('2d');
}

function clearScope() {
  for (const ctx of [scope.imageCtx, scope.fftCtx, scope.oscCtx]) {
    if (ctx) ctx.clearRect(0, 0, ctx.canvas.width, ctx.canvas.height);
  }
}

function prepareScope() {
  scope.imageCtx = scopeContext(els.scopeImage);
  scope.fftCtx = scopeContext(els.scopeFft);
  scope.oscCtx = scopeContext(els.scopeOsc);
  scope.column = null;
  clearScope();
}

async function corsReadable(url) {
  try {
    if (new URL(url).origin === location.origin) return true;
  } catch {
    return false;
  }
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), 2500);
  try {
    const res = await fetch(url, { mode: 'cors', cache: 'no-store', signal: controller.signal });
    return res.ok;
  } catch {
    return false;
  } finally {
    clearTimeout(timer);
    controller.abort();
  }
}

// Browsers only hand raw samples of a cross-origin stream to Web Audio when the
// server allows CORS; without it the graph would be silent, so skip analysis.
async function prepareScopeSource() {
  const Ctx = window.AudioContext || window.webkitAudioContext;
  if (!Ctx) {
    log(t('log.scopeUnsupported'), 'warn');
    return false;
  }
  let sameOrigin = false;
  try {
    sameOrigin = new URL(camAudioUrl()).origin === location.origin;
  } catch {
    sameOrigin = false;
  }
  if (!sameOrigin) {
    if (!(await corsReadable(camAudioUrl()))) {
      log(t('log.scopeNoCors'), 'warn');
      return false;
    }
    els.audio.crossOrigin = 'anonymous';
  }
  try {
    scope.audio = new Ctx();
    scope.source = scope.audio.createMediaElementSource(els.audio);
    scope.fft = scope.audio.createAnalyser();
    scope.fft.fftSize = 4096;  // ~85 ms at 48 kHz: enough for speech harmonics
    scope.fft.smoothingTimeConstant = 0.55;
    scope.fft.minDecibels = -95;
    scope.fft.maxDecibels = -15;
    scope.wave = scope.audio.createAnalyser();
    scope.wave.fftSize = 2048;  // ~128 ms at 16 kHz: a trace that survives short gaps
    scope.source.connect(scope.fft);
    scope.source.connect(scope.wave);
    scope.source.connect(scope.audio.destination);
    scope.fftBytes = new Uint8Array(scope.fft.frequencyBinCount);
    scope.waveBytes = new Uint8Array(scope.wave.fftSize);
    return true;
  } catch {
    scope.audio = null;
    scope.fft = null;
    scope.wave = null;
    return false;
  }
}

function drawSpectrogram(peak) {
  const ctx = scope.imageCtx;
  const canvas = ctx.canvas;
  const w = canvas.width;
  const h = canvas.height;
  if (w < 2 || h < 2) return;

  ctx.imageSmoothingEnabled = false;
  ctx.drawImage(canvas, -1, 0);
  if (!scope.column || scope.column.height !== h) scope.column = ctx.createImageData(1, h);
  const column = scope.column;
  const lut = scopePalette();
  const bins = scope.fft.frequencyBinCount;
  const nyquist = scope.audio.sampleRate / 2;

  // Levels relative to the loudest bin of the frame: quiet frames stay dark,
  // speech fills the palette instead of pinning it to the top.
  const loudest = Math.max(24, peak);
  for (let y = 0; y < h; y += 1) {
    const hz = SCOPE_MIN_HZ * (SCOPE_MAX_HZ / SCOPE_MIN_HZ) ** (1 - y / (h - 1));
    const bin = Math.min(bins - 1, Math.round((hz / nyquist) * bins));
    const level = Math.min(1, scope.fftBytes[bin] / loudest);
    const p = Math.round(255 * Math.max(0, (level - 0.18) / 0.82) ** 0.75) * 3;
    const i = y * 4;
    column.data[i] = lut[p];
    column.data[i + 1] = lut[p + 1];
    column.data[i + 2] = lut[p + 2];
    column.data[i + 3] = 255;
  }
  ctx.putImageData(column, w - 1, 0);

  // The plot scrolls itself left one pixel per frame, so the axis words have to
  // be stamped on the finished frame. Same words as the spectrum next door, but
  // here they run up the side because the spectrogram puts frequency on Y.
  if (w > 64 && h > 44) {
    ctx.font = '9px "JetBrains Mono", ui-monospace, monospace';
    ctx.fillStyle = 'rgba(228, 233, 240, 0.82)';
    ctx.shadowColor = 'rgba(0, 0, 0, 0.92)';
    ctx.shadowBlur = 3;
    ctx.textAlign = 'left';
    ctx.textBaseline = 'top';
    ctx.fillText(t('scope.high'), 4, 2);
    ctx.textBaseline = 'bottom';
    ctx.fillText(t('scope.low'), 4, h - 2);
    ctx.shadowBlur = 0;
  }
}

function drawSpectrum(gain) {
  const ctx = scope.fftCtx;
  const w = ctx.canvas.width;
  const h = ctx.canvas.height;
  ctx.clearRect(0, 0, w, h);
  if (w < 4 || h < 4) return;

  const bins = scope.fft.frequencyBinCount;
  const nyquist = scope.audio.sampleRate / 2;
  // The curve sits above the axis and the words sit below it, so the low end of
  // the spectrum never paints over its own labels.
  const base = h - 13;
  ctx.strokeStyle = 'rgba(120, 170, 210, 0.14)';
  ctx.lineWidth = 1;
  const marks = [100, 500, 1000, 2000, 4000, 8000];
  for (const hz of marks) {
    const t = Math.log(hz / SCOPE_MIN_HZ) / Math.log(SCOPE_MAX_HZ / SCOPE_MIN_HZ);
    const x = Math.round(t * (w - 1)) + 0.5;
    ctx.beginPath();
    ctx.moveTo(x, 0);
    ctx.lineTo(x, base);
    ctx.stroke();
  }

  const points = [];
  for (let x = 0; x < w; x += 1) {
    const f0 = SCOPE_MIN_HZ * (SCOPE_MAX_HZ / SCOPE_MIN_HZ) ** (x / w);
    const f1 = SCOPE_MIN_HZ * (SCOPE_MAX_HZ / SCOPE_MIN_HZ) ** ((x + 1) / w);
    const b0 = Math.min(bins - 1, Math.floor((f0 / nyquist) * bins));
    const b1 = Math.max(b0 + 1, Math.min(bins, Math.ceil((f1 / nyquist) * bins)));
    let peak = 0;
    for (let b = b0; b < b1; b += 1) if (scope.fftBytes[b] > peak) peak = scope.fftBytes[b];
    const level = Math.min(1, (peak * gain) / 255) ** 0.8;
    points.push(base - 1 - level * (base - 9));
  }

  ctx.beginPath();
  ctx.moveTo(0, base);
  for (let x = 0; x < points.length; x += 1) ctx.lineTo(x, points[x]);
  ctx.lineTo(w, base);
  ctx.closePath();
  const fill = ctx.createLinearGradient(0, 0, 0, base);
  fill.addColorStop(0, 'rgba(224, 122, 63, 0.34)');
  fill.addColorStop(1, 'rgba(224, 122, 63, 0.03)');
  ctx.fillStyle = fill;
  ctx.fill();

  ctx.beginPath();
  for (let x = 0; x < points.length; x += 1) {
    if (x === 0) ctx.moveTo(x, points[x]);
    else ctx.lineTo(x, points[x]);
  }
  ctx.strokeStyle = 'rgba(240, 169, 110, 0.92)';
  ctx.lineWidth = Math.max(1, window.devicePixelRatio > 1 ? 1.5 : 1);
  ctx.stroke();

  if (w > 150) {
    ctx.fillStyle = 'rgba(120, 140, 160, 0.75)';
    ctx.font = '9px "JetBrains Mono", ui-monospace, monospace';
    ctx.textBaseline = 'top';
    for (const hz of [100, 1000, 4000]) {
      const t = Math.log(hz / SCOPE_MIN_HZ) / Math.log(SCOPE_MAX_HZ / SCOPE_MIN_HZ);
      ctx.fillText(hz >= 1000 ? `${hz / 1000}k` : String(hz), Math.min(w - 18, Math.round(t * w) + 3), 2);
    }
    // Plain words at both ends: the axis runs from low to high, which is the
    // part a child needs to make sense of the picture.
    ctx.textBaseline = 'bottom';
    ctx.fillStyle = 'rgba(120, 140, 160, 0.7)';
    ctx.textAlign = 'left';
    ctx.fillText(t('scope.low'), 4, h - 3);
    ctx.textAlign = 'right';
    ctx.fillText(t('scope.high'), w - 4, h - 3);
    ctx.textAlign = 'left';
  }
}

function drawOscillogram() {
  const ctx = scope.oscCtx;
  const w = ctx.canvas.width;
  const h = ctx.canvas.height;
  ctx.clearRect(0, 0, w, h);
  if (w < 4 || h < 4) return;

  ctx.strokeStyle = 'rgba(120, 170, 210, 0.16)';
  ctx.lineWidth = 1;
  ctx.beginPath();
  ctx.moveTo(0, Math.round(h / 2) + 0.5);
  ctx.lineTo(w, Math.round(h / 2) + 0.5);
  ctx.stroke();

  const data = scope.waveBytes;
  const n = data.length;
  let start = 0;
  for (let i = 1; i < n >> 1; i += 1) {
    if (data[i - 1] < 128 && data[i] >= 128) {
      start = i;
      break;
    }
  }

  // Auto-scale to the frame's peak so a quiet microphone still shows a trace;
  // the floor keeps silence flat instead of blowing up the noise.
  let peak = 0;
  for (let i = start; i < n; i += 1) {
    const swing = Math.abs(data[i] - 128);
    if (swing > peak) peak = swing;
  }
  const scale = (h / 2 - 4) / Math.max(26, peak);

  ctx.beginPath();
  const span = n - start;
  for (let x = 0; x < w; x += 1) {
    const sample = data[start + Math.floor((x / w) * span)] - 128;
    const y = h / 2 - sample * scale;
    if (x === 0) ctx.moveTo(x, y);
    else ctx.lineTo(x, y);
  }
  ctx.strokeStyle = 'rgba(240, 169, 110, 0.9)';
  ctx.lineWidth = Math.max(1, window.devicePixelRatio > 1 ? 1.5 : 1);
  ctx.stroke();
}

function drawScope() {
  if (!scope.fft || !scope.imageCtx || document.hidden) return;
  scope.fft.getByteFrequencyData(scope.fftBytes);
  scope.wave.getByteTimeDomainData(scope.waveBytes);

  // Speech is quiet next to the analyser's fixed decibel range, so scale each
  // frame by its own loudest bin inside the displayed band. Silence still
  // bottoms out because the floor keeps the gain from exploding.
  const bins = scope.fft.frequencyBinCount;
  const nyquist = scope.audio.sampleRate / 2;
  const topBin = Math.min(bins - 1, Math.round((SCOPE_MAX_HZ / nyquist) * bins));
  let peak = 0;
  for (let b = 3; b <= topBin; b += 1) if (scope.fftBytes[b] > peak) peak = scope.fftBytes[b];
  const gain = 205 / Math.max(110, peak);

  drawSpectrogram(peak);
  drawSpectrum(gain);
  drawOscillogram();
}

function startScope() {
  if (!els.scope || !scope.audio) return;
  if (scope.audio.state === 'suspended') scope.audio.resume().catch(() => {});
  if (scope.timer) return;
  prepareScope();
  els.scope.dataset.state = 'live';
  scope.timer = setInterval(drawScope, Math.round(1000 / SCOPE_FPS));
  drawScope();
}

function stopScope() {
  if (scope.timer) clearInterval(scope.timer);
  scope.timer = null;
  if (els.scope) els.scope.dataset.state = 'idle';
  clearScope();
}

/* ------------------------------------------------------------- signal plot */

// One wide plot of the link strength, one sample per second. Driving away from
// the router shows up as the line sinking into the red band, which is the whole
// point: a number in decibels says nothing to a ten-year-old.
const SIGNAL_MIN_DBM = -95;
const SIGNAL_MAX_DBM = -30;
const SIGNAL_POINTS = 300;        // five minutes of history
const SIGNAL_SAMPLE_MS = 1000;

const signalPlot = {
  ctx: null,
  timer: null,
  history: [],
};

function signalValue() {
  const tm = state.telemetry;
  if (state.status !== 'online' || !tm) return null;
  const rssi = Number(tm.rssi);
  return Number.isFinite(rssi) && rssi !== 0 ? rssi : null;
}

function signalY(value, top, bottom) {
  const clamped = Math.min(SIGNAL_MAX_DBM, Math.max(SIGNAL_MIN_DBM, value));
  const f = (SIGNAL_MAX_DBM - clamped) / (SIGNAL_MAX_DBM - SIGNAL_MIN_DBM);
  return top + f * (bottom - top);
}

function drawSignalPlot() {
  const ctx = signalPlot.ctx;
  if (!ctx) return;
  const w = ctx.canvas.width;
  const h = ctx.canvas.height;
  ctx.clearRect(0, 0, w, h);
  if (w < 4 || h < 4) return;

  const top = 5;
  const bottom = h - 13;

  for (const level of SIGNAL_LEVELS) {
    const y0 = signalY(level.hi, top, bottom);
    const y1 = signalY(level.lo, top, bottom);
    ctx.fillStyle = level.tint;
    ctx.fillRect(0, Math.round(y0), w, Math.max(1, Math.round(y1 - y0)));
  }

  const values = signalPlot.history;
  const current = signalLevel(values[values.length - 1]);
  if (values.length > 1) {
    // While the buffer fills up the few samples are spread over the whole
    // width; once it is full the plot becomes a rolling five-minute window.
    const span = Math.max(2, Math.min(SIGNAL_POINTS, values.length));
    const step = w / (span - 1);
    const offset = span - values.length;
    const points = [];
    values.forEach((value, index) => {
      points.push(value === null ? null : [(offset + index) * step, signalY(value, top, bottom)]);
    });

    // Break the line where there was no telemetry instead of drawing a slope
    // that never happened. Each stretch is a subpath, so one stroke draws all.
    ctx.lineWidth = Math.max(1.4, window.devicePixelRatio > 1 ? 2 : 1.6);
    ctx.lineJoin = 'round';
    ctx.lineCap = 'round';
    ctx.beginPath();
    let open = false;
    for (const point of points) {
      if (!point) {
        open = false;
        continue;
      }
      if (!open) {
        ctx.moveTo(point[0], point[1]);
        open = true;
      } else {
        ctx.lineTo(point[0], point[1]);
      }
    }
    // The line stays neutral: the coloured bands already say how good the
    // signal is, and a green line sitting in the red band would only confuse.
    ctx.strokeStyle = 'rgba(240, 236, 226, 0.9)';
    ctx.stroke();

    const last = [...points].reverse().find(Boolean);
    if (last) {
      ctx.beginPath();
      ctx.arc(last[0], last[1], 2.8, 0, Math.PI * 2);
      ctx.fillStyle = current ? current.colour : '#ded9c8';
      ctx.fill();
    }
  }

  ctx.textBaseline = 'top';
  ctx.font = '9px "JetBrains Mono", ui-monospace, monospace';
  ctx.fillStyle = 'rgba(120, 140, 160, 0.7)';
  ctx.textAlign = 'left';
  ctx.fillText(t('signal.strong'), 4, 3);
  ctx.textBaseline = 'bottom';
  ctx.fillText(t('signal.weak'), 4, h - 3);
}

function sampleSignal() {
  signalPlot.history.push(signalValue());
  if (signalPlot.history.length > SIGNAL_POINTS) signalPlot.history.shift();
  const level = signalLevel(signalPlot.history[signalPlot.history.length - 1]);
  els.capSignal.textContent = level
    ? `${t('signal.title')} · ${t(level.key)}`
    : t('signal.title');
  if (!document.hidden) drawSignalPlot();
}

function startSignalPlot() {
  if (signalPlot.timer) return;
  signalPlot.ctx = scopeContext(els.scopeSignal);
  sampleSignal();
  signalPlot.timer = setInterval(sampleSignal, SIGNAL_SAMPLE_MS);
}

// The scope canvases are sized in device pixels, so the backing store has to
// follow layout changes inside the panel (not just window resizes) or the
// drawn labels end up stretched.
if (typeof ResizeObserver === 'function' && els.scope) {
  new ResizeObserver(() => {
    if (scope.timer) prepareScope();
  }).observe(els.scope);
  if (els.imgScope) {
    new ResizeObserver(() => {
      if (!imgStats.running) return;
      prepareImgStats();
      drawImgStats();
    }).observe(els.imgScope);
  }
  if (els.scopeSignal) {
    new ResizeObserver(() => {
      if (!signalPlot.timer) return;
      signalPlot.ctx = scopeContext(els.scopeSignal);
      drawSignalPlot();
    }).observe(els.scopeSignal);
  }
} else {
  window.addEventListener('resize', () => {
    if (scope.timer) prepareScope();
    if (imgStats.running) {
      prepareImgStats();
      drawImgStats();
    }
    if (signalPlot.timer) {
      signalPlot.ctx = scopeContext(els.scopeSignal);
      drawSignalPlot();
    }
  });
}

function cameraFailed() {
  clearTimeout(camTimer);
  setCamLive(false);
  streamStop();
  els.cam.hidden = true;
  els.camCanvas.hidden = true;
  els.camEmpty.hidden = false;
  els.camEmptyTitle.textContent = t('cam.unreachableTitle');
  els.camState.textContent = t('cam.offline');
  els.camState.removeAttribute('data-i18n');
  els.snapshotBtn.disabled = !snapshotUrl();
  log(t('log.cameraFail'), 'warn');
}

/* ------------------------------------------------------------- live video */

// The <img> element renders an MJPEG stream in the browser's own time: it
// buffers whole parts and there is no way to tell it "drop what is stale". For
// driving that delay is the difference between reacting and crashing, so the
// panel reads the same stream with fetch(), keeps only the newest complete JPEG
// and draws it into a canvas. A frame that arrives while the previous one is
// still being decoded replaces it instead of queueing.
const streamWatch = {
  controller: null,
  url: '',
  buffer: new Uint8Array(0),
  pending: null,
  decoding: false,
  frames: 0,
  dropped: 0,
  lastFrameMs: 0,
};

const CRLF2 = [13, 10, 13, 10];

function findBytes(haystack, needle, from = 0) {
  const last = haystack.length - needle.length;
  for (let i = from; i <= last; i += 1) {
    let hit = true;
    for (let j = 0; j < needle.length; j += 1) {
      if (haystack[i + j] !== needle[j]) {
        hit = false;
        break;
      }
    }
    if (hit) return i;
  }
  return -1;
}

function streamStop() {
  if (streamWatch.controller) streamWatch.controller.abort();
  streamWatch.controller = null;
  streamWatch.buffer = new Uint8Array(0);
  streamWatch.pending = null;
}

async function streamDraw() {
  if (streamWatch.decoding || !streamWatch.pending) return;
  streamWatch.decoding = true;
  const bytes = streamWatch.pending;
  streamWatch.pending = null;
  try {
    const bitmap = await createImageBitmap(new Blob([bytes], { type: 'image/jpeg' }));
    const canvas = els.camCanvas;
    if (canvas.width !== bitmap.width || canvas.height !== bitmap.height) {
      canvas.width = bitmap.width;
      canvas.height = bitmap.height;
    }
    canvas.getContext('2d').drawImage(bitmap, 0, 0);
    if (typeof bitmap.close === 'function') bitmap.close();
    streamWatch.frames += 1;
    streamWatch.lastFrameMs = performance.now();
    if (!state.camLive) {
      setCamLive(true);
      clearTimeout(camTimer);
      els.camState.textContent = t('cam.live');
      els.camState.removeAttribute('data-i18n');
      log(t('log.cameraLive'));
      syncCamView();
    }
  } catch {
    /* a broken frame is not worth a log line: the next one will do */
  }
  streamWatch.decoding = false;
  if (streamWatch.pending) streamDraw();
}

function streamFeed(chunk) {
  const merged = new Uint8Array(streamWatch.buffer.length + chunk.length);
  merged.set(streamWatch.buffer, 0);
  merged.set(chunk, streamWatch.buffer.length);
  streamWatch.buffer = merged;

  for (;;) {
    const view = streamWatch.buffer;
    const headerEnd = findBytes(view, CRLF2);
    if (headerEnd < 0) return;

    let header = '';
    for (let i = 0; i < headerEnd; i += 1) header += String.fromCharCode(view[i]);
    const match = /content-length:\s*(\d+)/i.exec(header);
    const start = headerEnd + CRLF2.length;
    if (!match) {
      streamWatch.buffer = view.subarray(start);
      continue;
    }

    const length = Number(match[1]);
    if (view.length < start + length) return;  // wait for the rest of the frame
    const jpeg = view.slice(start, start + length);
    let next = start + length;
    if (view[next] === 13 && view[next + 1] === 10) next += 2;
    streamWatch.buffer = view.subarray(next);

    if (streamWatch.pending) streamWatch.dropped += 1;  // never queue frames
    streamWatch.pending = jpeg;
    streamDraw();
  }
}

async function streamStart(url, onFail) {
  streamStop();
  streamWatch.url = url;
  streamWatch.dropped = 0;
  const controller = new AbortController();
  streamWatch.controller = controller;
  try {
    const res = await fetch(url, { signal: controller.signal, cache: 'no-store' });
    if (!res.ok || !res.body) throw new Error(`stream ${res.status}`);
    const reader = res.body.getReader();
    for (;;) {
      const { value, done } = await reader.read();
      if (done) break;
      streamFeed(value);
    }
    throw new Error('stream ended');
  } catch {
    if (controller.signal.aborted) return;
    streamWatch.controller = null;
    onFail();
  }
}

function streamSupported() {
  return typeof createImageBitmap === 'function'
    && typeof AbortController === 'function'
    && typeof ReadableStream === 'function';
}

/* ------------------------------------------------------- camera view settings */

// The camera owns the picture settings; the panel is a remote control for them.
// Values are the sensor's own ranges (-2..2 for the four sliders, seven colour
// effects), so nothing has to be translated twice. The rover keeps a copy so a
// fresh browser starts where the last one left off.
const CAM_VIEW_KEYS = ['brightness', 'contrast', 'saturation', 'sharpness', 'effect'];

function camViewDefaults() {
  return { preset: 'auto', brightness: 0, contrast: 0, saturation: 0, sharpness: 0, effect: 0, mirror: 0 };
}

function camOrigin() {
  const url = state.camSrc || camStreamUrl();
  try {
    const parsed = new URL(url);
    // The stream runs on its own port; settings, stills and status live on the
    // pages port, which is 80.
    return `${parsed.protocol}//${parsed.hostname}`;
  } catch {
    return '';
  }
}

function renderCamView() {
  const view = state.camView;
  for (const chip of els.camPresets.querySelectorAll('[data-preset]')) {
    chip.classList.toggle('on', chip.dataset.preset === view.preset);
  }
  for (const chip of els.camEffects.querySelectorAll('[data-effect]')) {
    chip.classList.toggle('on', Number(chip.dataset.effect) === view.effect);
  }
  for (const key of CAM_VIEW_KEYS) {
    const input = els[`cam${key[0].toUpperCase()}${key.slice(1)}`];
    if (input) input.value = String(view[key]);
    const out = els[`valCam${key[0].toUpperCase()}${key.slice(1)}`];
    if (out) out.textContent = String(view[key]);
  }
  if (els.camMirror) els.camMirror.checked = !!view.mirror;
}

let camViewTimer = null;

function setCamViewState(kind, key) {
  if (!els.camViewState) return;
  els.camViewState.dataset.state = kind;
  els.camViewState.textContent = t(key);
}

function sendCamView(delay = 150, presetOnly = false) {
  clearTimeout(camViewTimer);
  camViewTimer = setTimeout(async () => {
    const origin = camOrigin();
    if (!origin) {
      setCamViewState('local', 'camview.local');
      return;
    }
    const view = state.camView;
    // A preset click sends only the preset: the camera knows its own bundle and
    // sending the sliders along would immediately overwrite it.
    const query = presetOnly
      ? `preset=${encodeURIComponent(view.preset)}`
      : `preset=manual`
        + CAM_VIEW_KEYS.map((k) => `&${k}=${encodeURIComponent(view[k])}`).join('')
        + `&mirror=${view.mirror ? 1 : 0}`;
    try {
      const res = await fetch(`${origin}/settings?${query}`, { cache: 'no-store' });
      if (!res.ok) throw new Error(String(res.status));
      const applied = await res.json();
      state.camView = { ...camViewDefaults(), ...applied };
      renderCamView();
      setCamViewState('ok', 'camview.applied');
      pushConfig();
    } catch {
      setCamViewState('local', 'camview.local');
    }
  }, delay);
}

// Reads what the camera is really set to, so the panel never shows a lie after
// a reboot or a change made from another device.
async function syncCamView() {
  const origin = camOrigin();
  if (!origin) return;
  if (state.camViewFromConfig) {
    state.camViewFromConfig = false;
    sendCamView(0);
    return;
  }
  try {
    const res = await fetch(`${origin}/settings`, { cache: 'no-store' });
    if (!res.ok) return;
    const applied = await res.json();
    state.camView = { ...camViewDefaults(), ...applied };
    renderCamView();
    setCamViewState('ok', 'camview.applied');
  } catch {
    /* camera unreachable: keep the last known values */
  }
}

function setupCamView() {
  els.camPresets.addEventListener('click', (event) => {
    const chip = event.target.closest('[data-preset]');
    if (!chip) return;
    state.camView.preset = chip.dataset.preset;
    renderCamView();
    sendCamView(150, true);
  });

  els.camEffects.addEventListener('click', (event) => {
    const chip = event.target.closest('[data-effect]');
    if (!chip) return;
    state.camView.effect = Number(chip.dataset.effect);
    state.camView.preset = 'manual';
    renderCamView();
    sendCamView();
  });

  for (const key of CAM_VIEW_KEYS) {
    const input = els[`cam${key[0].toUpperCase()}${key.slice(1)}`];
    if (!input) continue;
    input.addEventListener('input', () => {
      state.camView[key] = Number(input.value);
      state.camView.preset = 'manual';
      renderCamView();
      sendCamView(200);
    });
  }

  if (els.camMirror) {
    els.camMirror.addEventListener('change', () => {
      state.camView.mirror = els.camMirror.checked ? 1 : 0;
      sendCamView(0);
    });
  }

  renderCamView();
}

function linkCamera(raw, persist = true) {
  const url = normalizeCamera(raw);
  if (!url) {
    log(t('log.cameraBad'), 'warn');
    return;
  }

  state.camSrc = url;
  if (persist) {
    state.camUrl = url;
    store.set('cam.url', raw.trim());
    pushConfig();
    els.camAddr.value = raw.trim();
  } else {
    els.camAddr.value = '';
  }
  setCamLive(false);
  els.camState.textContent = t('cam.linking');
  els.camState.removeAttribute('data-i18n');
  els.camEmpty.hidden = true;
  els.snapshotBtn.disabled = false;
  updateAudioState();

  clearTimeout(camTimer);
  camTimer = setTimeout(() => {
    if (!state.camLive) cameraFailed();
  }, 7000);

  // When the address came from the defaults, remember which host answered so
  // the stills and the sound use the same one, and try the next candidate if
  // this one never answers (mDNS is not everywhere).
  const autoHost = persist ? '' : camCandidateUrls().find((c) => url.startsWith(c.stream))?.host || '';

  const onFail = () => {
    if (autoHost) {
      const next = camCandidateUrls().find((c) => c.host !== autoHost);
      if (next) {
        log(t('log.cameraFallback', { host: next.host }), 'warn');
        linkCamera(next.stream, false);
        return;
      }
    }
    cameraFailed();
  };

  if (streamSupported()) {
    // Low-latency path: we parse the MJPEG ourselves and draw into a canvas.
    els.cam.hidden = true;
    els.camCanvas.hidden = false;
    streamStart(url, onFail);
    return;
  }

  // Fallback for browsers without streams: the plain <img>, with its buffering.
  streamStop();
  els.camCanvas.hidden = true;
  els.cam.hidden = false;
  const bust = `${url.includes('?') ? '&' : '?'}t=${Date.now()}`;
  els.cam.onload = () => {
    setCamLive(true);
    clearTimeout(camTimer);
    if (!persist) state.camHost = autoHost;
    els.camState.textContent = t('cam.live');
    els.camState.removeAttribute('data-i18n');
    log(t('log.cameraLive'));
    syncCamView();
  };
  els.cam.onerror = onFail;
  els.cam.src = url + bust;
}

function unlinkCamera() {
  clearTimeout(camTimer);
  setCamLive(false);
  streamStop();
  state.camUrl = '';
  store.set('cam.url', '');
  pushConfig();
  els.cam.onload = null;
  els.cam.onerror = null;
  els.cam.removeAttribute('src');
  els.cam.hidden = true;
  els.camCanvas.hidden = true;
  els.camEmpty.hidden = false;
  els.camEmptyTitle.textContent = t('cam.emptyTitle');
  els.camState.textContent = t('cam.notLinked');
  els.camState.removeAttribute('data-i18n');
  els.camAddr.value = '';
  els.snapshotBtn.disabled = true;
  if (state.audioPlaying) {
    els.audio.pause();
    state.audioPlaying = false;
  }
  stopScope();
  updateAudioState();
  syncImgStats();
  log(t('log.cameraUnlinked'));
}

/* --------------------------------------------------------------- drive loop */

function isArmModeHeld() {
  const index = state.mapping.buttons.armMode;
  return Number.isFinite(index) && state.pad ? buttonValue(state.pad, index) > 0.5 : false;
}

function sendDriveLoop() {
  const armMode = isArmModeHeld();
  const input = computeInput(armMode);
  state.input = input;

  const live = state.armed && activeDeadman();

  if (state.status === 'online') {
    if (live) {
      const now = Date.now();
      if (now - state.lastDriveMs >= 100 || input.t !== 0 || input.s !== 0) {
        state.seq += 1;
        send({ type: 'drive', t: input.t, s: input.s, seq: state.seq });
        state.lastDriveMs = now;
      }
    }
  } else if (live) {
    const dt = SEND_PERIOD_MS / 1000;
    const ramp = (current, target) => {
      const step = 3 * dt;
      const delta = target - current;
      return Math.abs(delta) <= step ? target : current + Math.sign(delta) * step;
    };
    state.simDuty.left = ramp(state.simDuty.left, clamp(input.t + input.s, -1, 1));
    state.simDuty.right = ramp(state.simDuty.right, clamp(input.t - input.s, -1, 1));
  }

  flushServos();
  renderStatus();
}

function tickUi() {
  const now = Date.now();
  const tm = state.telemetry;

  if (state.status === 'online') {
    if (now - state.lastTelemetryMs > TELEMETRY_STALE_MS
      && els.telemSource.textContent !== t('tele.stale')) {
      els.telemSource.textContent = t('tele.stale');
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
    renderRover();
    els.tIp.textContent = '—';
    els.tSsid.textContent = '—';
    els.tRssi.textContent = '—';
    els.tHeap.textContent = '—';
    els.tFs.textContent = '—';
    els.tCpu.textContent = '—';
    els.tTemp.textContent = '—';
    els.tClients.textContent = '—';
    els.tFw.textContent = '—';
    els.tVolt.textContent = '—';
    els.rowVolt.hidden = true;
  }

  if (now - state.lastLiveMs > 100) {
    state.lastLiveMs = now;
    if (padsDirty) {
      padsDirty = false;
      refreshPadUi();
    }
    updateMonitor(state.pad);
  }

  // Keep the control ownership alive (the rover expires silent owners) and take
  // control back when a stale panel is still holding it.
  if (state.status === 'online') {
    if (now - state.lastHeartbeatMs > 2000) {
      state.lastHeartbeatMs = now;
      send({ type: 'ping', t: now });
    }
    if (!state.claimed && now > state.claimRetryMs) {
      send({ type: 'claim' });
      state.claimRetryMs = now + 4000;
    }
  } else {
    state.lastHeartbeatMs = now;
  }
}

/* ------------------------------------------------------------------- setup */

function setLang(lang, { persist = true, push = true } = {}) {
  currentLang = lang === 'en' ? 'en' : 'pl';
  if (persist) store.set('ui.lang', currentLang);
  applyTranslations();
  monitorCache.axes = -1;
  monitorCache.buttons = -1;
  renderAll();
  refreshPadUi();
  updateMonitor(state.pad);
  updateAudioState();
  renderDebugLabels();
  if (imgStats.running) drawImgStats();
  if (!state.camLive) els.camEmptyTitle.textContent = t('cam.emptyTitle');
  if (push && persist) pushConfig();
}

function setupKeyboard() {
  const driveKeys = new Set(['ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight', 'KeyW', 'KeyA', 'KeyS', 'KeyD']);

  window.addEventListener('keydown', (event) => {
    const tag = event.target instanceof Element ? event.target.tagName : '';
    if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return;

    if (event.code === 'ShiftLeft' || event.code === 'ShiftRight') {
      setDeadman('key', true);
      return;
    }
    if (event.code === 'Space') {
      event.preventDefault();
      toggleStop();
      return;
    }
    // Y is the panic button: it stops at once, whatever the pad or the panel is
    // doing. B is the way out of the latched fault. Space and C stay as aliases.
    if (event.code === 'KeyY') {
      event.preventDefault();
      emergencyStop();
      return;
    }
    if (event.code === 'KeyB') {
      event.preventDefault();
      clearFault();
      return;
    }
    if (event.code === 'KeyL') {
      toggleLight('front');
      return;
    }
    if (event.code === 'KeyC') {
      clearFault();
      return;
    }
    if (event.code === 'KeyQ') {
      adjustServo(SERVO_PAN, -CAMERA_RATE * 0.05);
      return;
    }
    if (event.code === 'KeyE') {
      adjustServo(SERVO_PAN, CAMERA_RATE * 0.05);
      return;
    }
    if (driveKeys.has(event.code)) {
      event.preventDefault();
      keys.add(event.code);
    }
  });

  window.addEventListener('keyup', (event) => {
    if (event.code === 'ShiftLeft' || event.code === 'ShiftRight') {
      setDeadman('key', false);
      return;
    }
    keys.delete(event.code);
  });

  window.addEventListener('blur', () => {
    keys.clear();
    setDeadman('key', false);
  });
}

function activateTab(name) {
  document.querySelectorAll('.tab').forEach((tab) => tab.classList.toggle('on', tab.dataset.tab === name));
  document.querySelectorAll('.panel').forEach((panel) => panel.classList.toggle('on', panel.dataset.panel === name));
}

function openSettings(tabName = 'rover') {
  els.roverHost.value = state.host || autoHost();
  const detected = autoHost();
  els.roverDetected.textContent = detected
    ? t('rover.detected', { host: detected })
    : t('rover.notDetected');
  if (!els.configState.textContent || els.configState.textContent === '—') {
    els.configState.textContent = t('config.local');
  }
  monitorCache.axes = -1;
  monitorCache.buttons = -1;
  refreshPadUi();
  buildMonitor(state.pad);
  activateTab(tabName);
  els.settingsDialog.showModal();
}

function setupSettings() {
  els.settingsBtn.addEventListener('click', () => openSettings('rover'));
  els.settingsClose.addEventListener('click', () => els.settingsDialog.close());
  els.settingsDialog.addEventListener('close', () => {
    state.capture = null;
    refreshPadUi();
  });

  document.querySelectorAll('.tab').forEach((tab) => {
    tab.addEventListener('click', () => activateTab(tab.dataset.tab));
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
    pushConfig();
  });

  const axisBindings = [
    [els.padSteerAxis, 'steer'],
    [els.padThrottleAxis, 'throttle'],
    [els.padPanAxis, 'pan'],
    [els.padTiltAxis, 'tilt'],
  ];
  for (const [select, key] of axisBindings) {
    select.addEventListener('change', () => {
      state.mapping.axes[key] = Number(select.value);
      store.set('pad.mapping', state.mapping);
      pushConfig();
    });
  }

  const invertBindings = [
    [els.padInvertSteer, 'steer'],
    [els.padInvertThrottle, 'throttle'],
    [els.padInvertPan, 'pan'],
    [els.padInvertTilt, 'tilt'],
  ];
  for (const [checkbox, key] of invertBindings) {
    checkbox.addEventListener('change', () => {
      state.mapping.invert[key] = checkbox.checked;
      store.set('pad.mapping', state.mapping);
      pushConfig();
    });
  }

  els.padDeadzone.addEventListener('input', () => {
    state.mapping.deadzone = clamp(Number(els.padDeadzone.value) / 100, 0, 0.4);
    els.padDeadzoneVal.textContent = `${Math.round(state.mapping.deadzone * 100)}%`;
    store.set('pad.mapping', state.mapping);
  });
  els.padDeadzone.addEventListener('change', () => pushConfig());

  els.padReset.addEventListener('click', () => {
    state.mapping = JSON.parse(JSON.stringify(DEFAULT_MAPPING));
    store.set('pad.mapping', state.mapping);
    log(t('log.reset'));
    refreshPadUi();
    pushConfig();
  });

  for (const chip of els.bindChips) {
    chip.addEventListener('click', () => startCapture(chip.dataset.bind));
  }
}

function setupActions() {
  els.estopBtn.addEventListener('click', () => {
    // While a fault stands the same button is the way out.
    if (state.fault) clearFault();
    else emergencyStop();
  });
  els.clear.addEventListener('click', clearFault);
  els.faultClear.addEventListener('click', clearFault);

  for (const chip of els.lightChips) {
    chip.addEventListener('click', () => toggleLight(chip.dataset.light));
  }

  els.camConnect.addEventListener('click', () => {
    const stream = els.camAddr.value.trim();
    const snapshot = els.camSnapshot.value.trim();
    const audio = els.camAudioUrl.value.trim();
    els.settingsDialog.close();

    state.snapshotUrl = normalizeUrl(snapshot);
    const previousAudio = state.audioUrl;
    state.audioUrl = normalizeUrl(audio);
    if (state.audioUrl !== previousAudio) {
      els.audio.pause();
      els.audio.removeAttribute('src');
      state.audioPlaying = false;
      stopScope();
    }
    store.set('cam.snapshot', state.snapshotUrl);
    store.set('cam.audio', state.audioUrl);

    if (stream) linkCamera(stream);
    else {
      // Empty field means "use the rover's own forwarding", which is the
      // normal setup: the rover serves video on 8081 from any network.
      state.camUrl = '';
      store.set('cam.url', '');
      linkCamera(camStreamUrl(), false);
      pushConfig();
    }
    updateAudioState();
  });
  els.camUnlink.addEventListener('click', () => {
    els.settingsDialog.close();
    unlinkCamera();
  });
  els.camSetup.addEventListener('click', () => openSettings('camera'));

  els.snapshotBtn.addEventListener('click', takeSnapshot);
  els.audioBtn.addEventListener('click', toggleAudio);
  els.audioVolume.addEventListener('input', () => {
    els.audio.volume = Number(els.audioVolume.value) / 100;
    store.set('cam.volume', Number(els.audioVolume.value));
  });
  els.audio.addEventListener('ended', () => {
    state.audioPlaying = false;
    updateAudioState();
  });
  els.audio.addEventListener('ended', () => {
    state.audioPlaying = false;
    stopScope();
    updateAudioState();
  });
  els.audio.addEventListener('error', () => {
    if (!state.audioPlaying) return;
    state.audioPlaying = false;
    stopScope();
    updateAudioState();
    log(t('log.audioFail'), 'warn');
  });

  els.servos.forEach((slider, id) => {
    slider.addEventListener('input', () => {
      if (Number.isFinite(id)) setServo(id, Number(slider.value) / 100, { fromSlider: true });
      // Show what the rover accepted, not what the thumb asked for: while a
      // fault is latched the slider has already been snapped back.
      els.servoVals[id].textContent = String(Math.round(state.servos[id] * 100));
      renderRover();
    });
    slider.addEventListener('change', () => flushServos(true));
  });

  document.querySelectorAll('.lang').forEach((button) => {
    button.addEventListener('click', () => setLang(button.dataset.lang));
  });

  document.addEventListener('visibilitychange', () => {
    syncImgStats();
    if (document.hidden) {
      keys.clear();
      if (state.deadman.key || state.deadman.pad) {
        state.deadman.key = false;
        state.deadman.pad = false;
        if (state.status === 'online') send({ type: 'arm', armed: false });
        state.armed = false;
        renderAll();
      }
      // A background tab stops draining its socket, and the rover blocks while
      // writing telemetry to a client that does not read - which stalls its
      // control loop and cuts HTTP responses. Drop the link and come back when
      // the tab is visible again.
      if (state.ws && state.ws.readyState === WebSocket.OPEN) {
        state.suspended = true;
        state.ws.close();
      }
      return;
    }
    if (state.status === 'offline' && state.host) connect(state.host);
  });
}

function boot() {
  currentLang = detectLang();
  applyTranslations();

  setupKeyboard();
  setupSettings();
  setupActions();
  setupDebug();  setupDebugDrag();
  startSignalPlot();
  refreshPadUi();
  syncSliders();
  setupCamView();
  renderAll();

  if (state.camUrl) els.camAddr.value = state.camUrl;
  els.camSnapshot.value = state.snapshotUrl;
  els.camAudioUrl.value = state.audioUrl;
  // Empty fields mean "the camera's default address", so show that as a hint.
  els.camAddr.placeholder = autoCamUrl('stream');
  els.camSnapshot.placeholder = autoCamUrl('still');
  els.camAudioUrl.placeholder = autoCamUrl('audio');
  els.audioVolume.value = String(store.get('cam.volume', 70));
  els.audio.volume = Number(els.audioVolume.value) / 100;
  els.snapshotBtn.disabled = !camStillUrl();
  updateAudioState();
  log(t('log.ready'));
  if (state.host) connect(state.host);
  else log(t('log.noAddress'), 'warn');
  // The camera is a device of its own: link it whether or not a rover answered.
  if (!state.camLive) linkCamera(camStreamUrl(), false);

  setInterval(pollPad, 16);
  setInterval(sendDriveLoop, SEND_PERIOD_MS);
  setInterval(tickUi, UI_PERIOD_MS);
}

boot();
