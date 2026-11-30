#pragma once

#include <Arduino.h>

// Motor driver abstraction for the TB6612FNG.
//
// Both channels take a normalized command in [-1, 1]. The class ramps duty
// towards the commanded value so the gearmotors do not receive step changes,
// and keeps the driver in standby unless explicitly enabled.
class Drive {
 public:
  void begin();

  // Advance the duty ramp. Call at DRIVE_UPDATE_PERIOD_MS.
  void update();

  // Normalized command per side, positive = forward.
  void setTargets(float left, float right);

  // Immediate zero duty; the ramp starts again from the last known values.
  void stop();

  // Standby pin; disabling also forces both duties to zero.
  void enable(bool on);
  bool enabled() const { return enabled_; }

  float leftCommand() const { return targetLeft_; }
  float rightCommand() const { return targetRight_; }
  float leftDuty() const { return dutyLeft_; }
  float rightDuty() const { return dutyRight_; }

 private:
  void applyOutputs();
  static int8_t signOf(float value);
  static uint8_t toDuty(float magnitude);

  float targetLeft_ = 0.0f;
  float targetRight_ = 0.0f;
  float dutyLeft_ = 0.0f;
  float dutyRight_ = 0.0f;
  bool enabled_ = false;
  uint32_t lastUpdateMs_ = 0;
};
