// ARTURION-X1 load test for the bench dynamometer: ramp the duty slowly and let
// a person mark the moment the hanging load starts to move.
//
//   node lift-test.js --side=left --load=575 --radius=0.0275
//
// The ramp is continuous (default 2 % per second) instead of stepped, because the
// useful number is the *lowest* duty that lifts the load, and a step hides it.
// Press Enter when the load moves (or slips, or stops rising) and the frame is
// marked in the CSV; press Enter twice to stop early.
//
// --load is the hanging mass in grams, --radius the radius in metres at which the
// string acts, so the tool can print the torque that mass needs. Without them the
// raw duty/current is still recorded, and the arithmetic can be done later.
const fs = require('fs');
const WebSocket = require('ws');

const arg = (name, fallback) => {
  const hit = process.argv.find((a) => a.startsWith(`--${name}=`));
  return hit ? hit.slice(name.length + 3) : fallback;
};
const HOST = arg('host', 'arturion-x1.local');
const SIDE = arg('side', 'left');
const FROM = Number(arg('from', '0.05'));
const TO = Number(arg('to', '1'));
const RATE = Number(arg('rate', '0.02'));       // duty per second
const HOLD = Number(arg('hold', '3'));          // seconds at the top duty
const LOAD_G = Number(arg('load', '0'));
const RADIUS_M = Number(arg('radius', '0'));
const TRIP_MA = Number(arg('trip', '900'));     // a stalled motor at 100 % is not a test
const OUT = arg('out', `${process.env.TEMP || '/tmp'}/bench/lift-${SIDE}.csv`);

const G = 9.81;
const massKg = LOAD_G / 1000;
const forceN = massKg * G;
const torqueNm = RADIUS_M > 0 ? forceN * RADIUS_M : 0;

const ws = new WebSocket(`ws://${HOST}:81`);
const rows = [];
let seq = 0;
let duty = FROM;
let markDuty = 0;
let markMa = null;
let markPending = false;
let running = true;
let lastFrame = null;
let lastPower = null;
let faulted = false;

const send = (o) => { if (ws.readyState === WebSocket.OPEN) ws.send(JSON.stringify(o)); };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

function targetsFor(d) {
  if (SIDE === 'left') return { t: d / 2, s: d / 2 };
  if (SIDE === 'right') return { t: d / 2, s: -d / 2 };
  return { t: d, s: 0 };
}

ws.on('open', () => send({ type: 'claim', name: 'lift-test' }));
ws.on('message', (data) => {
  let f;
  try { f = JSON.parse(data.toString()); } catch { return; }
  if (f.type === 'telemetry') {
    lastFrame = f;
    const p = f.power && f.power.drive;
    if (p) lastPower = p;
    rows.push({
      at: new Date().toISOString(),
      uptime: f.uptime,
      commanded: Number(duty.toFixed(3)),
      side: SIDE,
      left: f.left,
      right: f.right,
      armed: f.armed ? 1 : 0,
      fault: f.fault || '',
      mv: p ? p.mv : '',
      ma: p ? p.ma : '',
      mw: p ? p.mw : '',
      temp: f.temp,
      mark: markPending ? 1 : 0,
    });
    if (markPending) {
      markPending = false;
      markMa = p && p.ma > 0 ? p.ma : null;
    }
    return;
  }
  if (f.type === 'error') console.log('refused:', f.message);
  if (f.type === 'fault') {
    faulted = true;
    running = false;
    console.log('FAULT:', f.reason);
  }
  if (f.type === 'disarmed') {
    faulted = true;
    running = false;
    console.log('drive released:', f.reason);
  }
});
ws.on('close', () => { running = false; });

// One Enter = "the load moved". A second Enter asks to stop.
let presses = 0;
process.stdin.setEncoding('utf8');
process.stdin.on('data', (chunk) => {
  const count = (chunk.match(/[\r\n]/g) || []).length;
  for (let i = 0; i < count; i += 1) {
    presses += 1;
    if (presses === 1) {
      markDuty = Number(duty.toFixed(3));
      markPending = true;
      const p = lastPower || {};
      const torque = torqueNm > 0 ? `  ~${torqueNm.toFixed(4)} N m at the shaft` : '';
      console.log(`>>> marked at duty ${markDuty.toFixed(3)}: ${p.ma ?? '?'} mA, ${p.mv ?? '?'} mV${torque}`);
    } else {
      console.log('>>> stopping on request');
      running = false;
    }
  }
});

