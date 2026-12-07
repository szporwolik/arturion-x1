// Does the panel keep its planned sound under a bounded ceiling?
//
// The pump turns the camera's endless WAV into one AudioBufferSourceNode per
// 60 ms block and schedules it on the audio clock. A source cannot play while
// the clock stands still (a suspended context, a locked phone, a backgrounded
// tab), so its buffer stays in memory and its `onended` never comes. The bug this
// harness was written for: with the clock frozen the panel kept reading and
// planning, and ten simulated minutes produced ten thousand sources.
//
// It loads the real panel in a real (headless) Chromium, but replaces
// AudioContext with a stub whose clock the test controls, because a browser's own
// clock cannot be stopped on demand. Everything under test - scheduleBlock(),
// pumpDropScheduled(), pumpContextChanged(), stopPump(), pumpLoop() - is the code
// the rover serves.
//
//   node audio-pump-test.js [--seconds=6] [--verbose]
//
// Requires playwright-core and a Chromium build (see the README).

const http = require('http');
const fs = require('fs');
const path = require('path');

const args = new Map(process.argv.slice(2).map((a) => {
  const [k, v = '1'] = a.replace(/^--/, '').split('=');
  return [k, v];
}));
const SECONDS = Number(args.get('seconds') || 6);
const VERBOSE = args.has('verbose');

const PANEL_DIR = path.resolve(__dirname, '..', '..', 'mission-control');
const PORT = 8391;

let failures = 0;
function check(ok, what) {
  console.log(`${ok ? '  ok  ' : 'FAIL  '} ${what}`);
  if (!ok) failures += 1;
}

// A 16 kHz mono PCM16 WAV that never ends, delivered at roughly real time so the
// pump sees what it sees from the camera: one buffer every few tens of ms.
function wavHead() {
  const head = Buffer.alloc(44);
  head.write('RIFF', 0);
  head.writeUInt32LE(0xFFFFFFFF, 4);
  head.write('WAVE', 8);
  head.write('fmt ', 12);
  head.writeUInt32LE(16, 16);
  head.writeUInt16LE(1, 20);
  head.writeUInt16LE(1, 22);
  head.writeUInt32LE(16000, 24);
  head.writeUInt32LE(32000, 28);
  head.writeUInt16LE(2, 32);
  head.writeUInt16LE(16, 34);
  head.write('data', 36);
  head.writeUInt32LE(0xFFFFFFFF, 40);
  return head;
}

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
};

function serveStatic(res, file) {
  fs.readFile(file, (err, body) => {
    if (err) {
      res.writeHead(404, { 'Content-Type': 'text/plain' });
      res.end('not found');
      return;
    }
    res.writeHead(200, { 'Content-Type': MIME[path.extname(file)] || 'application/octet-stream' });
    res.end(body);
  });
}

const server = http.createServer((req, res) => {
  const url = new URL(req.url, `http://127.0.0.1:${PORT}`);
  if (url.pathname === '/audio.wav') {
    res.writeHead(200, {
      'Content-Type': 'audio/wav',
      'Access-Control-Allow-Origin': '*',
      'Cache-Control': 'no-store',
    });
    res.write(wavHead());
    const block = Buffer.alloc(1920);   // 60 ms of 16 kHz mono PCM16
    for (let i = 0; i < block.length; i += 2) {
      block.writeInt16LE(Math.round(4000 * Math.sin(i / 6)), i);
    }
    const timer = setInterval(() => res.write(block), 60);
    req.on('close', () => clearInterval(timer));
    return;
  }
  const rel = url.pathname === '/' ? '/index.html' : url.pathname;
  serveStatic(res, path.join(PANEL_DIR, path.normalize(rel).replace(/^([/\\])+/, '')));
});

