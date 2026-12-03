#pragma once

#include <Arduino.h>

// The one light on the board that answers "is the rover alive, and is anybody
// driving it?".
//
// Four states, told apart at a glance from across a table:
//   three short blinks every 2 s   no Wi-Fi link at all (it is still looking)
//   one short blink every 2 s      on the network, no panel listening
//   slow blink (1 Hz)              a panel is connected and the drive is disarmed
//   fast blink (4 Hz)              the drive is armed
// The LED sits on a strapping pin, so it is driven only after setup() has run
// and it never holds the pin at a level the ROM cares about at reset.
class StatusLed {
 public:
  void begin(uint8_t pin);
  void update(uint32_t nowMs, bool linkUp, bool linked, bool armed);

 private:
  void write(bool on);

  uint8_t pin_ = 255;
  bool on_ = false;
  uint32_t lastToggleMs_ = 0;
  uint32_t cycleStartMs_ = 0;   // start of the blink pattern in the waiting states
  uint8_t state_ = 255;         // forces the first update to act
};
