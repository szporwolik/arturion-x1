// Does the wheels' failsafe really run while the control loop is blocked?
//
// The claim under test (docs/review-2026-12-07.md, finding 1): the 300 ms command
// window used to be checked inside the control loop, and a socket is able to hold
// that loop for seconds - so a rover being driven could keep its duty far past
// the window. The fix is a task outside the loop that brakes the bridge on its
// own. This harness makes the loop block on purpose and then asks the rover what
// happened.
//
// How the loop is blocked: a second TCP client completes a WebSocket upgrade
// halfway - it sends a request line and then stops - and the WebSockets library
// waits up to WEBSOCKETS_TCP_TIMEOUT (5 s) for the rest of the header. During that
// wait nothing else in the loop runs, telemetry stops, and before the fix the
// command timeout could not fire at all.
//
// The drive is commanded at zero duty on purpose: this measures *timing*, and a
// rover that moves while nobody is watching it is not worth the proof. What the
// brake writes is proved in tools/host-test; that the wheels physically stop is
// the operator's check on blocks.
//
//   node stall-test.js [--host=arturion-x1.local] [--block=3000] [--duty=0]

const net = require('net');
const WebSocket = require('ws');

const args = {};
for (const arg of process.argv.slice(2)) {
  const m = arg.match(/^--([^=]+)(?:=(.*))?$/);
  if (m) args[m[1]] = m[2] === undefined ? true : m[2];
}
const HOST = args.host || 'arturion-x1.local';
const PORT = Number(args.port || 81);
const VIA = args.via || 'ws';
const BLOCK_MS = Number(args.block || 3000);
const DUTY = Number(args.duty || 0);

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

function log(...parts) { console.log(...parts); }

// A deliberately incomplete request: enough for a server to accept the client and
// start parsing, never enough to finish. Whatever timeout that read has, it is
// spent with the control loop inside it.
function dribble(ms) {
  const port = VIA === 'http' ? 80 : PORT;
  return new Promise((resolve) => {
    const socket = net.connect(port, HOST);
    socket.on('connect', () => {
      if (VIA === 'http') {
        // A request line and one header, then silence: no blank line, no body.
        socket.write(`POST /api/panel HTTP/1.1\r\nHost: ${HOST}\r\n`
                     + `Content-Length: 400000\r\nContent-Type: application/octet-stream\r\n`);
      } else {
        // An upgrade that never finishes: no blank line to end the headers.
        socket.write(`GET / HTTP/1.1\r\nHost: ${HOST}\r\nUpgrade: websocket\r\n`
                     + `Connection: Upgrade\r\nSec-WebSocket-Version: 13\r\n`);
      }
    });
    socket.on('error', () => {});
    setTimeout(() => {
      socket.destroy();
      resolve();
    }, ms);
  });
}

