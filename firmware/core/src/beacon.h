#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

#include "config.h"

// The yellow beacon on the roof.
//
// One PCA9685 channel into a ULN2803A input, so the ESP only ever sends a logic
// level; the lamp current flows through the Darlington and its series resistor.
// It blinks while any joint is being driven, in the same 250/750 ms rhythm as the
// warning beep - the lamp and the tone are meant to read as one signal, not two.
//
// Nothing here waits: the phase is a timestamp and two constants, and the chip is
// only written when the phase actually changes. A rover without a PCA9685 logs it
// once and carries on; a beacon that cannot be written is not a reason to stop.
class Beacon {
 public:
  void begin();
  // Called every pass of the loop. `servosActive` is the rover's own answer to
  // "is anything being driven right now", not a guess from the panel.
  void loop(uint32_t nowMs, bool servosActive);
  void off(const char* reason);
  // A wiring check, not a feature: -1 hands the lamp back to the logic above,
  // 0 and 1 hold it dark or lit. Without a way to command the two states, a lamp
  // that never changes cannot be told apart from a chip that never switched - and
  // that is exactly the question a new light asks.
  void force(int level);
  int forced() const { return forced_; }

  bool active() const { return active_; }   // something has the joints live
  bool lit() const { return lit_; }         // the lamp is on in this phase
  uint8_t channel() const { return static_cast<uint8_t>(LIGHT_BEACON_CHANNEL); }

  void fillJson(JsonObject out) const;

 private:
  void write(bool on);

  bool active_ = false;
  bool lit_ = false;
  bool writeOk_ = true;
  uint32_t phaseMs_ = 0;
  int forced_ = -1;                  // -1 automatic, 0 held dark, 1 held lit
  uint8_t regs_[4] = {0, 0, 0, 0};   // last readback of the four LEDn registers
};

Beacon& beacon();
