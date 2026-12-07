'use strict';

/* ARTURION-X1 mission control
 * Rover link (JSON over WebSocket), telemetry, drive and manipulator input from
 * gamepad / keyboard, optional MJPEG camera and a schematic top view of the
 * rover. Without a link every number is the panel's own, and it says so.
 *
 * Control contract: the drive is only armed while the deadman input is held
 * (LB on a gamepad, Shift on the keyboard). Releasing it disarms immediately;
 * STOP latches a fault that has to be cleared before arming again.
 */

const WS_PORT = 81;
const SEND_PERIOD_MS = 40;
const UI_PERIOD_MS = 100;
const TELEMETRY_STALE_MS = 3000;
// A socket can stay "open" while nothing arrives: the rover lost the router or
// the hotspot, the laptop went to sleep. Six seconds of silence with an open
// socket is a dead link, whatever the socket thinks.
const LINK_SILENCE_MS = 6000;
const MAX_RECONNECT_ATTEMPTS = 4;
// When this page started, and whether a rover has ever answered on it. A fresh
// page is not "offline" in the alarming sense for its first seconds: the full
// link-lost notice waits for a link that worked and was lost, or for a page that
// has been trying for a while.
const BOOT_MS = Date.now();
const OFFLINE_NOTICE_MS = 8000;
let hadLink = false;

const SERVO_COUNT = 6;
const SERVO_BASE = 0;
const SERVO_SHOULDER = 1;
const SERVO_ELBOW = 2;
const SERVO_GRIPPER = 3;
const SERVO_PAN = 4;
const SERVO_TILT = 5;

// The firmware owns which channels are mounted the other way round and reports the
// table in every telemetry frame; the panel draws from it and keeps no copy. A copy
// is how the picture and the arm ended up moving in opposite directions.
function servoUnit(id) {
  const unit = state.servos[id];
  return state.servoInvert && state.servoInvert[id] ? 1 - unit : unit;
}

// Arm rates in window units per second. Slower than they were (0.55): with the arm
// assembled the joints move further for the same stick deflection, and the owner asked
// for the whole thing to be gentler - "ogranicz maksymalny ruch wszystkich plaszczyzn
// szczegolnie bazy - ma byc nieco wolniej". The base is the slowest of them because it
// swings the most mass and the widest arc: at 0.2 a full sweep takes five seconds,
// which is about what a hand can follow on a stick.
const JOINT_RATE = 0.40;      // units per second for shoulder and elbow
const BASE_RATE = 0.20;       // units per second for the turret - deliberately slower
const CAMERA_RATE = 0.55;     // units per second for camera pan/tilt
const GRIPPER_RATE = 0.9;     // units per second for the gripper
const SERVO_SEND_MS = 60;
const SERVO_EPSILON = 0.004;

const MAPPING_VERSION = 5;

const DEFAULT_MAPPING = {
  version: MAPPING_VERSION,
  deadzone: 0.14,
  // The base is the one joint a resting stick can move by accident: a cheap stick
  // that returns to 0.1 instead of 0 still passes a 14 % dead zone on its way back
  // and leaves the base creeping a degree at a time. It gets its own, wider zone
  // (the D-pad path and the slider are unaffected - both are deliberate).
  baseDeadzone: 0.22,
  axes: { steer: 0, throttle: 1, pan: 2, tilt: 3 },
  invert: { steer: false, throttle: true, pan: false, tilt: true },
  // Y is the emergency stop and B clears it: both under the right thumb, no
  // mode switch, no shoulder button. The headlights sit on the D-pad's left key
  // (the top and bottom keys step the display zoom, the horizontal pair is the
  // base while the arm is held), the horn is X and the beacon is A; every one of
  // them can be rebound in the settings like the rest.
  buttons: { deadman: 4, stop: 3, armMode: 5, lights: 14, beacon: 0, clear: 1, horn: 2 },
};

// v1 shipped B = beacon, Y = clear fault and Start = STOP.
const LEGACY_DEFAULT_BUTTONS = { deadman: 4, stop: 9, armMode: 5, lights: 0, beacon: 1, clear: 3 };
// v2 put the lights on A, the beacon on X and the horn on View/Back.
const LEGACY_V2_BUTTONS = { deadman: 4, stop: 3, armMode: 5, lights: 0, beacon: 2, clear: 1, horn: 8 };

let mappingMigrated = false;

function isLegacyDefaultButtons(buttons, legacy) {
  if (!buttons || typeof buttons !== 'object') return false;
  // A profile from an older version has exactly the old keys; one that was
  // hand-tuned differs in at least one place and is left alone.
  const keys = Object.keys(legacy);
  return keys.length === Object.keys(buttons).length && keys.every((k) => buttons[k] === legacy[k]);
}

const el = (id) => document.getElementById(id);

const els = {
  link: el('pill-link'),
  padPill: el('pill-pad'),
  statusline: el('statusline'),
  statusText: el('status-text'),
  statusEngines: el('status-engines'),
  cardDrive: el('card-drive'), cardCam: el('card-cam'), cardManip: el('card-manip'), cardRover: el('card-rover'),
  estopBtn: el('btn-estop'),
  connToast: el('conn-toast'),
  linkLost: el('link-lost'),

  stick: el('stick'), stickBase: el('stick-base'), stickDot: el('stick-dot'), stickHint: el('stick-hint'),
  valLeft: el('val-left'), valRight: el('val-right'),
  valThrottle: el('val-throttle'), valSteer: el('val-steer'),
  hornBtn: el('btn-horn'),
  debugBtn: el('btn-debug'), debugDialog: el('debug-dialog'), debugLog: el('debug-log'),
  debugStats: el('debug-stats'), debugPause: el('debug-pause'), debugClear: el('debug-clear'),
  debugCopy: el('debug-copy'), debugExport: el('debug-export'), debugClose: el('debug-close'), debugFilter: el('debug-filter'),
  debugTx: el('debug-tx'), debugRx: el('debug-rx'), debugChanges: el('debug-changes'),
  clear: el('btn-clear'),
  creditRoverFw: el('credit-fw-rover'), creditCamFw: el('credit-fw-cam'),
  // Power monitoring: three measured circuits and their own controls.
  powerGrid: el('power-grid'), powerBus: el('power-bus'), powerRange: el('power-range'),
  powerMode: el('power-mode'), cardPower: el('card-power'),
  powerPause: el('power-pause'), powerAlarm: el('power-alarm'),
  powerAlarmText: el('power-alarm-text'), powerAlarmReset: el('power-alarm-reset'),
  // Proximity: the HC-SR04 and its card. A measurement, never a brake.
  proxStatus: el('prox-status'), proxCm: el('prox-cm'), proxGauge: el('prox-gauge'),
  proxMark: el('prox-mark'), proxVerdict: el('prox-verdict'), proxSonar: el('scope-sonar'),
  proxCaption: el('cap-sonar'),
  // Air sensor (AHT20 + BMP280), present only when the module answered at boot.
  cardEnv: el('card-env'), envStatus: el('env-status'), envTemp: el('env-temp'), envHum: el('env-hum'),
  envPress: el('env-press'), envAlt: el('env-alt'), scopeEnv: el('scope-env'), envCaption: el('cap-env'),
  envP0: el('env-p0'), envP0Std: el('env-p0-std'),
  health: el('health'), healthMissing: el('health-missing'), healthRetry: el('health-retry'),
  linkLostSettings: el('link-lost-settings'),
  camState: el('cam-state'), cam: el('cam'), camCanvas: el('cam-canvas'), camEmpty: el('cam-empty'),
  camFrame: document.querySelector('.frame'),
  camEmptyTitle: el('cam-empty-title'), camSetup: el('cam-setup'),
  camAddr: el('cam-addr'), camConnect: el('cam-connect'), camUnlink: el('cam-unlink'),
  camSnapshot: el('cam-snapshot'), camAudioUrl: el('cam-audio-url'),
  snapshotBtn: el('btn-snapshot'), audioBtn: el('btn-audio'),
  camPresets: el('cam-presets'), camEffects: el('cam-effects'), camOrient: el('cam-orient'),
  camSize: el('cam-size'), camZoom: el('cam-zoom'), camStream: el('cam-stream'),
  camBrightness: el('cam-brightness'), camContrast: el('cam-contrast'),
  camSaturation: el('cam-saturation'), camSharpness: el('cam-sharpness'),
  valCamBrightness: el('val-cam-brightness'), valCamContrast: el('val-cam-contrast'),
  valCamSaturation: el('val-cam-saturation'), valCamSharpness: el('val-cam-sharpness'),
  audioVolume: el('audio-volume'), valAudioVolume: el('val-audio-volume'), audio: el('cam-audio'),
  hudTime: el('hud-time'),
  hudCam: el('hud-cam'),
  hudLabel: el('hud-label'),
  hudBat: el('hud-bat'),
  hudBatText: el('hud-bat-text'),
  scope: el('cam-scope'), scopeImage: el('scope-image'), scopeFft: el('scope-fft'), scopeOsc: el('scope-osc'),
  cutHigh: el('cut-high'), cutLow: el('cut-low'),
  audioGainMode: el('audio-gain-mode'), audioFilter: el('audio-filter'),
  audioGain: el('audio-gain'), valAudioGain: el('val-audio-gain'),
  audioCutoff: el('audio-cutoff'), valAudioCutoff: el('val-audio-cutoff'),
  audioWidth: el('audio-width'), valAudioWidth: el('val-audio-width'), rowAudioWidth: el('row-audio-width'),
  imgScope: el('img-scope'), scopeHist: el('scope-hist'), scopeMotion: el('scope-motion'),
  capHist: el('cap-hist'), capMotion: el('cap-motion'),
  scopeSignal: el('scope-signal'), sigRover: el('sig-rover'), sigCam: el('sig-cam'),
  configState: el('config-state'),
  telemSource: el('telemetry-source'),
  tIp: el('t-ip'), tSsid: el('t-ssid'), tRssi: el('t-rssi'), tHeap: el('t-heap'),
  tFs: el('t-fs'), tCpu: el('t-cpu'), tTemp: el('t-temp'),
  tClients: el('t-clients'), tVolt: el('t-volt'), rowVolt: el('row-volt'),
  tFw: el('t-fw'), tUptime: el('t-uptime'),
  unitMainChip: el('unit-main-chip'),
  camTeleChip: el('cam-tele-chip'),
  cIp: el('c-ip'), cSsid: el('c-ssid'), cRssi: el('c-rssi'), cUptime: el('c-uptime'),
  cHeap: el('c-heap'), cPsram: el('c-psram'), cTemp: el('c-temp'), cFw: el('c-fw'),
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
  takeover: el('takeover'), takeoverName: el('takeover-name'),
  takeoverClaim: el('takeover-claim'), takeoverStop: el('takeover-stop'),
  panelName: el('panel-name'),
  roverHost: el('rover-host'), roverDetected: el('rover-detected'),
  roverConnect: el('rover-connect'), roverAutodetect: el('rover-autodetect'),
  padDevice: el('pad-device'), padNote: el('pad-note'),
  padAxes: el('pad-axes'), padButtons: el('pad-buttons'),
  padSteerAxis: el('pad-steer-axis'), padThrottleAxis: el('pad-throttle-axis'),
  padPanAxis: el('pad-pan-axis'), padTiltAxis: el('pad-tilt-axis'),
  padInvertSteer: el('pad-invert-steer'), padInvertThrottle: el('pad-invert-throttle'),
  padInvertPan: el('pad-invert-pan'), padInvertTilt: el('pad-invert-tilt'),
  padDeadzone: el('pad-deadzone'), padDeadzoneVal: el('pad-deadzone-val'),
  padBaseDeadzone: el('pad-base-deadzone'), padBaseDeadzoneVal: el('pad-base-deadzone-val'),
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
  mappingMigrated = false;
  if (!raw || typeof raw !== 'object') return JSON.parse(JSON.stringify(DEFAULT_MAPPING));
  // Axis binding v4, dictated by the operator with the pad in his hands on
  // 2026-12-05: axis 0 base left/right, axis 1 elbow, axis 2 unused, axis 3 bark.
  // An older profile cannot be trusted to mean the same thing, so it is replaced
  // whole rather than merged - a stale axis is exactly what made the right stick
  // look like two elbows.
  //
  // v5 moved the headlights from the D-pad's top key to its left one, because the
  // top and bottom keys now step the display zoom. A v4 profile is merged like a
  // current one, so a pad that was tuned by hand keeps its tuning; only a lights
  // binding that still sits on the old default is moved.
  const version = raw.version === 4 ? MAPPING_VERSION : raw.version;
  if (version !== MAPPING_VERSION) {
    mappingMigrated = true;
    return JSON.parse(JSON.stringify(DEFAULT_MAPPING));
  }

  let buttons = { ...DEFAULT_MAPPING.buttons, ...(raw.buttons || {}) };
  if (raw.version === 4 && buttons.lights === 12) {
    buttons.lights = 14;
    mappingMigrated = true;
  }
  // A stored mapping that still carries a factory set is upgraded to the current
  // one; a hand-tuned mapping keeps whatever the operator chose.
  if (!raw.version && isLegacyDefaultButtons(raw.buttons, LEGACY_DEFAULT_BUTTONS)) {
    buttons = { ...DEFAULT_MAPPING.buttons };
    mappingMigrated = true;
  } else if (raw.version === 2 && isLegacyDefaultButtons(raw.buttons, LEGACY_V2_BUTTONS)) {
    buttons = { ...DEFAULT_MAPPING.buttons };
    mappingMigrated = true;
  }

  return {
    version: MAPPING_VERSION,
    deadzone: Number.isFinite(raw.deadzone) ? raw.deadzone : DEFAULT_MAPPING.deadzone,
    baseDeadzone: Number.isFinite(raw.baseDeadzone) ? raw.baseDeadzone : DEFAULT_MAPPING.baseDeadzone,
    axes: sanitiseAxes({ ...DEFAULT_MAPPING.axes, ...(raw.axes || {}) }),
    invert: { ...DEFAULT_MAPPING.invert, ...(raw.invert || {}) },
    buttons,
  };
}

// A stored profile can bind two roles to one physical axis - the right stick then
// looks as if up/down and left/right did the same thing, because they do: both
// roles read the same number. No pad works that way on purpose, so the duplicate
// is put back to the default rather than trusted.
function sanitiseAxes(axes) {
  const seen = new Set();
  const out = { ...axes };
  for (const role of Object.keys(DEFAULT_MAPPING.axes)) {
    const value = out[role];
    if (!Number.isInteger(value) || value < 0 || seen.has(value)) {
      out[role] = DEFAULT_MAPPING.axes[role];
      mappingMigrated = true;
    }
    seen.add(out[role]);
  }
  return out;
}

function loadMapping() {
  const mapping = loadMappingFrom(store.get('pad.mapping', null));
  if (mappingMigrated) store.set('pad.mapping', mapping);
  return mapping;
}

// The module is mounted so that the sensor's raw picture is mirrored, and one
// horizontal reversal is all it takes to put the world back the right way round.
// These are therefore the *normal* values, not a modification, and both
// orientation chips stay dark while they are in force. Measured by the operator,
// 2026-12-05: at the old pair he had to click `Lustro` and `Do góry nogami` to get
// a right-way-round picture - the panel had been compensating the wrong axis.
// Declared up here because `state` asks camViewDefaults() for its starting view
// while this file is still being evaluated: a `const` further down would still be
// in its temporal dead zone and the panel would die on load.
const CAM_MOUNTED = { mirror: 1, flip: 0 };

const state = {
  ws: null,
  host: store.get('rover.host', '') || autoHost(),
  status: 'offline',
  claimed: false,
  claimRetryMs: 0,
  passive: false,         // another panel holds control: this one only watches
  controlHolder: null,    // { name, ip } of that panel, for the notice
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
  deadman: { pad: false, key: false, pointer: false },
  disarmTimer: null,
  padStick: { t: 0, s: 0 },
  healthOk: true,
  padVector: { t: 0, s: 0 },
  lights: { front: false, rear: false, beacon: false },
  input: { t: 0, s: 0, source: 'none' },
  servos: [0.5, 0.5, 0.5, 0.5, 0.5, 0.5],
  servoSent: [0.5, 0.5, 0.5, 0.5, 0.5, 0.5],
  lastServoSendMs: 0,
  servosHeld: true,
  camUrl: store.get('cam.url', '') || '',
  camAuto: null,          // stream size the panel lowered itself to, or null
  snapshotUrl: store.get('cam.snapshot', '') || '',
  audioUrl: store.get('cam.audio', '') || '',
  camSrc: '',
  camHost: '',
  camWanted: false,       // a camera should be on screen (auto or typed)
  camView: camViewDefaults(),
  camViewFromConfig: false,
  camTele: null,          // last /status from the camera, for language switches
  creditFw: { rover: '', cam: '' },   // firmware versions shown in the footer
  audioPlaying: false,
  // Sound is on by default: the panel takes the microphone as soon as the
  // camera is live, and the button remembers an operator who turned it off.
  audioWanted: store.get('cam.audioOn', true) !== false,
  audioFailures: 0,
  camLive: false,
  seq: 0,
  lastDriveMs: 0,
  lastLiveMs: 0,
};

const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
const applyDeadzone = (v, dz) => (Math.abs(v) < dz ? 0 : (v - Math.sign(v) * dz) / (1 - dz));
const pct = (v) => `${Math.round(v * 100)}%`;
const signed = (v) => `${v > 0 ? '+' : ''}${Math.round(v * 100)}%`;

// The camera is a device of its own on the same network as the rover, so the
// panel addresses it by name — the same name resolves at home and on the phone
// hotspot, because both the rover and the camera are plain clients. Anything
// typed into the camera settings overrides it.
const CAM_HOST_NAME = 'arturion-x1-cam01.local';

// A name that resolved once is slower and less reliable than the address it resolved
// to: every new socket - and the stream opens one, the plots another, /status a third -
// asks mDNS again, and on a weak link an mDNS lookup that times out looks exactly like
// a camera that went away. So the first answer from /status is remembered and tried
// before the name, for this session only: an address can go stale after a router
// reboot, a name cannot.
let camKnownIp = '';

function camHostUrls(host) {
  const proto = location.protocol === 'https:' ? 'https:' : 'http:';
  return {
    host,
    stream: `${proto}//${host}:81/stream`,
    still: `${proto}//${host}/capture`,
    audio: `${proto}//${host}:82/audio.wav`,
    pages: `${proto}//${host}`,
  };
}

function camCandidateUrls() {
  const list = [];
  if (camKnownIp) list.push(camHostUrls(camKnownIp));
  list.push(camHostUrls(CAM_HOST_NAME));
  return list;
}

function autoCamUrl(kind) {
  if (state.camHost) {
    const pick = camCandidateUrls().find((c) => c.host === state.camHost) || camCandidateUrls()[0];
    return pick[kind];
  }
  return camCandidateUrls()[0][kind];
}

const camStreamUrl = () => state.camUrl || autoCamUrl('stream');
const camAudioUrl = () => state.audioUrl || autoCamUrl('audio');

// Short pan/tilt readout: it sits in the corner of the video and inside every
// saved snapshot, so it has to stay one line.
function cameraPoseText() {
  return `${t('cam.posePan', { value: signedDeg(state.servos[SERVO_PAN]) })}`
    + ` · ${t('cam.poseTilt', { value: signedDeg(state.servos[SERVO_TILT], true) })}`;
}

// The camera axes are commanded as a normalised position, and the readout says what
// that means in the unit an operator thinks in: -90..+90 degrees, with 0 in the
// middle of the travel. It is the commanded range and not a measured mechanical
// angle - nobody has put a protractor on this bracket - so the numbers are never
// dressed up as a measurement, and the drawings use the same scale so the picture
// and the label always agree.
//
// Tilt is flipped: the camera hangs nose-down on its bracket, so a servo move that
// lifts the lens reads as a downward tilt on the picture. The sign is inverted here,
// once, so the number says what the operator sees rather than what the servo did.
function signedDeg(value, inverted = false) {
  const deg = Math.round((value - 0.5) * 180) * (inverted ? -1 : 1);
  return deg > 0 ? `+${deg}` : `${deg}`;
}

/* ------------------------------------------------------------------- zoom */

// The display zoom is the panel's own: the frame arrives at one size and the
// canvas takes the middle 1/1, 1/2 or 1/4 of it and scales it back up. Nothing
// is asked of the camera, so it works on this sensor (which does not survive
// cropping its own window). What it cannot do is invent detail that was never
// sent, which is why the ceiling is 4x: at 320x240 that is already only 80x60
// real pixels, and 8x would be a 40x30 mosaic.
const ZOOM_STEPS = [1, 2, 4];

// Anything that is not one of the steps (an older saved profile says 3) snaps to
// the nearest one, so a chip is always lit and the crop always matches the chip.
function nearestZoom(value) {
  return ZOOM_STEPS.reduce(
    (best, step) => (Math.abs(step - value) < Math.abs(best - value) ? step : best),
    1,
  );
}

function displayZoom() {
  return nearestZoom(Number(state.camView.zoom) || 1);
}

// One place that changes the display zoom, so a pad press and a chip click can
// never drift apart: the value is snapped to a step, drawn and stored. Nothing is
// sent to the camera - the zoom is the panel's own crop of the frame it has.
function setZoom(step) {
  const value = nearestZoom(step);
  if (value === displayZoom()) return false;
  state.camView.zoom = value;
  renderCamView();
  store.set('cam.view', state.camView);
  pushConfig();
  log(t('log.camZoom', { zoom: value }));
  return true;
}

// The D-pad steps through ZOOM_STEPS in the order the chips are drawn, and stops
// at both ends instead of wrapping: a press that does nothing is better than a
// picture that jumps from 4x to 1x under a child's thumb.
function stepZoom(direction) {
  const current = ZOOM_STEPS.indexOf(displayZoom());
  const next = clamp(current + direction, 0, ZOOM_STEPS.length - 1);
  return setZoom(ZOOM_STEPS[next]);
}

// The centre window of a w×h picture for the current display zoom.
function zoomWindow(w, h) {
  const zoom = displayZoom();
  if (zoom <= 1.001) return { sx: 0, sy: 0, sw: w, sh: h };
  const sw = Math.max(1, Math.round(w / zoom));
  const sh = Math.max(1, Math.round(h / zoom));
  return { sx: Math.round((w - sw) / 2), sy: Math.round((h - sh) / 2), sw, sh };
}

// The one line that goes on the picture and into every snapshot. The zoom rides
// along only when there is one, because at 1x it would just be noise.
function camLabelText() {
  const zoom = displayZoom();
  return zoom > 1.001 ? `CAM-01 · MJPEG · ${zoom}×` : 'CAM-01 · MJPEG';
}

