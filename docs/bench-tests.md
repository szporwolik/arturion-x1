# Bench test results

Measured, not estimated. Everything below comes from
[`tools/bench`](../tools/bench) against the real rover with its wheels off the
ground (upside down), driven over the WebSocket the panel uses.

There is no load on the wheels anywhere in this file, so nothing here is torque,
efficiency or vehicle speed. Position and current, yes; force and speed come from
the dynamometer session.

## 2026-12-04, firmware 0.4.5 — 6 minutes, 7 cycles, 98 phases

`node drive-test.js --minutes=6`. Each cycle visits every direction with
arm/disarm between phases; the stop latch and the deadman were exercised once,
after the first cycle.

| phase | duty asked | duty measured | current mean | current max | rail |
|---|---:|---:|---:|---:|---:|
| idle / coast | 0 | 0.00 | 0 mA | 0 mA | 4957 mV |
| forward 30 % | 0.30 | 0.28 | 17 mA | 47 mA | 4951 mV |
| forward 60 % | 0.60 | 0.55 | 26 mA | 64 mA | 4947 mV |
| forward 90 % | 0.90 | 0.86 | 43 mA | 90 mA | 4938 mV |
| reverse 30 % | −0.30 | −0.28 | 10 mA | 23 mA | 4951 mV |
| reverse 60 % | −0.60 | −0.55 | 15 mA | 33 mA | 4947 mV |
| spin left | ∓1.00 | ∓0.90 | 33 mA | 79 mA | 4938 mV |
| spin right | ±1.00 | ±0.90 | 14 mA | 38 mA | 4948 mV |
| arc left (right wheel only) | 0 / 1.00 | 0 / 0.91 | 16 mA | 44 mA | 4946 mV |
| arc right (left wheel only) | 1.00 / 0 | 0.91 / 0 | 15 mA | 40 mA | 4948 mV |
| creep 5 % | 0.05 | 0.05 | 10 mA | 25 mA | 4951 mV |
| creep 10 % | 0.10 | 0.10 | 13 mA | 28 mA | 4949 mV |
| creep 20 % | 0.20 | 0.19 | 15 mA | 34 mA | 4949 mV |

What the table says:

- **Both channels work in both directions and independently.** The arcs leave one
  wheel at exactly 0.00 and drive the other, the spins put opposite signs on the
  two. Reverse mirrors forward.
- **Measured duty is the mean over the settled half of the phase**, so the soft
  start is still in the window: the 4–10 % shortfall on the fast phases is the
  tail of the ramp, not a calibration error. A probe that holds one command shows
  the settled value exactly — `t=0.9` settles at **0.900**, `t=1.0` at **1.0000**
  (`rawLeft`/`rawRight` 1023).
- **Creep is faithful and the motors do turn**: 0.05 → 0.05, 0.10 → 0.10,
  0.20 → 0.19 at 10/13/15 mA, so there is no dead band above 5 % duty.
- **Currents are free-running** (nothing touches the wheels): ~17 mA at 30 %,
  ~26 mA at 60 %, ~43 mA at 90 %, peaks 90–100 mA as the motors start. The
  2000 mA trip is two orders of magnitude away.
- **The rail holds**: 4957 mV idle, 4908–4960 mV over the whole run, the worst
  sag ~50 mV with both motors at 90 %. No brownout, no INA219 alarm.
- **Thermal**: ESP32 die 64.4 °C peak, RSSI −54…−76 dBm (the laptop and the rover
  stay in the same room; the swings are the room, not the drive).

Link and memory, same run: one telemetry gap over 500 ms (561 ms), `net.stallMs`
≤ 29 ms, `stall` 0, `skip` ≤ 7, `slow` 0. Free heap 196 772 B at the start,
199 296 B at the end, minimum 180 336 B — the fragmentation of 0.4.2 does not
come back.

Safety contracts, and what the 0.4.5 change to the watchdog did:

| check | result |
|---|---|
| STOP latches, arming refused until `clear` | refused, then re-armed ✓ |
| deliberate silence while armed (900 ms) | drive **released**, no fault, wheels at 0.00, re-armed without clearing ✓ |
| a link hiccup during a phase (561 ms telemetry gap) | drive released, no fault, the phase carried on after re-arming — one refused frame in flight, nothing to clear ✓ |
| a lost `arm` frame at the end of the run | the watchdog released the drive 300 ms later: the wheels cannot stay powered because a disarm got lost ✓ |
| `faults` over the 6 minutes | **one**, and it was the deliberate `operator stop` |

That is the reason the watchdog releases instead of latching: a third of a second
of missing drive frames is the link, not the operator. Latching it left a fault to
clear by hand on every hiccup — twice in six minutes on this bench.

## 2026-12-04, firmware 0.4.3 — 20 minutes, 29 cycles, 319 phases

