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
# while lwIP blocks - that one is measured on the rover with
# `tools/bench/stall-test.js`.

## What is tested

| Test | Firmware under test |
|---|---|
| `safety_test.cpp` | `firmware/core/src/safety.cpp` + `drive.cpp`: the drive watchdog's decision, the short-brake levels, the brake being held every pass and released only by a command, `Drive::update()`/`setMode()`/`cut()` unable to restore a duty while it is held, a disarmed drive left alone, the output mutex under two threads (the drive loop preempted in the middle of a write must not restore a duty the failsafe has braked), and the `millis()` wrap |
| `grab_test.cpp` | `firmware/navcam/src/grab_watch.h`: the camera's frame-grab watchdog rule, including the `millis() \| 1` arithmetic that used to point one millisecond into the future, both sides of the limit, and the `millis()` wrap |
| `blank_test.cpp` | `firmware/core/src/blank_window.h`: the inrush window that used to be a stored deadline and came back to life 24.9 days later. Checks the window at its edges, the old rule printed next to the new answer, both sides of the wrap, a second window after an expired one, and a simulated month of polling |
| `env_test.cpp` | `firmware/core/src/environment_sensor.cpp`: the AHT20 + BMP280 pair, with a scripted I²C bus so one chip can fail while the other answers. The BMP280 numbers are the datasheet's worked example (25.08 °C, 1006.53 hPa), and the freshness rule is checked chip by chip: a silent AHT20 costs the humidity and not the temperature, a silent BMP280 costs only the pressure, both silent means `null` everywhere, and a board without its AHT20 still reports a working module |
| `battery_test.cpp` | `firmware/core/src/battery_watch.h`: the pack's verdict, with time simulated. A 600 ms sag is not a flat battery, two seconds under the threshold is, clearing needs the higher level for as long, a missing reading changes nothing, and the chirp comes once when it latches and then every fifteen seconds |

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
