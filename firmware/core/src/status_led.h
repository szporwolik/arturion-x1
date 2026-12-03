#pragma once

#include <Arduino.h>

// The one light on the board that answers "is anybody driving me?".
//
// Three states are enough to tell apart at a glance from across a table:
//   off          nobody is connected
//   slow blink   a panel is connected and the drive is disarmed
//   fast blink   the drive is armed
// The LED sits on a strapping pin, so it is driven only after setup() has run
// and it never holds the pin at a level the ROM cares about at reset.
class StatusLed {
 public:
  void begin(uint8_t pin);
  void update(uint32_t nowMs, bool linked, bool armed);

 private:
  void write(bool on);

  uint8_t pin_ = 255;
  bool on_ = false;
  uint32_t lastToggleMs_ = 0;
  uint8_t state_ = 255;   // forces the first update to act
};
