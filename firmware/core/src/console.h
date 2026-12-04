#pragma once

#include <Arduino.h>

// A line-based console on the USB serial port, for the bench.
//
// The rover is driven over Wi-Fi, but the bench is where things break, and a
// link that dies exactly when it is needed is the reason this exists: with a
// cable plugged in, `servo 0 1200` moves a joint even when the panel cannot
// reach the rover at all.
//
// It is not a control path — the drive is not exposed here on purpose. What it
// does is the things that take a person and a mechanism: move one servo, find a
// joint's window with a current readout, check what is on the I²C bus.
void consoleBegin();
void consoleLoop();
