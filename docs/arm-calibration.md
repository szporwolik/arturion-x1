# Arm calibration and measured workspace

Working notes from the bench session on 2026-12-04. Everything here was measured on the
rover, over the USB cable, with the bench console in the core firmware. Numbers are
quoted with the instrument that produced them, because several of today's early
conclusions were wrong and the reason was always the instrument.

## Hardware as it stands

| channel | joint | notes |
|---:|---|---|
| 0 | shoulder | raises and lowers the arm; the background stays still when it moves |
| 1 | base | turning it swings the whole machine, **including the camera mast** |
| 2 | elbow | bends the forearm |
| 3 | gripper | free across its range, 28 mA |
| 4, 5 | camera pan/tilt | no servos fitted |

Channels 0 and 1 were the other way round in the code comments until photographs
settled it: a shoulder command moves the arm with the scene unchanged, a base command
turns the camera. An evening of "shoulder" calibration was spent on the base.

## Servo replacement

The first batch of Miuzei MG90S did **not position at all**. Evidence: commanded to
500 us and then to 1500 us with the arm free, the pose did not jump back to the middle
as a positional servo would - the arm simply kept creeping, at 14-20 mA, which is the
idle current of a servo spinning free. They were replaced with another brand of the
same class, and those hold a commanded angle and stay there (0 px change across
consecutive stills).

Practical test that separates the two, if this comes up again: power a servo, command
1500 us, and try to turn the horn by hand. A positional servo fights back. One with no
position feedback does not.

## Pulse range

Measured with `tools/bench/servo-camera-sweep.py`, then confirmed by eye:

| joint | 0 degrees | 180 degrees | span |
|---|---:|---:|---:|
| shoulder | 400 us | 2700 us | 2300 us |
| elbow | 400 us | 2700 us | 2300 us |
| base | 2700 us | 400 us | 2300 us (inverted) |

That is **12.8 us per degree**, nothing like the "500-2500 us = 180 degrees" in the
listing. Two firmware limits had been silently cutting the measurement short: the hard
floor was 500 us (raised to 200) and the hard ceiling was 2500 us (raised to 2700). A
`servo` command beyond either was clamped and the console reported the clamped value,
so the joint looked like it had stopped.

The base is inverted relative to the other two (`SERVO_INVERT_0`), because it is
mounted the other way round. Inverting in firmware is the right fix: moving the horn a
tooth along the spline would shift the zero as well.

Correction (2026-12-04, after the operator drove it): this flag was first written on
channel 1, because an early reading of the photographs had channel 1 turning the whole
machine and channel 0 raising the arm. The operator, who has the arm in front of him,
says the opposite - PWM 0 is the base and PWM 1 the shoulder - and the symptoms agreed
with him: the shoulder moved against the stick, the base moved against the D-pad, and
the panel's side view ran opposite to the real arm because it drew the commanded unit
while the firmware mirrored it. So the flag moved to `SERVO_INVERT_0`, channel 1 lost
it, and `SERVO_INVERTED` in `mission-control/app.js` mirrors the table for the
drawings. If a future measurement proves the channel roles were right the first time,
these three places have to change together.

## What the arm current can and cannot say

The INA219 sits on the whole servo rail, so all of these were taken with the other
channels released first (`servo-measure.py --isolate`).

- about 20 mA: the joint is idle. It is either at rest or spinning free.
- 100-250 mA: carrying the arm, working normally.
- 550-900 mA: at or near stall. On a 750 mA servo this is not a working point.

It **cannot** tell "pushing against a stop" from "holding weight", and it cannot tell
"the servo moved" from "the arm sagged". The camera settles those, which is why
`servo-camera-sweep.py` exists: it steps a channel and compares each still with the
previous one and with the first one.

## The base is flat, and that is the check that keeps the rest honest

Measured with the base alone and everything else released, settled current per position:

| us | settled | us | settled |
|---:|---:|---:|---:|
| 400 | 62 mA | 1600 | 13 mA |
| 500 | 62 | 1800 | 13 |
| **600** | **13** | 2000 | 14 |
| **800** | **13** | **2400** | **13** |
| 1000 | 13 | 2500 | 39 |
| 1200 | 13 | 2600 | 44 |
| 1400 | 13 | 2700 | 54 |

