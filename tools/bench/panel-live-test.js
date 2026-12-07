// The whole thing at once: the real panel, the real rover, the real camera.
//
// Every other harness checks one rule with a scripted client. This one opens the
// panel in Chromium the way the operator does, and asks whether the parts that
// only exist together still work together: the live picture, the sound, the
// keyboard deadman and one telemetry frame's worth of truth about the rover.
//
//   node panel-live-test.js --host=arturion-x1.local [--no-drive] [--drive-ms=1200]
//
// It DRIVES the rover for a second or so at low duty through the same keyboard path
// a person uses. Put it on the floor with room ahead, or pass --no-drive to check
// everything except the wheels.
//
// Needs playwright-core (npm install in this folder) and a Chromium build; the
// browser is looked for under %LOCALAPPDATA%\ms-playwright, or set CHROMIUM.

const path = require('path');
const pw = require('playwright-core');

const args = {};
for (const arg of process.argv.slice(2)) {
  const m = arg.match(/^--([^=]+)(?:=(.*))?$/);
  if (m) args[m[1]] = m[2] === undefined ? true : m[2];
}
const HOST = args.host || 'arturion-x1.local';
const DRIVE = !args['no-drive'];
const DRIVE_MS = Number(args['drive-ms'] || 1200);
const CHROMIUM = process.env.CHROMIUM
  || path.join(process.env.LOCALAPPDATA || '', 'ms-playwright', 'chromium-1255',
    'chrome-win64', 'chrome.exe');

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let failures = 0;
const check = (ok, what) => {
  console.log(`${ok ? '  ok  ' : 'FAIL  '} ${what}`);
  if (!ok) failures += 1;
};

