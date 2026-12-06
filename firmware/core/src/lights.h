#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

// The four lamps under the deck, one PCA9685 channel each into a ULN2803A input.
// The order came from the owner with the wiring in his hands on 2026-12-06:
//
//   PWM1 and PWM3 - position lamps, lit whenever the ESP32 is running
//   PWM2          - the stop lamp: lit while the rover stands, dark while it moves
//   PWM4          - the headlights, switched by the operator
//
// PWM0 is the yellow beacon and belongs to Beacon (src/beacon.cpp); the two modules
// never write each other's channel. The PCA9685 only ever drives a ULN input, so
// every write here is a logic level and the lamp current flows through the
// Darlington and its series resistor.
//
// Nothing blocks and nothing polls: the chip is written only when a lamp changes,
// which for the two position lamps means once, at boot.
class Lights {
 public:
  void begin();

  // The stop lamp follows the rover, not the panel: `moving` is the drive's own
  // answer, so a lamp that is dark shows wheels that are actually turning.
  void loop(bool moving);
  bool moving() const { return moving_; }

  // The headlights, from the operator (panel chip, keyboard, pad binding).
  void setHead(bool on);
  bool head() const { return head_; }

  // The two position lamps are on for as long as the firmware runs; this exists so
  // a wiring check can prove them dark without pulling a wire.
  void setPosition(bool on);

  void fillJson(JsonObject out) const;

 private:
  void writeChannel(uint8_t channel, bool on);

  bool position_ = true;
  bool stop_ = true;
  bool head_ = false;
  bool moving_ = false;
  bool ok_ = true;
};

Lights& lamps();
