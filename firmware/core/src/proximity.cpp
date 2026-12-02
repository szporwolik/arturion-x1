#include "proximity.h"

#include <math.h>

#include "config.h"

void ProximityGuard::begin() {
  mode_ = static_cast<Mode>(GUARD_MODE_DEFAULT);
  slowCm_ = GUARD_SLOW_CM;
  stopCm_ = GUARD_STOP_CM;
  warnCm_ = GUARD_WARN_CM;
  reset();
  Serial.printf("[guard] mode=%s slow=%.0f stop=%.0f cm\n", modeName(mode_),
                slowCm_, stopCm_);
}

void ProximityGuard::reset() {
  locked_ = false;
  blocked_ = false;
  limited_ = false;
  factor_ = 1.0f;
}

const char* ProximityGuard::modeName(Mode mode) {
  switch (mode) {
    case Mode::Off: return "off";
    case Mode::Protection: return "protection";
    default: return "warning";
  }
}

bool ProximityGuard::parseMode(const char* text, Mode* out) {
  if (!text || !out) return false;
  if (strcmp(text, "off") == 0) *out = Mode::Off;
  else if (strcmp(text, "warning") == 0) *out = Mode::Warning;
  else if (strcmp(text, "protection") == 0) *out = Mode::Protection;
  else return false;
  return true;
}

bool ProximityGuard::setMode(Mode mode) {
  if (mode_ == mode) return true;
  mode_ = mode;
  reset();
  Serial.printf("[guard] mode=%s\n", modeName(mode_));
  return true;
}

void ProximityGuard::setLimits(float slowCm, float stopCm) {
  // The stop distance has to sit below the slowing distance, and both inside
  // what the sensor can actually resolve.
  const float slow = constrain(slowCm, SONAR_MIN_CM + 5.0f, SONAR_MAX_CM);
  const float stop = constrain(stopCm, SONAR_MIN_CM, slow - 5.0f);
  slowCm_ = slow;
  stopCm_ = stop;
}

float ProximityGuard::limit(float throttle, const RangeSensor& sensor,
                            uint32_t nowMs) {
  limited_ = false;
  factor_ = 1.0f;

  // Reverse is always allowed: backing away from an obstacle is the escape
  // route, and nothing here should be able to trap the rover against a wall.
  if (throttle <= 0.0f) {
    locked_ = false;
    return throttle;
  }
  if (mode_ == Mode::Off) {
    reset();
    return throttle;
  }

  const RangeStatus status = sensor.status(nowMs);
  const float cm = sensor.distanceCm();
  const bool usable = status == RangeStatus::Valid && !isnan(cm);
  blocked_ = !usable;

  if (mode_ == Mode::Warning) {
    // Telemetry only: report what would happen, change nothing.
    if (usable) {
      if (cm < stopCm_) factor_ = 0.0f;
      else if (cm < slowCm_) factor_ = (cm - stopCm_) / (slowCm_ - stopCm_);
    } else {
      factor_ = 0.0f;
    }
    limited_ = factor_ < 0.999f;
    return throttle;
  }

  // Protection, from here on the throttle is ours.
  if (!usable) {
    // No reading is not "clear road": refuse to drive forward into what we
    // cannot see, and say so.
    locked_ = true;
    factor_ = 0.0f;
    limited_ = true;
    return 0.0f;
  }

  if (cm <= stopCm_) {
    locked_ = true;
    factor_ = 0.0f;
    limited_ = true;
    return 0.0f;
  }

  if (locked_) {
    // Do not creep on by itself once the obstacle has gone: the operator has to
    // stop asking for forward first, which is what releases the latch.
    factor_ = 0.0f;
    limited_ = true;
    return 0.0f;
  }

  if (cm < slowCm_) {
    factor_ = (cm - stopCm_) / (slowCm_ - stopCm_);
    limited_ = true;
    return throttle * factor_;
  }
  return throttle;
}

void ProximityGuard::fillJson(JsonObject out, const RangeSensor& sensor,
                              uint32_t nowMs) const {
  out["mode"] = modeName(mode_);
  out["slowCm"] = slowCm_;
  out["stopCm"] = stopCm_;
  out["warnCm"] = warnCm_;
  out["locked"] = locked_;
  out["blocked"] = blocked_;
  out["limited"] = limited_;
  out["factor"] = factor_;

  const RangeStatus status = sensor.status(nowMs);
  out["status"] = sensor.statusText(nowMs);
  const float cm = sensor.distanceCm();
  const bool usable = status == RangeStatus::Valid && !isnan(cm);
  if (usable) out["cm"] = roundf(cm * 10.0f) / 10.0f;
  else out["cm"] = nullptr;
  if (isnan(sensor.rawCm())) out["raw"] = nullptr;
  else out["raw"] = roundf(sensor.rawCm() * 10.0f) / 10.0f;
  out["median"] = sensor.medianCount();
  out["ageMs"] = sensor.ageMs(nowMs) == UINT32_MAX
                     ? 0
                     : static_cast<uint32_t>(sensor.ageMs(nowMs));
  out["ok"] = sensor.okCount();
  out["timeout"] = sensor.timeoutCount();
  out["range"] = sensor.rangeCount();
  // The obstacle verdict a child reads: clear, near, close, or unknown.
  const char* verdict = "unknown";
  if (usable) {
    if (cm <= stopCm_) verdict = "collision";
    else if (cm <= slowCm_) verdict = "close";
    else if (cm <= warnCm_) verdict = "near";
    else verdict = "clear";
  }
  out["verdict"] = verdict;
}