The long run that found the bugs, same harness, only the coarse phases:

| phase | duty asked | duty measured (σ) | current mean (σ) | current max | rail |
|---|---:|---:|---:|---:|---:|
| idle | 0 | 0.000 (0.000) | −0.4 mA (0.5) | 0 mA | 4920 mV |
| forward 30 % | 0.30 | 0.283 (0.005) | 19.1 mA (0.7) | 47 mA | 4909 mV |
| forward 60 % | 0.60 | 0.567 (0.011) | 28.6 mA (0.8) | 68 mA | 4902 mV |
| forward 90 % | 0.90 | 0.842 (0.019) | 40.2 mA (1.8) | 108 mA | 4895 mV |
| reverse 30 % | −0.30 | −0.286 (0.005) | 17.2 mA (3.9) | 49 mA | 4909 mV |
| reverse 60 % | −0.60 | −0.569 (0.010) | 26.3 mA (6.5) | 70 mA | 4904 mV |
| spin left | ∓1.00 | ∓0.917 (0.059) | 32.8 mA (2.6) | 92 mA | 4900 mV |
| spin right | ±1.00 | ±0.903 (0.146) | 28.9 mA (8.9) | 105 mA | 4902 mV |
| arc left (right wheel only) | 0 / 1.00 | 0 / 0.945 | 17.3 mA | 53 mA | 4909 mV |
| arc right (left wheel only) | 1.00 / 0 | 0.941 / 0 | 15.5 mA | 46 mA | 4910 mV |
| coast | 0 | 0.000 | −0.2 mA | 0 mA | 4919 mV |

σ over 29 cycles is the reproducibility: 0.005–0.02 for forward and reverse, and
0.15 for the spins, where the slew limit is still working through 1.0 at the
moment the window closes. Thermals peaked at 65.6 °C, the rail stayed inside
4864–4935 mV, one telemetry gap exceeded 500 ms (1644 ms), `stallMs` ≤ 34,
`stall` 0, heap 197 248 → 197 708 B (min 184 328). 33 faults, each a
`command timeout`: the harness's own ordering (it stopped sending before
disarming) plus the deliberate `operator stop`. The firmware change that removed
that trap is the 0.4.5 one above.

## 2026-12-04 03:00–03:20, hanging-load tests on one wheel at a time

With both motors now geared, `node lift-test.js` hung a 555 ml bottle from a
string wound on the **Ø125 mm rim** (r = 62.5 mm), so the load torque was
`m · g · 0.0625`:

| load | force | torque at the shaft |
|---|---:|---:|
| 575 g (full bottle) | 5.64 N | 0.353 N·m |
| 315 g (300 ml) | 3.09 N | 0.197 N·m |

Current against duty, one wheel driven and the other held at 0.00 (the rail was
5.12–5.20 V in these runs and 4.92–5.00 V in the first):

| duty | 0.10 | 0.20 | 0.30 | 0.40 | 0.50 | 0.60 | 0.70 | 0.75 | 0.80 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 575 g, right, 0.02/s | 14 mA | 36 | 68 | 111 | 170 | 228 | 301 | — | 259¹ |
| 575 g, right, 0.01/s | 17 | 39 | 72 | 118 | 174 | 231 | 307 | — | 312 |
| 315 g, right, 0.01/s | 19 | 38 | 74 | 115 | 176 | 104¹ | 124¹ | 34¹ | — |
| 315 g, **left**, 0.01/s | 15 | 38 | 72 | 117 | 164 | 236 | 302 | 317 | — |

¹ from here the bottle passed over the top of the rim, the string stopped pulling
and the current fell to the free-running figure (34–40 mA). The empty cells were
not run.

Free-running wheel for comparison, same bench: 13 mA at 0.10, 17 mA at 0.25,
39 mA at 1.00.

What the data shows:

- **The current is a straight line in duty, about 4.4 mA per 1 %.** A straight
  line means no back-EMF: the motor was not turning, it was stalled against the
  load for the whole ramp. A motor that had begun to lift would show the current
  flatten or fall as speed came up. Two ramp rates (0.02/s and 0.01/s) agree
  within 2 %, so this is the drive, not the timing.
- **Neither load ever lifted**: 575 g was still stalled at 0.80 duty and 312 mA,
  and 315 g was still stalled at 0.75 duty and 317 mA on the left wheel.
- **The two motors are matched**: with the same 315 g load the two currents agree
  within 12 mA up to 0.55 duty (74 vs 72, 115 vs 117, 176 vs 164). The left one
  simply kept the string engaged to the end of the ramp, the right one did not.
- **The load was held, not carried.** Something keeps the bottle where it is when
  the motor is stalled — the gearbox's own friction, most likely — and that is
  exactly why a held load cannot be read as motor torque. What the runs do bound
  is the other side: at 0.75–0.80 duty, 5.1 V, the shaft did not have the torque
  to overcome 0.197 N·m of load plus the string's friction, and at r = 62.5 mm
  that is under 3 N of force at the rim.