async function main() {
  const ws = new WebSocket(`ws://${HOST}:${PORT}`);
  const frames = [];
  let lastFrameAt = 0;
  let maxGap = 0;

  ws.on('message', (raw) => {
    let msg;
    try { msg = JSON.parse(raw.toString()); } catch { return; }
    const now = Date.now();
    if (msg.type === 'telemetry') {
      if (lastFrameAt) maxGap = Math.max(maxGap, now - lastFrameAt);
      lastFrameAt = now;
      frames.push(msg);
    } else if (msg.type === 'error' || msg.type === 'fault') {
      log(`  <- ${msg.type}: ${msg.reason || msg.message}`);
    }
  });

  await new Promise((resolve, reject) => {
    ws.on('open', resolve);
    ws.on('error', reject);
  });

  const send = (obj) => ws.send(JSON.stringify(obj));
  send({ type: 'claim', name: 'stall-test' });
  await sleep(400);

  const first = frames[frames.length - 1];
  if (!first) throw new Error('no telemetry from the rover');
  log(`rover fw ${first.fw}, safety block ${JSON.stringify(first.safety || null)}`);
  if (!first.safety) {
    log('this firmware has no `safety` block - the failsafe is not in it');
  }

  const tripsBefore = first.safety ? first.safety.trips : 0;
  const stallsBefore = first.net ? first.net.stall : 0;

  log(`arming, duty ${DUTY.toFixed(2)}, sending drive frames at 25 Hz`);
  send({ type: 'arm', armed: true });
  await sleep(100);

  let driving = true;
  const driver = (async () => {
    let seq = 0;
    while (driving) {
      send({ type: 'drive', t: DUTY, s: 0, seq: seq++ });
      await sleep(40);
    }
  })();
  await sleep(1000);

  log(`blocking the loop for ${BLOCK_MS} ms (${VIA})`);
  const stopAt = Date.now();
  let firstFrameAfter = 0;
  const markFirst = (msg) => {
    if (!firstFrameAfter && msg.type === 'telemetry' && Date.now() >= stopAt) {
      firstFrameAfter = Date.now() - stopAt;
    }
  };
  ws.on('message', (raw) => {
    try { markFirst(JSON.parse(raw.toString())); } catch { /* not our business */ }
  });
  maxGap = 0;
  lastFrameAt = 0;
  // Stop commanding at the same instant the loop goes deaf: the window has to
  // expire, and nobody is going to renew it.
  driving = false;
  await driver;
  await dribble(BLOCK_MS);
  const blockedFor = Date.now() - stopAt;

  log('waiting for the loop to come back');
  await sleep(2500);

  const after = frames[frames.length - 1];
  if (!after) {
    log('FAIL: no telemetry at all after the block');
    ws.close();
    process.exit(1);
  }

  const safety = after.safety || {};
  const net = after.net || {};
  // How long the panel heard nothing, whichever way it shows up: either the first
  // frame after the marker was late (the block began before the next tick), or the
  // gap between two frames swallowed it (a tick landed just before the block).
  const deafFor = Math.max(firstFrameAfter, maxGap);
  log('');
  log(`blocked for        ${blockedFor} ms (asked ${BLOCK_MS})`);
  log(`first frame after   ${firstFrameAfter} ms  <- a tick that landed before the block`);
  log(`longest silence    ${maxGap} ms   <- between two frames after the marker`);
  log(`deaf for           ${deafFor} ms  <- the larger of the two`);
  log(`safety.trips       ${tripsBefore} -> ${safety.trips}`);
  log(`safety.gapMs       ${safety.gapMs} ms   (the age of the last command when it braked)`);
  log(`safety.tripped     ${safety.tripped}`);
  log(`net.stall          ${stallsBefore} -> ${net.stall}`);
  log(`net.stallMs        ${net.stallMs}`);
  log(`fault              "${after.fault || ''}"`);
  log(`bridge             ${JSON.stringify(after.bridge)}`);

  let failures = 0;
  const check = (ok, what) => {
    log(`${ok ? '  ok  ' : 'FAIL  '} ${what}`);
    if (!ok) failures += 1;
  };
  check(!!after.safety, 'the rover reports a safety block');
  check(safety.trips === tripsBefore + 1, 'the failsafe tripped exactly once');
  check(safety.gapMs >= 300 && safety.gapMs < 300 + 200,
        `it braked at the 300 ms window (${safety.gapMs} ms), not when the loop came back`);
  check(deafFor >= BLOCK_MS - 500,
        `the control loop really was deaf (the panel heard nothing for ${deafFor} ms)`);
  check(after.bridge && after.bridge.rawLeft === 0 && after.bridge.rawRight === 0,
        'the drive is at zero duty afterwards');

  send({ type: 'arm', armed: false });
  await sleep(200);
  send({ type: 'release' });
  await sleep(200);
  ws.close();
  log(failures === 0 ? '\nPASS' : `\nFAILED (${failures})`);
  process.exit(failures === 0 ? 0 : 1);
}

main().catch((err) => {
  console.error('harness error:', err.message);
  process.exit(1);
});
