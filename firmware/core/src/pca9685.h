#pragma once

#include <Arduino.h>

#include "config.h"

// PCA9685 16-channel PWM driver: the arm, the camera and the lighting.
//
// Only the servo part is used so far: 50 Hz, 12-bit, one pulse per channel. The
// chip is optional hardware in the same sense as the air sensor — a rover
// without it logs `[pca] absent`, publishes `present: false` and keeps driving,
// but a servo command is answered with an error instead of being swallowed.
//
// The board answers at two addresses on this bus: 0x40 (its own) and 0x70 (the
// factory-enabled "all call" address, which is how one write can stop all sixteen
// outputs at once).
class Pca9685 {
 public:
  void begin();

  bool present() const { return present_; }
  // Put the chip back together after it lost its register file - the sleep bit, the
  // prescaler and every channel go with a supply glitch, so writing one register is
  // not a repair. Leaves every output a steady low and says whether it worked.
  bool recover();
  // How many times the chip has been set up (begin() plus every recover()). A writer
  // that remembers what it last applied compares this: after a rebuild the chip
  // holds nothing, so a "the value has not changed" optimisation would skip the very
  // write that brings a channel back.
  uint16_t generation() const { return generation_; }
  // Value 0..1 across this channel's own pulse window, set by servo_cfg.
  bool setUnit(uint8_t channel, float value);
  // Refuses a pulse outside this channel's window and writes nothing, so the
  // window is the one limit every path obeys. False means "blocked", not "the
  // chip did not answer".
  bool setPulse(uint8_t channel, uint16_t micros);
  // Per-channel window. Two servos of the same model are never quite the same,
  // and an arm joint often needs less travel than the servo offers, so the window
  // lives per channel rather than in one constant.
  bool setRange(uint8_t channel, uint16_t minUs, uint16_t maxUs);
  uint16_t minUs(uint8_t channel) const;
  uint16_t maxUs(uint8_t channel) const;
  // No pulse at all: the joint goes slack instead of holding.
  bool off(uint8_t channel);
  void allOff();
  // A light is not a servo: the chip's own "full on" / "full off" bits hold the
  // output steady instead of sending a 50 Hz pulse train, which is what a Darlington
  // input wants and what makes a lamp stay lit rather than flicker at 13 % duty.
  bool fullOn(uint8_t channel);
  bool fullOff(uint8_t channel);
  // The four LEDn registers as the chip really holds them (ON_L, ON_H, OFF_L,
  // OFF_H). A lamp that does not do what it was told is either the chip or the
  // wiring, and this is how the two are told apart from the desk.
  bool readChannelRegs(uint8_t channel, uint8_t* out4);

  // True when this channel's normalised value is mirrored before it becomes a pulse.
  // The panel needs the answer to draw the arm the way the hardware moves it.
  bool inverted(uint8_t channel) const;
  uint16_t lastMicros(uint8_t channel) const;  // Reads the pulse width back out of the chip, so "the command was accepted" can
  // be told apart from "the chip is really generating it".
  bool readBackUs(uint8_t channel, uint16_t* micros) const;

 private:
  bool write8(uint8_t reg, uint8_t value);
  bool writeChannel(uint8_t channel, uint16_t offCounts);
  bool writeFull(uint8_t channel, bool on);

  bool present_ = false;
  uint8_t failures_ = 0;
  uint16_t generation_ = 0;   // bumped by begin() and by every successful recover()
  uint16_t micros_[PCA9685_CHANNELS] = {0};
  uint16_t minUs_[PCA9685_CHANNELS] = {0};
  uint16_t maxUs_[PCA9685_CHANNELS] = {0};
};

Pca9685& pca9685();
