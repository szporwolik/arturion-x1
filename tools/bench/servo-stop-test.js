// Does STOP really stop the arm, or does it only stop the wheels?
//
// The claim under test (docs/review-2026-12-07.md, finding 2): stopAll() latched
// a fault and stopped the drive, but the servo targets and their ramps survived,
// so rampServos() kept walking the joints towards the pose the operator had asked
// for - for up to SERVO_HOLD_TIMEOUT_MS - and `servo_us` was not gated by the
// fault at all. Both are checked here against the real arm.
//
// The joint is moved a few percent, not across its range: this is a bench test on
// a machine with an arm on it, and the gripper (joint 3) is the one whose travel
// disturbs nothing. The ramp is slowed down for the duration of the test so there
// is something to interrupt, and put back afterwards.
//
//   node servo-stop-test.js [--host=arturion-x1.local]

const WebSocket = require('ws');

const args = {};
for (const arg of process.argv.slice(2)) {
  const m = arg.match(/^--([^=]+)(?:=(.*))?$/);
  if (m) args[m[1]] = m[2] === undefined ? true : m[2];
}
const HOST = args.host || 'arturion-x1.local';
const JOINT = Number(args.joint ?? 3);

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const log = (...p) => console.log(...p);

async function main() {
  const ws = new WebSocket(`ws://${HOST}:81`);
  let last = null;
  const errors = [];
  ws.on('message', (raw) => {
    let msg;
    try { msg = JSON.parse(raw.toString()); } catch { return; }
    if (msg.type === 'telemetry') last = msg;
    if (msg.type === 'error') errors.push(msg.message);
  });
  await new Promise((res, rej) => { ws.on('open', res); ws.on('error', rej); });
  const send = (o) => ws.send(JSON.stringify(o));

  send({ type: 'claim', name: 'servo-stop-test' });
  await sleep(400);
  if (!last) throw new Error('no telemetry');
  log(`rover fw ${last.fw}, slew ${last.servo.slewPerSec}/s, joint ${JOINT} at ${last.servos[JOINT].toFixed(3)}`);

  const originalSlew = last.servo.slewPerSec;
  const start = last.servos[JOINT];
  const mid = Math.min(0.90, start + 0.05);
  const target = Math.min(0.95, start + 0.12);

  // Slow enough to interrupt, and a move small enough that the arm barely stirs.
  // Two commands, not one: the first command to a slack joint *is* its starting
  // position, so a single command would jump instead of ramping and there would be
  // nothing in flight to cancel.
  send({ type: 'servo_cfg', slew: 0.2 });
  await sleep(200);
  log(`slew now ${last.servo.slewPerSec}/s`);
  send({ type: 'servo', id: JOINT, value: start });
  await sleep(150);
  log(`moving joint ${JOINT} from ${start.toFixed(3)} to ${target.toFixed(3)} at 0.2/s`);
  send({ type: 'servo', id: JOINT, value: target });

  // Wait until it is visibly on its way, but nowhere near the target.
  const rampStart = Date.now();
  while (Date.now() - rampStart < 3000) {
    await sleep(80);
    if (last && last.servos[JOINT] > mid) break;
  }
  const beforeStop = last.servos[JOINT];
  log(`mid-ramp at ${beforeStop.toFixed(3)}, sending STOP`);

  send({ type: 'stop' });
  const stoppedAt = Date.now();

  const samples = [];
  while (Date.now() - stoppedAt < 1000) {
    await sleep(100);
    if (!last) continue;
    samples.push({
      ms: Date.now() - stoppedAt,
      value: last.servos[JOINT],
      us: last.servo.readbackUs ? last.servo.readbackUs[JOINT] : null,
      fault: !!last.fault,
    });
  }
  const peak = Math.max(...samples.map((s) => s.value));
  log('');
  log('after STOP:');
  for (const s of samples) log(`  +${String(s.ms).padStart(4)} ms  value ${s.value.toFixed(3)}  readback ${s.us}  fault ${s.fault}`);

  // The refused raw pulse: the joint must not accept one while the fault stands.
  errors.length = 0;
  send({ type: 'servo_us', id: JOINT, us: 1500 });
  await sleep(300);
  const refusedWhileFaulted = errors.some((e) => /fault latched/.test(e));
  log(`servo_us while faulted -> ${errors.join(' | ') || 'no answer'}`);

  send({ type: 'clear' });
  await sleep(200);
  errors.length = 0;
  send({ type: 'servo_us', id: JOINT, us: 1500 });
  await sleep(300);
  const acceptedAfterClear = errors.length === 0;
  log(`servo_us after clear    -> ${errors.join(' | ') || 'accepted'}`);

  send({ type: 'servo_cfg', slew: originalSlew });
  await sleep(100);

  let failures = 0;
  const check = (ok, what) => { log(`${ok ? '  ok  ' : 'FAIL  '} ${what}`); if (!ok) failures += 1; };
  log('');
  check(beforeStop < target - 0.02,
        `the ramp was really interrupted (${beforeStop.toFixed(3)} of ${target.toFixed(3)})`);
  check(peak <= beforeStop + 0.02,
        `the joint did not keep travelling to ${target.toFixed(3)} (peak ${peak.toFixed(3)})`);
  check(samples.some((s) => s.fault), 'the fault is latched and reported');
  check(refusedWhileFaulted, 'servo_us is refused while the fault stands');
  check(acceptedAfterClear, 'servo_us works again after clear');

  send({ type: 'release' });
  await sleep(200);
  ws.close();
  log(failures === 0 ? '\nPASS' : `\nFAILED (${failures})`);
  process.exit(failures === 0 ? 0 : 1);
}

main().catch((e) => { console.error('harness error:', e.message); process.exit(1); });