function renderCamLabel() {
  if (els.hudLabel) els.hudLabel.textContent = camLabelText();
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
let reconnectSlow = false;   // settled into the slow retry beat
let hostFellBack = false;    // already tried the address this page was loaded from
let linkCheck = null;        // silent-socket watchdog

// A rover on DHCP gets a new address whenever its lease changes (2026-12-03:
// an address saved months ago, answering at a different one today). The name it
// advertises over mDNS survives that, so a saved IP that has never answered on
// this page falls back to it instead of sitting on a dead address.
const MDNS_NAME = 'arturion-x1.local';
const MDNS_RETRY_MS = 45000;
let sessionOnline = false;   // a telemetry frame arrived on the current host
let mdnsTriedMs = 0;

function isRawIp(host) {
  return /^\d{1,3}(\.\d{1,3}){3}$/.test(host || '');
}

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
const STATUS_PATH = '/api/status';

// The panel is served by the rover itself, so a relative path always reaches the
// machine that owns these files — and it has to be relative: the moment the saved
// address falls back to the mDNS name (see MDNS_NAME) an absolute URL becomes a
// cross-origin request, and the rover answers without CORS headers, so the browser
// blocks it and the settings card quietly stops working (seen in the console on
// 2026-12-04: "Access to fetch at 'http://arturion-x1.local/api/config' from origin
// 'http://192.168.1.50' has been blocked by CORS policy").
function roverHttpBase() {
  return location.protocol === 'file:' ? `http://${state.host}` : '';
}

function configUrl() {
  return state.host ? `${roverHttpBase()}${CONFIG_PATH}` : '';
}

function statusUrl() {
  return state.host ? `${roverHttpBase()}${STATUS_PATH}` : '';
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
    // The rover may still be holding a factory profile from an older numbering:
    // store the upgraded one back so the next device starts already correct.
    if (mappingMigrated) pushConfig(300);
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
  if (cfg.env && Number.isFinite(Number(cfg.env.p0)) && Number(cfg.env.p0) > 0) {
    setEnvReference(Number(cfg.env.p0), { push: false });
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
      env: { p0: envView.p0 },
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

// A dropped link is a thing a child fixes by walking back towards the rover or
// by switching the rover off and on again, and that can take a minute. So the
// panel never stops trying: after a few quick attempts it settles into a slow
// beat and says so once, instead of giving up and leaving a dead page.
function scheduleReconnect() {
  if (reconnectTimer || !state.host) return;
  const slow = reconnectAttempt >= MAX_RECONNECT_ATTEMPTS;
  if (slow && !reconnectSlow) {
    reconnectSlow = true;
    log(t('log.notReachable'), 'warn');
  }
  const delay = slow ? 10000 : Math.min(10000, 1500 * Math.pow(1.6, reconnectAttempt));
  reconnectAttempt += 1;
  reconnectTimer = setTimeout(() => {
    reconnectTimer = null;
    if (state.status === 'offline' && state.host && !document.hidden) {
      connect(state.host);
    } else if (state.status === 'offline') {
      scheduleReconnect();
    }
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
  // A fresh address starts unproven: until a telemetry frame arrives the panel
  // cannot tell a rover from a dead lease.
  sessionOnline = false;
  // The silence watchdog measures from here, not from the last frame: a fresh
  // socket gets its six seconds to prove itself before it is torn down again.
  state.lastTelemetryMs = Date.now();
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
    reconnectSlow = false;
    // A socket that opened is not a rover that answers. The panel goes online
    // when a telemetry frame arrives, not when the handshake succeeds: on a weak
    // link the handshake wins long before the first frame does, and claiming the
    // link was up there is what made the offline frame flash on and off.
    state.status = 'connecting';
    state.lastTelemetryMs = Date.now();
    // The rover hands control to the newest panel, so this claim both introduces
    // the panel by name and proves it is here.
    send({ type: 'claim', name: panelName() });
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
    state.deadman.pointer = false;
    // A socket we closed ourselves because the tab went away is not a fault.
    const suspended = state.suspended;
    state.suspended = false;
    if (state.status !== 'offline' && !suspended) log(t('log.linkLost'), 'bad');
    if (state.status !== 'offline' && suspended) log(t('log.suspended'), 'warn');
    state.status = 'offline';
    // With no link there is nobody to be locked out by, so the notice goes and
    // the camera comes back: a panel in simulation still shows the picture.
    dropPassive();
    if (state.camWanted && !state.camLive) resumeCamera();
    holdServos();
    renderAll();
    syncImgStats();
    if (!suspended) {
      // The panel is served by a rover, so the address it was loaded from is a
      // rover by definition. A saved address that disagrees is almost always a
      // stale lease (2026-12-03: an address saved in the browser, the rover
      // answering at another) - try the page's own host once before settling
      // into the offline frame.
      const own = autoHost();
      if (!hostFellBack && own && own !== state.host) {
        hostFellBack = true;
        log(t('log.hostFallback', { saved: state.host, host: own }), 'warn');
        connect(own);
        return;
      }
      // Nothing ever answered on this address: it is a stale lease, not a link
      // that dropped. Ask the name instead of the number.
      if (!sessionOnline && isRawIp(state.host) && Date.now() - mdnsTriedMs > MDNS_RETRY_MS) {
        mdnsTriedMs = Date.now();
        log(t('log.hostFallbackMdns', { saved: state.host, host: MDNS_NAME }), 'warn');
        connect(MDNS_NAME);
        return;
      }
      scheduleReconnect();
    }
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
const WIRE_FLUSH_MS = 120; // one row batch per frame interval, not one per message

// The raw line of every rendered row, kept beside the node instead of inside a
// data attribute: expanding and collapsing a row needs the original text again.
const rowRaw = new WeakMap();
const wireQueue = [];
let wireFlushTimer = 0;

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
  servo: 'one servo target, ramped on the rover (future: pid block)',
  servo_cfg: 'how fast a joint may travel towards its target',
  pid: 'reserved: per-servo PID gains',
  light: 'lamp states',
  sound: 'horn and LB/RB warning request (hold-to-sound)',
  power: 'reset peaks, energy or a latched overload',
  drive_cfg: 'inversion, slew, duty ceiling, bridge mode',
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
  // A closed debug window costs nothing. Building a row here means a dozen DOM
  // elements, a clock format and a scroll measurement — at 10–35 frames a second
  // that is real work for a window nobody is looking at. The ring buffer above
  // keeps every frame either way, and opening the dialog re-renders the log.
  if (!els.debugDialog || !els.debugDialog.open) return;
  if (wire.paused) {
    wire.pending += 1;
    wireRenderStats();
    return;
  }
  // Rows are built in one batch per frame interval, not one DOM burst per
  // message: ten messages in a 100 ms window used to mean ten layouts.
  wireQueue.push(frame);
  if (wireQueue.length > WIRE_ROWS) wireQueue.splice(0, wireQueue.length - WIRE_ROWS);
  if (!wireFlushTimer) wireFlushTimer = setTimeout(wireFlush, WIRE_FLUSH_MS);
}

function wireFlush() {
  wireFlushTimer = 0;
  if (!els.debugLog || !wireQueue.length) return;
  const batch = wireQueue.splice(0, wireQueue.length);
  // One layout read before the writes, one scroll write after them.
  const atBottom = els.debugLog.scrollTop + els.debugLog.clientHeight >= els.debugLog.scrollHeight - 24;
  const fragment = document.createDocumentFragment();
  for (const frame of batch) {
    const signature = wireSignature(frame);
    if (wire.onlyChanges && signature === wire.lastSignature && wire.lastRow) {
      frame.repeats = Number(wire.lastRow.dataset.repeats || 1) + 1;
      wire.lastRow.dataset.repeats = String(frame.repeats);
      const size = wire.lastRow.querySelector('.dbg-size');
      if (size) size.textContent = `×${frame.repeats}`;
      continue;
    }
    const row = wireRow(frame);
    wire.lastSignature = signature;
    wire.lastRow = row;
    fragment.append(row);
  }
  els.debugLog.append(fragment);
  while (els.debugLog.children.length > WIRE_ROWS) els.debugLog.firstElementChild.remove();
  if (atBottom) els.debugLog.scrollTop = els.debugLog.scrollHeight;
  wireRenderStats();
}

// One listener for the whole list instead of one per row: three hundred rows used
// to mean three hundred closures, thrown away and rebuilt on every re-render.
function wireRowClick(event) {
  const row = event.target instanceof Element ? event.target.closest('.dbg-row') : null;
  if (!row) return;
  const body = row.querySelector('.dbg-body');
  if (!body) return;
  row.classList.toggle('open');
  if (row.classList.contains('open')) {
    try {
      body.textContent = JSON.stringify(JSON.parse(body.textContent), null, 2);
    } catch {
      /* not JSON: leave the raw line as it is */
    }
  } else {
    body.textContent = rowRaw.get(row) || body.textContent;
  }
}

function wireRow(frame) {
  const row = document.createElement('li');
  row.className = 'dbg-row';
  row.dataset.dir = frame.dir;
  row.dataset.type = frame.type;
  row.dataset.repeats = String(frame.repeats);

  const time = document.createElement('time');
  time.textContent = wireClock(frame.at);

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
  rowRaw.set(row, frame.raw);
  return row;
}

// HH:MM:SS.mmm without toLocaleTimeString: this runs for every row, and ICU
// formatting costs more than the row itself.
function wireClock(date) {
  const p = (value, width = 2) => String(value).padStart(width, '0');
  return `${p(date.getHours())}:${p(date.getMinutes())}:${p(date.getSeconds())}.${p(date.getMilliseconds(), 3)}`;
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
      raw: rowRaw.get(row) || '',
    });
  }
}

function wireClear() {
  wire.frames.length = 0;
  wire.dropped = 0;
  wire.pending = 0;
  wire.lastRow = null;
  wire.lastSignature = '';
  wireQueue.length = 0;
  if (wireFlushTimer) {
    clearTimeout(wireFlushTimer);
    wireFlushTimer = 0;
  }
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
  wireQueue.length = 0;
  if (wireFlushTimer) {
    clearTimeout(wireFlushTimer);
    wireFlushTimer = 0;
  }
  for (const frame of wire.frames) wireAppend(frame);
  wireFlush();   // one batch, one layout
  els.debugLog.scrollTop = els.debugLog.scrollHeight;
  wireRenderStats();
}

function setupDebug() {
  if (!els.debugBtn || !els.debugDialog) return;
  renderDebugLabels();
  wireRenderStats();
  els.debugLog.addEventListener('click', wireRowClick);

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
    case 'telemetry': {
      // How late this frame is has to be measured before the stamp moves.
      const lateBy = state.lastTelemetryMs ? Date.now() - state.lastTelemetryMs : 0;
      state.lastTelemetryMs = Date.now();
      sessionOnline = true;
      applyTelemetry(msg, lateBy);
      break;
    }
    case 'hello':
      if (msg.fw) els.tFw.textContent = msg.fw;
      log(t('log.fw', { fw: msg.fw || '?' }));
      // How the rover last restarted. "brownout" during a drive is a power
      // problem, "panic" or a watchdog is a firmware one - and from the panel
      // alone an unexplained reboot looks like a lost link.
      if (msg.reset && msg.reset !== 'power-on') log(t('log.bootReason', { reason: msg.reset }), 'warn');
      break;
    case 'claimed':
      if (!state.claimed) log(t('log.claimed'));
      state.claimed = true;
      state.claimRetryMs = 0;
      setPassive(false);
      break;
    case 'owner':
      // Someone else took the sticks: from now on this panel only watches.
      setPassive(true, { name: msg.name || '', ip: msg.ip || '' });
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
    case 'disarmed':
      // The rover stopped the wheels without latching a fault: a dropped
      // control link, a stale deadman. Nothing to clear, hold the deadman and
      // drive on.
      state.armed = false;
      state.deadman.pad = false;
      state.deadman.key = false;
      state.deadman.pointer = false;
      log(t('log.released', { reason: faultReason(msg.reason || '') }), 'warn');
      renderAll();
      break;
    case 'error':
      log(t('log.roverSays', { message: msg.message }), 'warn');
      if (msg.message === 'not the control owner') {
        state.claimed = false;
        state.claimRetryMs = Date.now() + 4000;
      }
      // The rover refuses what it is not armed for. Finding that out from a
      // reply is late enough: stop pushing at once instead of waiting for the
      // next telemetry frame, which is exactly the frame a congested link is
      // late with. A queue of refused frames is how a weak link is made worse.
      applyRefusal(msg.message);
      break;
    default:
      break;
  }
}

/* ------------------------------------------------------------- control owner */

// The rover gives the sticks to the newest panel, so a second phone on the same
// rover is a real possibility. This panel then turns into a spectator: shown a
// full-page notice naming who drives, and silent on every channel that costs
// the link something (camera polls, stills, the video stream, the sound). The
// WebSocket stays open — the rover pushes, and a takeover has to reach us the
// moment it happens.
function setPassive(on, holder) {
  const next = !!on;
  if (next && holder) state.controlHolder = holder;
  if (state.passive === next) {
    // Same state: only the owner's name may have arrived since, and the notice
    // is refreshed once instead of on every telemetry frame.
    if (next && els.takeoverName && els.takeoverName.textContent !== holderLabel(state.controlHolder)) {
      renderTakeover();
    }
    return;
  }
  state.passive = next;
  if (next) {
    state.controlHolder = holder || state.controlHolder;
    // Losing control also means not being the owner any more: without this the
    // panel keeps believing it holds the sticks and never refreshes the name of
    // the one that took them.
    state.claimed = false;
    // Nothing may be held from a panel that no longer drives.
    state.deadman.pad = false;
    state.deadman.key = false;
    state.deadman.pointer = false;
    state.armed = false;
    state.padVector = { t: 0, s: 0 };
    state.input = { t: 0, s: 0, source: 'none' };
    suspendCamera();
    if (state.audioPlaying) stopAudio();
    clearInterval(camTeleTimer);
    camTeleTimer = 0;
    stopImgStats();
    log(t('log.controlTaken', { who: holderLabel(state.controlHolder) }), 'warn');
  } else {
    state.controlHolder = null;
    startCamTelemetry();
    syncImgStats();
    resumeCamera();
    log(t('log.controlMine'));
  }
  renderTakeover();
  renderAll();
}

function holderLabel(holder) {
  if (!holder) return '—';
  const name = (holder.name || '').trim();
  const ip = (holder.ip || '').trim();
  if (name && ip) return `${name} · ${ip}`;
  return name || ip || '—';
}

// Drops the notice without starting anything: used when the link itself is
// gone, because then there is no other panel to defer to.
function dropPassive() {
  if (!state.passive) return;
  state.passive = false;
  state.controlHolder = null;
  renderTakeover();
}

function renderTakeover() {
  if (!els.takeover) return;
  const wasHidden = els.takeover.hidden;
  els.takeover.hidden = !state.passive;
  document.body.dataset.passive = state.passive ? 'true' : 'false';
  if (state.passive) {
    els.takeoverName.textContent = holderLabel(state.controlHolder);
    if (wasHidden && els.takeoverClaim) els.takeoverClaim.focus();
  }
}

// The camera and the microphone accept one viewer each, so a panel that is only
// watching has to let go of them: otherwise the panel that does have control
// sits behind "kamera nie odpowiada" and the spectator stole it.
function suspendCamera() {
  clearTimeout(camTimer);
  clearTimeout(camRetryTimer);
  camRetryTimer = null;
  camRetryDelay = CAM_RETRY_MIN_MS;
  streamStop();
  setCamLive(false);
  els.cam.onload = null;
  els.cam.onerror = null;
  els.cam.removeAttribute('src');
  els.cam.hidden = true;
  els.camCanvas.hidden = true;
  els.camEmpty.hidden = false;
  els.camEmptyTitle.textContent = t('cam.emptyTitle');
  els.camState.textContent = t('cam.passive');
  els.camState.removeAttribute('data-i18n');
  syncImgStats();
}

function resumeCamera() {
  if (!state.camWanted) return;
  const url = state.camSrc || camStreamUrl();
  if (url) linkCamera(url, false);
}

function stopAudio() {
  els.audio.pause();
  stopPump();
  state.audioPlaying = false;
  stopScope();
  updateAudioState();
}

// The name this panel shows to the others. A browser cannot read the machine's
// hostname, so the settings field wins and a browser/OS guess is the fallback.
function panelNameGuess() {
  const ua = navigator.userAgent || '';
  const os = /Windows/i.test(ua) ? 'Windows'
    : /Android/i.test(ua) ? 'Android'
      : /iPhone|iPad|iPod/i.test(ua) ? 'iOS'
        : /Mac OS X/i.test(ua) ? 'macOS'
          : /Linux/i.test(ua) ? 'Linux' : '';
  const br = /Edg\//.test(ua) ? 'Edge'
    : /OPR\//.test(ua) ? 'Opera'
      : /Firefox\//.test(ua) ? 'Firefox'
        : /Chrome\//.test(ua) ? 'Chrome'
          : /Safari\//.test(ua) ? 'Safari' : '';
  if (br && os) return `${br} · ${os}`;
  return br || os || 'panel';
}

function panelName() {
  const custom = String(store.get('panel.name', '') || '').trim();
  return (custom || panelNameGuess()).slice(0, 32);
}

function claimControl() {
  if (state.status !== 'online') {
    log(t('log.claimOffline'), 'warn');
    return;
  }
  send({ type: 'claim', name: panelName() });
  log(t('log.claimSent'));
}

/* ------------------------------------------------------- video vs control
 * The stream is by far the largest thing on the radio, and the rover's telemetry
 * shares it. Measured on this rover: 800x600 at 12 fps (~230 kB/s) took the
 * control channel down to a fraction of its rate while 320x240 kept it healthy.
 * So the panel watches how late telemetry arrives and steps the picture down one
 * size when the control link is being starved, then gives the size back after a
 * minute of clean frames. The operator's own choice is never overwritten: it is
 * stored apart and restored, and a click on a size chip clears the step-down.
 */

const LINK_WATCH_MS = 10000;      // the window the gaps are counted in
const LINK_LATE_MS = 600;         // a frame this late is a late frame
const LINK_LATE_LIMIT = 3;        // this many late frames in the window is a starved link
const LINK_CLEAN_MS = 60000;      // this long without a late frame gives a step back

const linkWatch = { gaps: [], cleanSinceMs: 0 };

function noteTelemetryGap(gapMs) {
  const now = Date.now();
  linkWatch.gaps.push({ at: now, gap: gapMs });
  while (linkWatch.gaps.length && now - linkWatch.gaps[0].at > LINK_WATCH_MS) linkWatch.gaps.shift();
}

function watchLinkBudget(now) {
  const late = linkWatch.gaps.filter((entry) => entry.gap >= LINK_LATE_MS).length;
  const step = state.camAuto === null ? Number(state.camView.size) : state.camAuto;
  if (!Number.isFinite(step)) return;
  if (late >= LINK_LATE_LIMIT && step > 0) {
    state.camAuto = step - 1;
    linkWatch.gaps.length = 0;   // count again from scratch, one step per decision
    linkWatch.cleanSinceMs = now;
    renderCamView();
    applyStreamSize(state.camAuto);
    log(t('log.camSizeAuto', { size: t(`camview.size${state.camAuto}`) }), 'warn');
    return;
  }
  if (state.camAuto !== null && late === 0) {
    if (!linkWatch.cleanSinceMs) linkWatch.cleanSinceMs = now;
    else if (now - linkWatch.cleanSinceMs >= LINK_CLEAN_MS) {
      state.camAuto = null;
      renderCamView();
      applyStreamSize(effectiveStreamSize());
      log(t('log.camSizeBack', { size: t(`camview.size${effectiveStreamSize()}`) }));
    }
  } else {
    linkWatch.cleanSinceMs = 0;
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

function applyTelemetry(tm, lateBy = 0) {
  // A frame that arrives on a link that was down is a reconnection, and it is the
  // one moment the panel must not trust its own numbers: the arm has been sitting
  // where the rover left it, so the rover's targets are read back and adopted
  // instead of the panel snapping the joints to whatever it remembered.
  const first = state.telemetry === null || state.status !== 'online';
  if (state.status !== 'online') {
    // The first frame is what makes a link: until it arrives the numbers on
    // screen are the panel's own, and the toast says so.
    state.status = 'online';
    hadLink = true;
    log(t('log.linkOk'));
  }
  // How late telemetry is arriving is the panel's only honest measure of what
  // the video is costing the control channel.
  if (lateBy > 0 && lateBy < LINK_SILENCE_MS) noteTelemetryGap(lateBy);
  state.telemetry = tm;
  if (tm.servo && Array.isArray(tm.servo.invert)) state.servoInvert = tm.servo.invert;
  applyHealth(tm.health);
  state.armed = !!tm.armed;
  state.fault = tm.fault || '';
  state.lights = tm.lights || state.lights;

  if (first && Array.isArray(tm.servos) && tm.servos.length === SERVO_COUNT) {
    // Adopt the rover's positions on every (re)connect, so neither a reload nor a
    // dropped link resets the arm to the panel's own idea of where it is.
    state.servos = tm.servos.map((v) => clamp(Number(v) || 0, 0, 1));
    state.servoSent = state.servos.slice();
    armTouched.fill(false);
    syncSliders();
  }

  // What the motors are actually doing, as a pair of numbers under the stick.
  els.valLeft.textContent = signed(tm.left || 0);
  els.valRight.textContent = signed(tm.right || 0);
  // Gaz and Skręt belong to whoever holds the sticks, so they come from the
  // input picture rather than from the rover's own duty.
  renderStick();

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
  setCreditFw('rover', tm.fw);

  els.telemSource.textContent = t('tele.live');
  if (els.unitMainChip && tm.mode) els.unitMainChip.textContent = tm.mode;
  // The rover names the panel that holds the sticks. If it is not us, this one
  // is a spectator — decided here too, so a panel that was already open when
  // another took over still learns about it even if it missed the notice.
  if (Number.isFinite(Number(tm.control)) && Number(tm.control) >= 0 && !state.claimed) {
    setPassive(true, { name: tm.controlName || '', ip: tm.controlIp || '' });
  }
  applyPowerTelemetry(tm.power);
  applyEnv(tm.env);
  applySonar(tm.sonar);
  applyBuzzer(tm.buzzer);
  renderAll();
}

/* ------------------------------------------------------ camera telemetry */

// The camera is a separate machine: the rover never sees its numbers, so the
// panel asks the camera's own /status directly. Two seconds is plenty for
// reading; anything faster only spends radio time the video wants.
const CAM_STATUS_PERIOD_MS = 2000;
const CAM_STATUS_TIMEOUT_MS = 4000;

function camTelemetryDash() {
  // Dropping the last reading is what breaks the camera line in the signal
  // plot: no data, no line, rather than a straight slope that never happened.
  // The picture numbers (fps, frame size, timings, mic level, slot) stay in the
  // camera's own /status for debugging; the panel keeps the rows a child can
  // make sense of: where it is, how strong the link is, how much memory is left.
  state.camTele = null;
  for (const key of ['cIp', 'cSsid', 'cRssi', 'cUptime', 'cHeap', 'cPsram', 'cTemp', 'cFw']) {
    if (els[key]) els[key].textContent = '—';
  }
  if (els.camTeleChip) {
    els.camTeleChip.textContent = t('cam.offline');
    els.camTeleChip.className = 'readouts-chip off';
  }
  if (els.camStream) els.camStream.textContent = '—';
  renderCamView();
}

function megaText(free, total) {
  const f = Number(free);
  const t2 = Number(total);
  if (!Number.isFinite(f) || !Number.isFinite(t2) || t2 <= 0) return '—';
  const using = t2 - f;
  const pct = Math.round((using / t2) * 100);
  return `${(using / 1048576).toFixed(1)}/${(t2 / 1048576).toFixed(1)} MB (${pct}%)`;
}

function applyCamTelemetry(st) {
  state.camTele = st;
  // The address that just answered is the cheapest one to use next time: it skips
  // mDNS on every further request, and it is what keeps a weak link from looking like
  // a dead camera.
  if (typeof st.ip === 'string' && st.ip) camKnownIp = st.ip;
  renderCamView();   // the zoom chips quote how many pixels each step uses
  els.cIp.textContent = st.ip || '—';
  els.cSsid.textContent = st.ssid || '—';
  const level = signalLevel(Number(st.rssi));
  els.cRssi.textContent = level ? `${t(level.key)} · ${st.rssi} dBm` : '—';
  els.cUptime.textContent = formatUptime(Number(st.uptime));

  const heapTotal = Number(st.heapTotal);
  const heap = Number(st.heap);
  const heapKnown = Number.isFinite(heap) && Number.isFinite(heapTotal) && heapTotal > 0;
  els.cHeap.textContent = usageText(heapKnown ? { used: heapTotal - heap, total: heapTotal } : heap);
  els.cHeap.title = Number.isFinite(Number(st.heapMin))
    ? t('tele.camHeapMin', { value: `${Math.round(Number(st.heapMin) / 1024)} kB` })
    : '';

  els.cPsram.textContent = megaText(st.psramFree, st.psramTotal);
  els.cTemp.textContent = Number.isFinite(Number(st.tempC)) ? `${Number(st.tempC).toFixed(1)} °C` : '—';
  els.cFw.textContent = st.fw || '—';
  setCreditFw('cam', st.fw);

  // The stream's own numbers live in the card header, where a child looks when
  // the video feels slow: frames per second and the real pixel size, which a
  // zoomed window makes smaller than the chosen size.
  if (els.camStream) {
    const fps = Number(st.fps);
    const pxW = Number(st.w);
    const pxH = Number(st.h);
    const parts = [];
    parts.push(Number.isFinite(fps) && fps > 0 ? `${Math.round(fps)} ${t('camview.fpsUnit')}` : '—');
    if (pxW > 0 && pxH > 0) parts.push(`${pxW}×${pxH} px`);
    els.camStream.textContent = parts.join(' · ');
  }

  if (els.camTeleChip) {
    els.camTeleChip.textContent = t('tele.camOk');
    els.camTeleChip.className = 'readouts-chip on';
  }
}

async function pollCamTelemetry() {
  if (document.hidden) return;
  const origin = camOrigin();
  if (!origin) {
    camTelemetryDash();
    return;
  }
  const ctrl = typeof AbortController === 'function' ? new AbortController() : null;
  const kill = ctrl ? setTimeout(() => ctrl.abort(), CAM_STATUS_TIMEOUT_MS) : 0;
  try {
    const res = await fetch(`${origin}/status`, { cache: 'no-store', signal: ctrl ? ctrl.signal : undefined });
    if (!res.ok) throw new Error(String(res.status));
    applyCamTelemetry(await res.json());
  } catch {
    camTelemetryDash();
  } finally {
    if (kill) clearTimeout(kill);
  }
}

let camTeleTimer = 0;

function startCamTelemetry() {
  camTelemetryDash();
  if (camTeleTimer) clearInterval(camTeleTimer);
  camTeleTimer = 0;
  if (state.passive) return;   // a watching panel leaves the camera alone
  camTeleTimer = setInterval(pollCamTelemetry, CAM_STATUS_PERIOD_MS);
  pollCamTelemetry();
}

/* ---------------------------------------------------------------- health
 * The three INA219 monitors are not optional equipment: they are how the rover
 * knows what its motors and servos are pulling, which is what its overload
 * protection is made of. A rover that cannot see its own current does not get a
 * dashboard and does not get armed - it gets CHECK ENGINE, and this overlay has
 * no way past it, because there is nothing behind it worth reaching.
 */

function applyHealth(health) {
  if (!health || health.ok === undefined) return;
  const ok = !!health.ok;
  state.healthOk = ok;
  if (els.health) els.health.hidden = ok;
  if (!ok && els.healthMissing) {
    els.healthMissing.textContent = String(health.missing || '—');
  }
}

function setupHealth() {
  if (!els.healthRetry) return;
  els.healthRetry.addEventListener('click', async () => {
    // The rover probes the bus once, at boot, so this can only re-ask the rover
    // what it already knows; a monitor that came back needs a restart, and the
    // overlay says so.
    try {
      const res = await fetch(statusUrl(), { cache: 'no-store' });
      if (res.ok) applyHealth((await res.json()).health);
    } catch {
      /* still offline: the overlay stays, which is correct */
    }
    if (!state.healthOk) log(t('log.healthStillMissing'), 'bad');
  });
}

/* ------------------------------------------------------------- analog stick
 * One picture for both jobs: with a pad connected the dot follows the pad, and
 * without one the same dot is the steering control, dragged with a mouse or a
 * finger. The deadman is the pointer itself — pressing the stick arms the
 * drive, letting go disarms it — so nothing can be driven by a page that was
 * left alone.
 */

const STICK_DEAD_ZONE = 0.12;
const STICK_SIZE = 126;          // must match .stick-base in styles.css

const stickState = { x: 0, y: 0, holding: false };

function stickVectorFromEvent(event) {
  const base = els.stickBase;
  if (!base) return { x: 0, y: 0 };
  const rect = base.getBoundingClientRect();
  const radius = Math.min(rect.width, rect.height) / 2;
  if (radius <= 0) return { x: 0, y: 0 };
  let x = (event.clientX - (rect.left + rect.width / 2)) / radius;
  let y = ((rect.top + rect.height / 2) - event.clientY) / radius;
  const magnitude = Math.hypot(x, y);
  if (magnitude > 1) {
    x /= magnitude;
    y /= magnitude;
  }
  // Radial dead zone with a rescale, so the whole travel is still usable after
  // the middle is taken out.
  const clamped = Math.min(1, magnitude);
  const scaled = clamped <= STICK_DEAD_ZONE
    ? 0
    : Math.min(1, (clamped - STICK_DEAD_ZONE) / (1 - STICK_DEAD_ZONE));
  if (magnitude <= 0 || scaled === 0) return { x: 0, y: 0 };
  return { x: (x / magnitude) * scaled, y: (y / magnitude) * scaled };
}

function stickUsable() {
  // A pad owns the drive when it is there: the stick becomes its mirror, and
  // dragging on the picture would be a second opinion nobody asked for.
  return !state.pad && !state.passive;
}

function beginStickHold(event) {
  if (!stickUsable()) return;
  event.preventDefault();
  els.stickBase.setPointerCapture?.(event.pointerId);
  stickState.holding = true;
  const v = stickVectorFromEvent(event);
  stickState.x = v.x;
  stickState.y = v.y;
  setDeadman('pointer', true);
  renderStick();
}

function moveStickHold(event) {
  if (!stickState.holding) return;
  const v = stickVectorFromEvent(event);
  stickState.x = v.x;
  stickState.y = v.y;
  renderStick();
}

function endStickHold() {
  if (!stickState.holding) return;
  stickState.holding = false;
  stickState.x = 0;
  stickState.y = 0;
  setDeadman('pointer', false);
  renderStick();
}

function setupStick() {
  const base = els.stickBase;
  if (!base) return;
  base.addEventListener('pointerdown', beginStickHold);
  base.addEventListener('pointermove', moveStickHold);
  base.addEventListener('pointerup', endStickHold);
  base.addEventListener('pointercancel', endStickHold);
  base.addEventListener('lostpointercapture', endStickHold);
  window.addEventListener('blur', endStickHold);
  document.addEventListener('visibilitychange', () => {
    if (document.hidden) endStickHold();
  });
}

// Where the dot sits: the pad's own stick, the keyboard, or the mouse, whichever
// produced the last command. `state.input` is refreshed by sendDriveLoop, so the
// picture and the command can never disagree.
function renderStick() {
  if (!els.stick || !els.stickDot) return;
  const padDriving = !!state.pad && !stickState.holding;
  const source = stickState.holding
    ? 'pointer'
    : (padDriving ? 'pad' : (state.input && state.input.source !== 'none' ? state.input.source : 'none'));
  els.stick.dataset.source = source === 'keyboard' ? 'none' : source;
  if (els.stickHint) {
    els.stickHint.textContent = t(padDriving ? 'drive.stickHintPad' : 'drive.stickHint');
  }
  let x = 0;
  let y = 0;
  if (stickState.holding) {
    x = stickState.x;
    y = stickState.y;
  } else if (padDriving) {
    // The pad's own stick, dead zone and inversion included: this is the number
    // that would be sent if LB were held.
    x = state.padStick.s || 0;
    y = state.padStick.t || 0;
  } else if (state.input) {
    x = state.input.s || 0;
    y = state.input.t || 0;
  }
  const travel = (STICK_SIZE / 2) - 14;
  els.stickDot.style.transform = `translate(${(x * travel).toFixed(1)}px, ${(-y * travel).toFixed(1)}px)`;
  els.valThrottle.textContent = signed(y);
  els.valSteer.textContent = signed(x);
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

/* ---------------------------------------------------------------- rendering */

function renderPills() {
  const online = state.status === 'online';
  const linkKind = online ? 'ok' : state.status === 'connecting' ? 'warn' : (state.host ? 'bad' : 'warn');
  const linkKey = online ? 'value.link.online'
    : state.status === 'connecting' ? 'value.link.linking'
      : (state.host ? 'value.link.offline' : 'value.link.sim');
  setPill(els.link, 'pill.link', t(linkKey), linkKind,
    state.host ? `${t('rover.addrLabel')}: ${state.host}` : t('log.noAddress'));

  // The link strength lives in the charts card and in the telemetry rows now;
  // a third place in the header only made the strip busier.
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

  // No live rover: a popup says so and stays until telemetry is back. The
  // numbers on screen are not wrapped in yellow any more - that frame turned a
  // two-second hiccup into a mode the panel appeared to enter.
  const offline = state.status !== 'online';
  if (els.connToast) els.connToast.hidden = !offline;
  // The same news, at full size, because a toast is easy to miss and every number
  // on the panel is a lie until telemetry arrives. It waits for a link that was
  // lost or for a page that has been trying for a while, so a normal page load no
  // longer opens on "the rover does not answer" - and it keeps a way out
  // (Ustawienia), because the address field is exactly what a linkless page needs.
  const showLost = offline && (hadLink || Date.now() - BOOT_MS > OFFLINE_NOTICE_MS);
  if (els.linkLost) els.linkLost.hidden = !showLost;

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
  if (els.cardCam) els.cardCam.dataset.live = driveLive ? 'true' : 'false';
  if (els.cardManip) els.cardManip.dataset.live = armLive ? 'true' : 'false';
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
  const shoulder = servoUnit(SERVO_SHOULDER);
  const elbow = servoUnit(SERVO_ELBOW);
  const grip = servoUnit(SERVO_GRIPPER);

  // Angles are measured from "straight up" and grow clockwise, matching the
  // step() helper used by the top view: 90 deg points to the right. The
  // shoulder stops before the arm can swing through the deck, and the forearm
  // is drawn resting on the deck instead of passing through it - the drawing
  // shows a real mechanical limit, not an idealised robot.
  //
  // On this machine a rising pulse raises the arm (measured with the camera:
  // 400 us is lower than 680 us), and servoUnit() is the normalised pulse, so
  // 0 must be the low end and 1 the raised one. The old formula had it the
  // other way round, which made the drawn arm move against the real one and
  // made every inversion setting look broken.
  const DECK_Y = 76;
  const a1 = 110 - shoulder * 90;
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
    // Same flip as the readout: the bracket hangs nose-down, so the drawing turns the
    // camera the way it really moves.
    const tiltDeg = -(state.servos[SERVO_TILT] - 0.5) * 180;
    els.camSide.setAttribute('transform', `rotate(${tiltDeg.toFixed(1)} 64 44)`);
  }
}

function renderRover() {
  const tm = state.telemetry;
  const armed = state.armed;
  const online = state.status === 'online';
  const left = armed && online && tm ? tm.left || 0 : 0;
  const right = armed && online && tm ? tm.right || 0 : 0;

  setWheelFill(els.wheelRlFill, left);
  setWheelFill(els.wheelRrFill, right);

  renderSensors(online ? tm : null);

  const pan = state.servos[SERVO_PAN];
  const tilt = state.servos[SERVO_TILT];
  const panDeg = (pan - 0.5) * 180;                 // -90..90 deg, front is up
  els.cameraMarker.setAttribute('transform', `rotate(${panDeg.toFixed(1)} 160 218)`);
  if (els.hudCam) els.hudCam.textContent = cameraPoseText();

  const base = servoUnit(SERVO_BASE);
  const shoulder = servoUnit(SERVO_SHOULDER);
  const elbow = servoUnit(SERVO_ELBOW);
  const grip = servoUnit(SERVO_GRIPPER);

  // Seen from above the arm is a plan projection: only the base servo swings
  // it sideways, while the shoulder and elbow merely shorten the outline (a
  // raised joint hides part of its own length). The angles match the side view
  // so both drawings tell the same story.
  const azimuth = (base - 0.5) * 180;
  // Same convention as the side view: servoUnit() is the normalised pulse and
  // a rising pulse raises the arm (camera measurement, 2026-12-05).
  const elevUpper = -40 + 110 * shoulder;                    // degrees above the floor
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
  renderTakeover();
  // The footer's two versions are built from a template, so a language switch has
  // to redraw them like the zoom chips.
  renderCreditFw();
  // LB/RB and a lost link both change what the buzzer should be doing.
  pushSound();
}

/* The two firmware versions in the footer: the rover's, from telemetry, and the
 * camera's, from its /status. Both boards are built together and carry the same
 * number, so a pair that differs is worth a colour - that is the one line where a
 * board left behind is visible without opening two cards. */
function setCreditFw(kind, version) {
  state.creditFw[kind] = typeof version === 'string' ? version.trim() : '';
  renderCreditFw();
}

function renderCreditFw() {
  const { rover, cam } = state.creditFw;
  const stale = String(Boolean(rover && cam && rover !== cam));
  if (els.creditRoverFw) {
    els.creditRoverFw.textContent = t('credit.roverFw', { version: rover || '—' });
    els.creditRoverFw.dataset.stale = stale;
  }
  if (els.creditCamFw) {
    els.creditCamFw.textContent = t('credit.camFw', { version: cam || '—' });
    els.creditCamFw.dataset.stale = stale;
  }
}

/* --------------------------------------------------------------- deadman */

function activeDeadman() {
  return state.deadman.pad || state.deadman.key || state.deadman.pointer;
}

// A refusal from the rover is the fastest truth there is about what it will
// accept, and it arrives before telemetry does when the link is busy. Acting on
// it keeps this panel from answering "not armed" with another command — the
// rover would answer that too, and the exchange alone can hold up its loop.
function applyRefusal(message) {
  const text = String(message || '');
  if (text === 'not armed') {
    if (state.armed) log(t('log.roverDisarmed'), 'warn');
    state.armed = false;
    state.telemetry = state.telemetry ? { ...state.telemetry, armed: false } : state.telemetry;
    renderStatus();
    return;
  }
  if (text === 'power monitors missing') {
    // The rover refused to arm because one of the three INA219 did not answer at
    // boot: that is the CHECK ENGINE screen, not a log line.
    applyHealth({ ok: false, missing: t('health.unknown') });
    return;
  }
  // Anything else (a latched fault, an out-of-range value) is already reported
  // by the log line above and by the next telemetry frame.
}

// One log line per press, not one per pad poll, while there is no link.
let deadmanNoLinkLogged = false;

function setDeadman(source, held) {
  if (state.deadman[source] === held) return;
  // A panel that does not hold control has no deadman to offer.
  if (state.passive) return;
  // There is nobody to arm without a link, and pretending otherwise would light
  // the "motors active" strip for a rover that cannot hear it.
  if (held && state.status !== 'online') {
    if (!deadmanNoLinkLogged) {
      deadmanNoLinkLogged = true;
      log(t('log.simArmed'), 'warn');
    }
    renderStatus();
    return;
  }
  deadmanNoLinkLogged = false;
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
    send({ type: 'arm', armed: true });
    state.armed = true;
  } else {
    if (state.status === 'online') sendDisarm();
    state.armed = false;
    state.padVector = { t: 0, s: 0 };
    state.input = { t: 0, s: 0, source: 'none' };
    renderDuty(0, 0);
  }
  renderAll();
}

// A release that never arrives leaves the rover armed and rolling, so the disarm
// is repeated: the frame is idempotent and cheap, and the alternative is a rover
// that keeps going after the operator's thumb came off the button.
function sendDisarm() {
  send({ type: 'arm', armed: false });
  clearTimeout(state.disarmTimer);
  let repeats = 2;
  const again = () => {
    if (repeats-- <= 0) return;
    if (state.armed || activeDeadman()) return;   // the operator grabbed it back
    send({ type: 'arm', armed: false });
    state.disarmTimer = setTimeout(again, 70);
  };
  state.disarmTimer = setTimeout(again, 70);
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
  // The on-screen stick is the middle of the priority order: it outranks the
  // keyboard while it is being held, and a pad outranks both.
  if (stickState.holding) {
    return { t: stickState.y, s: stickState.x, source: 'stick' };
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

// The D-pad and the stick clicks as the standard mapping numbers them: 12-15 are
// up/down/left/right and 11 is a press of the right stick. Named once, because the
// zoom steps, the zoom-in/out pair, the tune and the camera centre all live on them.
const PAD_DPAD_UP = 12;
const PAD_DPAD_DOWN = 13;
const PAD_DPAD_LEFT = 14;
const PAD_DPAD_RIGHT = 15;
const PAD_R3 = 11;
const PAD_DPAD_ALL = [PAD_DPAD_UP, PAD_DPAD_DOWN, PAD_DPAD_LEFT, PAD_DPAD_RIGHT];
// The order the rover knows them in: the name travels in the `say` field, so the
// eight motifs stay readable in the frame log.
const PAD_SAY_DIRS = [
  { button: PAD_DPAD_UP, name: 'up' },
  { button: PAD_DPAD_DOWN, name: 'down' },
  { button: PAD_DPAD_LEFT, name: 'left' },
  { button: PAD_DPAD_RIGHT, name: 'right' },
];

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

  if (!pad) {
    if (soundState.hornPad || soundState.tunePad) {
      soundState.hornPad = false;
      soundState.tunePad = false;
      pushSound();
    }
    return;
  }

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

  // Buttons keep working in every mode, including with a latched fault - but the keys
  // of the D-pad stand aside while a shoulder is down, because that is when they
  // become the sound box (owner, 2026-12-06: "lb lub rb i dpad maja byc dzwieki").
  // A lights binding moved to another button still works everywhere.
  const noShoulder = !armMode && !driveMode;
  const lightsOnDpad = PAD_DPAD_ALL.includes(bound.lights);
  if (presses.includes(bound.stop)) emergencyStop();
  if (presses.includes(bound.clear)) clearFault();
  if (presses.includes(bound.lights) && (noShoulder || !lightsOnDpad)) toggleLight('front');
  if (presses.includes(bound.beacon)) toggleLight('beacon');

  // The D-pad's vertical pair steps the display zoom one click per press (edge, not
  // level, so holding the key does not walk the whole ladder), and only when no
  // shoulder is down: under LB it would zoom while the operator is driving.
  if (noShoulder) {
    if (presses.includes(PAD_DPAD_UP)) stepZoom(1);
    if (presses.includes(PAD_DPAD_DOWN)) stepZoom(-1);
  }
  // Clicking the right stick while the camera is in hand puts pan and tilt back in
  // the middle - the one pose anybody can find again without reading the sliders.
  if (presses.includes(PAD_R3) && driveMode && !armMode) centreCamera();

  // The horn is hold-to-sound, so it is read as a level, not an edge.
  const hornHeld = held(bound.horn);
  if (hornHeld !== soundState.hornPad) {
    soundState.hornPad = hornHeld;
    pushSound();
  }

  // Under a shoulder the D-pad is a sound box and nothing else: each of its four keys
  // has its own motif, bright for LB and drooping for RB, so a child can learn four
  // happy noises and four sad ones by mashing. With neither held the right key plays
  // the song for as long as it is held.
  const sayDir = PAD_SAY_DIRS.find((entry) => presses.includes(entry.button));
  if (sayDir && (armMode || driveMode)) {
    sendSay(`${armMode ? 'sad' : 'happy'}-${sayDir.name}`);
  }
  const tuneHeld = noShoulder && held(PAD_DPAD_RIGHT);
  if (tuneHeld !== soundState.tunePad) {
    soundState.tunePad = tuneHeld;
    pushSound();
    if (tuneHeld) log(t('log.tune'));
  }

  state.padVector = driveMode && !armMode ? { s: steer, t: throttle } : { t: 0, s: 0 };
  // What the stick itself is doing, whatever the deadman has to say about it:
  // the analog picture on the panel is a read-out of the pad, so it moves when
  // the stick moves and the hint explains why the rover is still standing.
  state.padStick = armMode ? { t: 0, s: 0 } : { t: throttle, s: steer };

  if (state.fault || dt <= 0) return;

  const rx = applyDeadzone(axisValue(pad, map.axes.pan) * (map.invert.pan ? -1 : 1), map.deadzone);
  const ry = applyDeadzone(axisValue(pad, map.axes.tilt) * (map.invert.tilt ? -1 : 1), map.deadzone);

  if (armMode) {
    // Both sticks drive the arm, one joint per axis and nothing doubled:
    // left X base, left Y shoulder, right X elbow. The right stick's vertical axis
    // is left free - the gripper lives on the triggers, RT closes and LT opens, so a
    // hand can hold the jaw while the other stick keeps aiming. The D-pad stays as a
    // second base axis for fine work.
    // Direction is decided in one place only: the firmware's SERVO_INVERT_* flags.
    // The panel used to bake extra minus signs in here, so the shoulder was inverted
    // twice (once here, once by SERVO_INVERT_1) and came out moving the wrong way.
    //
    // The base gets the wider of the two dead zones: a stick that returns to 0.1
    // instead of 0 must not leave the turret creeping, and the operator can widen it
    // further in the settings without making the drive sluggish.
    const baseZone = Math.max(map.deadzone, map.baseDeadzone);
    // The turret answers to the horizontal of *both* sticks, left and right, because
    // that is the movement every hand tries first - the owner asked for the right
    // stick's left/right to do the same thing as the left stick's. Two sticks pulling
    // the same way add up; opposing presses cancel, and the sum is clamped so a pair
    // of full deflections cannot ask for more than one full deflection.
    const lxLeft = applyDeadzone(axisValue(pad, map.axes.steer), baseZone);
    const lxRight = applyDeadzone(axisValue(pad, map.axes.pan), baseZone);
    const lx = clamp(lxLeft + lxRight, -1, 1);
    // Both sticks' verticals are flipped for the arm - operator, 2026-12-05: "oba
    // analogi ... gora/dol podmieniamy". This is a stick convention and not a servo
    // one, which is why the minus lives here and not in map.invert: those flags
    // describe the drive's throttle and the camera's pan and tilt, and both of them
    // were already confirmed pointing the right way with the pad in hand.
    const ly = -applyDeadzone(axisValue(pad, map.axes.throttle), map.deadzone);
    if (Math.abs(lx) > 0) adjustServo(SERVO_BASE, lx * BASE_RATE * dt);
    // The operator's own axis map, dictated with the pad in his hands on 2026-12-05:
    // 0 base left/right, 1 elbow, 2 unused, 3 bark. Axis 2 is deliberately not read -
    // leaving a spare axis bound to a joint is what made one joint appear twice.
    if (Math.abs(ly) > 0) adjustServo(SERVO_ELBOW, ly * JOINT_RATE * dt);
    // The firmware mirrors channel 1 (SERVO_INVERT_1), so the panel must not mirror it
    // again - two minuses cancelled and the axis came out not inverted at all. The one
    // minus below is the stick's own up/down flip, applied to the right stick as it is
    // to the left one above.
    if (Math.abs(ry) > 0) adjustServo(SERVO_SHOULDER, -ry * JOINT_RATE * dt);
    // The D-pad is not a second base any more: with no shoulder held its left key is
    // the headlights, up/down the zoom and right the song, and with RB down its right
    // key says "No!" - the owner's own arrangement, 2026-12-06. The turret keeps the
    // horizontal of both sticks.
    // Gripper on the triggers, and only on the triggers: RT closes, LT opens. Both
    // together cancel rather than fight - a jaw told to close and open in the same
    // frame is a way to sit on the mechanism's stop at half voltage. 0.05 is the
    // smallest press worth acting on, so a resting finger cannot squeeze anything.
    // The sign is the one the owner confirmed on the machine: a positive delta opens
    // the jaws, so closing is the minus and RT is the trigger that produces it.
    const { lt, rt } = triggers(pad);
    const squeeze = (Math.abs(lt) > 0.05 ? lt : 0) - (Math.abs(rt) > 0.05 ? rt : 0);
    if (Math.abs(squeeze) > 0.05) adjustServo(SERVO_GRIPPER, squeeze * GRIPPER_RATE * dt);
    return;
  }

  if (!driveMode) return;

  if (Math.abs(rx) > 0) adjustServo(SERVO_PAN, rx * CAMERA_RATE * dt);
  if (Math.abs(ry) > 0) adjustServo(SERVO_TILT, -ry * CAMERA_RATE * dt);
}

/* ------------------------------------------------------------------ servos */

function adjustServo(id, delta) {
  if (!Number.isFinite(delta) || delta === 0) return;
  if (armHoldActive && id < ARM_SERVO_COUNT) armTouched[id] = true;
  setServo(id, clamp(state.servos[id] + delta, 0, 1));
}

// Both camera joints back to the middle. Used by the right stick's click, which
// is the quickest way back to a picture of straight ahead after panning around.
function centreCamera() {
  setServo(SERVO_PAN, 0.5);
  setServo(SERVO_TILT, 0.5);
  log(t('log.camCentre'));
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
  if (state.servosHeld) {
    state.servosHeld = false;
    log(t('log.servoActive'));
  }
  state.servos[id] = v;
  if (!fromSlider) syncSlider(id);
  renderRover();
  flushServos();
}

function flushServos(force = false) {
  if (state.status !== 'online' || state.fault || state.passive) {
    // While a fault stands the rover refuses servo frames; do not queue them.
    // A passive panel is not allowed to move the arm either.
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
  els.padBaseDeadzone.value = String(Math.round(map.baseDeadzone * 100));
  els.padBaseDeadzoneVal.textContent = `${Math.round(map.baseDeadzone * 100)}%`;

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
  state.deadman.pointer = false;
  state.padVector = { t: 0, s: 0 };
  state.input = { t: 0, s: 0, source: 'none' };
  state.fault = state.fault || 'operator stop';
  renderDuty(0, 0);
  holdServos();
  renderAll();
  log(t(online ? 'log.estop' : 'log.simStop'), 'bad');
}

// The main STOP also freezes the arm: the panel stops sending joint targets, so
// the PCA9685 keeps repeating the last pulse and the joints hold where they are.
// Holding is not the same as letting go — the servos keep their torque.
function holdServos() {
  if (state.servosHeld) return;
  state.servosHeld = true;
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

// The two motor figures under the stick. Gaz and Skręt are not here: renderStick
// owns them, so the command picture has one author and cannot flicker between
// two of them.
function renderDuty(left, right) {
  els.valLeft.textContent = signed(left);
  els.valRight.textContent = signed(right);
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

// The camera's own still endpoint, used only to open a picture in a new tab when
// the panel has nothing on screen. Nothing fetches it through the rover any more:
// that relay held the rover's loop for seconds and cost the operator the link.
function directStillUrl() {
  if (state.snapshotUrl) return state.snapshotUrl;
  // The candidate list names the still endpoint "still"; asking it for
  // "snapshot" returned undefined and quietly turned the image plots off.
  if (!state.camUrl) return autoCamUrl('still');
  // The still lives on the pages port, not on the stream port: pageOriginOf()
  // drops the ":81" a stream address carries, so a hand-typed stream address
  // still leads to the right /capture.
  const origin = pageOriginOf(state.camUrl || camStreamUrl());
  return origin ? `${origin}/capture` : '';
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
  const cam = camLabelText();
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

  // Low battery, one plate higher in the same corner - what a camera does, and the
  // only warning somebody watching the picture is guaranteed to see. Drawn from the
  // rover's own verdict, never from a number this canvas invented.
  if (batteryView.low) {
    const colour = batteryView.critical
      ? 'rgba(255, 122, 106, 0.99)'
      : 'rgba(245, 198, 128, 0.98)';
    const batText = batteryText();
    const cellW = Math.round(15 * s);
    const cellH = Math.round(8 * s);
    const cellGap = Math.round(6 * s);
    const batW = cellW + cellGap + textWidth(batText);
    const batY = camY - camPlate.h - Math.round(4 * s);
    hudPlate(ctx, left, batY, batW + camPlate.pad * 2, camPlate.h, s);
    // The cell: outline, nub, and a fill that says how much is left.
    const cellX = left + camPlate.pad;
    const cellY = batY + (camPlate.h - cellH) / 2;
    ctx.strokeStyle = colour;
    ctx.lineWidth = Math.max(1, Math.round(s));
    ctx.strokeRect(cellX + 0.5, cellY + 0.5, cellW - 1, cellH - 1);
    ctx.fillStyle = colour;
    ctx.fillRect(cellX + cellW, cellY + cellH * 0.3, Math.max(1, Math.round(2 * s)),
      Math.max(1, Math.round(cellH * 0.4)));
    const inner = Math.max(0, Math.round((cellW - 3) * batteryLevel()));
    if (inner > 0) ctx.fillRect(cellX + 1.5, cellY + 1.5, inner, cellH - 3);
    ctx.fillStyle = colour;
    ctx.fillText(batText, cellX + cellW + cellGap, batY + camPlate.h / 2 + Math.round(s));
  }
  ctx.restore();
}

function snapshotFrom(source, w, h, name, alreadyCropped = false) {
  // A photograph is cropped, never enlarged: the display zoom decides which part
  // of the sensor is saved, and the file keeps the pixels the sensor really had.
  // The live canvas is already the cropped picture, so it is copied whole.
  const srcW = Number(source.width) || w;
  const srcH = Number(source.height) || h;
  const win = alreadyCropped ? { sx: 0, sy: 0, sw: srcW, sh: srcH } : zoomWindow(srcW, srcH);
  const canvas = document.createElement('canvas');
  canvas.width = win.sw;
  canvas.height = win.sh;
  const ctx = canvas.getContext('2d');
  if (!ctx) return Promise.resolve(false);
  ctx.drawImage(source, win.sx, win.sy, win.sw, win.sh, 0, 0, win.sw, win.sh);
  decorateSnapshot(ctx, win.sw, win.sh, isoStamp());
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

let hudClock = null;

function updateHudClock() {
  if (!els.hudTime) return;
  els.hudTime.textContent = isoStamp();
}

function setCamLive(value) {
  state.camLive = value;
  if (els.camFrame) els.camFrame.dataset.live = value ? 'true' : 'false';
  // The shutter works from the live canvas, so it follows the picture, not a
  // camera endpoint.
  if (els.snapshotBtn) els.snapshotBtn.disabled = !value && !directStillUrl();
  if (value) {
    updateHudClock();
    if (!hudClock) hudClock = setInterval(updateHudClock, 1000);
    // Sound is on by default; this is the moment there is something to listen to.
    startAudioWanted();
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

// Decodes a JPEG into something drawable. Used by the image plots when they have
// to read the camera's /preview because no live canvas is running.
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

async function takeSnapshot() {
  // The picture is already here. The stream is decoded into a canvas the panel
  // owns, so a snapshot is that canvas plus the HUD, saved straight to the
  // operator's disk: instant, at the stream resolution, and free of any request
  // to the rover. It used to fetch the camera's own still *through the rover*,
  // and that relay could hold the rover's loop for seconds - clicking "save a
  // picture" is how the operator used to lose the link.
  const canvas = els.camCanvas;
  const name = snapshotName();
  const live = state.camLive && canvas && canvas.width > 0 && canvas.height > 0;
  if (live && (await snapshotFrom(canvas, canvas.width, canvas.height, name, true))) {
    log(t('log.snapshotFrame', { file: name }));
    return;
  }

  // Nothing on screen to copy: open the camera's own still in a tab and let the
  // browser save it. Still no relay - the rover is not part of this.
  const url = directStillUrl();
  if (!url) {
    log(t('cam.snapshotOff'), 'warn');
    return;
  }
  const tab = window.open(url, '_blank', 'noopener');
  if (tab) log(t('log.snapshotTab'), 'warn');
  else log(t('log.snapshotFail'), 'bad');
}
function updateAudioState() {
  const hasUrl = !!camAudioUrl();
  els.audioBtn.disabled = !hasUrl;
  els.audioBtn.classList.toggle('on', state.audioPlaying);
  // The button is the state: lit with a pause icon while the sound runs, dim
  // with a speaker while it does not. The plots beside it show what is arriving,
  // so the old "dźwięk włączony" caption was saying the same thing twice.
  els.audioBtn.title = hasUrl ? camAudioUrl() : t('cam.audioNone');
  els.audioBtn.setAttribute('aria-pressed', state.audioPlaying ? 'true' : 'false');
}

/* Sound on by default, without fighting the browser. A page that has not been
   touched yet may not make noise, and starting the pump against a suspended
   audio clock would queue blocks for a clock that never advances. So the panel
   asks once, and if the context says "not yet" it waits for the first click or
   key and starts then — the same gesture that arms the sticks. */
let audioGestureArmed = false;

function armAudioGesture() {
  if (audioGestureArmed) return;
  audioGestureArmed = true;
  const go = async () => {
    window.removeEventListener('pointerdown', go, true);
    window.removeEventListener('keydown', go, true);
    audioGestureArmed = false;
    if (!state.audioWanted || state.audioPlaying) return;
    if (scope.audio && scope.audio.state !== 'running') {
      try {
        await scope.audio.resume();
      } catch { /* stay armed below if it still refuses */ }
    }
    if (scope.audio && scope.audio.state !== 'running') {
      armAudioGesture();
      return;
    }
    toggleAudio();
  };
  window.addEventListener('pointerdown', go, true);
  window.addEventListener('keydown', go, true);
}

async function startAudioWanted() {
  if (!state.audioWanted || state.audioPlaying || !camAudioUrl()) return;
  // Two failures in a row is a camera that has no sound to give: stop asking on
  // every reconnect and leave the button to the operator.
  if (state.audioFailures >= 2) return;
  if (!scope.audio) await prepareScopeSource();
  if (!scope.audio) {
    // No readable samples (no CORS): the element can still play, but only after
    // a gesture, since that is a media element and not a Web Audio graph.
    armAudioGesture();
    return;
  }
  if (scope.audio.state !== 'running') {
    try {
      await scope.audio.resume();
    } catch { /* handled by the check below */ }
  }
  if (scope.audio.state !== 'running') {
    armAudioGesture();
    return;
  }
  await toggleAudio();
}

async function toggleAudio() {
  if (!camAudioUrl()) {
    log(t('cam.audioNone'), 'warn');
    return;
  }
  if (state.audioPlaying) {
    stopAudio();
    log(t('log.audioOff'));
    return;
  }
  // The analyser needs readable samples, which a cross-origin camera only
  // provides with CORS; decide before any stream starts loading.
  if (!scope.audio) await prepareScopeSource();
  let started = false;
  if (scope.audio) {
    started = await startAudioStream();
  } else {
    // No readable samples (no CORS, or no Web Audio): the element still plays,
    // so the rover keeps its ears even when the plots stay empty.
    const audio = els.audio;
    if (audio.src !== camAudioUrl()) audio.src = camAudioUrl();
    if (audio.ended) audio.currentTime = 0;
    audio.volume = audioVolumeFraction();
    try {
      await audio.play();
      started = true;
    } catch {
      started = false;
    }
  }
  if (started) {
    state.audioPlaying = true;
    state.audioFailures = 0;
    log(t('log.audioOn'));
  } else {
    state.audioPlaying = false;
    state.audioFailures += 1;
    log(t('log.audioFail'), 'warn');
  }
  updateAudioState();
  if (state.audioPlaying) startScope();
  else stopScope();
}

// The operator asked for sound and should not have to ask twice. A pump that died
// with the link leaves audioWanted true and audioPlaying false, and this beat is
// what brings it back once the camera answers again; the wait between attempts
// keeps a camera without sound from being hammered.
let audioRetryAt = 0;

function audioWatchdog() {
  if (!state.audioWanted || state.audioPlaying || !state.camLive) return;
  if (state.audioFailures >= 2) return;
  const now = performance.now();
  if (now < audioRetryAt) return;
  audioRetryAt = now + 3000;
  startAudioWanted();
}

/* --------------------------------------------------------------- image plots */// Two plots computed in the browser from the camera picture: how bright the
// scene is, and how much it changes between frames. While the video runs they
// are fed straight from the canvas that already holds the last decoded frame —
// no timer, no request, one frame of delay — so they follow the picture instead
// of trailing behind it. Only when there is no canvas (the plain <img> fallback,
// or a stream that has not delivered yet) does a slow poll of the camera's
// cheap `/preview` keep them alive.
const IMGSTAT_W = 64;
const IMGSTAT_H = 48;
const IMGSTAT_BINS = 32;
const IMGSTAT_POINTS = 60;
const IMGSTAT_FONT = '9px "JetBrains Mono", ui-monospace, monospace';
const IMGSTAT_STREAM_MS = 150;    // how often the live canvas is sampled
const IMGSTAT_FALLBACK_MS = 1000; // /preview poll without a live canvas
// The motion figure was tuned on frames a third of a second apart; sampling the
// canvas six times a second would make the same scene look six times calmer, so
// every sample is normalised back to that reference interval.
const IMGSTAT_MOTION_REF_MS = 350;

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
  lastSampleMs: 0,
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

// While the video runs, its canvas is the cheapest source there is: the pixels
// are already decoded here, and a still request to the camera would steal a
// frame from the stream and radio time from the link. The camera's `/preview`
// is the same frame at the streaming size and costs nothing extra, which is
// what the fallback uses when no canvas is being drawn.
function imgStatsStreamFresh() {
  return streamWatch.frames > 0 && performance.now() - streamWatch.lastFrameMs < 1500;
}

function imgStatsPreviewUrl() {
  const origin = camOrigin();
  return origin ? `${origin}/preview` : '';
}

async function imgStatsFrame() {
  if (imgStatsStreamFresh()) {
    imgStats.source = 'stream';
    return { source: els.camCanvas, interval: IMGSTAT_STREAM_MS };
  }
  const url = imgStatsPreviewUrl();
  if (!url) return null;
  try {
    const res = await fetch(url, { cache: 'no-store' });
    if (!res.ok) throw new Error(String(res.status));
    const frame = await loadFrame(await res.blob());
    if (!frame) return null;
    imgStats.source = url;
    return { ...frame, interval: IMGSTAT_FALLBACK_MS };
  } catch {
    imgStats.source = '';
    return null;
  }
}

// Fed from the streaming task: no timer, no request, one frame of delay.
function sampleStreamedImage() {
  if (!imgStats.running || imgStats.busy || state.passive || document.hidden) return;
  const now = performance.now();
  if (now - imgStats.lastSampleMs < IMGSTAT_STREAM_MS) return;
  const interval = imgStats.lastSampleMs ? now - imgStats.lastSampleMs : IMGSTAT_STREAM_MS;
  imgStats.lastSampleMs = now;
  imgStats.source = 'stream';
  imgStats.misses = 0;
  sampleImgStats({ source: els.camCanvas }, interval);
  if (els.imgScope) els.imgScope.dataset.state = 'live';
  drawImgStats();
}

function sampleImgStats(frame, intervalMs = IMGSTAT_MOTION_REF_MS) {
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
  // A mean pixel change of 32/255 across a third of a second is already a busy
  // scene; shorter intervals are scaled up so the reading means the same thing
  // whatever the sampling rate.
  const factor = Math.max(0.3, Math.min(8, intervalMs / IMGSTAT_MOTION_REF_MS));
  imgStats.current = previous ? Math.min(1, (delta / count / 32) * factor) : 0;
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
  // Motion is plotted on its own fixed 0..100% scale, the same one the caption
  // prints, so the height and the number always agree.
  const step = IMGSTAT_POINTS > 1 ? w / (IMGSTAT_POINTS - 1) : w;
  const offset = IMGSTAT_POINTS - samples.length;
  const points = samples.map((value, index) => {
    const x = (offset + index) * step;
    return [x, base - clamp(value, 0, 1) * (base - top)];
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
  // Live frames feed the plots straight from the canvas; the timer only keeps
  // the fallback poll honest and must not add requests on top of the stream.
  if (imgStatsStreamFresh()) {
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
    imgStats.lastSampleMs = performance.now();
    sampleImgStats(frame, frame.interval || IMGSTAT_MOTION_REF_MS);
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

  scheduleImgStats(IMGSTAT_FALLBACK_MS);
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
  const wanted = !document.hidden && !state.passive && (state.camLive || !!directStillUrl());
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
  agc: null,
  gainNode: null,
  filterNode: null,
  volumeNode: null,
  autoDb: 0,
  fftBytes: null,
  waveBytes: null,
  agcBytes: null,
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
    // Every node runs at the context rate (44.1 or 48 kHz), whatever the WAV
    // was recorded at: the browser resamples on the way in. Window lengths are
    // therefore counted in context samples, not in stream samples.
    scope.fft = scope.audio.createAnalyser();
    scope.fft.fftSize = 4096;  // ~85 ms at 48 kHz: enough for speech harmonics
    // 0.55 was calm but visibly late: a clap reached the plots a fifth of a
    // second after the speaker. 0.25 still smooths the bars, without hiding
    // the moment they describe.
    scope.fft.smoothingTimeConstant = 0.25;
    // The analyser maps its decibel window onto the 0..255 bytes the plots read,
    // so this window *is* the vertical axis of the picture. It stays fixed:
    // a bright bar must mean a loud sound, not "the loudest one this frame".
    scope.fft.minDecibels = -95;
    scope.fft.maxDecibels = -15;
    scope.wave = scope.audio.createAnalyser();
    scope.wave.fftSize = 2048;  // ~43 ms at 48 kHz: a few periods of a low voice
    // gain -> filter -> analyzers and speakers: everything the plots show is
    // what the ears hear, so a cut filter visibly empties the spectrum. The
    // source is connected by startAudioStream(), because there are two of them.
    scope.gainNode = scope.audio.createGain();
    scope.filterNode = scope.audio.createBiquadFilter();
    scope.volumeNode = scope.audio.createGain();
    scope.volumeNode.connect(scope.audio.destination);
    scope.gainNode.connect(scope.filterNode);
    scope.filterNode.connect(scope.fft);
    scope.filterNode.connect(scope.wave);
    // The listening volume sits after the tap, so turning the speaker down does
    // not empty the plots: the analysis describes the signal, not the knob.
    scope.filterNode.connect(scope.volumeNode);
    // The automatic level listens before the filter, so a low pass cannot fool
    // it into cranking the gain back up and hiding the very dip it created.
    scope.agc = scope.audio.createAnalyser();
    scope.agc.fftSize = 1024;
    scope.gainNode.connect(scope.agc);
    scope.fftBytes = new Uint8Array(scope.fft.frequencyBinCount);
    scope.waveBytes = new Uint8Array(scope.wave.fftSize);
    scope.agcBytes = new Uint8Array(scope.agc.fftSize);
    // A phone call, a locked screen or a muted tab can suspend this context at any
    // moment; the pump has to know, because a block planned then can never play.
    scope.audio.addEventListener('statechange', pumpContextChanged);
    applyAudioSettings();
    return true;
  } catch {
    scope.audio = null;
    scope.fft = null;
    scope.wave = null;
    scope.agc = null;
    scope.gainNode = null;
    scope.filterNode = null;
    scope.volumeNode = null;
    return false;
  }
}

/* -------------------------------------------------------------- audio pump */

// A media element keeps about half a second of audio in hand to ride out
// network jitter (measured on a loopback mock: 522-755 ms, and a Wi-Fi link
// makes it worse), so the plots describe a moment that is already gone. So the
// panel pumps the WAV itself: read the bytes, turn PCM16 into samples and
// schedule them on the audio clock with a reserve we choose.
//
// The reserve is the delay: 180 ms is safe everywhere but visible, 90 ms is
// nearly instant and only survives a link that delivers on time. So it is not a
// constant any more — the pump starts at the fast end, grows by 50 ms every time
// a block arrives too late to play, and creeps back down while nothing is late.
// A good link settles near 90 ms, a flaky one finds its own floor by itself.
const PUMP_RESERVE_FAST = 0.09;
const PUMP_RESERVE_SLOW = 0.45;
const PUMP_RESERVE_STEP_UP = 0.05;
const PUMP_RESERVE_STEP_DOWN = 0.01;
const PUMP_CALM_MS = 10000;
const PUMP_BLOCK_MS = 60;
const PUMP_MAX_BEHIND = 1.5;
// How far ahead of the live clock the pump may plan, on top of its reserve, and
// how many one-shot sources it may keep alive at once. Both exist because a
// scheduled block is a buffer held in memory until its moment comes: with a
// stopped audio clock (a suspended context, a locked phone) nothing ever plays,
// so without a ceiling every block read would add another source for ever —
// measured at 10 000 sources and 38.4 MB of samples in ten simulated minutes.
const PUMP_MAX_AHEAD = 0.35;
const PUMP_MAX_SOURCES = 16;
// How many consecutive scheduling calls may see the very same audio time before
// the clock counts as stopped. A running graph moves it between calls, and the
// horizon above already limits how many blocks one call can create, so a long run
// of identical readings can only mean a clock that is not advancing.
const PUMP_CLOCK_STALL_CALLS = 20;

const audioPump = {
  gen: 0,
  abort: null,
  next: 0,
  resyncs: 0,
  dropped: 0,
  blocks: 0,
  sources: new Set(),   // {src, when} for every block planned and not yet finished
  clockLast: -1,        // last audio time seen while planning
  clockSame: 0,         // how many calls in a row have seen it unchanged
  stalled: false,       // the clock has stopped while the context still claims to run
  reserve: PUMP_RESERVE_FAST,
  lastResync: 0,
  lastDownAdjust: 0,
  mode: '',      // 'pump' while we feed the graph ourselves, 'element' after a fallback
};

// Bookmarks a planned block so it can be silenced before its moment comes. A
// block that has not started yet is the only kind that may be dropped without a
// click; one already playing is finicky to stop and is left to run out.
function pumpPlan(src, when) {
  const entry = { src, when };
  audioPump.sources.add(entry);
  src.onended = () => {
    audioPump.sources.delete(entry);
    try { src.disconnect(); } catch { /* the graph may be gone already */ }
  };
  return entry;
}

// Stops and forgets every planned block that starts after `fromWhen` (0 = all of
// them). Used on a resync, on a stopped clock and when the sound is switched off:
// audio that is late must be dropped, never played as a backlog.
function pumpDropScheduled(fromWhen = 0) {
  for (const entry of [...audioPump.sources]) {
    if (entry.when <= fromWhen) continue;
    try {
      entry.src.onended = null;
      entry.src.stop();
      entry.src.disconnect();
    } catch { /* finished in the meantime */ }
    audioPump.sources.delete(entry);
    audioPump.dropped += 1;
  }
}

// A context that still says "running" can stop moving its clock anyway (a hung
// audio thread, a virtual device that went away). Blocks planned then can never
// play, so the plan is emptied and nothing more is created until the clock moves.
function pumpClockStalled(now) {
  if (now !== audioPump.clockLast) {
    audioPump.clockLast = now;
    audioPump.clockSame = 0;
    audioPump.stalled = false;
    return false;
  }
  audioPump.clockSame += 1;
  if (audioPump.clockSame >= PUMP_CLOCK_STALL_CALLS) audioPump.stalled = true;
  return audioPump.stalled;
}

// The audio clock can stop under us (a phone call, a locked screen, a tab the
// browser mutes). Nothing planned while it stands still can ever play, so the
// queue is emptied and the pump resyncs to live when the clock moves again.
function pumpContextChanged() {
  const ac = scope.audio;
  if (!ac) return;
  if (ac.state !== 'running') {
    pumpDropScheduled(0);
    audioPump.next = 0;
    return;
  }
  if (audioPump.mode === 'pump' && state.audioPlaying) {
    audioPump.next = ac.currentTime + audioPump.reserve;
  }
}

// A block that could not be played on time is the one honest signal that the
// reserve is too small for this link.
function pumpLate() {
  audioPump.resyncs += 1;
  audioPump.lastResync = performance.now();
  audioPump.lastDownAdjust = audioPump.lastResync;
  audioPump.reserve = Math.min(PUMP_RESERVE_SLOW, audioPump.reserve + PUMP_RESERVE_STEP_UP);
}

// Quiet for a while? Try a little less reserve, slowly, so a link that had one
// bad minute does not stay slow for the rest of the mission.
function pumpRelax(now) {
  if (now - audioPump.lastResync < PUMP_CALM_MS) return;
  if (now - audioPump.lastDownAdjust < PUMP_CALM_MS) return;
  audioPump.lastDownAdjust = now;
  audioPump.reserve = Math.max(PUMP_RESERVE_FAST, audioPump.reserve - PUMP_RESERVE_STEP_DOWN);
}

function readU16(bytes, at) { return bytes[at] | (bytes[at + 1] << 8); }
function readU32(bytes, at) {
  return (bytes[at] | (bytes[at + 1] << 8) | (bytes[at + 2] << 16) | (bytes[at + 3] << 24)) >>> 0;
}
function ascii(bytes, at, length) {
  let out = '';
  for (let i = 0; i < length; i += 1) out += String.fromCharCode(bytes[at + i]);
  return out;
}

// Walks the RIFF chunks the way a decoder does, but only as far as the sample
// format. An endless WAV usually lies about its sizes (0xFFFFFFFF), so the
// "data" chunk is read as "everything from here on".
function parseWavHead(bytes) {
  if (bytes.length < 12 || ascii(bytes, 0, 4) !== 'RIFF' || ascii(bytes, 8, 4) !== 'WAVE') return null;
  let p = 12;
  let fmt = null;
  while (p + 8 <= bytes.length) {
    const id = ascii(bytes, p, 4);
    const size = readU32(bytes, p + 4);
    if (id === 'fmt ') {
      if (p + 24 > bytes.length) return null;
      fmt = {
        code: readU16(bytes, p + 8),
        channels: readU16(bytes, p + 10),
        rate: readU32(bytes, p + 12),
        bits: readU16(bytes, p + 22),
      };
      p += 8 + size + (size & 1);
      continue;
    }
    if (id === 'data') return fmt ? { fmt, dataAt: p + 8 } : null;
    p += 8 + size + (size & 1);
  }
  return null;
}

// One scheduled block: bytes -> AudioBuffer -> the same gain node the element
// used to feed. Sources are one-shot; the graph releases each one as it ends.
function scheduleBlock(bytes, fmt) {
  const ac = scope.audio;
  // Only a running clock can play a buffer. A suspended or interrupted context
  // cannot, so planning one anyway would hold its samples in memory for nothing
  // and then let the whole backlog fire at once when the clock resumes.
  if (!ac || ac.state !== 'running') {
    pumpDropScheduled(0);
    audioPump.next = 0;
    audioPump.dropped += 1;
    return;
  }
  const frameBytes = (fmt.bits / 8) * fmt.channels;
  const frames = Math.floor(bytes.length / frameBytes);
  if (!frames) return;
  const buffer = ac.createBuffer(1, frames, fmt.rate);
  const out = buffer.getChannelData(0);
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  for (let i = 0; i < frames; i += 1) {
    let sum = 0;
    for (let c = 0; c < fmt.channels; c += 1) {
      sum += view.getInt16(i * frameBytes + c * 2, true) / 32768;
    }
    out[i] = sum / fmt.channels;
  }
  const now = ac.currentTime;
  // A clock that is not moving makes every buffer unplayable: drop what was
  // planned and wait for the graph to come back, instead of filling memory.
  if (pumpClockStalled(now)) {
    pumpDropScheduled(0);
    audioPump.next = 0;
    audioPump.dropped += 1;
    return;
  }
  // A late block (network hiccup) cannot be played in the past, so the clock
  // jumps back to live instead of drifting further behind with every hiccup.
  if (audioPump.next < now + 0.02) {
    pumpLate();
    audioPump.next = now + audioPump.reserve;
  }
  // ...and it is never planned beyond the horizon either: a link that delivers
  // faster than real time builds the same unplayable queue from the other side.
  if (audioPump.next > now + audioPump.reserve + PUMP_MAX_AHEAD
      || audioPump.sources.size >= PUMP_MAX_SOURCES) {
    pumpLate();
    audioPump.next = now + audioPump.reserve;
    pumpDropScheduled(audioPump.next);
    audioPump.dropped += 1;
    return;
  }
  const src = ac.createBufferSource();
  src.buffer = buffer;
  src.connect(scope.gainNode);
  pumpPlan(src, audioPump.next);
  src.start(audioPump.next);
  audioPump.next += buffer.duration;
  audioPump.blocks += 1;
}

async function pumpAudio(url) {
  const ctrl = new AbortController();
  audioPump.abort = ctrl;
  const gen = audioPump.gen;
  const res = await fetch(url, { mode: 'cors', cache: 'no-store', signal: ctrl.signal });
  if (!res.ok || !res.body) throw new Error(`audio ${res.status}`);
  const reader = res.body.getReader();

  let head = new Uint8Array(0);
  let parsed = null;
  while (!parsed) {
    const { value, done } = await reader.read();
    if (done) throw new Error('audio ended before its header');
    const merged = new Uint8Array(head.length + value.length);
    merged.set(head);
    merged.set(value, head.length);
    head = merged;
    parsed = parseWavHead(head);
    if (!parsed && head.length > 65536) throw new Error('no wav header');
  }
  const { fmt } = parsed;
  if (fmt.code !== 1 || fmt.bits !== 16 || !fmt.rate || fmt.channels < 1 || fmt.channels > 2) {
    throw new Error(`unsupported wav ${fmt.code}/${fmt.bits}/${fmt.channels}`);
  }
  const blockBytes = Math.round((fmt.rate * PUMP_BLOCK_MS) / 1000) * (fmt.bits / 8) * fmt.channels;
  audioPump.reserve = PUMP_RESERVE_FAST;
  audioPump.lastResync = 0;
  audioPump.lastDownAdjust = 0;
  audioPump.next = scope.audio.currentTime + audioPump.reserve;
  audioPump.blocks = 0;
  audioPump.resyncs = 0;
  audioPump.dropped = 0;
  pumpDropScheduled(0);
  // The loop outlives this call by design — it runs until the stream ends or
  // stopPump() aborts it, so it is started and forgotten rather than awaited.
  pumpLoop(reader, fmt, gen, head.subarray(parsed.dataAt), blockBytes).catch(() => {});
}

async function pumpLoop(reader, fmt, gen, carry, blockBytes) {
  try {
    let pending = carry;
    while (audioPump.gen === gen) {
      while (pending.length >= blockBytes) {
        scheduleBlock(pending.subarray(0, blockBytes), fmt);
        pending = pending.subarray(blockBytes);
      }
      const { value, done } = await reader.read();
      if (done) break;
      const merged = new Uint8Array(pending.length + value.length);
      merged.set(pending);
      merged.set(value, pending.length);
      pending = merged;
      // A router buffer that flushes at once must not turn into a queue of stale
      // audio: keep the newest two blocks and jump the clock back to live.
      if (audioPump.next - scope.audio.currentTime > PUMP_MAX_BEHIND) {
        const keep = blockBytes * 2;
        if (pending.length > keep) pending = pending.subarray(pending.length - keep);
        pumpLate();
        audioPump.next = scope.audio.currentTime + audioPump.reserve;
        // The blocks planned for the old, late timeline are dropped with it.
        pumpDropScheduled(audioPump.next);
      }
      pumpRelax(performance.now());
    }
  } finally {
    // The sound is an endless fetch on its own port, and a Wi-Fi hiccup, a camera
    // reboot or a second viewer taking the stream ends it without anybody asking.
    // The panel used to keep believing the sound was playing, so every later start
    // returned early and the operator had to press the button twice to get it back
    // ("trzeba jeszcze raz ... wlaczac dzwiek"). Leaving the loop means "not
    // playing", and audioWatchdog() starts a fresh one if sound is still wanted.
    if (audioPump.gen === gen) {
      audioPump.mode = 'idle';
      if (state.audioPlaying) {
        state.audioPlaying = false;
        updateAudioState();
        stopScope();
        log(t('log.audioLost'), 'warn');
      }
    }
  }
}

function stopPump() {
  audioPump.gen += 1;
  if (audioPump.abort) audioPump.abort.abort();
  audioPump.abort = null;
  audioPump.next = 0;
  // Whatever was already planned belongs to the session being stopped: leaving it
  // in the graph would play it over the next one, or over a silence the operator
  // asked for.
  pumpDropScheduled(0);
}

// Start the sound: our own pump when the camera speaks plain PCM WAV, the
// element when it does not (another encoder, or a proxy rewriting the stream).
async function startAudioStream() {
  stopPump();
  try {
    await pumpAudio(camAudioUrl());
    audioPump.mode = 'pump';
    return true;
  } catch {
    stopPump();
    audioPump.mode = 'element';
    if (scope.audio && !scope.source) {
      try {
        scope.source = scope.audio.createMediaElementSource(els.audio);
        scope.source.connect(scope.gainNode);
      } catch {
        return false;
      }
    }
    const audio = els.audio;
    if (audio.src !== camAudioUrl()) audio.src = camAudioUrl();
    if (audio.ended) audio.currentTime = 0;
    applyVolume();
    try {
      await audio.play();
      return true;
    } catch {
      return false;
    }
  }
}

function drawSpectrogram() {
  const ctx = scope.imageCtx;
  const canvas = ctx.canvas;
  const w = canvas.width;
  const h = canvas.height;
  if (w < 2 || h < 2) return;

  ctx.imageSmoothingEnabled = false;
  ctx.drawImage(canvas, -1, 0);  if (!scope.column || scope.column.height !== h) scope.column = ctx.createImageData(1, h);
  const column = scope.column;
  const lut = scopePalette();
  const bins = scope.fft.frequencyBinCount;
  const nyquist = scope.audio.sampleRate / 2;

  // The brightness is the level itself, straight from the fixed decibel window
  // of the analyser: the same sound is equally bright in every column, so the
  // picture can be compared across seconds and the gain knob visibly lifts it.
  for (let y = 0; y < h; y += 1) {
    const hz = SCOPE_MIN_HZ * (SCOPE_MAX_HZ / SCOPE_MIN_HZ) ** (1 - y / (h - 1));
    const bin = Math.min(bins - 1, Math.round((hz / nyquist) * bins));
    const level = scope.fftBytes[bin] / 255;
    const p = Math.round(255 * Math.max(0, (level - 0.16) / 0.84) ** 0.8) * 3;
    const i = y * 4;
    column.data[i] = lut[p];
    column.data[i + 1] = lut[p + 1];
    column.data[i + 2] = lut[p + 2];
    column.data[i + 3] = 255;
  }
  ctx.putImageData(column, w - 1, 0);

  // No words stamped inside the picture any more: the spectrogram shares its
  // frequency axis with the spectrum beside it, which already carries the ticks
  // and the two plain words, and a second set on top of a bright heat map read
  // as noise rather than as an axis.
}

function drawSpectrum() {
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
    const level = peak / 255;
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

  drawFilterCurve(ctx, w, base);
}

// The filter drawn on top of the spectrum, from the node's own coefficients.
// It shares the bars' vertical scale: 0 dB (nothing cut) sits exactly at the
// top where the loudest bar ends, and -80 dB touches the floor, so the dashed
// line really does show which bars it is pushing down. Seeing the curve move
// while the bars disappear behind it is the whole lesson.
function drawFilterCurve(ctx, w, base) {
  const node = scope.filterNode;
  if (!node || audioSettings.filter === 'allpass' || w < 8) return;
  const points = 96;
  const freqs = new Float32Array(points);
  const mag = new Float32Array(points);
  const phase = new Float32Array(points);
  for (let i = 0; i < points; i += 1) {
    freqs[i] = AUDIO_FMIN * (AUDIO_FMAX / AUDIO_FMIN) ** (i / (points - 1));
  }
  try {
    node.getFrequencyResponse(freqs, mag, phase);
  } catch {
    return;
  }
  const yOf = (db) => base - 1 - (clamp(db, -80, 0) / 80) * (base - 9);
  ctx.save();
  ctx.beginPath();
  for (let i = 0; i < points; i += 1) {
    const x = (i / (points - 1)) * (w - 1);
    const db = 20 * Math.log10(Math.max(1e-6, mag[i]));
    if (i === 0) ctx.moveTo(x, yOf(db));
    else ctx.lineTo(x, yOf(db));
  }
  ctx.setLineDash([4, 3]);
  ctx.strokeStyle = 'rgba(232, 140, 80, 0.95)';
  ctx.lineWidth = Math.max(1, window.devicePixelRatio > 1 ? 1.5 : 1);
  ctx.stroke();
  ctx.restore();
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
  // Trigger on the first rising zero crossing, so a steady tone stands still
  // instead of sliding sideways from frame to frame.
  let start = 0;
  for (let i = 1; i < n >> 1; i += 1) {
    if (data[i - 1] < 128 && data[i] >= 128) {
      start = i;
      break;
    }
  }

  // The height is absolute: 255 is the loudest level the converter can report,
  // so a tall wave really is a loud sound, and the gain slider or a filter
  // changes the height the same way it changes what you hear.
  const mid = h / 2;
  const yOf = (value) => mid - ((value - 128) / 128) * (mid - 4);
  const span = Math.max(1, n - start);
  // One column of pixels covers several samples; drawing just one of them would
  // alias a high tone into a slow phantom wobble, so each column shows the whole
  // range it covers, the way a real scope does.
  const upper = new Float32Array(w);
  const lower = new Float32Array(w);
  for (let x = 0; x < w; x += 1) {
    const from = start + Math.floor((x / w) * span);
    const to = Math.min(n, Math.max(from + 1, start + Math.floor(((x + 1) / w) * span)));
    let lo = 255;
    let hi = 0;
    for (let i = from; i < to; i += 1) {
      if (data[i] < lo) lo = data[i];
      if (data[i] > hi) hi = data[i];
    }
    if (lo > hi) lo = hi = 128;
    upper[x] = yOf(hi);
    lower[x] = yOf(lo);
  }

  ctx.beginPath();
  ctx.moveTo(0, lower[0]);
  for (let x = 1; x < w; x += 1) ctx.lineTo(x, lower[x]);
  for (let x = w - 1; x >= 0; x -= 1) ctx.lineTo(x, upper[x]);
  ctx.closePath();
  ctx.fillStyle = 'rgba(224, 122, 63, 0.22)';
  ctx.fill();

  ctx.beginPath();
  for (let x = 0; x < w; x += 1) {
    if (x === 0) ctx.moveTo(x, upper[x]);
    else ctx.lineTo(x, upper[x]);
  }
  ctx.strokeStyle = 'rgba(240, 169, 110, 0.9)';
  ctx.lineWidth = Math.max(1, window.devicePixelRatio > 1 ? 1.5 : 1);
  ctx.stroke();
}

function drawScope(now = performance.now()) {
  if (!scope.fft || !scope.imageCtx || document.hidden) return;
  scope.fft.getByteFrequencyData(scope.fftBytes);
  scope.wave.getByteTimeDomainData(scope.waveBytes);

  if (audioSettings.gainMode === 'auto') autoGainTick();

  const columnMs = 1000 / SCOPE_FPS;
  const since = now - (scope.timer ? scope.timer.lastColumn : 0);
  if (!scope.timer || since >= columnMs) {
    if (scope.timer) scope.timer.lastColumn = now;
    drawSpectrogram();
  }
  drawSpectrum();
  drawOscillogram();
}

/* ------------------------------------------------------------ audio knobs */

// The sound card is a toy box: gain (auto or by hand) and one biquad that can
// be a low pass, a high pass or a band pass. Everything runs in the browser, so
// the plots and the speaker hear exactly the same filtered signal.
const AUDIO_FMIN = SCOPE_MIN_HZ;
const AUDIO_FMAX = SCOPE_MAX_HZ;
const AUDIO_DEFAULTS = { gainMode: 'auto', gainDb: 0, filter: 'allpass', cutoff: 500, width: 50 };
const audioSettings = { ...AUDIO_DEFAULTS, ...(store.get('audio.set', {}) || {}) };

const cutoffFromSlider = (v) => AUDIO_FMIN * (AUDIO_FMAX / AUDIO_FMIN) ** (clamp(v, 0, 1000) / 1000);
const widthQ = (v) => 0.7 * (8 / 0.7) ** (1 - clamp(v, 0, 100) / 100);
const dbToGain = (db) => 10 ** (db / 20);

function fmtHz(hz) {
  return hz >= 1000 ? `${(hz / 1000).toFixed(1)} kHz` : `${Math.round(hz)} Hz`;
}

// Frequency of a point on the log axis both plots use.
function axisFraction(hz) {
  return Math.log(clamp(hz, AUDIO_FMIN, AUDIO_FMAX) / AUDIO_FMIN) / Math.log(AUDIO_FMAX / AUDIO_FMIN);
}

// The band the filter keeps, as frequencies. Everything outside it gets shaded
// on the spectrogram, so the picture says what the ear hears. A band-stop does
// the opposite — it kills the middle and keeps the sides — and is reported as
// `notch` so the overlay can shade the hole instead of the surroundings.
function audioPassBand() {
  const centre = cutoffFromSlider(audioSettings.cutoff);
  if (audioSettings.filter === 'lowpass') return { lo: AUDIO_FMIN, hi: centre };
  if (audioSettings.filter === 'highpass') return { lo: centre, hi: AUDIO_FMAX };
  if (audioSettings.filter === 'bandpass' || audioSettings.filter === 'bandstop') {
    const bw = centre / widthQ(audioSettings.width);
    return {
      lo: Math.max(AUDIO_FMIN, centre - bw / 2),
      hi: Math.min(AUDIO_FMAX, centre + bw / 2),
      notch: audioSettings.filter === 'bandstop',
    };
  }
  return null;
}

// Volume is a multiplier on the same gain node the automatic level drives, so
// one knob is the listener's and the other belongs to the analysis — neither
// cancels the other, and the plots keep showing the signal that comes out.
function audioVolumeFraction() {
  return clamp(Number(els.audioVolume ? els.audioVolume.value : 100) / 100, 0, 1);
}

// The slider sits in the sound panel beside a readout, so the number has to
// follow the thumb: "70 %" says more to a seven-year-old than a bar length.
function renderAudioVolume() {
  if (els.valAudioVolume) els.valAudioVolume.textContent = `${Math.round(audioVolumeFraction() * 100)} %`;
}

function appliedGainDb() {
  return audioSettings.gainMode === 'auto' ? scope.autoDb : audioSettings.gainDb;
}

function applyGain() {
  if (scope.gainNode) scope.gainNode.gain.value = dbToGain(appliedGainDb());
}

// The element's own volume is pinned to full while the graph is in charge: in
// Chrome it scales what a MediaElementSource hands over, so turning the speaker
// down would empty the plots. Without a graph (no CORS, no analysis) the element
// is the only volume there is.
function applyVolume() {
  if (scope.volumeNode) scope.volumeNode.gain.value = audioVolumeFraction();
  els.audio.volume = scope.volumeNode ? 1 : audioVolumeFraction();
  renderAudioVolume();
}

function applyAudioSettings() {
  if (scope.filterNode) {
    // Web Audio calls the band-stop "notch"; everything else keeps its own name.
    scope.filterNode.type = audioSettings.filter === 'bandstop' ? 'notch' : audioSettings.filter;
    scope.filterNode.frequency.value = cutoffFromSlider(audioSettings.cutoff);
    // Low and high pass stay gentle (Butterworth); the two band filters use the
    // width slider as their Q, which is what makes the band narrow or wide.
    const bandFilter = audioSettings.filter === 'bandpass' || audioSettings.filter === 'bandstop';
    scope.filterNode.Q.value = bandFilter ? widthQ(audioSettings.width) : 0.7;
  }
  applyGain();
  applyVolume();
}

// Auto gain: follow the loudness of the room so a whisper and a shout both land
// in the middle of the plots. The step is slow on purpose - a gain that chases
// every syllable turns speech into a pumping mess.
function autoGainTick() {
  if (!scope.gainNode || !scope.agc || !scope.agcBytes) return;
  scope.agc.getByteTimeDomainData(scope.agcBytes);
  const data = scope.agcBytes;
  let sum = 0;
  for (let i = 0; i < data.length; i += 1) {
    const v = (data[i] - 128) / 128;
    sum += v * v;
  }
  const rms = Math.sqrt(sum / data.length);
  const target = 0.12;
  // `wanted` is how many decibels the gain still needs (the level is measured
  // after the gain, so the error is already relative to what is applied now):
  // add a little of it each frame and the loop settles where rms == target.
  // While the room is silent there is nothing to measure, so the gain holds
  // still instead of winding up to maximum on the noise floor.
  if (rms >= 0.0005) {
    const wanted = 20 * Math.log10(target / rms);
    scope.autoDb = clamp(scope.autoDb + wanted * 0.08, -20, 24);
    applyGain();
    if (els.valAudioGain) setGainReadout(scope.autoDb, true);
  }
}

// The gain readout, in both languages a child meets here: decibels on the first
// line and the plain multiplier underneath. +6 dB really is ×2 and −6 dB is
// ×0.5, so the pair teaches the scale instead of hiding it.
function fmtTimes(db) {
  const times = 10 ** (db / 20);
  const text = times >= 10 ? times.toFixed(1) : times >= 1 ? times.toFixed(1) : times.toFixed(2);
  // "1.0" reads as "1", "0.50" as "0.5": trailing zeros are noise here.
  return `×${text.replace(/\.0+$/, '').replace(/(\.\d*?)0+$/, '$1')}`;
}

function setGainReadout(db, auto) {
  if (!els.valAudioGain) return;
  if (!els.gainHead || !els.gainHead.isConnected) {
    els.valAudioGain.textContent = '';
    els.gainHead = document.createTextNode('');
    els.gainTimes = document.createElement('i');
    els.valAudioGain.append(els.gainHead, els.gainTimes);
  }
  const rounded = Math.round(db);
  const sign = rounded > 0 ? '+' : '';
  const head = auto ? `auto ${sign}${rounded} dB` : `${sign}${rounded} dB`;
  if (els.gainHead.nodeValue !== head) els.gainHead.nodeValue = head;
  const times = fmtTimes(rounded);
  if (els.gainTimes.textContent !== times) els.gainTimes.textContent = times;
}

function updateBandOverlay() {
  const band = audioPassBand();
  const set = (node, top, height) => {
    if (!node) return;
    if (top === null) {
      node.hidden = true;
      return;
    }
    node.hidden = false;
    node.style.top = `${top}%`;
    node.style.height = `${height}%`;
  };
  if (!band) {
    set(els.cutHigh, null, 0);
    set(els.cutLow, null, 0);
    return;
  }
  const yHi = (1 - axisFraction(band.hi)) * 100;
  const yLo = (1 - axisFraction(band.lo)) * 100;
  if (band.notch) {
    // A band-stop keeps the sides, so the hatch goes over the hole in the middle
    // instead of around it.
    set(els.cutHigh, yHi, Math.max(0, yLo - yHi));
    set(els.cutLow, null, 0);
    return;
  }
  set(els.cutHigh, 0, yHi);        // everything above the pass band
  set(els.cutLow, yLo, 100 - yLo); // everything below it
}

function renderAudioSettings() {
  for (const chip of els.audioGainMode?.querySelectorAll('[data-gain]') || []) {
    chip.classList.toggle('on', chip.dataset.gain === audioSettings.gainMode);
  }
  for (const chip of els.audioFilter?.querySelectorAll('[data-filter]') || []) {
    chip.classList.toggle('on', chip.dataset.filter === audioSettings.filter);
  }
  if (els.audioGain) {
    els.audioGain.value = String(audioSettings.gainDb);
    els.audioGain.disabled = audioSettings.gainMode === 'auto';
  }
  if (els.valAudioGain) {
    // dB for the engineer, × for the child: 0 dB is ×1 (nothing changed), +6 dB
    // is ×2 (twice as loud), −6 dB is ×0.5. Two lines so the slider keeps room.
    const db = audioSettings.gainMode === 'auto' ? scope.autoDb : audioSettings.gainDb;
    setGainReadout(db, audioSettings.gainMode === 'auto');
  }
  if (els.audioCutoff) els.audioCutoff.value = String(audioSettings.cutoff);
  if (els.valAudioCutoff) els.valAudioCutoff.textContent = fmtHz(cutoffFromSlider(audioSettings.cutoff));
  if (els.audioWidth) els.audioWidth.value = String(audioSettings.width);
  if (els.valAudioWidth) els.valAudioWidth.textContent = widthQ(audioSettings.width).toFixed(1);
  if (els.rowAudioWidth) {
    els.rowAudioWidth.hidden = audioSettings.filter !== 'bandpass' && audioSettings.filter !== 'bandstop';
  }
  updateBandOverlay();
}

function saveAudioSettings() {
  store.set('audio.set', audioSettings);
  applyAudioSettings();
  renderAudioSettings();
}

function setupAudioSettings() {
  els.audioGainMode?.addEventListener('click', (event) => {
    const chip = event.target.closest('[data-gain]');
    if (!chip) return;
    audioSettings.gainMode = chip.dataset.gain;
    if (audioSettings.gainMode === 'auto' && scope.gainNode) {
      // Manual gain becomes the starting point of the automatic one: the node
      // carries volume as well, so the level is kept as its own number.
      scope.autoDb = audioSettings.gainDb;
    }
    saveAudioSettings();
  });

  els.audioFilter?.addEventListener('click', (event) => {
    const chip = event.target.closest('[data-filter]');
    if (!chip) return;
    audioSettings.filter = chip.dataset.filter;
    saveAudioSettings();
  });

  els.audioGain?.addEventListener('input', () => {
    audioSettings.gainDb = Number(els.audioGain.value);
    audioSettings.gainMode = 'manual';
    saveAudioSettings();
  });

  els.audioCutoff?.addEventListener('input', () => {
    audioSettings.cutoff = Number(els.audioCutoff.value);
    saveAudioSettings();
  });

  els.audioWidth?.addEventListener('input', () => {
    audioSettings.width = Number(els.audioWidth.value);
    saveAudioSettings();
  });

  renderAudioSettings();
}


// Frames come from requestAnimationFrame: the bars move with the screen instead
// of on a 33 ms timer that drifts against it. The spectrogram still scrolls at
// SCOPE_FPS columns per second, because its horizontal axis is time and a 120 Hz
// screen must not stretch it.
function startScope() {
  if (!els.scope || !scope.audio) return;
  if (scope.audio.state === 'suspended') scope.audio.resume().catch(() => {});
  if (scope.timer) return;
  prepareScope();
  els.scope.dataset.state = 'live';
  scope.timer = { raf: 0, lastColumn: 0 };
  const frame = (now) => {
    if (!scope.timer) return;
    scope.timer.raf = requestAnimationFrame(frame);
    drawScope(now);
  };
  scope.timer.raf = requestAnimationFrame(frame);
  drawScope(performance.now());
}

function stopScope() {
  if (scope.timer && scope.timer.raf) cancelAnimationFrame(scope.timer.raf);
  scope.timer = null;
  if (els.scope) els.scope.dataset.state = 'idle';
  clearScope();
}

/* ------------------------------------------------------------- signal plot */

// Two links, one plot, one sample per second: the rover's own board and the
// camera. Driving away from the router shows both lines sinking into the red
// bands, which is the whole point — a number in decibels says nothing to a
// child, and now they can see *which* of the two is dropping.
const SIGNAL_MIN_DBM = -95;
const SIGNAL_MAX_DBM = -30;
const SIGNAL_POINTS = 300;        // five minutes of history
const SIGNAL_SAMPLE_MS = 1000;
const SIGNAL_SERIES = [
  { key: 'rover', el: 'sigRover', colour: 'rgba(232, 140, 80, 0.95)' },
  { key: 'cam', el: 'sigCam', colour: 'rgba(120, 176, 214, 0.95)' },
];

const signalPlot = {
  ctx: null,
  timer: null,
  history: { rover: [], cam: [] },
};

function signalValue(kind) {
  if (kind === 'cam') {
    const cam = state.camTele;
    if (!cam) return null;
    const rssi = Number(cam.rssi);
    return Number.isFinite(rssi) && rssi !== 0 ? rssi : null;
  }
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

// Each line is stroked on its own, in its own colour: the bands already say how
// good the signal is, the colour says which machine it belongs to.
function strokeSignal(ctx, values, colour, top, bottom, w) {
  if (values.length < 2) return;
  // While the buffer fills up the few samples are spread over the whole width;
  // once it is full the plot becomes a rolling five-minute window.
  const span = Math.max(2, Math.min(SIGNAL_POINTS, values.length));
  const step = w / (span - 1);
  const offset = span - values.length;

  ctx.lineWidth = Math.max(1.4, window.devicePixelRatio > 1 ? 2 : 1.6);
  ctx.lineJoin = 'round';
  ctx.lineCap = 'round';
  ctx.strokeStyle = colour;
  ctx.beginPath();
  let open = false;
  let last = null;
  values.forEach((value, index) => {
    if (value === null) {
      open = false;
      return;
    }
    // Break the line where there was no reading instead of drawing a slope that
    // never happened.
    const x = (offset + index) * step;
    const y = signalY(value, top, bottom);
    if (!open) {
      ctx.moveTo(x, y);
      open = true;
    } else {
      ctx.lineTo(x, y);
    }
    last = [x, y, value];
  });
  ctx.stroke();

  if (last) {
    const level = signalLevel(last[2]);
    ctx.beginPath();
    ctx.arc(last[0], last[1], 2.8, 0, Math.PI * 2);
    ctx.fillStyle = level ? level.colour : colour;
    ctx.fill();
  }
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

  for (const series of SIGNAL_SERIES) {
    strokeSignal(ctx, signalPlot.history[series.key], series.colour, top, bottom, w);
  }

  ctx.textBaseline = 'top';
  ctx.font = '9px "JetBrains Mono", ui-monospace, monospace';
  ctx.fillStyle = 'rgba(120, 140, 160, 0.7)';
  ctx.textAlign = 'left';
  // The ends of the scale use the same words as the bands and the pill, so the
  // top of the plot and the caption of the line never disagree.
  ctx.fillText(t('signal.veryGood'), 4, 3);
  ctx.textBaseline = 'bottom';
  ctx.fillText(t('signal.veryBad'), 4, h - 3);
}

function signalLegend(el, value) {
  if (!el) return;
  const level = value === null ? null : signalLevel(value);
  el.textContent = level ? `${t(level.key)} · ${Math.round(value)} dBm` : '—';
  el.dataset.kind = level ? level.kind : '';
}

function sampleSignal() {
  for (const series of SIGNAL_SERIES) {
    const history = signalPlot.history[series.key];
    const value = signalValue(series.key);
    history.push(value);
    if (history.length > SIGNAL_POINTS) history.shift();
    signalLegend(els[series.el], value);
  }
  if (!document.hidden) drawSignalPlot();
}

function startSignalPlot() {
  if (signalPlot.timer) return;
  signalPlot.ctx = scopeContext(els.scopeSignal);
  sampleSignal();
  signalPlot.timer = setInterval(sampleSignal, SIGNAL_SAMPLE_MS);
}

/* ------------------------------------------------------------ power monitor
 * Three circuits, three charts. The samples arrive with the telemetry frame
 * (10 Hz), so the history is a fixed-capacity ring buffer in the browser: the
 * rover never has to remember a trend, and switching the window is instant.
 */

const POWER_SECTIONS = [
  { key: 'drive', colour: '#e07a3f', fill: 'rgba(224, 122, 63, 0.16)' },
  { key: 'arm', colour: '#5b9bd5', fill: 'rgba(91, 155, 213, 0.16)' },
  { key: 'navcam', colour: '#4fbf87', fill: 'rgba(79, 191, 135, 0.16)' },
];

/* ------------------------------------------------------------------ battery
 * The pack's verdict comes from the rover - it looks at the worst of its three
 * rails - so the panel never guesses it from a single number. While it says the
 * rail is low, the picture carries a BAT plate in its bottom-left corner, the way a
 * camera shows its own battery: the operator flies this rover by looking at that
 * picture, and a warning anywhere else is a warning in the wrong place.
 */
const BATTERY_EMPTY_MV = 4200;   // where the little bar is drawn empty

const batteryView = {
  low: false,
  critical: false,
  mv: null,
  warnMv: 4700,
};

function applyBatteryTelemetry(power) {
  const data = (power && power.battery) || null;
  batteryView.low = !!(data && data.low);
  batteryView.critical = !!(data && data.critical);
  const mv = data ? Number(data.mv) : NaN;
  batteryView.mv = Number.isFinite(mv) && mv > 0 ? mv : null;
  const warn = data ? Number(data.warnMv) : NaN;
  batteryView.warnMv = Number.isFinite(warn) && warn > 0 ? warn : 4700;
  renderBattery();
}

// How much of the little bar is filled: the threshold is the top, 4.2 V the bottom,
// so the bar is half full exactly when the pack is halfway into trouble.
function batteryLevel() {
  if (batteryView.mv === null) return 0;
  const span = Math.max(1, batteryView.warnMv - BATTERY_EMPTY_MV);
  return clamp((batteryView.mv - BATTERY_EMPTY_MV) / span, 0, 1);
}

// "BAT 4.62 V" - the word every camera uses and the number that says how bad it is.
// Without a voltage to report it still says BAT, because the verdict is the point.
function batteryText() {
  if (batteryView.mv === null) return 'BAT';
  return `BAT ${(batteryView.mv / 1000).toFixed(2)} V`;
}

function renderBattery() {
  if (!els.hudBat) return;
  els.hudBat.hidden = !batteryView.low;
  if (!batteryView.low) return;
  els.hudBat.dataset.critical = String(batteryView.critical);
  els.hudBat.style.setProperty('--fill', `${Math.round(batteryLevel() * 100)}%`);
  if (els.hudBatText) els.hudBatText.textContent = batteryText();
}
const POWER_RANGES = [15, 30, 60, 120];
const POWER_HZ = 5;                  // the rover sends power every second frame
const POWER_CAPACITY = 120 * POWER_HZ;
const POWER_SCALES = [100, 200, 250, 500, 750, 1000, 1500, 2000, 2500, 3000, 4000, 5000, 8000];

const powerView = {
  rangeSec: 60,
  paused: false,
  frozenAt: 0,
  sample: {},        // key -> [{ t, ma }]
  ctx: {},           // key -> 2d context
  cells: {},         // key -> { article, pill, ... }
  lastData: null,
  drawing: false,
};

function powerCells() {
  if (Object.keys(powerView.cells).length) return powerView.cells;
  for (const section of POWER_SECTIONS) {
    const article = els.powerGrid
      ? els.powerGrid.querySelector(`[data-power="${section.key}"]`)
      : null;
    if (!article) continue;
    powerView.cells[section.key] = {
      article,
      pill: article.querySelector('[data-power-pill]'),
      ma: article.querySelector('[data-power-ma]'),
      mv: article.querySelector('[data-power-mv]'),
      mw: article.querySelector('[data-power-mw]'),
      peak: article.querySelector('[data-power-peak]'),
      wh: article.querySelector('[data-power-wh]'),
      mah: article.querySelector('[data-power-mah]'),
      limit: article.querySelector('[data-power-limit]'),
      caption: article.querySelector('[data-power-caption]'),
      canvas: article.querySelector('[data-power-canvas]'),
      peakBtn: article.querySelector('[data-power-peak-reset]'),
      energyBtn: article.querySelector('[data-power-energy-reset]'),
    };
    powerView.sample[section.key] = [];
  }
  return powerView.cells;
}

function formatMa(value) {
  const v = Number(value);
  if (!Number.isFinite(v)) return '—';
  return Math.abs(v) >= 1000 ? `${(v / 1000).toFixed(2)} A` : `${Math.round(v)} mA`;
}

function formatWatts(value) {
  const v = Number(value);
  if (!Number.isFinite(v)) return '—';
  return v >= 1000 ? `${(v / 1000).toFixed(2)} W` : `${Math.round(v)} mW`;
}

// Rounds the top of the chart up to a value a person reads without thinking:
// a scale that ends at 1379 mA is harder to judge than one that ends at 1500.
function powerScale(maxMa) {
  const wanted = Math.max(100, Number(maxMa) || 0);
  return POWER_SCALES.find((step) => step >= wanted) || 8000;
}

// The threshold is not part of the scale unless the data comes close to it: a
// chart that always ends at 2 A draws a 40 mA motor as a flat line along the
// bottom, which is what the operator complained about. The dashed trip line
// simply stays off the top (and the card still names the threshold in words)
// until the current gets within ~half of it.
function powerScaleFor(peakMa, tripMa) {
  const peak = Math.max(0, Number(peakMa) || 0);
  const trip = Number(tripMa) || 0;
  const nearTrip = trip > 0 && peak > trip * 0.55;
  return powerScale(nearTrip ? Math.max(trip, peak) : peak * 1.15);
}

function pushPowerSample(key, ma) {
  const history = powerView.sample[key];
  if (!history) return;
  const now = Date.now() / 1000;
  history.push({ t: now, ma: Number.isFinite(ma) ? ma : null });
  // Keep one extra window so switching to a longer range still has data.
  const keep = POWER_CAPACITY;
  if (history.length > keep) history.splice(0, history.length - keep);
}

function powerStatusKey(section) {
  if (!section) return 'offline';
  if (section.alarm && section.alarm.active) return 'overload';
  const status = String(section.status || 'offline');
  if (status === 'ok') return 'ok';
  if (status === 'stale') return 'stale';
  return 'offline';
}

function applyPowerTelemetry(power) {
  const cells = powerCells();
  powerView.lastData = power || null;
  applyBatteryTelemetry(power);
  if (!power) return;

  let present = 0;
  for (const section of POWER_SECTIONS) {
    const data = power[section.key] || {};
    const cell = cells[section.key];
    const kind = powerStatusKey(data);
    if (data.present) present += 1;
    if (!cell) continue;

    if (!powerView.paused) pushPowerSample(section.key, data.ma);

    cell.article.dataset.status = kind;
    if (cell.pill) {
      cell.pill.textContent = t(`power.state.${kind}`);
    }
    if (cell.ma) cell.ma.textContent = kind === 'ok' || kind === 'overload' ? formatMa(data.ma) : '—';
    if (cell.mv) cell.mv.textContent = Number.isFinite(data.mv) ? `${(data.mv / 1000).toFixed(2)} V` : '—';
    if (cell.mw) cell.mw.textContent = formatWatts(data.mw);
    if (cell.peak) cell.peak.textContent = formatMa(data.peakMa);
    if (cell.wh) cell.wh.textContent = Number.isFinite(data.wh) ? `${data.wh.toFixed(3)} Wh` : '—';
    if (cell.mah) cell.mah.textContent = Number.isFinite(data.mah) ? `${data.mah} mAh` : '—';

    const trip = Number(data.limit && data.limit.tripMa) || 0;
    const active = !!(data.limit && data.limit.active);
    if (cell.limit) {
      // The threshold alone leaves the question open: is anything watching it?
      // The second half of the line answers that, including when it cannot.
      const threshold = trip > 0 ? t('power.trip', { ma: trip }) : t('power.tripOff');
      cell.limit.textContent = `${threshold} · ${t(active ? 'power.protectionOn' : 'power.noProtection')}`;
    }
    if (cell.caption) {
      const peakInWindow = Math.max(0, ...powerView.sample[section.key].slice(-powerView.rangeSec * POWER_HZ).map((s) => s.ma || 0));
      const scale = powerScaleFor(peakInWindow, trip);
      cell.caption.textContent = `${powerView.rangeSec} s · ${t('power.scaleTo', { ma: scale })}`;
    }
    const offline = kind === 'offline';
    if (cell.peakBtn) cell.peakBtn.disabled = offline;
    if (cell.energyBtn) cell.energyBtn.disabled = offline;
  }

  if (els.powerBus) {
    els.powerBus.textContent = `${present}/3 INA219`;
    els.powerBus.dataset.state = present === 3 ? 'ok' : (present === 0 ? 'bad' : 'warn');
  }

  const alarmed = POWER_SECTIONS.map((s) => ({ s, a: (power[s.key] || {}).alarm }))
    .filter((entry) => entry.a && entry.a.active);
  if (els.powerAlarm) {
    els.powerAlarm.hidden = alarmed.length === 0;
    if (alarmed.length && els.powerAlarmText) {
      els.powerAlarmText.textContent = alarmed
        .map((entry) => `${t(`power.${entry.s.key}`)}: ${entry.a.reason || ''}`)
        .join(' · ');
    }
  }

  schedulePowerDraw();
}

function preparePowerCanvas(cell) {
  if (!cell || !cell.canvas) return null;
  const dpr = Math.min(window.devicePixelRatio || 1, 2);
  const rect = cell.canvas.getBoundingClientRect();
  const width = Math.max(40, Math.round(rect.width * dpr));
  const height = Math.max(30, Math.round(rect.height * dpr));
  if (cell.canvas.width !== width) cell.canvas.width = width;
  if (cell.canvas.height !== height) cell.canvas.height = height;
  if (!powerView.ctx[cell.canvas.dataset.key || '']) {
    // willReadFrequently is not needed here: nothing is read back from these.
  }
  const ctx = cell.canvas.getContext('2d');
  return ctx;
}

function drawPowerChart(key) {
  const cell = powerCells()[key];
  const ctx = preparePowerCanvas(cell);
  if (!ctx) return;
  const w = ctx.canvas.width;
  const h = ctx.canvas.height;
  ctx.clearRect(0, 0, w, h);
  if (w < 8 || h < 8) return;

  const section = POWER_SECTIONS.find((s) => s.key === key);
  const data = (powerView.lastData && powerView.lastData[key]) || {};
  const trip = Number(data.limit && data.limit.tripMa) || 0;
  const windowSec = powerView.rangeSec;
  const now = powerView.paused && powerView.frozenAt ? powerView.frozenAt : Date.now() / 1000;
  const from = now - windowSec;

  const history = powerView.sample[key] || [];
  const visible = history.filter((sample) => sample.t >= from);
  let peakInWindow = 0;
  for (const sample of visible) {
    if (sample.ma !== null && sample.ma > peakInWindow) peakInWindow = sample.ma;
  }
  const scale = powerScaleFor(peakInWindow, trip);

  const top = 4;
  const bottom = h - 4;
  const yOf = (ma) => bottom - (clamp(ma / scale, 0, 1) * (bottom - top));

  // Grid at a quarter, a half and three quarters: enough to judge a value, few
  // enough to stay out of the way of a 54 px tall plot.
  ctx.strokeStyle = 'rgba(120, 140, 160, 0.14)';
  ctx.lineWidth = 1;
  for (const part of [0.25, 0.5, 0.75]) {
    const y = Math.round(top + (bottom - top) * part) + 0.5;
    ctx.beginPath();
    ctx.moveTo(0, y);
    ctx.lineTo(w, y);
    ctx.stroke();
  }

  if (trip > 0 && trip <= scale) {
    ctx.save();
    ctx.strokeStyle = 'rgba(242, 193, 78, 0.75)';
    ctx.setLineDash([4, 4]);
    const y = Math.round(yOf(trip)) + 0.5;
    ctx.beginPath();
    ctx.moveTo(0, y);
    ctx.lineTo(w, y);
    ctx.stroke();
    ctx.restore();
  }

  if (visible.length >= 2) {
    const xOf = (t) => ((t - from) / windowSec) * w;
    ctx.beginPath();
    let open = false;
    let lastPoint = null;
    for (const sample of visible) {
      if (sample.ma === null) {
        open = false;
        continue;
      }
      const x = xOf(sample.t);
      const y = yOf(sample.ma);
      if (!open) {
        ctx.moveTo(x, y);
        open = true;
      } else {
        ctx.lineTo(x, y);
      }
      lastPoint = { x, y };
    }
    // Area under the line, then the line itself: the fill makes a 20 mA idle
    // current visible instead of leaving an empty box.
    if (lastPoint) {
      ctx.save();
      ctx.lineTo(lastPoint.x, bottom);
      ctx.lineTo(xOf(visible.find((s) => s.ma !== null).t), bottom);
      ctx.closePath();
      ctx.fillStyle = section.fill;
      ctx.fill();
      ctx.restore();
    }
    ctx.strokeStyle = section.colour;
    ctx.lineWidth = Math.max(1.2, window.devicePixelRatio > 1 ? 1.8 : 1.4);
    ctx.lineJoin = 'round';
    ctx.lineCap = 'round';
    ctx.beginPath();
    open = false;
    for (const sample of visible) {
      if (sample.ma === null) {
        open = false;
        continue;
      }
      const x = xOf(sample.t);
      const y = yOf(sample.ma);
      if (!open) {
        ctx.moveTo(x, y);
        open = true;
      } else {
        ctx.lineTo(x, y);
      }
    }
    ctx.stroke();
    if (lastPoint) {
      ctx.beginPath();
      ctx.arc(lastPoint.x, lastPoint.y, 2.4, 0, Math.PI * 2);
      ctx.fillStyle = section.colour;
      ctx.fill();
    }
  }

  // Scale ends, tiny and grey: they are reference, not data.
  ctx.fillStyle = 'rgba(127, 147, 168, 0.75)';
  ctx.font = '9px "JetBrains Mono", ui-monospace, monospace';
  ctx.textAlign = 'right';
  ctx.textBaseline = 'top';
  ctx.fillText(String(scale), w - 3, 2);
  ctx.textBaseline = 'bottom';
  ctx.fillText('0', w - 3, h - 2);
}

function schedulePowerDraw() {
  if (powerView.drawing) return;
  powerView.drawing = true;
  requestAnimationFrame(() => {
    powerView.drawing = false;
    for (const section of POWER_SECTIONS) drawPowerChart(section.key);
  });
}

function setPowerRange(seconds) {
  const value = POWER_RANGES.includes(Number(seconds)) ? Number(seconds) : 60;
  powerView.rangeSec = value;
  if (els.powerRange) {
    for (const chip of els.powerRange.querySelectorAll('[data-range]')) {
      chip.classList.toggle('on', Number(chip.dataset.range) === value);
    }
  }
  for (const section of POWER_SECTIONS) {
    const cell = powerCells()[section.key];
    if (cell && cell.caption) {
      cell.caption.textContent = `${value} s · ${t('power.scaleTo', { ma: powerScale(0) })}`;
    }
  }
  schedulePowerDraw();
}

function setPowerMode(mode, save) {
  const value = mode === 'detail' ? 'detail' : 'compact';
  if (els.cardPower) els.cardPower.dataset.mode = value;
  if (els.powerMode) {
    for (const chip of els.powerMode.querySelectorAll('[data-power-mode]')) {
      chip.classList.toggle('on', chip.dataset.powerMode === value);
    }
  }
  if (save) store.set('power.mode', value);
  // The card just changed height, so the canvases have a new box to fill. The
  // ResizeObserver on the grid does it too, but not in the same frame.
  schedulePowerDraw();
}

function setPowerPaused(paused) {
  powerView.paused = paused;
  powerView.frozenAt = paused ? Date.now() / 1000 : 0;
  if (els.powerPause) {
    els.powerPause.classList.toggle('on', paused);
    els.powerPause.textContent = t(paused ? 'power.resume' : 'power.pause');
  }
  schedulePowerDraw();
}

function setupPower() {
  const cells = powerCells();
  setPowerMode(store.get('power.mode'), false);
  if (els.powerMode) {
    els.powerMode.addEventListener('click', (event) => {
      const chip = event.target.closest('[data-power-mode]');
      if (chip) setPowerMode(chip.dataset.powerMode, true);
    });
  }
  if (els.powerRange) {
    els.powerRange.addEventListener('click', (event) => {
      const chip = event.target.closest('[data-range]');
      if (chip) setPowerRange(chip.dataset.range);
    });
  }
  if (els.powerPause) {
    els.powerPause.addEventListener('click', () => setPowerPaused(!powerView.paused));
  }
  if (els.powerAlarmReset) {
    els.powerAlarmReset.addEventListener('click', () => {
      send({ type: 'power', section: 'all', what: 'alarm' });
      log(t('log.powerAlarmCleared'));
    });
  }
  for (const section of POWER_SECTIONS) {
    const cell = cells[section.key];
    if (!cell) continue;
    if (cell.peakBtn) {
      cell.peakBtn.addEventListener('click', () => {
        send({ type: 'power', section: section.key, what: 'peak' });
        log(t('log.powerPeakReset', { section: t(`power.${section.key}`) }));
      });
    }
    if (cell.energyBtn) {
      cell.energyBtn.addEventListener('click', () => {
        send({ type: 'power', section: section.key, what: 'energy' });
        log(t('log.powerEnergyReset', { section: t(`power.${section.key}`) }));
      });
    }
  }
  setPowerRange(powerView.rangeSec);
  if (typeof ResizeObserver === 'function' && els.powerGrid) {
    new ResizeObserver(() => schedulePowerDraw()).observe(els.powerGrid);
  }
}

/* ------------------------------------------------------------- proximity
 * One HC-SR04, one honest number. The chart keeps a minute at the telemetry
 * rate; the gauge maps the four bands the operator agreed to (15 / 25 / 50 cm)
 * onto equal widths, because the first 15 cm matter far more than whether the
 * wall is at 200 or 400. No reading is drawn as grey, never as "clear".
 */

const PROX_HZ = 10;
const PROX_CAPACITY = 60 * PROX_HZ;
// The card's own scale: green above 50 cm, yellow to 25, orange to 15, red below.
// These numbers are a display band, not a limit: the drive never reads them.
const PROX_BANDS = { near: 50, close: 25, stop: 15 };
const PROX_ZONES = [
  { key: 'stop', upTo: PROX_BANDS.stop },
  { key: 'close', upTo: PROX_BANDS.close },
  { key: 'near', upTo: PROX_BANDS.near },
  { key: 'clear', upTo: 400 },
];

const proxView = {
  history: [],          // { t, cm } with cm null when there was no valid reading
  ctx: null,
  drawing: false,
  sonar: null,
};

function proxZone(cm) {
  if (!Number.isFinite(cm)) return 'none';
  for (const zone of PROX_ZONES) {
    if (cm < zone.upTo) return zone.key;
  }
  return 'clear';
}

// Marker position inside the gauge: equal slices, fraction within a slice.
function proxGaugePosition(cm) {
  if (!Number.isFinite(cm)) return null;
  let low = 0;
  for (let i = 0; i < PROX_ZONES.length; i += 1) {
    const zone = PROX_ZONES[i];
    const span = zone.upTo - low;
    if (cm < zone.upTo) {
      const within = Math.max(0, Math.min(1, (cm - low) / span));
      return (i + within) / PROX_ZONES.length;
    }
    low = zone.upTo;
  }
  return 1;
}

function pushProxSample(cm) {
  const now = Date.now() / 1000;
  proxView.history.push({ t: now, cm: Number.isFinite(cm) ? cm : null });
  if (proxView.history.length > PROX_CAPACITY) {
    proxView.history.splice(0, proxView.history.length - PROX_CAPACITY);
  }
}

function applySonar(sonar) {
  if (!sonar) return;
  proxView.sonar = sonar;
  const status = String(sonar.status || 'offline');
  const cm = Number(sonar.cm);
  const valid = status === 'valid' && Number.isFinite(cm);
  const zone = valid ? proxZone(cm) : 'none';

  pushProxSample(valid ? cm : null);

  if (els.proxStatus) {
    els.proxStatus.textContent = t(`prox.state.${status}`);
    els.proxStatus.dataset.zone = zone;
  }
  if (els.proxCm) els.proxCm.textContent = valid ? String(Math.round(cm)) : '—';
  if (els.proxGauge) els.proxGauge.dataset.zone = zone;
  if (els.proxMark) {
    const at = proxGaugePosition(valid ? cm : null);
    if (at === null) {
      els.proxMark.hidden = true;
    } else {
      els.proxMark.hidden = false;
      els.proxMark.style.left = `${(at * 100).toFixed(2)}%`;
    }
  }
  if (els.proxVerdict) {
    // The words follow the same four bands as the gauge, so what the card says
    // and what it shows can never disagree. Nothing here reaches the motors.
    const verdictKey = zone === 'stop' ? 'collision'
      : zone === 'close' ? 'close'
      : zone === 'near' ? 'near'
      : zone === 'clear' ? 'clear'
      : 'unknown';
    els.proxVerdict.textContent = t(`prox.verdict.${verdictKey}`);
    els.proxVerdict.dataset.zone = zone;
  }

  scheduleProxDraw();
}

function drawProxChart() {
  const ctx = proxView.ctx;
  if (!ctx) return;
  const w = ctx.canvas.width;
  const h = ctx.canvas.height;
  ctx.clearRect(0, 0, w, h);
  if (w < 8 || h < 8) return;

  const windowSec = 60;
  const now = Date.now() / 1000;
  const from = now - windowSec;
  const visible = proxView.history.filter((sample) => sample.t >= from);
  let peak = 0;
  for (const sample of visible) {
    if (sample.cm !== null && sample.cm > peak) peak = sample.cm;
  }
  const scale = Math.max(60, Math.min(400, Math.ceil(Math.max(peak, PROX_BANDS.near) / 20) * 20));

  const top = 4;
  const bottom = h - 4;
  const yOf = (cm) => bottom - (clamp(cm / scale, 0, 1) * (bottom - top));
  const xOf = (t) => ((t - from) / windowSec) * w;

  // The band edges, dashed: they are the picture's own scale (50 / 25 / 15 cm),
  // not a limit of any kind.
  for (const [value, colour] of [[PROX_BANDS.near, 'rgba(242, 193, 78, 0.5)'],
                                 [PROX_BANDS.close, 'rgba(239, 138, 60, 0.55)'],
                                 [PROX_BANDS.stop, 'rgba(239, 83, 80, 0.6)']]) {
    if (!(value > 0) || value > scale) continue;
    ctx.save();
    ctx.strokeStyle = colour;
    ctx.setLineDash([4, 4]);
    const y = Math.round(yOf(value)) + 0.5;
    ctx.beginPath();
    ctx.moveTo(0, y);
    ctx.lineTo(w, y);
    ctx.stroke();
    ctx.restore();
  }

  if (visible.length >= 2) {
    ctx.strokeStyle = '#ded9c8';
    ctx.lineWidth = Math.max(1.2, window.devicePixelRatio > 1 ? 1.8 : 1.4);
    ctx.lineJoin = 'round';
    ctx.lineCap = 'round';
    ctx.beginPath();
    let open = false;
    let last = null;
    for (const sample of visible) {
      if (sample.cm === null) {
        open = false;   // a gap means no reading, not a straight line
        continue;
      }
      const x = xOf(sample.t);
      const y = yOf(sample.cm);
      if (!open) {
        ctx.moveTo(x, y);
        open = true;
      } else {
        ctx.lineTo(x, y);
      }
      last = { x, y };
    }
    ctx.stroke();
    if (last) {
      ctx.beginPath();
      ctx.arc(last.x, last.y, 2.4, 0, Math.PI * 2);
      ctx.fillStyle = '#ded9c8';
      ctx.fill();
    }
  }

  ctx.fillStyle = 'rgba(127, 147, 168, 0.75)';
  ctx.font = '9px "JetBrains Mono", ui-monospace, monospace';
  ctx.textAlign = 'right';
  ctx.textBaseline = 'top';
  ctx.fillText(`${scale} cm`, w - 3, 2);
  ctx.textBaseline = 'bottom';
  ctx.fillText('0', w - 3, h - 2);
}

function scheduleProxDraw() {
  if (proxView.drawing) return;
  proxView.drawing = true;
  requestAnimationFrame(() => {
    proxView.drawing = false;
    drawProxChart();
  });
}

/* ------------------------------------------------------------------- air
 * AHT20 + BMP280, discovered at boot by the rover. The card exists only while
 * the module answers: a rover with nothing on that address sends
 * `env.present = false` and this section stays hidden, which is the rule for
 * every optional sensor the young engineer plugs in.
 *
 * Altitude is computed here, not on the rover: it depends on the reference
 * pressure the operator chooses, and that number belongs to the person reading
 * the card, not to the firmware.
 */

const ENV_HZ = 1;                       // the sensor itself is read every 2 s
const ENV_CAPACITY = 60 * ENV_HZ;
const STANDARD_PRESSURE_HPA = 1013.25;

const envView = {
  history: [],      // { t, temp, hum }
  ctx: null,
  drawing: false,
  present: false,
  p0: STANDARD_PRESSURE_HPA,
  lastPushMs: 0,
};

// 44330 * (1 - (p/p0)^(1/5.255)): the international barometric formula. At the
// reference pressure the altitude is zero by definition, so the number means
// "how far above the level the reference describes".
function altitudeMeters(hPa, referenceHpa) {
  if (!(hPa > 0) || !(referenceHpa > 0)) return null;
  return 44330 * (1 - Math.pow(hPa / referenceHpa, 1 / 5.255));
}

function applyEnv(env) {
  if (!env || typeof env !== 'object') return;
  const present = !!env.present;
  envView.present = present;
  if (els.cardEnv) els.cardEnv.hidden = !present;
  if (!present) return;

  const temp = env.tempC === null || env.tempC === undefined ? null : Number(env.tempC);
  const hum = env.humPct === null || env.humPct === undefined ? null : Number(env.humPct);
  const hPa = env.hPa === null || env.hPa === undefined ? null : Number(env.hPa);

  if (els.envTemp) els.envTemp.textContent = Number.isFinite(temp) ? temp.toFixed(1) : '—';
  if (els.envHum) els.envHum.textContent = Number.isFinite(hum) ? hum.toFixed(0) : '—';
  if (els.envPress) els.envPress.textContent = Number.isFinite(hPa) ? hPa.toFixed(1) : '—';
  const alt = Number.isFinite(hPa) ? altitudeMeters(hPa, envView.p0) : null;
  if (els.envAlt) els.envAlt.textContent = Number.isFinite(alt) ? String(Math.round(alt)) : '—';
  if (els.envStatus) {
    // Which chips answered, so the card explains itself when only half of the
    // module works (a BMP280 alone has no humidity to give).
    const parts = [];
    if (env.aht20) parts.push('AHT20');
    if (env.bmp280) parts.push('BMP280');
    els.envStatus.textContent = parts.join(' + ') || '—';
  }

  // One sample a second, not one per telemetry frame: the sensor itself is read
  // every two seconds, and a sixty-sample history is meant to be a minute.
  const nowMs = Date.now();
  if (nowMs - envView.lastPushMs >= 1000) {
    envView.lastPushMs = nowMs;
    envView.history.push({
      t: nowMs / 1000,
      temp: Number.isFinite(temp) ? temp : null,
      hum: Number.isFinite(hum) ? hum : null,
    });
    if (envView.history.length > ENV_CAPACITY) {
      envView.history.splice(0, envView.history.length - ENV_CAPACITY);
    }
  }
  scheduleEnvDraw();
}

function drawEnvChart() {
  const ctx = envView.ctx;
  if (!ctx) return;
  const w = ctx.canvas.width;
  const h = ctx.canvas.height;
  ctx.clearRect(0, 0, w, h);
  if (w < 8 || h < 8) return;

  const windowSec = 60;
  const now = Date.now() / 1000;
  const from = now - windowSec;
  const visible = envView.history.filter((s) => s.t >= from);
  const series = [
    { key: 'temp', colour: 'rgba(240, 169, 110, 0.95)' },
    { key: 'hum', colour: 'rgba(120, 176, 214, 0.95)' },
  ];
  const top = 4;
  const bottom = h - 4;
  const xOf = (t) => ((t - from) / windowSec) * w;

  for (const line of series) {
    const values = visible.filter((s) => s[line.key] !== null).map((s) => s[line.key]);
    if (values.length < 2) continue;
    // Each line in its own range: the two quantities never share a unit, and
    // pretending they do would draw a lie. The padding keeps a flat line off the
    // frame edge so "nothing is changing" is visible as a line, not as an edge.
    let min = Math.min(...values);
    let max = Math.max(...values);
    if (!(max - min > 0.6)) {
      const mid = (min + max) / 2;
      min = mid - 0.3;
      max = mid + 0.3;
    }
    const pad = (max - min) * 0.15;
    min -= pad;
    max += pad;
    const yOf = (v) => bottom - ((v - min) / (max - min)) * (bottom - top);
    ctx.strokeStyle = line.colour;
    ctx.lineWidth = Math.max(1.2, window.devicePixelRatio > 1 ? 1.7 : 1.3);
    ctx.lineJoin = 'round';
    ctx.lineCap = 'round';
    ctx.beginPath();
    let open = false;
    let last = null;
    for (const sample of visible) {
      const value = sample[line.key];
      if (value === null) {
        open = false;
        continue;
      }
      const x = xOf(sample.t);
      const y = yOf(value);
      if (!open) {
        ctx.moveTo(x, y);
        open = true;
      } else {
        ctx.lineTo(x, y);
      }
      last = { x, y };
    }
    ctx.stroke();
    if (last) {
      ctx.beginPath();
      ctx.arc(last.x, last.y, 2.2, 0, Math.PI * 2);
      ctx.fillStyle = line.colour;
      ctx.fill();
    }
  }

  const lastTemp = [...visible].reverse().find((s) => s.temp !== null);
  const lastHum = [...visible].reverse().find((s) => s.hum !== null);
  if (els.envCaption) {
    els.envCaption.textContent = t('env.caption', {
      temp: lastTemp ? lastTemp.temp.toFixed(1) : '—',
      hum: lastHum ? lastHum.hum.toFixed(0) : '—',
    });
  }
}

function scheduleEnvDraw() {
  if (envView.drawing) return;
  envView.drawing = true;
  requestAnimationFrame(() => {
    envView.drawing = false;
    drawEnvChart();
  });
}

function setEnvReference(value, { push = true } = {}) {
  const parsed = Number(value);
  const clamped = Number.isFinite(parsed) ? clamp(parsed, 900, 1080) : STANDARD_PRESSURE_HPA;
  envView.p0 = Math.round(clamped * 100) / 100;
  if (els.envP0) els.envP0.value = envView.p0.toFixed(2);
  store.set('env.p0', envView.p0);
  if (push) pushConfig();
  const tm = state.telemetry;
  if (tm) applyEnv({ ...(tm.env || {}), present: envView.present });
}

function setupEnv() {
  envView.ctx = els.scopeEnv ? els.scopeEnv.getContext('2d') : null;
  const size = () => {
    if (!els.scopeEnv) return;
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const rect = els.scopeEnv.getBoundingClientRect();
    els.scopeEnv.width = Math.max(40, Math.round(rect.width * dpr));
    els.scopeEnv.height = Math.max(30, Math.round(rect.height * dpr));
    envView.ctx = els.scopeEnv.getContext('2d');
    drawEnvChart();
  };
  size();
  if (typeof ResizeObserver === 'function' && els.scopeEnv) {
    new ResizeObserver(size).observe(els.scopeEnv);
  }
  setEnvReference(store.get('env.p0', STANDARD_PRESSURE_HPA), { push: false });
  if (els.envP0) {
    els.envP0.addEventListener('change', () => setEnvReference(els.envP0.value));
  }
  if (els.envP0Std) {
    els.envP0Std.addEventListener('click', () => {
      setEnvReference(STANDARD_PRESSURE_HPA);
      log(t('log.envRefStandard'));
    });
  }
  if (els.envCaption) els.envCaption.textContent = t('env.caption', { temp: '—', hum: '—' });
}

function setupProximity() {
  proxView.ctx = els.proxSonar ? els.proxSonar.getContext('2d') : null;
  if (els.proxSonar) {
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const rect = els.proxSonar.getBoundingClientRect();
    els.proxSonar.width = Math.max(40, Math.round(rect.width * dpr));
    els.proxSonar.height = Math.max(30, Math.round(rect.height * dpr));
  }
  if (els.proxCaption) els.proxCaption.textContent = t('prox.caption');
  if (typeof ResizeObserver === 'function' && els.proxSonar) {
    new ResizeObserver(() => {
      const dpr = Math.min(window.devicePixelRatio || 1, 2);
      const rect = els.proxSonar.getBoundingClientRect();
      els.proxSonar.width = Math.max(40, Math.round(rect.width * dpr));
      els.proxSonar.height = Math.max(30, Math.round(rect.height * dpr));
      proxView.ctx = els.proxSonar.getContext('2d');
      drawProxChart();
    }).observe(els.proxSonar);
  }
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
  els.snapshotBtn.disabled = !state.camLive && !directStillUrl();
  log(t('log.cameraFail'), 'warn');
  // Forget the remembered address: if it answered before and does not now, the lease
  // may have moved, and the next attempt should ask the name again.
  camKnownIp = '';
  scheduleCameraRetry();
}

/* ------------------------------------------------- camera retry and stall */

// A camera that reboots after an update, or after a power blip on the bench,
// comes back by itself within seconds. The panel therefore keeps trying on a
// patient, growing beat instead of leaving a dead frame on screen for ever.
const CAM_RETRY_MIN_MS = 2000;
const CAM_STALL_MS = 4000;

let camRetryTimer = null;
let camRetryDelay = CAM_RETRY_MIN_MS;

function scheduleCameraRetry() {
  if (camRetryTimer || document.hidden) return;
  if (!state.camWanted) return;         // the operator unlinked the camera
  camRetryTimer = setTimeout(() => {
    camRetryTimer = null;
    if (state.camLive || document.hidden || !state.camWanted) return;
    log(t('log.cameraRetry'), 'warn');
    linkCamera(camStreamUrl(), false);
    camRetryDelay = Math.min(10000, Math.round(camRetryDelay * 1.5));
  }, camRetryDelay);
}

// A stream that stops producing frames without closing the socket leaves the
// last picture frozen on screen, which is worse than an honest "no camera":
// the operator would drive blind. Every live frame stamps lastFrameMs.
function watchStreamStall() {
  if (!state.camLive || !streamWatch.lastFrameMs) return;
  if (performance.now() - streamWatch.lastFrameMs < CAM_STALL_MS) return;
  streamWatch.lastFrameMs = 0;
  log(t('log.cameraStalled'), 'warn');
  cameraFailed();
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
    // The display zoom happens here and nowhere else: the middle of the frame is
    // scaled up into the same canvas, so the HUD, the plots and the snapshot all
    // describe the picture the operator is looking at.
    const win = zoomWindow(bitmap.width, bitmap.height);
    canvas.getContext('2d').drawImage(
      bitmap, win.sx, win.sy, win.sw, win.sh, 0, 0, canvas.width, canvas.height,
    );
    if (typeof bitmap.close === 'function') bitmap.close();
    streamWatch.frames += 1;
    streamWatch.lastFrameMs = performance.now();
    // The plots read this very canvas, so they never lag behind the picture.
    sampleStreamedImage();
    if (!state.camLive) {
      setCamLive(true);
      clearTimeout(camTimer);
      clearTimeout(camRetryTimer);
      camRetryTimer = null;
      camRetryDelay = CAM_RETRY_MIN_MS;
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
  // The panel sends its whole view on every connect, so these must stay equal to
  // the navcam's own g_view pair - otherwise every page load would put the world
  // back on the ceiling.
  return {
    preset: 'auto', brightness: 0, contrast: 0, saturation: 0, sharpness: 0,
    effect: 0, mirror: CAM_MOUNTED.mirror, flip: CAM_MOUNTED.flip, size: 0, zoom: 1,
  };
}

// A chip lights only when the picture departs from that normal state, and because
// the registers map one-to-one onto the two visual axes on this mount, a chip being
// lit means exactly what its label says: `Lustro` for a left-right reversal,
// `Do góry nogami` for a top-bottom one. Both dark is the normal picture.
function orientIsOn(key, view = state.camView) {
  return (Number(view[key]) ? 1 : 0) !== CAM_MOUNTED[key];
}

// The stream runs on its own port, 81, while settings, stills, previews and
// status live on the pages port, 80. A camera that streams somewhere else (a
// test server, a relay) keeps its own port instead.
function pageOriginOf(url) {
  try {
    const parsed = new URL(url);
    if (parsed.port === '81') return `${parsed.protocol}//${parsed.hostname}`;
    const port = parsed.port && parsed.port !== '80' ? `:${parsed.port}` : '';
    return `${parsed.protocol}//${parsed.hostname}${port}`;
  } catch {
    return '';
  }
}

function camOrigin() {
  return pageOriginOf(state.camSrc || camStreamUrl());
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
  if (els.camOrient) {
    for (const chip of els.camOrient.querySelectorAll('[data-orient]')) {
      chip.classList.toggle('on', orientIsOn(chip.dataset.orient));
    }
  }
  if (els.camSize) {
    for (const chip of els.camSize.querySelectorAll('[data-size]')) {
      chip.classList.toggle('on', Number(chip.dataset.size) === effectiveStreamSize());
    }
    const lowered = state.camAuto !== null;
    els.camSize.title = lowered ? t('camview.sizeAuto') : '';
  }
  if (els.camZoom) {
    // The zoom is the panel's own crop of the frame, so the camera has no say
    // in whether the buttons work. The tooltip says how many real pixels each
    // step would be made of, because that is the whole cost of a display zoom.
    const streamW = Number(state.camTele && state.camTele.w);
    for (const chip of els.camZoom.querySelectorAll('[data-zoom]')) {
      const chipZoom = Number(chip.dataset.zoom);
      chip.classList.toggle('on', chipZoom === Number(view.zoom));
      chip.disabled = !ZOOM_STEPS.includes(chipZoom);
      const px = streamW > 0 ? Math.round(streamW / chipZoom) : '—';
      chip.title = t('camview.zoomChip', { zoom: chipZoom, px });
    }
  }
  renderCamLabel();
}

let camViewTimer = null;

// The stream the camera is actually asked for: the operator's choice, lowered by
// the panel when the control link is starved (see watchLinkBudget).
function effectiveStreamSize() {
  const wanted = Number(state.camView.size);
  if (!Number.isFinite(wanted)) return 0;
  return state.camAuto === null ? wanted : Math.min(wanted, state.camAuto);
}

// Change only the size, without letting the camera's answer overwrite the
// operator's stored choice.
async function applyStreamSize(size) {
  const origin = camOrigin();
  if (!origin) return;
  try {
    await fetch(`${origin}/settings?size=${size}`, { cache: 'no-store' });
  } catch {
    /* the camera's own retry loop owns failures */
  }
}

function sendCamView(delay = 150, presetOnly = false) {
  clearTimeout(camViewTimer);
  camViewTimer = setTimeout(async () => {
    const origin = camOrigin();
    // No camera, nothing to send: the values stay in state and in the rover's
    // config, and go out as soon as a camera answers. The card header already
    // says the camera is not answering, so no extra note is needed here.
    if (!origin) return;
    const view = state.camView;
    // A preset click sends only the preset: the camera knows its own bundle and
    // sending the sliders along would immediately overwrite it.
    const query = presetOnly
      ? `preset=${encodeURIComponent(view.preset)}`
      : `preset=manual`
        + CAM_VIEW_KEYS.map((k) => `&${k}=${encodeURIComponent(view[k])}`).join('')
        + `&mirror=${view.mirror ? 1 : 0}`
        + `&flip=${view.flip ? 1 : 0}`
        + `&size=${encodeURIComponent(view.size)}`;
    // The zoom is not in the query on purpose: it is the panel's own crop, not
    // the camera's, so there is nothing for the camera to apply.
    try {
      const res = await fetch(`${origin}/settings?${query}`, { cache: 'no-store' });
      if (!res.ok) throw new Error(String(res.status));
      const applied = await res.json();
      // Keep our display zoom: the camera always answers with its own 1x.
      const display = displayZoom();
      state.camView = { ...camViewDefaults(), ...applied, zoom: display };
      renderCamView();
      pushConfig();
    } catch {
      /* the camera did not take it; the values stay local until it answers */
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
    // The picture settings live in the camera and are adopted from it, because the
    // panel is only their remote control. The stream size does not: that is the
    // operator's choice, and adopting the camera's answer replaced "Wysoka" with
    // whatever the camera had been left at, so a dropped picture came back small
    // and had to be clicked up again ("kilka razy stracilem obraz i wtedy trzeba
    // jeszcze raz klikac na wysoko").
    const wanted = Number(state.camView.size);
    state.camView = {
      ...camViewDefaults(),
      ...applied,
      size: Number.isFinite(wanted) ? wanted : Number(applied.size),
      zoom: displayZoom(),
    };
    renderCamView();
    // And the camera is told again, in case it was left on something else.
    applyStreamSize(effectiveStreamSize());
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

  if (els.camOrient) {
    els.camOrient.addEventListener('click', (event) => {
      const chip = event.target.closest('[data-orient]');
      if (!chip) return;
      const key = chip.dataset.orient;
      // Each chip is one sensor register, and on this mount each register is one
      // visual axis, so the click does what the label promises and nothing else.
      state.camView[key] = state.camView[key] ? 0 : 1;
      renderCamView();
      sendCamView(0);
    });
  }

  if (els.camSize) {
    els.camSize.addEventListener('click', (event) => {
      const chip = event.target.closest('[data-size]');
      if (!chip) return;
      // An explicit choice wins over the panel's own step-down.
      state.camAuto = null;
      state.camView.size = Number(chip.dataset.size);
      renderCamView();
      sendCamView(0);
      log(t('log.camSize', { size: t(`camview.size${chip.dataset.size}`) }));
    });
  }

  if (els.camZoom) {
    els.camZoom.addEventListener('click', (event) => {
      const chip = event.target.closest('[data-zoom]');
      if (!chip || chip.disabled) return;
      // A display zoom: the panel crops the frame it already has, so there is
      // nothing to send the camera and the picture changes on the next frame.
      setZoom(chip.dataset.zoom);
    });
  }

  renderCamView();
}

function linkCamera(raw, persist = true, triedFallback = false) {
  const url = normalizeCamera(raw);
  if (!url) {
    log(t('log.cameraBad'), 'warn');
    return;
  }

  state.camSrc = url;
  state.camWanted = true;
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
    // One fallback per attempt, never a loop: with both addresses tried the panel
    // waits for the retry beat, because bouncing between the two of them opened a
    // stream, aborted it, opened the other and so on - a page can spend a minute
    // like that and never show a picture.
    if (autoHost && !triedFallback) {
      const next = camCandidateUrls().find((c) => c.host !== autoHost);
      if (next) {
        log(t('log.cameraFallback', { host: next.host }), 'warn');
        linkCamera(next.stream, false, true);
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
  state.camWanted = false;
  clearTimeout(camRetryTimer);
  camRetryTimer = null;
  camRetryDelay = CAM_RETRY_MIN_MS;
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
    stopPump();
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

/* ------------------------------------------------------------------ buzzer
 * LB and RB mean the engines are live, so the rover says so out loud: a beeping
 * warning pattern while either is held. The horn is a steady tone at a higher
 * pitch and wins over the pattern; when it is released the beeping comes back if
 * a button is still down, because the rover rebuilds its state from what it
 * hears, not from what it remembers.
 *
 * Both are hold-to-sound: the panel repeats the request five times a second and
 * the rover drops it 400 ms after the last one, so a release that never arrives
 * (tab closed, Wi-Fi gone) cannot leave the horn screaming.
 */

const SOUND_REFRESH_MS = 200;

const soundState = {
  hornPad: false,
  hornKey: false,
  hornButton: false,
  tunePad: false,
  warningSent: false,
  hornSent: false,
  tuneSent: false,
  timer: null,
};

function soundHornHeld() {
  return soundState.hornPad || soundState.hornKey || soundState.hornButton;
}

// A one-shot interjection: bright with LB down, drooping with RB down. The rover
// plays a short shape and clears it by itself, so nothing has to be refreshed five
// times a second like the horn. The current warning/horn/tune state rides along,
// because the rover reads every field of the frame it is given.
function sendSay(kind) {
  if (state.passive || state.status !== 'online' || state.fault) return;
  send({
    type: 'sound',
    warning: activeDeadman() || isArmModeHeld(),
    horn: soundHornHeld(),
    tune: soundState.tunePad,
    say: kind,
  });
}

function pushSound(refresh) {
  // A spectator sounds nothing, and neither does a rover with a latched fault:
  // the engines are dead, so there is nothing to announce. The rover enforces
  // the same rule on its side.
  const quiet = state.passive || state.status !== 'online' || !!state.fault;
  const warning = quiet ? false : (activeDeadman() || isArmModeHeld());
  const horn = quiet ? false : soundHornHeld();
  const tune = quiet ? false : soundState.tunePad;
  const active = warning || horn || tune;
  // `refresh` comes from the repeat timer: the rover drops the request 400 ms
  // after the last frame, so a held button has to keep saying so. Every other
  // call only reports a change, which keeps the socket quiet.
  if (refresh || warning !== soundState.warningSent || horn !== soundState.hornSent
    || tune !== soundState.tuneSent) {
    send({ type: 'sound', warning, horn, tune });
    soundState.warningSent = warning;
    soundState.hornSent = horn;
    soundState.tuneSent = tune;
  }
  if (active && !soundState.timer) {
    soundState.timer = setInterval(() => pushSound(true), SOUND_REFRESH_MS);
  } else if (!active && soundState.timer) {
    clearInterval(soundState.timer);
    soundState.timer = null;
  }
  if (els.hornBtn) {
    els.hornBtn.classList.toggle('on', horn);
  }
}

function applyBuzzer(buzzer) {
  state.buzzer = buzzer || null;
  const chip = els.hornBtn;
  if (!chip) return;
  const kind = buzzer && buzzer.state ? String(buzzer.state) : 'silent';
  chip.dataset.buzzer = kind;
  // Only the rover knows for certain: it is the one making the noise. A chip
  // that stays lit after the button was released is how a stuck horn shows up.
  chip.classList.toggle('sounding', kind !== 'silent');
  chip.title = t('drive.hornState', { state: t(`buzzer.state.${kind}`) });
}

function setupHorn() {
  const chip = els.hornBtn;
  if (!chip) return;
  const press = (on) => {
    soundState.hornButton = on;
    pushSound();
  };
  chip.addEventListener('pointerdown', (event) => {
    event.preventDefault();
    chip.setPointerCapture?.(event.pointerId);
    press(true);
  });
  chip.addEventListener('pointerup', () => press(false));
  chip.addEventListener('pointercancel', () => press(false));
  chip.addEventListener('lostpointercapture', () => press(false));
}

// The rover powers the arm only while somebody is asking it to: every servo frame in
// this file carries hold:true and refreshes a 400 ms timer on the rover, and the frame
// sent when the button is released carries hold:false so the joints go slack at once
// instead of humming against gravity. A joint that holds itself at 500 mA is how one
// servo was destroyed on the bench.
const ARM_SERVO_COUNT = 4;
const SERVO_HOLD_MS = 40;
let armHoldActive = false;
let lastServoHoldMs = 0;
// Which joints the operator has actually asked for since the arm button went down.
// A joint that was released has sagged, and the rover still remembers the target it
// held before letting go - so waking every channel at once would snap the whole arm
// back to positions nobody is asking for. Only the axis being worked is energised.
let armTouched = [false, false, false, false];

function sendServoHold(on) {
  armHoldActive = on;
  for (let id = 0; id < ARM_SERVO_COUNT; id += 1) {
    if (on && !armTouched[id]) continue;
    send({ type: 'servo', id, value: Number(state.servos[id].toFixed(3)), hold: on });
  }
  if (!on) armTouched = [false, false, false, false];
  lastServoHoldMs = performance.now();
}

function sendDriveLoop() {
  const armMode = isArmModeHeld();
  const input = computeInput(armMode);
  state.input = input;
  renderStick();

  // A spectator sends nothing that moves anything.
  if (state.passive) {
    renderStatus();
    return;
  }

  // Keep the arm energised while the button is held, let go the moment it is not.
  if (state.status === 'online' && !state.fault) {
    if (armMode) {
      if (performance.now() - lastServoHoldMs >= SERVO_HOLD_MS) sendServoHold(true);
    } else if (armHoldActive) {
      sendServoHold(false);
    }
  } else if (armHoldActive) {
    sendServoHold(false);
  }

  const live = state.armed && activeDeadman();

  if (state.status === 'online' && live) {
    const now = Date.now();
    if (now - state.lastDriveMs >= 100 || input.t !== 0 || input.s !== 0) {
      state.seq += 1;
      send({ type: 'drive', t: input.t, s: input.s, seq: state.seq });
      state.lastDriveMs = now;
    }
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
    if (!state.armed && tm) renderDuty(tm.left || 0, tm.right || 0);
  } else {
    els.telemSource.textContent = t('tele.sim');
    renderDuty(0, 0);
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

  // Keep the control ownership alive (the rover expires silent owners). A panel
  // that is only watching never asks again on its own: two panels claiming at
  // each other would fight over the rover every few seconds.
  if (state.status === 'online') {
    if (now - state.lastHeartbeatMs > 2000) {
      state.lastHeartbeatMs = now;
      send({ type: 'ping', t: now });
    }
    if (!state.claimed && !state.passive && now > state.claimRetryMs) {
      claimControl();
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
  // The zoom chips build their tooltips from a template, so they have to be
  // rebuilt in the new language.
  renderCamView();
  refreshPadUi();
  updateMonitor(state.pad);
  updateAudioState();
  renderDebugLabels();
  if (imgStats.running) drawImgStats();
  if (!state.camLive) els.camEmptyTitle.textContent = t('cam.emptyTitle');
  // The camera chip is a word, not a number: refresh it in the new language.
  if (state.camTele) applyCamTelemetry(state.camTele);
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
      emergencyStop();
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
    if (event.code === 'KeyH') {
      // Hold to honk; the key repeat is ignored so it stays a level.
      if (!event.repeat && !soundState.hornKey) {
        soundState.hornKey = true;
        pushSound();
      }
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
    if (event.code === 'KeyH') {
      soundState.hornKey = false;
      pushSound();
      return;
    }
    keys.delete(event.code);
  });

  window.addEventListener('blur', () => {
    keys.clear();
    setDeadman('key', false);
    // Losing focus mid-honk must not leave the rover howling.
    soundState.hornKey = false;
    soundState.tunePad = false;
    pushSound();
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

  // The name other panels see in the hand-over notice. It lives on this device,
  // not on the rover: each computer keeps its own.
  if (els.panelName) {
    els.panelName.placeholder = panelNameGuess();
    els.panelName.value = String(store.get('panel.name', '') || '');
    els.panelName.addEventListener('change', () => {
      const value = els.panelName.value.trim().slice(0, 32);
      els.panelName.value = value;
      store.set('panel.name', value);
      // Tell the rover right away so the other panel's notice shows the new name.
      if (state.claimed) send({ type: 'hello', name: panelName() });
    });
  }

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

  els.padBaseDeadzone.addEventListener('input', () => {
    state.mapping.baseDeadzone = clamp(Number(els.padBaseDeadzone.value) / 100, 0, 0.5);
    els.padBaseDeadzoneVal.textContent = `${Math.round(state.mapping.baseDeadzone * 100)}%`;
    store.set('pad.mapping', state.mapping);
  });
  els.padBaseDeadzone.addEventListener('change', () => pushConfig());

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

  // The link-lost notice covers the page, so its own button is the only way to
  // reach the address field while the rover is away.
  if (els.linkLostSettings) {
    els.linkLostSettings.addEventListener('click', () => openSettings('rover'));
  }

  // The hand-over notice: take the sticks back, or stop the rover from here.
  // STOP is allowed from any panel — a spectator that sees something wrong must
  // not have to win control first.
  if (els.takeoverClaim) {
    els.takeoverClaim.addEventListener('click', () => {
      els.takeoverClaim.disabled = true;
      setTimeout(() => { els.takeoverClaim.disabled = false; }, 1200);
      claimControl();
    });
  }
  if (els.takeoverStop) {
    els.takeoverStop.addEventListener('click', () => {
      // No local log line: the rover's own ack and fault frames arrive in a
      // moment and say the same thing once.
      send({ type: 'stop' });
    });
  }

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
      stopPump();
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
  els.audioBtn.addEventListener('click', () => {
    // The click is also the operator's answer to "do you want sound at all?".
    const wantSound = !state.audioPlaying;
    state.audioWanted = wantSound;
    state.audioFailures = 0;
    store.set('cam.audioOn', wantSound);
    toggleAudio();
  });
  els.audioVolume.addEventListener('input', () => {
    applyVolume();
    store.set('cam.volume', Number(els.audioVolume.value));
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
    if (!slider) return;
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
      if (state.deadman.key || state.deadman.pad || state.deadman.pointer) {
        state.deadman.key = false;
        state.deadman.pointer = false;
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
  setupAudioSettings();
  setupPower();
  setupProximity();
  setupEnv();
  setupHealth();
  setupHorn();
  setupStick();
  renderStick();
  renderAll();

  if (state.camUrl) els.camAddr.value = state.camUrl;
  els.camSnapshot.value = state.snapshotUrl;
  els.camAudioUrl.value = state.audioUrl;
  // Empty fields mean "the camera's default address", so show that as a hint.
  els.camAddr.placeholder = autoCamUrl('stream');
  els.camSnapshot.placeholder = autoCamUrl('still');
  els.camAudioUrl.placeholder = autoCamUrl('audio');
  els.audioVolume.value = String(store.get('cam.volume', 70));
  renderAudioVolume();
  els.audio.volume = 1;
  els.snapshotBtn.disabled = !state.camLive && !directStillUrl();
  updateAudioState();
  log(t('log.ready'));
  if (state.host) connect(state.host);
  else log(t('log.noAddress'), 'warn');
  // The camera is a device of its own: link it whether or not a rover answered.
  if (!state.camLive) linkCamera(camStreamUrl(), false);
  startCamTelemetry();

  setInterval(pollPad, 16);
  setInterval(sendDriveLoop, SEND_PERIOD_MS);
  setInterval(tickUi, UI_PERIOD_MS);
  // Two watchdogs, one beat: a silent socket is not a link, and a frozen frame
  // is not a picture. Both are cheap checks on state that is already updated.
  setInterval(() => {
    const silent = Date.now() - state.lastTelemetryMs > LINK_SILENCE_MS;
    if (silent && (state.status === 'online' || state.status === 'connecting')) {
      // A socket that opened and then said nothing is as dead as a closed one,
      // and it is the case that used to alternate the offline frame with a link
      // that only ever completed a handshake.
      if (state.status === 'online') log(t('log.linkSilent'), 'warn');
      state.status = 'offline';
      state.claimed = false;
      renderAll();
      connect(state.host);
      return;
    }
    watchStreamStall();
    if (state.status === 'online') watchLinkBudget(Date.now());
    audioWatchdog();
  }, 1000);
}

boot();
