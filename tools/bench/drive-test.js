// ARTURION-X1 bench harness: drives the motors through every direction, arms and
// disarms, latches and clears the stop, and records what the rover reports.
//
// Usage: node drive-test.js --minutes=20 [--host=arturion-x1.local] [--max=0.9]
const fs = require('fs');
const WebSocket = require('ws');

const arg = (name, fallback) => {
  const hit = process.argv.find((a) => a.startsWith(`--${name}=`));
  return hit ? hit.slice(name.length + 3) : fallback;
};
const HOST = arg('host', 'arturion-x1.local');
const MINUTES = Number(arg('minutes', '20'));
const MAX = Number(arg('max', '0.9'));
const DRIVE_PERIOD_MS = 40;      // the rover's command window is 300 ms
const OUT = `${process.env.TEMP || '/tmp'}/bench/report.json`;

const phases = [
  { name: 'idle', t: 0, s: 0, ms: 2000, arm: false },
  { name: 'fwd30', t: 0.3, s: 0, ms: 3500 },
  { name: 'fwd60', t: 0.6, s: 0, ms: 3500 },
  { name: 'fwd90', t: MAX, s: 0, ms: 3000 },
  { name: 'rev30', t: -0.3, s: 0, ms: 3500 },
  { name: 'rev60', t: -0.6, s: 0, ms: 3500 },
  { name: 'spinL', t: 0, s: -1, ms: 3000 },
  { name: 'spinR', t: 0, s: 1, ms: 3000 },
  { name: 'arcL', t: 0.5, s: -0.5, ms: 3500 },
  { name: 'arcR', t: 0.5, s: 0.5, ms: 3500 },
  { name: 'creep05', t: 0.05, s: 0, ms: 3000 },
  { name: 'creep10', t: 0.1, s: 0, ms: 3000 },
  { name: 'creep20', t: 0.2, s: 0, ms: 3000 },
  { name: 'coast', t: 0, s: 0, ms: 1500 },
];

function expectedDuty(t, s) {
  let left = t + s;
  let right = t - s;
  const peak = Math.max(Math.abs(left), Math.abs(right));
  if (peak > 1) {
    left /= peak;
    right /= peak;
  }
  return { left, right };
}

const stats = {
  startedAt: new Date().toISOString(),
  host: HOST,
  minutes: MINUTES,
  maxDuty: MAX,
  phases: [],
  errors: [],
  faults: [],
  disarms: [],
  hiccups: [],
  acks: [],
  gaps: [],
  netMax: { stallMs: 0, stall: 0, skip: 0, slow: 0 },
  heap: { first: null, last: null, min: null },
  temp: { max: 0 },
  rssi: { min: 0, max: -200 },
  currentMax: { drive: 0, arm: 0, navcam: 0 },
  voltage: { min: 99999, max: 0 },
};

const ws = new WebSocket(`ws://${HOST}:81`);
let seq = 0;
let telemetry = [];
let armedNow = false;
let phaseActive = false;
let finished = false;
let lastFrame = null;

function send(obj) {
  if (ws.readyState !== WebSocket.OPEN) return false;
  ws.send(JSON.stringify(obj));
  return true;
}

ws.on('open', () => {
  console.log('connected to', HOST);
  send({ type: 'claim', name: 'bench-harness' });
});

