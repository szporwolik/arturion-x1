# Bench harnesses for the drive

Node.js and Python scripts that talk to the rover's WebSocket on port 81 (or to
the camera's HTTP ports), hold the deadman the way the panel does, and record what
the hardware reports. They are for the bench: on blocks, upside down, or on the
dynamometer — never for driving. Most of them exist to prove a fix rather than to
explore, and each says in its header what it is checking.

```powershell
cd tools\bench
npm install          # ws, and playwright-core for the panel harness
node drive-test.js --minutes=20
node duty-sweep.js --side=both --from=0.05 --to=1 --step=0.05 --hold=5
node stall-test.js --via=http        # does the wheels' failsafe run while the loop is blocked?
node servo-stop-test.js              # does STOP really stop the arm?
node pca-recover-test.js             # does a held joint come back after the chip is rebuilt?
node tx-pressure.js                  # does the rover notice a congested link?
node audio-pump-test.js              # does the panel's sound stay bounded when the clock stops?
node panel-live-test.js --host=arturion-x1.local   # picture, sound, deadman and telemetry together
python cam-stress.py --seconds 45    # streams, settings, stills and size changes at once
python cam-settings.py               # does a photo change the picture?
python cam-slow-viewer.py            # does one slow viewer block the camera for everybody?
python cam-pending.py                # does a silent connection keep the picture from the next viewer?
python panel-upload-test.py --host arturion-x1.local --password ... --bundle ../../firmware/core/data/index.html.gz
```

## The eleven that check one thing each

| Script | What it proves | How |
|---|---|---|
| `stall-test.js` | the 300 ms drive stop is not hostage to the network | sends a partial HTTP request, which holds `handleClient()` for its body wait; then asks the rover how late its own failsafe was (`safety.gapMs`) and how long the panel heard nothing (`deaf for`, the larger of "first frame after the marker" and "longest gap between two frames") |
| `servo-stop-test.js` | STOP cancels a servo ramp and `servo_us` obeys the latch | slows the ramp, stops the gripper mid-travel, watches the PCA readback for a second, then tries a raw pulse before and after `clear` |
| `tx-pressure.js` | the telemetry governor sees a link that cannot drain | one client reads normally and carries the evidence, a second reads one frame and then goes quiet for `--b-pause` ms (3 s by default: a quarter of a second is absorbed by the socket buffer and is not pressure); reports `net.slow`, `net.maxMs`, `net.skip`, `net.div` |
| `cam-stress.py` | nothing in `/settings`, a still, a size change or a viewer hand-over can take the camera down | hammers all of them at once against a live stream and checks the uptime afterwards |
| `cam-settings.py` | a still or a size change keeps the picture the operator chose | measures luma and chroma with PIL either side of the interruption, and uses an undisturbed pair as the noise floor |
| `cam-slow-viewer.py` | one slow viewer must not block the sensor for everybody | a viewer that reads one kilobyte per 300 ms and one that stops reading entirely, while `/status`, `/settings` and `/capture` are timed |
| `cam-pending.py` | a connection that opens the stream port and says nothing must not keep the picture from the next viewer | viewer A watches, B connects and stays silent, C asks for `/stream`; each reads in its own thread (a *stalled* current viewer is a different case, and reading only C hides exactly what is being measured); checks the takeover time, that A is told the stream ended, and that the camera did not restart |
| `audio-pump-test.js` | the panel's planned sound has a ceiling | loads the real panel in headless Chromium with an `AudioContext` whose clock the test controls, streams an endless WAV at real time, then freezes the clock, suspends the context and stops the sound, checking the number of live sources and that nothing is created while the clock stands still |
| `panel-live-test.js` | the parts that only exist together still work together | opens the panel in Chromium the way the operator does: live picture, sound pumping with a bounded plan, the keyboard deadman commanding and releasing the wheels (`--no-drive` skips that), and one telemetry frame's `fw`, `net`, `health` and `env` |
| `panel-upload-test.py` | a bad panel upload must not take the interface away | wrong password, a body that is not gzip, a body shorter than its `Content-Length`, then the real bundle; the panel is fetched after each |

