// ARTURION-X1 servo sweep: find out where a joint actually moves.
//
//   node servo-sweep.js --id=0 --from=800 --to=2200 --step=25 --dwell=600
//
// Steps the pulse width of one PCA9685 channel and records the arm rail current
// at every step. A servo that is moving draws a burst per step; one that has hit
// a mechanical stop draws a steady higher current and buzzes, which is what the
// table is for: the usable window is where the bursts stop rising.
//
// The arm should be free to move and clear of the table. Nothing here knows where
// a joint's stop is, so watch the mechanism while it runs and press Ctrl+C at the
// first sign of strain.
const fs = require('fs');
const WebSocket = require('ws');

const arg = (name, fallback) => {
  const hit = process.argv.find((a) => a.startsWith(`--${name}=`));
  return hit ? hit.slice(name.length + 3) : fallback;
};
const HOST = arg('host', 'arturion-x1.local');
const ID = Number(arg('id', '0'));
const FROM = Number(arg('from', '800'));
const TO = Number(arg('to', '2200'));
const STEP = Number(arg('step', '25'));
const DWELL = Number(arg('dwell', '600'));
const OUT = arg('out', `${process.env.TEMP || '/tmp'}/bench/servo-${ID}.csv`);

const ws = new WebSocket(`ws://${HOST}:81`);
const rows = [];
let lastPower = null;

const send = (o) => { if (ws.readyState === WebSocket.OPEN) ws.send(JSON.stringify(o)); };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

ws.on('message', (data) => {
  let f;
  try { f = JSON.parse(data.toString()); } catch { return; }
  if (f.type === 'telemetry' && f.power && f.power.arm) lastPower = f.power.arm;
  if (f.type === 'error') console.log('  refused:', f.message);
  if (f.type === 'fault') console.log('  FAULT:', f.reason);
});

(async () => {
  await new Promise((r) => ws.once('open', r));
  await sleep(600);
  send({ type: 'claim', name: 'servo-sweep' });
  await sleep(300);
  send({ type: 'clear' });
  await sleep(300);

  const steps = [];
  for (let us = FROM; us <= TO; us += STEP) steps.push(us);
  console.log(`channel ${ID}: ${FROM} to ${TO} us in ${STEP} us steps, ${DWELL} ms each (${steps.length} steps)`);
  console.log('  us     mA (mean)  mA (max)   mV');
  for (const us of steps) {
    send({ type: 'servo_us', id: ID, us });
    // Sample the rail while the servo holds this width. The burst of the move
    // itself lands in the first samples, which is what shows a stall.
    const seen = [];
    const t0 = Date.now();
    while (Date.now() - t0 < DWELL) {
      if (lastPower && typeof lastPower.ma === 'number') seen.push(lastPower);
      await sleep(40);
    }
    const ma = seen.map((s) => s.ma);
    const mean = ma.length ? Math.round(ma.reduce((a, b) => a + b, 0) / ma.length) : null;
    const max = ma.length ? Math.round(Math.max(...ma)) : null;
    const mv = seen.length ? Math.round(seen[seen.length - 1].mv) : null;
    rows.push({ us, mean, max, mv });
    console.log(`  ${String(us).padStart(4)}   ${String(mean).padStart(6)}    ${String(max).padStart(6)}   ${String(mv).padStart(5)}`);
  }

  const header = ['us', 'meanMa', 'maxMa', 'mv'];
  fs.writeFileSync(OUT, header.join(',') + '\n' + rows.map((r) => header.map((k) => r[k]).join(',')).join('\n'));
  const peaks = rows.filter((r) => r.mean !== null).sort((a, b) => b.mean - a.mean).slice(0, 5);
  console.log('---');
  console.log(`wrote ${rows.length} rows to ${OUT}`);
  console.log('five hardest steps (likely a stop or a bind):',
    peaks.map((r) => `${r.us} us ${r.mean} mA`).join(', '));
  process.exit(0);
})();
