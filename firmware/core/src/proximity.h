#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

#include "config.h"
#include "range_sensor.h"

// What the distance sensor is allowed to do to the throttle.
//
// Three modes, agreed with the operator:
//   off        - telemetry only, the sensor never touches the drive
//   warning    - telemetry and the panel's warning, still no intervention
//   protection - forward speed is scaled down from GUARD_SLOW_CM and stopped at
//                GUARD_STOP_CM; no reliable measurement blocks forward motion
//                altogether, while reverse stays available so the rover can
//                always back away from what it found.
//
// Once the guard has stopped a forward command it latches: the operator has to
// ask again (release the stick, or push it after the rover has stopped), which
// is what "do not resume by itself" means on a link that streams a setpoint ten
// times a second.
class ProximityGuard {
 public:
  enum class Mode : uint8_t { Off = 0, Warning = 1, Protection = 2 };

  void begin();

  Mode mode() const { return mode_; }
  bool setMode(Mode mode);
  static const char* modeName(Mode mode);
  static bool parseMode(const char* text, Mode* out);

  void setLimits(float slowCm, float stopCm);
  float slowCm() const { return slowCm_; }
  float stopCm() const { return stopCm_; }

  // Scales a forward command. Negative throttle (reverse) passes untouched.
  // `blocked` separates "there is something close" from "there is no reading".
  float limit(float throttle, const RangeSensor& sensor, uint32_t nowMs);

  bool locked() const { return locked_; }
  bool lastBlocked() const { return blocked_; }
  bool lastLimited() const { return limited_; }
  float lastFactor() const { return factor_; }

  void fillJson(JsonObject out, const RangeSensor& sensor, uint32_t nowMs) const;

 private:
  void reset();

  Mode mode_ = Mode::Warning;
  float slowCm_ = GUARD_SLOW_CM;
  float stopCm_ = GUARD_STOP_CM;
  float warnCm_ = GUARD_WARN_CM;

  bool locked_ = false;      // a stop was commanded; the operator must re-ask
  bool blocked_ = false;     // nothing reliable to drive by
  bool limited_ = false;     // forward command was scaled down
  float factor_ = 1.0f;
};
