// Does a held joint come back after the servo driver is rebuilt?
//
// Finding 5 in docs/review-2026-12-07.md: Pca9685::recover() switches every output
// off, but WebController still remembered what it had applied, so the ramp skipped
// the write - "the value has not changed" - and a joint the operator was holding
// stayed dark for as long as they held it. The memory is invalidated by the chip's
// generation counter now, and this script reproduces the case on the real arm:
//
//   1. hold the gripper at one position with the panel's 25 Hz refresh;
//   2. ask the chip to rebuild itself (`pca recover`, a bench diagnostic);
//   3. keep holding the same position, without moving the stick;
//   4. the pulse read back from the chip must come back.
//
// A joint nobody is holding must stay off across the same rebuild.
//
//   node pca-recover-test.js [--host=arturion-x1.local]

const WebSocket = require('ws');

const args = {};
for (const arg of process.argv.slice(2)) {
  const m = arg.match(/^--([^=]+)(?:=(.*))?$/);
  if (m) args[m[1]] = m[2] === undefined ? true : m[2];
}
const HOST = args.host || 'arturion-x1.local';
const HELD = Number(args.joint ?? 3);
const RELEASED = Number(args.other ?? 1);

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const log = (...p) => console.log(...p);

async function main() {
  const ws = new WebSocket(`ws://${HOST}:81`);
  let last = null;
  const acked = [];
  const errors = [];
  ws.on('message', (raw) => {
    let msg;
    try { msg = JSON.parse(raw.toString()); } catch { return; }
    if (msg.type === 'telemetry') last = msg;
    else if (msg.type === 'error') errors.push(msg.message);
    else if (msg.type === 'ack') acked.push(msg);
  });
  await new Promise((res, rej) => { ws.on('open', res); ws.on('error', rej); });
  const send = (o) => ws.send(JSON.stringify(o));

  send({ type: 'claim', name: 'pca-recover-test' });
  await sleep(400);
  if (!last) throw new Error('no telemetry');

  const genBefore = last.servo.pcaGen;
  const target = last.servos[HELD];
  log(`rover fw ${last.fw}, chip generation ${genBefore}`);
  log(`holding joint ${HELD} at ${target.toFixed(3)}, joint ${RELEASED} released`);

  // The panel's own rhythm: a hold frame 25 times a second, same value.
  let holding = true;
  const heartbeat = (async () => {
    while (holding) {
      send({ type: 'servo', id: HELD, value: target, hold: true });
      await sleep(40);
    }
  })();
  await sleep(600);
  const beforeHeld = last.servo.readbackUs[HELD];
  const beforeReleased = last.servo.readbackUs[RELEASED];
  log(`before the rebuild: held readback ${beforeHeld} us, released ${beforeReleased}`);

  log('rebuilding the chip (pca recover)');
  acked.length = 0;
  send({ type: 'pca', what: 'recover' });
  await sleep(600);
  const ack = acked.find((a) => a.what === 'pca recover');
  log(`answer: ${ack ? JSON.stringify(ack) : 'none'}${errors.length ? '  errors: ' + errors.join(' | ') : ''}`);

  // Keep holding without touching the value, which is what an operator does.
  await sleep(900);
  const afterHeld = last.servo.readbackUs[HELD];
  const afterReleased = last.servo.readbackUs[RELEASED];
  holding = false;
  await heartbeat;

  log(`after the rebuild:  held readback ${afterHeld} us, released ${afterReleased}`);
  log(`chip generation now ${last.servo.pcaGen}`);

  let failures = 0;
  const check = (ok, what) => { log(`${ok ? '  ok  ' : 'FAIL  '} ${what}`); if (!ok) failures += 1; };
  log('');
  check(ack && ack.ok === true, 'the chip was rebuilt');
  check(last.servo.pcaGen === genBefore + 1, `the generation moved (${genBefore} -> ${last.servo.pcaGen})`);
  check(beforeHeld > 0, `the held joint had a pulse to begin with (${beforeHeld} us)`);
  check(afterHeld > 0, `and it has one again after the rebuild (${afterHeld} us)`);
  check(Math.abs(afterHeld - beforeHeld) < 120,
        `without moving: ${beforeHeld} -> ${afterHeld} us`);
  // "No pulse" reads back as the whole period (20000 us at 50 Hz), not as zero.
  const offUs = 1000000 / 50;
  check(beforeReleased >= offUs - 100 && afterReleased >= offUs - 100,
        `the released joint stayed off (${beforeReleased} -> ${afterReleased} us, no pulse)`);

  send({ type: 'release' });
  await sleep(200);
  ws.close();
  log(failures === 0 ? '\nPASS' : `\nFAILED (${failures})`);
  process.exit(failures === 0 ? 0 : 1);
}

main().catch((e) => { console.error('harness error:', e.message); process.exit(1); });