The numbers these scripts produced are recorded in `docs/bench-tests.md` and next to
the rule they prove in `docs/firmware-core.md`; the software-only checks (the failsafe
rule, the brake levels, the camera's grab watchdog arithmetic, the inrush window, the
air sensor) live in `tools/host-test`.

Two things to know before believing a result from these scripts. The camera serves
**one stream viewer at a time**, and a browser panel is a viewer too: if a panel is
open, it takes the port back every couple of seconds and `cam-stress.py` reports the
stream counters as "not judged" instead of pretending they are wrong.
`cam-settings.py` refuses to compare pictures in a dark room (luma below 8), because
there the auto-exposure wanders further between two readings than any real setting
would move it - run it with the lights on.

`audio-pump-test.js` is the one harness that needs no rover and no camera: it serves
the panel files from this folder and opens them in headless Chromium through
`playwright-core` (`npm install` brings it in; the browser is looked for under
`%LOCALAPPDATA%\ms-playwright`, or set `CHROMIUM` to a `chrome.exe`). It replaces
`AudioContext` with a stub so the audio clock can be stopped on demand, which a real
browser will not do; everything else - the pump, the scheduling, the stop path - is
the code the rover serves.
## What the rover expects from any client

- `{"type":"claim","name":"…"}` — the newest panel takes the sticks.
- `{"type":"clear"}` — drops a latched fault.
- `{"type":"arm","armed":true}` — arms **only** with no latched fault and all
  three INA219 answering.
- `{"type":"drive","t":-1…1,"s":-1…1,"seq":n}` at least every 300 ms while armed.
  Stop sending and the rover stops the wheels and releases the drive within a
  third of a second — the deadman. Nothing latches, so holding the deadman again
  is all it takes to go on; every phase here sends drive frames at 25 Hz and
  disarms *before* the frames stop.
- `{"type":"arm","armed":false}` — disarms.

`left = t + s`, `right = t − s`, both scaled by the same factor when the pair
leaves −1…1. So one wheel alone is `t = s = duty/2` for the left side and
`t = −s = duty/2` for the right.

## drive-test.js

Cycles through every direction — forward 30/60/90 %, reverse 30/60 %, spin left
and right, both arcs (one wheel at a time), creep at 5/10/20 % and a coast — with
arm/disarm between phases, then once per run exercises the stop latch and the
deadman. Prints one line per phase and a summary, and writes `report.json`
(`%TEMP%\bench\report.json` on Windows).

Each line is `phase  commanded  measured duty / wanted  mean mA (max)  mV`:
the measured duty is the mean of the rover's own `left`/`right` over the settled
half of the phase, so the soft start and the slew limit are not counted as error.

Flags worth reading:

- `NEVER ARMED` — the arm was refused; the log says why (`fault latched, clear
  first`, `power monitors missing`, `not the control owner`).
- `duty off by x` — the settled duty differs from the command by more than 0.06.
- `FAULT in n frames` — a latched fault during the phase; the wheels were stopped
  by the rover, not by the harness.

## duty-sweep.js

Holds one duty at a time (default 5 % steps, 5 s each, 1.2 s to settle) so a
person can read force, speed or temperature off a dynamometer, and writes every
telemetry frame to CSV. `--side=left|right` drives one wheel and leaves the other
at exactly 0, which is what a per-motor measurement needs; `--side=both` drives
the pair.

| column | meaning |
|---|---|
| `at`, `ms`, `uptime` | wall clock, rover milliseconds, rover seconds since boot |
| `phase`, `done` | which step this frame belongs to; `done=1` is the settled hold, `done=0` the ramps |
| `commanded`, `side` | the duty asked for and which wheel |
| `left`, `right` | the rover's own duty |
| `armed`, `fault` | state, and the reason if it latched |
| `mv`, `ma`, `mw` | drive-rail voltage and current from INA219 0x41 (blank on the frames that carry no power sample) |
| `driveMax`, `temp`, `rssi`, `heap` | bridge limit, die temperature, signal, free heap |