Flat 13-14 mA from 600 to 2400 us. The base carries nothing, so it has no reason to
cost more anywhere; a rise means the servo is being driven past where the mechanism
lets it go. That is the test the owner insisted on and it is the right one: for a joint
that lifts nothing, any variation is the joint being forced.

An earlier sweep of the base showed 534-665 mA at 0-80% and 22 mA at 100%, and that was
read as "the base angle decides the arm's load". It does not. Those readings were taken
with the arm powered and resting against the structure; when the base is measured by
itself it is flat, and the differences belonged to the arm.

**Final base calibration: 0 degrees = 600 us, 180 degrees = 2400 us, 10.0 us per
degree, no inversion.**

## The cheap cells in the grid did not reproduce

The shoulder x elbow grid with the base at maximum showed cells at 34-49 mA. Running the
same three commands again gave 1033 and 1091 mA. The low readings depended on the arm
resting against something while the grid walked through it, not on the pose itself, so
they are not a home position and must not be stored as one.

What survives is the shape rather than the number: the arm is cheapest when it is folded
towards one end of the shoulder's travel, and every pose that reaches forward costs
600-1200 mA on the rail.

## Measured workspace

Shoulder x elbow grid, 7 x 7, base parked at 100%. Settled current in mA.

Elbow across the top, shoulder down the side.

| shoulder \ elbow | 400 | 780 | 1160 | 1540 | 1920 | 2300 | 2680 |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1000 | 336 | 24 | 84 | 39 | 38 | 176 | 762 |
| 1250 | 277 | 26 | 74 | 38 | 53 | 167 | 751 |
| 1500 | 442 | 22 | 96 | 31 | 45 | 162 | 725 |
| 1750 | 225 | 24 | 69 | 29 | 37 | 173 | 770 |
| 2000 | 617 | 23 | 77 | 29 | 46 | 172 | 750 |
| 2250 | 552 | 23 | 96 | 31 | 42 | 174 | 768 |
| 2500 | 337 | 27 | 116 | 42 | 46 | 185 | 766 |

The same grid with the base at 50% has **no** cell below 300 mA. The base position is
not a detail, it is the precondition.

Usable region in practice:

- base 90-100% (400-630 us)
- shoulder 1000-2500 us
- elbow 400-2300 us; the 2680 column is 725-770 mA at every shoulder angle and is the
  arm's only genuinely dead zone

## A servo was destroyed during this session

One shoulder servo overheated and burned while being held at about 500 mA for repeated
measurements. Two lessons, both recorded because they cost hardware:

- 500 mA on a 750 mA servo is continuous overload, not a working point.
- Long automated sweeps across poses the arm cannot hold are how a servo dies. The
  measurement gained nothing that the settled current at a few points did not already
  say.

## Code that came out of this

- `firmware/core/src/arm.{h,cpp}` - `armSolve(x, y)` for a point in millimetres,
  `armApply()` to turn the solved angles into pulses, `armForward()` for telemetry.
- Console commands `arm <x> <y>` and `where`, for testing without the panel.
- `tools/bench/servo-measure.py` - settled current per position, other channels released.
- `tools/bench/servo-pose.py`, `servo-pose-path.py` - pairs of joints, not one at a time.
- `tools/bench/servo-camera-sweep.py` - steps a channel and photographs it, which is the
  only instrument that can see whether the arm moved.
- `tools/bench/servo-pose-match.py` - finds the pulses that reproduce a pose set by hand.

## The arm is powered only while a button is held

Decided on 2026-12-04: the arm servos must not hold a pose on their own. The panel
repeats its `servo` frames at about 25 Hz while the operator holds the arm button; a
channel that goes unrefreshed for `SERVO_HOLD_TIMEOUT_MS` (400 ms) is released, and a
frame carrying `hold:false` releases it immediately. This is the same rule the buzzer
uses for its horn, and it exists because a joint that hums against gravity at 500 mA is
how tonight's servo died.

Raw console commands (`servo`, `pct`, `sb`) deliberately bypass this: they write the
pulse straight to the chip so the bench can pose a joint and watch it, which is what the
calibration above needed. A joint posed from the console therefore stays energised until
`off` is sent. The timeout governs the operator's path - the panel and the pad - where a
dropped frame must not leave a servo humming.

## Still open

- Link lengths for `armSolve`, pivot to pivot, measured with a ruler. 80/80 mm are the
  reference EEZYbotARM MK1 numbers and are placeholders.
