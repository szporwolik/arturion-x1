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

## What these numbers do not say

- No load was on the wheels, so nothing here is torque, efficiency or vehicle
  speed. A dynamometer run (`duty-sweep.js`) is what turns duty into force.
- One motor had its gearbox fitted and the other did not, and one INA219 covers
  the whole drive rail, so the per-motor difference is invisible in this data.
- The rail is USB 5 V from a laptop in all of this. A power bank will sag
  differently, and that is worth measuring before the rover leaves the bench.
- Duty is what the bridge is told, not what the wheel does: there are no encoders
  yet.