// The audio stub. `now` only moves when the test says so, which is the whole
// point: a real context cannot be frozen mid-stream.
const AUDIO_STUB = `
(() => {
  const stats = {
    created: 0,
    started: 0,
    stopped: 0,
    live: new Set(),
    ended: 0,
  };
  window.__audio = stats;

  function node(extra) {
    return Object.assign({ connect() {}, disconnect() {} }, extra);
  }

  class FakeAudioContext {
    constructor() {
      this.sampleRate = 48000;
      this.state = 'running';
      this.now = 0;
      this.listeners = {};
      this.destination = node();
      // A real clock cannot be stopped on demand, so this one runs only when asked.
      this.autoRun = false;
      this.origin = 0;
      this.t0 = 0;
      this.rate = 1;
    }
    get currentTime() {
      if (this.autoRun) this.now = this.origin + ((performance.now() - this.t0) / 1000) * this.rate;
      return this.now;
    }
    run(rate = 1) {
      this.origin = this.now;
      this.t0 = performance.now();
      this.rate = rate;
      this.autoRun = true;
    }
    freeze() { this.autoRun = false; }
    addEventListener(type, fn) {
      (this.listeners[type] = this.listeners[type] || []).push(fn);
    }
    removeEventListener(type, fn) {
      const list = this.listeners[type] || [];
      const at = list.indexOf(fn);
      if (at >= 0) list.splice(at, 1);
    }
    setState(state) {
      this.state = state;
      for (const fn of (this.listeners.statechange || []).slice()) fn({ target: this });
    }
    createBuffer(channels, frames, rate) {
      const data = new Float32Array(frames);
      return {
        numberOfChannels: channels,
        length: frames,
        sampleRate: rate,
        duration: frames / rate,
        getChannelData: () => data,
      };
    }
    createBufferSource() {
      const src = node({ buffer: null, onended: null });
      src.start = (when) => {
        src.when = when;
        stats.started += 1;
        stats.live.add(src);
      };
      src.stop = () => {
        if (!stats.live.has(src)) return;
        stats.live.delete(src);
        stats.stopped += 1;
      };
      stats.created += 1;
      return src;
    }
    createGain() { return node({ gain: { value: 1 } }); }
    createAnalyser() {
      const a = node({
        smoothingTimeConstant: 0,
        minDecibels: -100,
        maxDecibels: -30,
        fftSize: 2048,
        get frequencyBinCount() { return this.fftSize / 2; },
        getByteFrequencyData(bytes) { bytes.fill(0); },
        getByteTimeDomainData(bytes) { bytes.fill(128); },
      });
      return a;
    }
    createBiquadFilter() {
      return node({ type: 'lowpass', frequency: { value: 350 }, Q: { value: 0.7 }, gain: { value: 0 } });
    }
    createMediaElementSource() { return node(); }
    async resume() { this.setState('running'); }
    async suspend() { this.setState('suspended'); }
    async close() { this.setState('closed'); }
  }

  window.AudioContext = FakeAudioContext;
  window.webkitAudioContext = FakeAudioContext;
})();
`;

async function main() {
  let playwright;
  try {
    playwright = require('playwright-core');
  } catch {
    console.error('playwright-core is not installed: npm install (see tools/bench/README.md)');
    return 1;
  }

  await new Promise((resolve) => server.listen(PORT, '127.0.0.1', resolve));

  const executablePath = process.env.CHROMIUM
    || path.join(process.env.LOCALAPPDATA || '', 'ms-playwright', 'chromium-1255', 'chrome-win64', 'chrome.exe');
  const launch = { args: ['--autoplay-policy=no-user-gesture-required'] };
  if (fs.existsSync(executablePath)) launch.executablePath = executablePath;

  const browser = await playwright.chromium.launch(launch);
  try {
    failures += await run(browser);
  } finally {
    await browser.close().catch(() => {});
    server.close();
  }
  console.log(`\n${failures === 0 ? 'PASS' : 'FAILED'} (${failures} failure${failures === 1 ? '' : 's'})`);
  return failures === 0 ? 0 : 1;
}