async function main() {
  const browser = await pw.chromium.launch({
    executablePath: CHROMIUM,
    args: ['--autoplay-policy=no-user-gesture-required'],
  });
  const failuresBefore = failures;
  try {
    const page = await browser.newPage({ viewport: { width: 1400, height: 900 } });
    const errors = [];
    page.on('pageerror', (e) => errors.push(String(e)));

    await page.goto(`http://${HOST}/`, { waitUntil: 'load' });
    await page.waitForFunction(() => state.status === 'online', null, { timeout: 25000 });
    console.log('panel online');

    // ------------------------------------------------------------------ picture
    await page.evaluate(() => setCamLive(true));
    await page.waitForFunction(() => state.camLive === true, null, { timeout: 20000 });
    await sleep(2000);
    const cam = await page.evaluate(() => ({ live: state.camLive, src: state.camSrc }));
    console.log(`  camera: ${cam.src}`);
    check(cam.live === true, 'the live picture is running');

    // -------------------------------------------------------------------- sound
    const audio = await page.evaluate(async () => {
      await startAudioWanted();
      return { playing: state.audioPlaying, mode: audioPump.mode };
    });
    check(audio.playing === true && audio.mode === 'pump',
          `the sound is pumping the WAV itself (${audio.mode})`);

    await sleep(10000);
    const sound = await page.evaluate(() => ({
      playing: state.audioPlaying,
      blocks: audioPump.blocks,
      sources: audioPump.sources.size,
      reserve: Math.round(audioPump.reserve * 1000),
    }));
    console.log(`  sound: ${sound.blocks} blocks, ${sound.sources} live sources, `
      + `reserve ${sound.reserve} ms`);
    check(sound.playing === true, 'it is still playing after ten seconds');
    check(sound.blocks > 40, `blocks keep arriving (${sound.blocks})`);
    check(sound.sources <= 16, `the plan stays bounded (${sound.sources} sources)`);

    // -------------------------------------------------------------------- drive
    if (DRIVE) {
      await page.evaluate(() => {
        window.__duty = [];
        window.__driveWatch = setInterval(() => {
          const tm = state.telemetry;
          if (tm) window.__duty.push({ l: tm.left, r: tm.right });
        }, 50);
      });
      await page.keyboard.down('Shift');
      await page.keyboard.down('w');
      await sleep(DRIVE_MS);
      const driving = await page.evaluate(() => {
        const peak = Math.max(0, ...window.__duty.map(
          (d) => Math.max(Math.abs(d.l || 0), Math.abs(d.r || 0))));
        return { armed: state.armed, peak };
      });
      await page.keyboard.up('w');
      await page.keyboard.up('Shift');
      await sleep(800);
      const after = await page.evaluate(() => {
        const last = window.__duty[window.__duty.length - 1] || {};
        clearInterval(window.__driveWatch);
        return { armed: state.armed, l: last.l, r: last.r };
      });
      check(driving.armed === true && driving.peak > 0.01,
            `the deadman commanded the wheels (peak ${driving.peak})`);
      check(!after.armed && !after.l && !after.r, 'and released them to zero');
    } else {
      console.log('  drive: skipped (--no-drive)');
    }

    // ----------------------------------------------------------------- telemetry
    const tm = await page.evaluate(() => {
      const t = state.telemetry || {};
      return { fw: t.fw, net: t.net, env: t.env, health: t.health, dist: t.distance };
    });
    console.log(`  telemetry: fw ${tm.fw}, net ${JSON.stringify(tm.net)}, `
      + `health ${JSON.stringify(tm.health)}, distance ${tm.dist}`);
    check(typeof tm.fw === 'string' && tm.fw.length > 0, `the rover reports its firmware`);
    check(tm.net && tm.net.stallMs < 500,
          `the control loop is not stalling (${tm.net && tm.net.stallMs} ms)`);
    check(tm.health && tm.health.ok === true, 'the three power monitors answered');
    check(tm.env && typeof tm.env.present === 'boolean',
          `the air card has a verdict (present ${tm.env && tm.env.present})`);

    // ------------------------------------------------- the picture's own warnings
    // The pose reads in degrees, and the BAT plate exists only while the rover says
    // the pack is low. Both are injected here because a healthy rover has no reason
    // to show either one - the point is that the panel reacts to the verdict, not
    // that the rover is persuaded to sag on cue.
    const hud = await page.evaluate(() => {
      if (state.ws) {
        state.ws.onclose = null;
        state.ws.close();
        state.ws = null;
      }
      state.servos[4] = 0.75;
      // Tilt is printed inverted on purpose: 0.75 lifts the lens (measured with two
      // stills), so the tilt half of the pose has to come out negative while the pan
      // half of the same value is positive. One positive and one negative proves the
      // sign is applied to tilt and to nothing else.
      state.servos[5] = 0.75;
      renderRover();
      const pose = cameraPoseText();
      applyPowerTelemetry({ battery: { low: true, critical: false, mv: 4620, warnMv: 4700 } });
      const low = {
        hidden: els.hudBat.hidden,
        text: els.hudBatText.textContent,
        fill: els.hudBat.style.getPropertyValue('--fill'),
      };
      applyPowerTelemetry({ battery: { low: false, critical: false, mv: 4920, warnMv: 4700 } });
      return { pose, low, afterHidden: els.hudBat.hidden };
    });
    console.log(`  hud: pose ${hud.pose}, bat ${JSON.stringify(hud.low)}`);
    check(hud.pose.includes('+45') && hud.pose.includes('-45'),
          `the camera pose reads in degrees (${hud.pose})`);
    check(hud.low.hidden === false && hud.low.text === 'BAT 4.62 V',
          `a low pack puts BAT on the picture (${hud.low.text}, ${hud.low.fill})`);
    check(hud.afterHidden === true, 'and a healthy pack takes it away again');

    check(errors.length === 0,
          `no page errors${errors.length ? `: ${errors.slice(0, 3).join(' | ')}` : ''}`);

    await page.evaluate(() => setCamLive(false));
  } finally {
    await browser.close().catch(() => {});
  }
  console.log(failures === failuresBefore ? '\nPASS' : `\nFAILED (${failures - failuresBefore})`);
  return failures === failuresBefore ? 0 : 1;
}

main().then((code) => { process.exitCode = code; }).catch((err) => {
  console.error('harness error:', err.message);
  process.exitCode = 1;
});
