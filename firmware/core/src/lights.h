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
  // answer, so a lamp that is dark shows wheels that are actually turning. Called
  // every pass; it also re-reads the chip on a slow beat and puts back any channel
  // that has lost its state, because a PCA9685 that browns out comes back with
  // every output dark and a lamp written once at boot would stay dark for ever.
  void loop(uint32_t nowMs, bool moving);
  bool moving() const { return moving_; }

  // The headlights, from the operator (panel chip, keyboard, pad binding).
  void setHead(bool on);
  bool head() const { return head_; }

  // The two position lamps are on for as long as the firmware runs; this exists so
  // a wiring check can prove them dark without pulling a wire.
  void setPosition(bool on);

  void fillJson(JsonObject out) const;
  // How many times a lamp had to be put back because the chip had lost it. Zero on
  // a healthy board; a number that keeps climbing is the chip losing power.
  uint16_t rewrites() const { return rewrites_; }

  // A wiring check, not a feature: blink ONE channel for LIGHT_CHECK_MS so a lamp
  // can be matched to a channel by eye, then hand everything back to the logic
  // above. Without it a lamp that never lights cannot be told apart from a channel
  // nobody drives - and with four lamps on four channels that is exactly the
  // question a new harness asks.
  bool check(const char* which, uint32_t nowMs);
  const char* checking() const { return checkName_; }

 private:
  void writeChannel(uint8_t channel, bool on);
  bool wanted(uint8_t channel) const;
  void writeAll();

  bool position_ = true;
  bool stop_ = true;
  bool head_ = false;
  bool moving_ = false;
  bool ok_ = true;
  uint32_t checkMs_ = 0;
  uint16_t rewrites_ = 0;
  // Why a lamp had to be put back, split by what the chip claimed:
  //   lostReset - the four registers read all zero, which is what a chip that lost
  //               power or was re-initialised looks like;
  //   lostOff   - full-off, so somebody switched it off on purpose;
  //   lostPwm   - a pulse count where a level belongs, so somebody wrote this channel
  //               through the servo path.
  // A plain counter cannot tell those apart, and the fix is different for each.
  uint16_t lostReset_ = 0;
  uint16_t lostOff_ = 0;
  uint16_t lostPwm_ = 0;
  uint16_t recoveries_ = 0;
  bool rebuilding_ = false;
  // What the last put-back was: which lamp, what the chip claimed, and when. A
  // counter alone says "the chip lost something"; this says what, which is the
  // difference between a brownout and a misread.
  char lastFix_[8] = "";
  char lastFixReg_[9] = "";
  uint32_t lastFixMs_ = 0;
  // The channel under test, or -1. checkName_ is a copy of what the caller asked
  // for, not a pointer to it: the caller's string lives inside a command document
  // that is freed the moment the command returns, and a name that outlives its
  // document is how the telemetry grew a corrupted frame on 2026-12-06.
  int8_t checkChannel_ = -1;
  bool checkLit_ = false;
  uint32_t checkPhaseMs_ = 0;
  uint32_t checkUntilMs_ = 0;
  char checkName_[8] = "";
};

Lights& lamps();
