// Does the rover notice a congested link, or does it keep trying at full rate?
//
// The claim under test (docs/review-2026-12-07.md, finding 5): the governor was
// fed txSlow_ and txMaxMs_ measured from a clock that every successful write
// refreshed, so a frame that took 120 ms to drain was recorded as taking zero and
// the telemetry rate never stepped down. The other half was that replacing a
// waiting telemetry frame - the definition of a link that is not draining - did
// not count as congestion either.
//
// Here one client (A) reads normally, which is how the numbers are observed, and a
// second client (B) stops reading for long stretches, so the rover's writes to B
// have to wait. Both counters are global, so A's telemetry carries the evidence.
//
//   node tx-pressure.js [--host=arturion-x1.local] [--pressure=35] [--recover=25]

const WebSocket = require('ws');

const args = {};
for (const arg of process.argv.slice(2)) {
  const m = arg.match(/^--([^=]+)(?:=(.*))?$/);
  if (m) args[m[1]] = m[2] === undefined ? true : m[2];
}
const HOST = args.host || 'arturion-x1.local';
const PRESSURE_S = Number(args.pressure || 35);
const RECOVER_S = Number(args.recover || 25);
// How long B stops reading after each frame. A quarter of a second is not
// pressure: the socket buffer swallows several frames and every one of them
// completes, so the rover has nothing to report. Three seconds fills the buffer,
// which is what a link that cannot drain actually looks like.
const B_PAUSE_MS = Number(args['b-pause'] || 3000);

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const log = (...p) => console.log(...p);

function open(name) {
  return new Promise((resolve, reject) => {
    const ws = new WebSocket(`ws://${HOST}:81`);
    ws.on('open', () => resolve(ws));
    ws.on('error', reject);
  });
}

async function main() {
  const a = await open('A');
  const samples = [];
  let aClosed = false;
  a.on('message', (raw) => {
    let m;
    try { m = JSON.parse(raw.toString()); } catch { return; }
    if (m.type === 'telemetry' && m.net) samples.push({ at: Date.now(), net: m.net });
  });
  a.on('close', () => { aClosed = true; });

  // A rover leaves out a client it has not heard from in a while - a panel that
  // sends nothing for that long looks exactly like a frozen tab. An observer is
  // chatty on purpose so that what it measures is the *other* client.
  const keepTalking = setInterval(() => a.send(JSON.stringify({ type: 'ping' })), 2000);
  a.send(JSON.stringify({ type: 'claim', name: 'pressure-a' }));
  await sleep(300);

  const b = await open('B');
  b.send(JSON.stringify({ type: 'claim', name: 'pressure-b' }));
  // B reads one frame per tick and then stops for a moment: a slow reader, not a
  // dead one. Its receive window keeps opening just often enough for frames to
  // complete, and each of them takes time - which is the state the governor is
  // supposed to notice.
  b.on('message', () => {
    b._socket.pause();
    setTimeout(() => { try { b._socket.resume(); } catch { /* closed */ } }, B_PAUSE_MS);
  });
  await sleep(500);

  const first = samples[samples.length - 1];
  if (!first) throw new Error('no telemetry');
  log(`rover answered, net ${JSON.stringify(first.net)}`);

  // B goes quiet for long stretches too, so the queue has to decide what to drop.
  log(`B reads slowly for ${PRESSURE_S} s (${B_PAUSE_MS} ms of silence after every frame)`);
  const pressureFrom = samples.length;
  await sleep(PRESSURE_S * 1000);
  const during = samples.slice(pressureFrom);
  const slowDuring = during.length ? during[during.length - 1].net.slow : 0;
  const maxMsDuring = Math.max(0, ...during.map((s) => s.net.maxMs));
  const divDuring = during.length ? Math.max(...during.map((s) => s.net.div)) : 1;
  const skipDuring = during.length
    ? during[during.length - 1].net.skip - (first.net.skip || 0) : 0;

  log(`  frames seen by A while B was slow: ${during.length}`);
  log(`  net.slow  ${first.net.slow} -> ${slowDuring}`);
  log(`  net.maxMs worst ${maxMsDuring} ms`);
  log(`  net.skip  +${skipDuring}`);
  log(`  net.div   up to ${divDuring}`);

  log('closing B and letting the link recover');
  b.terminate();
  const recoverFrom = samples.length;
  await sleep(RECOVER_S * 1000);
  const recovered = samples.slice(recoverFrom);
  const after = samples[samples.length - 1];
  log(`  frames seen by A while recovering: ${recovered.length}`);
  log(`  net.div after ${RECOVER_S} s: ${after.net.div}`);
  log(`  A closed by the rover: ${aClosed}`);

  let failures = 0;
  const check = (ok, what) => { log(`${ok ? '  ok  ' : 'FAIL  '} ${what}`); if (!ok) failures += 1; };
  log('');
  check(slowDuring > first.net.slow || skipDuring > 0,
        'the rover saw the congestion (slow sends or replaced frames)');
  check(maxMsDuring >= 40, `a frame really did take time to drain (${maxMsDuring} ms)`);
  check(divDuring > 1, `the governor stepped the telemetry rate down (div ${divDuring})`);
  check(after.net.div === 1, `and stepped it back up once the link was clean (div ${after.net.div})`);

  a.close();
  clearInterval(keepTalking);
  log(failures === 0 ? '\nPASS' : `\nFAILED (${failures})`);
  process.exit(failures === 0 ? 0 : 1);
}

main().catch((e) => { console.error('harness error:', e.message); process.exit(1); });