- `ARM_SHOULDER_ZERO_US`, `ARM_SHOULDER_DIR`, `ARM_ELBOW_ZERO_US`, `ARM_ELBOW_DIR` -
  the four numbers that make solved angles match the hardware. Currently guessed.
- The exact elbow boundary between 2300 and 2680 us.
- Encode the workspace above as limits, so `armApply()` cannot leave it.
- Whether the arm can be made to reach the table at all; it did not in any pose tried.

## The shoulder holds only at its two ends - measured 2026-12-05 on the bench

Channel 1 was swept in 50 us steps through the serial console, reading the arm INA219
after every step (`sb 1 400 1500 50 500`):

| us | mA | | us | mA |
|---|---|---|---|---|
| 400 | 21 | | 700 | 540 |
| 450 | 71 | | 800 | 529 |
| 500 | 129 | | 900 | 523 |
| 550 | 65 | | 1000 | 519 |
| 600 | 132 | | 1200 | 513 |
| 650 | 337 | | 1500 | 507 |

From 700 us upward the current is flat at ~500 mA. The elbow, swept the same way,
changes current (733 -> 27 mA) because it is actually travelling. The first reading of
this was "the joint is pressed against something, so its travel stops at 650 us" and the
window was narrowed to 400-650 us for a while. That reading was wrong, and the mistake is
worth keeping: **500 ms per step is shorter than this arm takes to move**, so the flat
current was the servo still working, not a stop.

Re-measured with three seconds per step, arm free on its platform (2026-12-05):

| pulse | arm rail | |
|---:|---:|---|
| 2700 us | 13 mA | free, top of travel |
| 2400 us | 577 mA | |
| 2000 us | 563 mA | |
| 1600 us | 554 mA | |
| 1200 us | 548 mA | |
| 800 us | 542 mA | |
| 500 us | 537 mA | |
| 300 us | 20 mA | free, bottom of travel |
| 280 us | 624 mA | against the stop |
| 260 us | 600 mA | nothing moving |

The joint reaches both ends - 2700 us and 300 us - and strains at *every* pulse in
between. That is not a pulse-window problem: it is the signature of a 9 g servo holding
a lever arm against gravity with no margin left, and no value in `config.h` changes it.
The shoulder needs a counterweight, a spring, or an MG996R-class servo before the arm can
be posed anywhere except its two rests, and until then it should not be left energised at
an intermediate angle: 550 mA on a 9 g servo is close to stall and the coil has no way to
shed the heat.

### ...and the bottom of that table was a servo running away

The owner corrected it with one sentence: *"ustaw 180 powoduje ze serwo sie kreci w
prawo, ustaw 170 ustawia w jednym miejscu"*. A position servo commanded past the end of
its feedback pot has no error it can ever reach, so the amplifier drives the motor for
ever: the horn turns, the arm never arrives, and the current is the only evidence.

Re-scanned with the free servo, 1.8 s of settle and a second of samples per step:

| pulse | arm rail | verdict |
|---:|---:|---|
| 355 us | 14 mA | holds |
| 345 us | 17 mA | holds |
| 335 us | 18 mA | holds |
| 325 us | 18 mA | holds |
| 315 us | 216-222 mA, in bursts | running away |
| 305 us | 103 mA | on the edge |
| 300 us | 24 mA with 220 mA bursts | running away |

A held pose on this rail is 17-18 mA; a servo that never reaches its target sits at
210-235 mA. The 20 mA reading at 300 us in the table above was taken between bursts, and
"free, bottom of travel" was the wrong reading of it.

What the firmware does with that: the shoulder window is `SERVO_WINDOW_1_MIN 360` /
`SERVO_WINDOW_1_MAX 2700` - 360 us is the lowest pulse that holds still (18-25 mA, no
bursts) and costs about 4.5 degrees of the 180. A pulse outside a channel's window is
**refused** rather than clamped, so nothing can drive a joint past its calibrated travel
and report success. `win <id> <min> <max>` in the bench console (RAM only) or `servo_cfg`
over the WebSocket moves the window when a joint is re-calibrated; `setRange()` keeps it
inside 200-2700 us with at least 100 us of travel.

## The workspace map: shoulder and elbow together (2026-12-05)

One joint at a time finds the ends of a range and says nothing about the middle, so
`tools/bench/servo-workspace.py` steps both joints over a grid, releases them between
poses, and records what the arm rail reads at each pair. Settle 1.8 s, release 0.4 s,
shoulder 300-2700 in 400 us steps, elbow 400-2700 in 460 us steps:

