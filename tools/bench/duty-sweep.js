// ARTURION-X1 duty sweep for the bench dynamometer.
//
// Holds one duty at a time so a person can read force, speed or temperature off
// the rig, and writes every telemetry frame to CSV: the rover's own duty, drive
// current, rail voltage and the phase being held.
//
//   node duty-sweep.js --side=both --from=0.05 --to=1 --step=0.05 --hold=5
//   node duty-sweep.js --side=left --from=0.1 --to=1 --step=0.1 --hold=8 --out=left.csv
//
// --side=left spins only the left wheel (right commanded to 0), so each motor can
// be measured on its own.
const fs = require('fs');
const WebSocket = require('ws');

const arg = (name, fallback) => {
  const hit = process.argv.find((a) => a.startsWith(`--${name}=`));
  return hit ? hit.slice(name.length + 3) : fallback;
};
const HOST = arg('host', 'arturion-x1.local');
const SIDE = arg('side', 'both');
const FROM = Number(arg('from', '0.05'));
const TO = Number(arg('to', '1'));
const STEP = Number(arg('step', '0.05'));
const HOLD = Number(arg('hold', '5'));
const REPEAT = Number(arg('repeat', '1'));
const OUT = arg('out', `${process.env.TEMP || '/tmp'}/bench/sweep-${SIDE}.csv`);

const ws = new WebSocket(`ws://${HOST}:81`);
const rows = [];
let seq = 0;
let armedNow = false;
let lastFrame = null;
let lastPower = null;
let phase = null;
let running = true;

const send = (o) => { if (ws.readyState === WebSocket.OPEN) ws.send(JSON.stringify(o)); };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

ws.on('open', () => send({ type: 'claim', name: 'sweep' }));
ws.on('message', (data) => {
  let f;
  try { f = JSON.parse(data.toString()); } catch { return; }
  if (f.type === 'telemetry') {
    lastFrame = f;
    const p = f.power && f.power.drive;
    // Not every frame carries a power sample, so the console line keeps the last
    // one that did instead of printing a hole.
    if (p) lastPower = p;
    rows.push({
      at: new Date().toISOString(),
      ms: f.ms,
      uptime: f.uptime,
      phase: phase ? phase.label : '',
      done: phase && phase.done ? 1 : 0,
      commanded: phase ? phase.duty : 0,
      side: SIDE,
      left: f.left,
      right: f.right,
      armed: f.armed ? 1 : 0,
      fault: f.fault || '',
      mv: p ? p.mv : '',
      ma: p ? p.ma : '',
      mw: p ? p.mw : '',
      driveMax: f.bridge ? f.bridge.max : '',
      temp: f.temp,
      rssi: f.rssi,
      heap: f.heap ? f.heap.free : '',
    });
    return;
  }
  if (f.type === 'error') console.log('refused:', f.message);
  if (f.type === 'fault') console.log('FAULT:', f.reason);
});

function targetsFor(duty) {
  // left = t + s, right = t - s, so one wheel at rest is t = s = duty/2 for the
  // left side and t = -s for the right.
  if (SIDE === 'left') return { t: duty / 2, s: duty / 2 };
  if (SIDE === 'right') return { t: duty / 2, s: -duty / 2 };
  return { t: duty, s: 0 };
}

(async () => {
  await new Promise((r) => ws.once('open', r));
  await sleep(600);
  send({ type: 'claim', name: 'sweep' });
  await sleep(300);
  send({ type: 'clear' });
  await sleep(200);
  const beat = setInterval(() => send({ type: 'ping', t: Date.now() }), 2000);

  const steps = [];
  for (let r = 0; r < REPEAT; r += 1) {
    for (let d = FROM; d <= TO + 1e-9; d += STEP) steps.push(Number(d.toFixed(3)));
  }
  console.log(`sweeping ${SIDE} from ${FROM} to ${TO} in ${STEP} steps, ${HOLD} s each, ${steps.length} steps`);

  for (const duty of steps) {
    const { t, s } = targetsFor(duty);
    phase = { duty, label: `${SIDE}${duty.toFixed(2)}`, done: false };
    console.log(`--- ${phase.label} (t=${t.toFixed(2)} s=${s.toFixed(2)})`);

    let alive = true;
    const ticker = setInterval(() => {
      if (!alive) return;
      if (!armedNow) { send({ type: 'arm', armed: true }); armedNow = true; }
      seq += 1;
      send({ type: 'drive', t, s, seq });
    }, 40);

    send({ type: 'clear' });
    send({ type: 'arm', armed: true });
    armedNow = true;
    await sleep(1200);            // ramp up, then measure what it settles at
    phase.done = true;
    await sleep(HOLD * 1000);
    // Read the settled point while the wheels are still turning: after the
    // disarm every duty is zero, and so is every current.
    const held = lastFrame;
    const heldPower = lastPower;
    phase.done = false;           // the ramp down is marked as well

    alive = false;
    await sleep(60);
    send({ type: 'arm', armed: false });
    armedNow = false;
    await sleep(250);
    clearInterval(ticker);
    const p = heldPower;
    console.log(`    settled: left ${held ? held.left.toFixed(2) : '?'} right ${held ? held.right.toFixed(2) : '?'}` +
                ` ${p ? p.ma : '?'} mA ${p ? p.mv : '?'} mV`);
  }

  clearInterval(beat);
  running = false;
  const header = Object.keys(rows[0] || { at: 0 }).join(',');
  fs.writeFileSync(OUT, header + '\n' + rows.map((r) => Object.values(r).join(',')).join('\n'));
  console.log(`wrote ${rows.length} rows to ${OUT}`);
  process.exit(0);
})();