(async () => {
  await new Promise((r) => ws.once('open', r));
  await sleep(600);
  send({ type: 'claim', name: 'lift-test' });
  await sleep(300);
  send({ type: 'clear' });
  await sleep(200);

  console.log(`ramping ${SIDE} from ${FROM} to ${TO} at ${RATE}/s, trip ${TRIP_MA} mA`);
  if (LOAD_G > 0 && RADIUS_M > 0) {
    console.log(`load ${LOAD_G} g = ${forceN.toFixed(2)} N at r=${(RADIUS_M * 1000).toFixed(1)} mm` +
                ` -> needs ${torqueNm.toFixed(4)} N m at the shaft`);
  } else {
    console.log('no --load/--radius: recording duty and current only');
  }
  console.log('press Enter when the load moves, twice to stop early');

  const ticker = setInterval(() => {
    if (!running) return;
    const { t, s } = targetsFor(duty);
    seq += 1;
    send({ type: 'drive', t, s, seq });
  }, 40);
  const reporter = setInterval(() => {
    const p = lastPower || {};
    console.log(`  duty ${duty.toFixed(3)}  ${lastFrame ? lastFrame.left.toFixed(2) : '?'}/${lastFrame ? lastFrame.right.toFixed(2) : '?'}` +
                `  ${p.ma ?? '?'} mA  ${p.mv ?? '?'} mV`);
    if ((p.ma || 0) > TRIP_MA) {
      console.log(`!! ${p.ma} mA is over the ${TRIP_MA} mA trip: stopping`);
      running = false;
    }
  }, 500);

  send({ type: 'clear' });
  send({ type: 'arm', armed: true });
  // One frame right away: an armed rover with no drive frame is one the 300 ms
  // watchdog releases, which would look like a fault at duty 0.
  seq += 1;
  send({ type: 'drive', t: 0, s: 0, seq });
  await sleep(300);
  if (!lastFrame || !lastFrame.armed) {
    console.log(`the rover did not arm (${lastFrame && lastFrame.fault ? lastFrame.fault : 'no telemetry'}) - nothing to test`);
    clearInterval(ticker);
    clearInterval(reporter);
    process.exit(1);
  }

  const started = Date.now();
  let last = started;
  while (running && duty < TO) {
    await sleep(50);
    const now = Date.now();
    duty = Math.min(TO, duty + (RATE * (now - last)) / 1000);
    last = now;
  }
  if (running) {
    console.log(`--- holding ${TO.toFixed(2)} for ${HOLD} s`);
    await sleep(HOLD * 1000);
  }

  clearInterval(ticker);
  clearInterval(reporter);
  send({ type: 'arm', armed: false });
  await sleep(300);

  const header = ['at', 'uptime', 'commanded', 'side', 'left', 'right', 'armed', 'fault', 'mv', 'ma', 'mw', 'temp', 'mark'];
  fs.writeFileSync(OUT, header.join(',') + '\n' + rows.map((r) => header.map((k) => r[k]).join(',')).join('\n'));

  const peak = rows.reduce((m, r) => Math.max(m, Number(r.ma) || 0), 0);
  console.log(`wrote ${rows.length} rows to ${OUT}`);
  console.log(`peak ${peak} mA, ended at duty ${duty.toFixed(3)}${faulted ? ', ended on a fault' : ''}`);
  if (markDuty > 0) {
    const torque = torqueNm > 0 ? ` (~${torqueNm.toFixed(4)} N m at the shaft, ${forceN.toFixed(2)} N at ${(RADIUS_M * 1000).toFixed(1)} mm)` : '';
    console.log(`load moved at duty ${markDuty.toFixed(3)}, ${markMa ?? '?'} mA${torque}`);
  } else {
    console.log('no mark: the load never moved in this ramp');
  }
  process.exit(0);
})();