| elbow \ shoulder | 300 | 700 | 1100 | 1500 | 1900 | 2300 | 2700 |
|---|---|---|---|---|---|---|---|
| 400  | . | # | # | # | # | # | # |
| 860  | o | o | # | # | # | # | # |
| 1320 | . | o | # | # | # | # | # |
| 1780 | # | # | # | o | # | # | # |
| 2240 | o | o | # | # | # | # | # |
| 2700 | . | # | o | # | # | # | # |

`. free (<120 mA) · o loaded (120-350) · # straining (350-700) · ! stalled (>700)`

The map is almost all `#`: **folding the elbow does not rescue the shoulder**. The only
column that is ever free is the shoulder at 300 us, which is the pose where the arm rests
on its platform and the servo has nothing to hold. A stray `o` here and there is the
measurement landing while the joint was still moving, not a usable region - and that is
worth saying out loud, because a table this noisy invites reading a shape into it.

Two controls back the reading up:

- **Elbow alone**, shoulder released, 3 s per step: 400, 800, 1200, 1600, 2000, 2400 and
  2700 us all drew 13-14 mA. The elbow is free across its whole window when it only has to
  move the forearm - so the strain in the map above is the shoulder, not the elbow.
- **One pose held for ten seconds** (shoulder 1500, elbow 1320): 626, 913, 775, 742, 719,
  698, 637, 724, 722, 720 mA, with the rail sagging to 4.79-4.83 V. It does not settle
  down, which rules out the "the sweep was too fast, it was still travelling" explanation
  that had already fooled this bench once.

Conclusion, and it is a mechanical one: with 9 g servos this arm has two usable poses,
"resting down" and "resting up", and nothing in between. The EEZYbotARM family expects
MG996R-class servos on the base and shoulder for exactly this reason. Until one is fitted
(or the arm is counterweighted), the honest thing for the firmware to do is what it does:
hold no pose it cannot hold, and power nothing at boot.

## Kinematics: three bugs that only a round trip could find

`arm <x> <y>` followed by `where` is the test - solve a point, write the pulses, read them
back, and see whether the arm is where it was asked to be.

1. **`armApply()` double-inverted the shoulder.** It computed a pulse, turned it into a
   normalised unit, and handed that to `setUnit()`, which mirrors the value again for a
   channel whose `SERVO_INVERT_n` is 1 - and the shoulder is exactly that channel. Poses
   came out mirrored about the middle of the window, and a 0 degree pose still looked
   right because 0.5 is the one value a mirror does not move. The kinematics now speak
   microseconds end to end and write with `setPulse()`; `setUnit()` stays the panel's
   path, where "one end of the window" is what a slider means.
2. **The solver returned the elbow's supplement.** `armSolve()` reported `180 - inner`
   while `armForward()` was written for the inner angle (180 degrees = straight arm), so
   the two disagreed by construction: `arm 80 10` landed at (111, 83). Now `arm 80 10`
   reads back as exactly (80, 10), and a host check of ten targets round-trips with 0.00 mm
   error.
3. **One microsecond-per-degree constant for both joints.** The shoulder window is 2400 us
   wide, the elbow's 2300, and 180 degrees spans the window in both cases, so the
   conversion is derived per channel from the window itself. A shared 12.8 us/deg put the
   shoulder's solved poses up to 60 us outside its own travel - which, now that pulses
   outside a window are refused, would have looked like "the arm cannot reach that".

A refused pose now names what it needed, e.g. `[arm] needs shoulder 2792 us (window
300-2700) - outside and elbow 1085 us (window 400-2700)`, because that is a calibration
question and not an error.

Still unmeasured, and the reason `ARM_LINK_UPPER_MM` / `ARM_LINK_FORE_MM` are still the
reference 80/80: the two link lengths (a ruler, pivot to pivot), the pulse at which the
upper arm is truly horizontal (`ARM_SHOULDER_ZERO_US`, currently the middle of the window
by inference), and which end of the elbow's window is the folded one
(`ARM_ELBOW_ZERO_US 400`, also inferred - the camera was never aimed at the elbow at both
ends). With the reach model wrong by an unknown amount, `arm 60 40` currently asks for
2792 us of shoulder and is correctly refused.