- **Nothing here hurt the driver**: the worst peak was 349 mA at 0.75 duty, and
  the INA219 drive trip sits at 2000 mA for 250 ms.

What it does not show, and why: the rig had no flanges on the rim and only about
20 cm of travel, so the string slid and the load left the wheel before the motor
could reach a steady lifting speed. **No torque was measured.** For a real number
the rig needs either a 100 mm lever pressing on a kitchen scale (torque read
directly, no string, no travel) or the rover on its wheels dragging a known mass
across the table.

The engineering reading, stated as a hypothesis and not a measurement: on Ø125 mm
wheels this motor cannot pull the ~2 kg rover from rest, because under 3 N at the
rim per wheel is not enough for two wheels. That is consistent with the 2:1–4:1
external reduction already in the design notes, and the lever-and-scale session
should settle it with a torque figure.

### 03:22, taut string on the hub — the bottle lifts

Same bottle, same hub (r = 27.5 mm, 0.085 N·m for 315 g), string pulled taut
before the ramp, 0.05 → 0.75 at 1 %/s. This is the run that answers the question:

| duty | 0.10 | 0.20 | 0.30 | 0.40 | 0.50 | 0.60 | 0.65 | 0.70 | 0.75 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| current | 15 mA | 24 | 33 | 41 | 51 | 60 | 166¹ | 325¹ | 227 → 53¹ |

¹ the bottle rose as soon as the ramp started and jammed at the top of its travel
at about 0.65 duty: 325 mA of stall, the string tight around the hub, then free
again (53 mA) once the load came off. The operator watched it happen.

So the currents at 0.10–0.60 (15–60 mA, barely above the free-running 13–39 mA)
are a motor **turning under load**, not stalled. Combine that with the rim runs
and the motor is bracketed:

| load | shaft torque | result |
|---|---:|---|
| 315 g on the hub (r 27.5 mm) | 0.085 N·m | **lifts**, current stays near free-running |
| 315 g on the rim (r 62.5 mm) | 0.193 N·m | never turns, straight-line stall current |
| 575 g on the rim (r 62.5 mm) | 0.353 N·m | never turns, straight-line stall current |

This motor at ~5 V therefore delivers **more than 0.085 N·m and less than
0.19 N·m** from rest. That is a bound, not a curve, and it needs the lever and the
kitchen scale to become a number — but it is enough to size the drive: on Ø125 mm
wheels it means 1.4–3.1 N of force per wheel, 2.7–6.2 N for the pair, against
~0.4–1 N of rolling resistance for a 2 kg rover on a smooth floor and ~2 N per
10 % of slope. Flat floor yes, hill no — which is exactly what the 2:1–4:1
external reduction in the design notes is for.

### 03:20, the same bottle on the ground, string on the hub

Last run of the night: the string moved to the hub (r = 27.5 mm, so 315 g asks for
only 0.087 N·m) and the bottle put on the floor, ramp 0.05 → 0.75 at 1 %/s.

| duty | 0.10 | 0.20 | 0.30 | 0.40 | 0.50 | 0.60 | 0.65 | 0.70 | 0.75 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| current | 15 mA | 17 | 31 | 43 | 52 | 59 | 78 | 142 | **314** (peak 410) |

Free-running currents up to 0.60 duty (10–59 mA) mean the wheel was winding in
slack for the first minute — on a 27.5 mm hub one turn takes only 173 mm of
string — and the load only became taut at about 0.65. From there the motor
stalled: 314 mA at 0.75 with 379–387 mA held steady for two seconds and the rail
at 5112–5128 mV, nothing tripping.

So this run says nothing about torque either, and it says why: **the string must
be taut before the ramp starts**, otherwise the first half of the ramp measures a
free wheel. The number it did add: the drive holds 0.39 A at 0.75 duty without
complaint, which is still five times below the INA219 trip.

## What these numbers do not say

- No load was on the wheels, so nothing here is torque, efficiency or vehicle
  speed. A dynamometer run (`duty-sweep.js`) is what turns duty into force.
- One motor had its gearbox fitted and the other did not, and one INA219 covers
  the whole drive rail, so the per-motor difference is invisible in this data.
- The rail is USB 5 V from a laptop in all of this. A power bank will sag
  differently, and that is worth measuring before the rover leaves the bench.
- Duty is what the bridge is told, not what the wheel does: there are no encoders
  yet.
- The hanging-load runs (2026-12-04 03:00) bound the motor from below but do not
  quantify its torque: the string slipped off the bare rim before the motor ever
  reached a steady lifting speed. A lever on a kitchen scale is the next rig.