async function run(browser) {
  failures = 0;
  const page = await browser.newPage();
  const errors = [];
  page.on('pageerror', (e) => errors.push(String(e)));
  page.on('console', (m) => {
    if (m.type() === 'error' && VERBOSE) console.log(`  [page] ${m.text()}`);
  });

  await page.addInitScript(AUDIO_STUB);
  await page.goto(`http://127.0.0.1:${PORT}/?bench=1`, { waitUntil: 'load' });

  // The panel is asked not to talk to a rover: this test is about the sound.
  await page.evaluate(() => {
    state.audioUrl = `${location.origin}/audio.wav`;
    state.audioWanted = true;
    state.camLive = true;
    // No rover is listening on this port; keep the retries slow and out of the way.
    if (state.ws) {
      state.ws.onclose = null;
      state.ws.close();
      state.ws = null;
    }
    state.status = 'offline';
  });

  const prepared = await page.evaluate(async () => {
    const ok = await prepareScopeSource();
    // Normal playback: the clock has to move, or every block would be unplayable.
    if (ok) scope.audio.run();
    const started = ok ? await startAudioStream() : false;
    return { ok, started, mode: audioPump.mode, state: scope.audio && scope.audio.state };
  });
  check(prepared.ok, 'the audio graph is built on the stub context');
  check(prepared.started, 'the pump starts on the endless WAV');
  check(prepared.mode === 'pump', `the panel is pumping the WAV itself (mode ${prepared.mode})`);

  // Let it play normally for a moment: the sources must come and go.
  await page.waitForTimeout(1200);
  const playing = await page.evaluate(() => ({
    created: window.__audio.created,
    live: window.__audio.live.size,
    blocks: audioPump.blocks,
    next: audioPump.next,
    now: scope.audio.currentTime,
  }));
  if (VERBOSE) console.log('  playing:', playing);
  check(playing.created > 2, `blocks were scheduled (${playing.created})`);
  check(playing.live <= 20, `only a handful of sources are alive at once (${playing.live})`);

  // ---------------------------------------------------------------- 1. frozen clock
  // The reported case: the clock stops, the camera keeps sending.
  await page.evaluate(() => { scope.audio.freeze(); });
  await page.waitForTimeout(1500);          // let it notice the stopped clock
  const settled = await page.evaluate(() => ({
    created: window.__audio.created,
    stopped: window.__audio.stopped,
    live: window.__audio.live.size,
    planned: audioPump.sources.size,
    dropped: audioPump.dropped,
    stalled: audioPump.stalled,
    next: audioPump.next,
    now: scope.audio.currentTime,
  }));
  if (VERBOSE) console.log('  frozen:', settled);
  check(settled.stalled, 'the panel notices that the audio clock has stopped');
  check(settled.live <= 20, `live sources stay bounded (${settled.live})`);
  check(settled.planned <= 16, `the plan stays bounded (${settled.planned} sources)`);
  check(settled.next <= settled.now + 1.0,
    `the plan stays near the clock (next - now = ${(settled.next - settled.now).toFixed(2)} s)`);

  // ...and then it must go quiet: no new source may be created for the rest of
  // the freeze, because none of them could ever play.
  await page.waitForTimeout(SECONDS * 1000);
  const frozen = await page.evaluate(() => ({
    created: window.__audio.created,
    stopped: window.__audio.stopped,
    live: window.__audio.live.size,
    planned: audioPump.sources.size,
    dropped: audioPump.dropped,
  }));
  if (VERBOSE) console.log('  frozen later:', frozen);
  const extra = frozen.created - settled.created;
  check(extra === 0,
    `a frozen clock stops the plan entirely (${extra} created in ${SECONDS} s; the bug made one per block)`);
  check(frozen.live === 0 && frozen.planned === 0, 'and nothing is left waiting to play');

  // ---------------------------------------------------------- 2. stopped context
  await page.evaluate(() => { scope.audio.setState('suspended'); });
  const suspended = await page.evaluate(() => ({
    live: window.__audio.live.size,
    planned: audioPump.sources.size,
    next: audioPump.next,
  }));
  check(suspended.planned === 0, 'a suspended context empties the plan');
  check(suspended.live === 0, `...and silences what was planned (${suspended.live} left)`);
  check(suspended.next === 0, 'and forgets where it was, so it can only resync to live');

  const duringSuspend = await page.evaluate(() => window.__audio.created);
  await page.waitForTimeout(800);
  const afterSuspend = await page.evaluate(() => ({
    created: window.__audio.created,
    live: window.__audio.live.size,
  }));
  check(afterSuspend.created - duringSuspend <= 2,
    `nothing is planned while the context is suspended (${afterSuspend.created - duringSuspend} created)`);
  check(afterSuspend.live === 0, 'and no source is left behind');

  // ------------------------------------------------------------- 3. back to live
  await page.evaluate(() => {
    scope.audio.run();              // the clock starts moving again from here
    scope.audio.setState('running');
  });
  await page.waitForTimeout(900);
  const resumed = await page.evaluate(() => ({
    live: window.__audio.live.size,
    blocks: audioPump.blocks,
    next: audioPump.next,
    now: scope.audio.currentTime,
  }));
  if (VERBOSE) console.log('  resumed:', resumed);
  check(resumed.live > 0, 'the sound comes back after the clock resumes');
  check(resumed.next >= resumed.now, 'and it is planned in the future, not as a backlog');

  // ---------------------------------------------------------- 4. stopping the sound
  // toggleAudio() clears the wish before it stops, and the watchdog honours that
  // wish; here the wish is cleared by hand so the watchdog cannot restart the very
  // thing the test is checking is off.
  await page.evaluate(() => { state.audioWanted = false; stopAudio(); });
  const stopped = await page.evaluate(() => ({
    planned: audioPump.sources.size,
    live: window.__audio.live.size,
    next: audioPump.next,
  }));
  check(stopped.planned === 0 && stopped.live === 0, 'switching the sound off silences the planned blocks');
  check(stopped.next === 0, 'and leaves the pump ready to start from live');

  const finalCreated = await page.evaluate(() => window.__audio.created);
  await page.waitForTimeout(700);
  const idleCreated = await page.evaluate(() => window.__audio.created);
  check(idleCreated === finalCreated, `nothing is planned once the sound is off (${idleCreated - finalCreated} created)`);

  check(errors.length === 0, `no page errors${errors.length ? `: ${errors.slice(0, 3).join(' | ')}` : ''}`);

  await page.close();
  return failures;
}

main().then((code) => { process.exitCode = code; }).catch((err) => {
  console.error(err);
  process.exitCode = 1;
});