ws.on('message', (data) => {
  let f;
  try { f = JSON.parse(data.toString()); } catch { return; }
  switch (f.type) {
    case 'hello':
      console.log(`hello: fw=${f.fw} reset=${f.reset} armed=${f.armed}`);
      stats.firmware = f.fw;
      stats.reset = f.reset;
      break;
    case 'error':
      stats.errors.push({ at: new Date().toISOString(), message: f.message });
      console.log('rover refused:', f.message);
      break;
    case 'fault':
      stats.faults.push({ at: new Date().toISOString(), reason: f.reason });
      console.log('FAULT:', f.reason);
      break;
    case 'disarmed':
      stats.disarms.push({ at: new Date().toISOString(), reason: f.reason, duringPhase: phaseActive });
      if (phaseActive) stats.hiccups.push({ at: new Date().toISOString(), reason: f.reason });
      // The rover let go on its own (a gap in the stream). The ticker has to
      // know, or it keeps pushing drive frames at a disarmed rover for the rest
      // of the phase.
      armedNow = false;
      console.log('drive released:', f.reason, phaseActive ? '(during a phase)' : '');
      break;
    case 'ack':
      stats.acks.push(f.what);
      break;
    case 'telemetry': {
      const now = Date.now();
      if (telemetry.length) {
        const gap = now - telemetry[telemetry.length - 1].at;
        if (gap > 500) stats.gaps.push(gap);
      }
      telemetry.push({ at: now, frame: f });
      if (telemetry.length > 600) telemetry.shift();
      lastFrame = f;
      if (f.net) {
        stats.netMax.stallMs = Math.max(stats.netMax.stallMs, f.net.stallMs || 0);
        stats.netMax.stall = Math.max(stats.netMax.stall, f.net.stall || 0);
        stats.netMax.skip = Math.max(stats.netMax.skip, f.net.skip || 0);
        stats.netMax.slow = Math.max(stats.netMax.slow, f.net.slow || 0);
      }
      if (f.heap) {
        if (stats.heap.first === null) stats.heap.first = f.heap.free;
        stats.heap.last = f.heap.free;
        stats.heap.min = stats.heap.min === null ? f.heap.free : Math.min(stats.heap.min, f.heap.free);
      }
      if (typeof f.temp === 'number') stats.temp.max = Math.max(stats.temp.max, f.temp);
      if (typeof f.rssi === 'number') {
        stats.rssi.min = Math.min(stats.rssi.min, f.rssi);
        stats.rssi.max = Math.max(stats.rssi.max, f.rssi);
      }
      const p = f.power || {};
      for (const key of ['drive', 'arm', 'navcam']) {
        const sec = p[key];
        if (!sec || typeof sec.ma !== 'number') continue;
        stats.currentMax[key] = Math.max(stats.currentMax[key], sec.ma);
        if (key === 'drive' && typeof sec.mv === 'number' && sec.mv > 0) {
          stats.voltage.min = Math.min(stats.voltage.min, sec.mv);
          stats.voltage.max = Math.max(stats.voltage.max, sec.mv);
        }
      }
      break;
    }
    default:
      break;
  }
});
ws.on('error', (e) => console.log('socket error:', e.message));
ws.on('close', (c) => {
  console.log('socket closed', c);
  finished = true;
  stats.errors.push({ at: new Date().toISOString(), message: `socket closed ${c}` });
});

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const mean = (arr) => (arr.length ? arr.reduce((a, b) => a + b, 0) / arr.length : 0);