Average the `done=1` rows of each phase, ignoring the blank power cells, to get
the steady state; join them with the numbers read off the rig.

## lift-test.js

A hanging load instead of a free-spinning wheel: the duty ramps continuously
(default 2 % per second) and the person at the rig presses **Enter** the moment
the load starts to move, so the exact duty and current of that moment are marked
in the CSV. A second Enter stops early; 900 mA, a fault or a released drive stop
it too, because a stalled motor at 100 % is not a measurement.

```powershell
node lift-test.js --side=right --load=575 --radius=0.0625
```

`--load` is the hanging mass in grams, `--radius` the radius in metres where the
string acts, so the tool prints the torque that mass needs and, at the mark, the
torque the motor delivered. One run per mass: the lowest duty that lifts a known
load *is* the motor's output at that duty.

Two things it taught us about the rig, worth knowing before the next session: a
string on a bare rim slides off, and the bottle needs ~40 cm of travel, or it
passes over the top of the wheel and the load turns into an assistant. The
current is still readable when that happens — a stalled motor draws a straight
line in duty, a turning one does not — but the torque is not, so this gives a
bound and [the lever on a kitchen scale](../../docs/bench-tests.md) is the
measurement.

## servo-sweep.js

Steps one PCA9685 channel in raw microseconds and records the arm rail current at
every step, so a joint's real window can be found by measurement instead of by
ear:

```powershell
node servo-sweep.js --id=0 --from=1000 --to=2000 --step=50 --dwell=400
```

Read the table like this: small bursts mean the servo is moving; a steady high
current (hundreds of mA) means it is pressed against a stop and will cook; a flat
low current across the whole range means it is not moving at all. Watch the
mechanism while it runs — nothing in the tool knows where a stop is.

Result for the four arm joints on 2026-12-04 is in
[docs/bench-tests.md](../../docs/bench-tests.md) and in the servo section of
[firmware-core.md](../../docs/firmware-core.md).

## servo-channel-map.py

Answers a question that costs hours when it is merely assumed: **which PCA9685
channel actually moves which joint**. It drives one channel at a time to two pulses
and compares camera stills, because a lead plugged into the wrong row produces a
joint that moves the wrong thing while the firmware is convinced it is right:

```powershell
python tools/bench/servo-channel-map.py --camera http://arturion-x1-cam01.local
python tools/bench/servo-channel-map.py --channels 1 2 --pulses 600 2400 --keep
```

The camera must be pointed at the arm and nobody should be holding it - a hand in
the frame reads as movement. Big change between the two pulses = that channel owns
the arm; no change with a steady current = that channel is pushing something that
cannot move.

It opens the port with DTR and RTS low, like every other tool here: pyserial
asserts both on open and this board resets on that, which silently loses the first
seconds of commands.

## servo-workspace.py

Maps the arm over a grid of shoulder x elbow pulses and records the arm rail
current at each pair, because one joint at a time only finds the ends of a range:

```powershell
python tools/bench/servo-workspace.py
python tools/bench/servo-workspace.py --shoulder 300 2700 400 --elbow 400 2700 460 --json map.json
```

The matrix marks `.` free, `o` loaded, `#` straining, `!` stalled. Both joints are
released between poses so one measurement does not warm the servo for the next, and
`--abort-ma` stops the run rather than leaving a joint stalled. Results for 2026-12-05
are in [docs/arm-calibration.md](../../docs/arm-calibration.md).

## Results so far

See [docs/bench-tests.md](../../docs/bench-tests.md) for the run of 2026-12-04:
29 cycles, 319 phases, currents, voltages, thermal and link behaviour.
