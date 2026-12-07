# Host tests for the firmware's pure logic
#
# Some firmware rules are promises about *time* rather than about hardware: the
# drive failsafe must brake 300 ms after the last command even when the control
# loop is stuck in a socket, and the send queue must not confuse "this frame was
# slow" with "this client stopped reading". Waiting 300 ms per case on the board
# would make those tests slow, flaky and dependent on a Wi-Fi link, so the real
# source files are compiled for the Windows host against a small stub of the
# Arduino API (`stubs/Arduino.h`) and driven with a simulated clock.
#
# This is not a replacement for the on-board tests. It proves the rule and the
# pins a rule writes; it cannot prove that a FreeRTOS task really keeps running
# while lwIP blocks - that one is measured on the rover (see
# `docs/review-2026-12-07.md`).

## What is tested

| Test | Firmware under test |
|---|---|
| `safety_test.cpp` | `firmware/core/src/safety.cpp` + `drive.cpp`: the drive watchdog's decision, the short-brake levels, the brake being held every pass and released only by a command, `Drive::update()`/`setMode()`/`cut()` unable to restore a duty while it is held, a disarmed drive left alone, and the `millis()` wrap |
| `grab_test.cpp` | `firmware/navcam/src/grab_watch.h`: the camera's frame-grab watchdog rule, including the `millis() \| 1` arithmetic that used to point one millisecond into the future, both sides of the limit, and the `millis()` wrap |

## Running

```powershell
cd tools/host-test
.\run.ps1
```

The script finds Visual Studio through `vswhere`, builds in a temporary folder and
runs the tests. Exit code 0 means every check passed. Nothing under
`.build/` is committed.

## Adding a test

Add a `*_test.cpp` next to `safety_test.cpp`, list the firmware sources it needs
in `run.ps1` (they are compiled, not copied, so the test always sees the real
code), and extend the stub only with what those sources actually call. Keep the
stub honest: if a stub stops matching the Arduino API, a test can pass while the
board does something else.