async function runPhase(phase) {
  const start = Date.now();
  const expect = expectedDuty(phase.t, phase.s);
  let alive = true;
  phaseActive = phase.arm !== false;
  // The ticker runs for the whole phase, including the disarm at its end: the
  // rover's 300 ms command watchdog latches "command timeout" if drive frames
  // stop while it is still armed, and a bench test must not fake that.
  const ticker = setInterval(() => {
    if (!alive) return;
    if (phase.arm === false) return;   // nothing to drive: an idle phase stays silent
    if (!armedNow) {
      send({ type: 'arm', armed: true });
      armedNow = true;
    }
    seq += 1;
    send({ type: 'drive', t: phase.t, s: phase.s, seq });
  }, DRIVE_PERIOD_MS);

  if (phase.arm === false) {
    send({ type: 'arm', armed: false });
    armedNow = false;
  } else {
    send({ type: 'clear' });
    send({ type: 'arm', armed: true });
    armedNow = true;
  }

  await sleep(450);                 // arm, then the soft start ramps up
  const armedSeen = !!(lastFrame && lastFrame.armed);
  await sleep(phase.ms);

  // Stop the ticker first, then disarm: the other order lets the ticker re-arm
  // between the two and the rover latches "command timeout" 300 ms later, which
  // is the watchdog working correctly and the harness being wrong.
  alive = false;
  phaseActive = false;
  await sleep(60);
  send({ type: 'arm', armed: false });
  armedNow = false;
  await sleep(200);
  clearInterval(ticker);

  const frames = telemetry.filter((x) => x.at >= start);
  const tail = frames.filter((x) => x.at >= start + phase.ms * 0.55);
  const pick = tail.length ? tail : frames;
  const dutyL = pick.map((x) => x.frame.left || 0);
  const dutyR = pick.map((x) => x.frame.right || 0);
  const ma = pick.map((x) => (x.frame.power && x.frame.power.drive && x.frame.power.drive.ma) || 0);
  const mv = pick.map((x) => (x.frame.power && x.frame.power.drive && x.frame.power.drive.mv) || 0).filter((v) => v > 0);
  const faulted = pick.filter((x) => x.frame.fault).length;

  const entry = {
    name: phase.name,
    commanded: { t: phase.t, s: phase.s },
    expected: { left: expect.left, right: expect.right },
    armedSeen,
    frames: pick.length,
    duty: { leftMean: mean(dutyL), rightMean: mean(dutyR), leftMax: Math.max(...dutyL, 0), rightMax: Math.max(...dutyR, 0) },
    current: { meanMa: Math.round(mean(ma)), maxMa: Math.round(Math.max(...ma, 0)) },
    voltage: { meanMv: Math.round(mean(mv)), minMv: mv.length ? Math.min(...mv) : null },
    faultedFrames: faulted,
  };
  // The soft start means the first half of a phase is still ramping up, so the
  // tail is what gets compared against the command.
  entry.dutyError = Math.max(
    Math.abs(entry.duty.leftMean - expect.left),
    Math.abs(entry.duty.rightMean - expect.right),
  );
  stats.phases.push(entry);

  const flag = [];
  if (phase.arm !== false && !armedSeen) flag.push('NEVER ARMED');
  if (entry.dutyError > 0.06) flag.push(`duty off by ${entry.dutyError.toFixed(2)}`);
  if (faulted) flag.push(`FAULT in ${faulted} frames`);
  console.log(
    `${phase.name.padEnd(6)} t=${String(phase.t).padStart(5)} s=${String(phase.s).padStart(4)}` +
    ` L ${entry.duty.leftMean.toFixed(2)}/${expect.left.toFixed(2)}` +
    ` R ${entry.duty.rightMean.toFixed(2)}/${expect.right.toFixed(2)}` +
    ` ${String(entry.current.meanMa).padStart(4)} mA (max ${entry.current.maxMa})` +
    ` ${entry.voltage.meanMv ?? '-'} mV` +
    (flag.length ? `  <-- ${flag.join(', ')}` : ''),
  );
  return entry;
}

async function stopCycle() {
  console.log('--- stop latch ---');
  send({ type: 'stop' });
  await sleep(400);
  const before = stats.errors.length;
  send({ type: 'arm', armed: true });
  await sleep(400);
  const refused = stats.errors.length > before;
  send({ type: 'clear' });
  await sleep(250);
  send({ type: 'arm', armed: true });
  // Fed, not merely armed: an armed rover with no drive frames is a rover the
  // 300 ms watchdog releases, and that release would be this harness's doing.
  seq += 1;
  send({ type: 'drive', t: 0, s: 0, seq });
  await sleep(150);
  seq += 1;
  send({ type: 'drive', t: 0, s: 0, seq });
  await sleep(150);
  const rearmed = !!(lastFrame && lastFrame.armed);
  send({ type: 'arm', armed: false });
  await sleep(250);
  const afterOff = lastFrame && lastFrame.armed === false;
  console.log(`stop latch: refused while latched = ${refused}, re-armed after clear = ${rearmed}, disarmed again = ${afterOff}`);
  stats.stopLatch = { armingRefusedWhileLatched: refused, rearmedAfterClear: rearmed, disarmedAgain: afterOff };
}

async function deadmanCycle() {
  // Arming, letting the watchdog release the drive, and re-arming is the path
  // the operator hits every time the link hiccups. It stops the wheels and says
  // so; it is not a fault, so nothing has to be cleared.
  console.log('--- deadman / timeout ---');
  send({ type: 'clear' });
  send({ type: 'arm', armed: true });
  await sleep(150);
  const beforeFaults = stats.faults.length;
  const beforeReleases = stats.disarms.length;
  await sleep(900);                       // no drive frames on purpose
  const latched = stats.faults.length > beforeFaults;
  const released = stats.disarms.length > beforeReleases;
  const stopped = lastFrame && Math.abs(lastFrame.left) < 0.02 && Math.abs(lastFrame.right) < 0.02;
  const armedStill = !!(lastFrame && lastFrame.armed);
  send({ type: 'arm', armed: true });
  await sleep(250);
  const rearmed = !!(lastFrame && lastFrame.armed);
  send({ type: 'arm', armed: false });
  await sleep(250);
  console.log(`timeout: released = ${released}, fault latched = ${latched}, wheels stopped = ${stopped},`
    + ` armed while silent = ${armedStill}, re-armed = ${rearmed}`);
  stats.deadman = { released, faultLatched: latched, wheelsStopped: stopped, armedWhileSilent: armedStill, rearmed };
}

(async () => {
  await new Promise((resolve) => ws.once('open', resolve));
  await sleep(700);
  send({ type: 'claim', name: 'bench-harness' });
  await sleep(300);
  send({ type: 'clear' });
  await sleep(200);
  const beat = setInterval(() => send({ type: 'ping', t: Date.now() }), 2000);
  const until = Date.now() + MINUTES * 60 * 1000;
  let cycle = 0;
  while (Date.now() < until && !finished) {
    cycle += 1;
    console.log(`===== cycle ${cycle} (${((until - Date.now()) / 60000).toFixed(1)} min left) =====`);
    for (const phase of phases) {
      if (finished) break;
      await runPhase(phase);
    }
    await sleep(800);
    if (cycle === 1) {
      await stopCycle();
      await deadmanCycle();
    }
  }
  clearInterval(beat);
  finished = true;
  stats.finishedAt = new Date().toISOString();
  stats.cycles = cycle;
  fs.writeFileSync(OUT, JSON.stringify(stats, null, 2));
  console.log('--- summary ---');
  console.log('cycles', cycle, 'phases', stats.phases.length, 'firmware', stats.firmware, 'reset', stats.reset);
  console.log('errors', stats.errors.length, JSON.stringify(stats.errors.slice(0, 6)));
  console.log('faults', stats.faults.length, JSON.stringify(stats.faults.slice(0, 6)));
  console.log('releases', stats.disarms.length, JSON.stringify(stats.disarms.slice(0, 4)));
  console.log('releases during a phase (link hiccups)', stats.hiccups.length);
  console.log('telemetry gaps > 500 ms:', stats.gaps.length, 'worst', (stats.gaps.length ? Math.max(...stats.gaps) : 0) + ' ms');
  console.log('net worst stallMs', stats.netMax.stallMs, 'stall', stats.netMax.stall, 'skip', stats.netMax.skip, 'slow', stats.netMax.slow);
  console.log('current max drive/arm/navcam', JSON.stringify(stats.currentMax));
  console.log('drive voltage', stats.voltage.min, '-', stats.voltage.max, 'mV');
  console.log('heap first', stats.heap.first, 'last', stats.heap.last, 'min', stats.heap.min);
  console.log('temp max', stats.temp.max, 'rssi', stats.rssi.min, '-', stats.rssi.max);
  const worst = [...stats.phases].sort((a, b) => b.dutyError - a.dutyError).slice(0, 6);
  console.log('worst duty tracking', JSON.stringify(worst.map((p) => [p.name, Number(p.dutyError.toFixed(2))])));
  console.log('stop latch', JSON.stringify(stats.stopLatch), 'deadman', JSON.stringify(stats.deadman));
  console.log('report written to', OUT);
  process.exit(0);
})();
