#include "arm.h"

#include <math.h>

#include "config.h"
#include "pca9685.h"

namespace {

const float kRadToDeg = 57.29577951f;
const float kDegToRad = 0.01745329252f;

float clampf(float value, float lo, float hi) {
  if (value < lo) return lo;
  if (value > hi) return hi;
  return value;
}

// Both arm servos measured 2300 us for 180 degrees, so one conversion serves both and
// the two numbers that actually differ per joint are the zero pulse and the direction.
float pulseFor(float deg, float zeroUs, float dir) {
  return zeroUs + dir * deg * ARM_US_PER_DEG;
}

bool unitFor(uint8_t channel, float us, float* unit) {
  const float lo = pca9685().minUs(channel);
  const float hi = pca9685().maxUs(channel);
  if (us < lo || us > hi) return false;
  *unit = (us - lo) / (hi - lo);
  return true;
}

}  // namespace

float armMaxReachMm() { return ARM_LINK_UPPER_MM + ARM_LINK_FORE_MM; }

bool armApplyBase(float deg) {
  const float us = ARM_BASE_ZERO_US + ARM_BASE_DIR * deg * ARM_BASE_US_PER_DEG;
  float unit = 0.0f;
  if (!unitFor(ARM_BASE_CHANNEL, us, &unit)) return false;
  pca9685().setUnit(ARM_BASE_CHANNEL, unit);
  return true;
}

bool armSolve(float xMm, float yMm, ArmPose* out) {
  if (out == nullptr) return false;

  const float l1 = ARM_LINK_UPPER_MM;
  const float l2 = ARM_LINK_FORE_MM;

  float reach = sqrtf(xMm * xMm + yMm * yMm);
  const float nearest = fabsf(l1 - l2) + 1.0f;
  const float furthest = l1 + l2 - 1.0f;

  bool reachable = true;
  if (reach < nearest) {
    reach = nearest;
    reachable = false;
  }
  if (reach > furthest) {
    reach = furthest;
    reachable = false;
  }

  // Inner angle at the elbow from the law of cosines, then the shoulder from the angle
  // to the target plus the offset that the same triangle puts between them. This picks
  // the elbow-up solution, which is the one a table-top arm uses.
  const float cosElbow = clampf((l1 * l1 + l2 * l2 - reach * reach) / (2.0f * l1 * l2), -1.0f, 1.0f);
  const float elbowInner = acosf(cosElbow);
  const float cosShoulder = clampf((l1 * l1 + reach * reach - l2 * l2) / (2.0f * l1 * reach), -1.0f, 1.0f);
  const float shoulderOffset = acosf(cosShoulder);
  const float bearing = atan2f(yMm, xMm);

  out->shoulderDeg = (bearing + shoulderOffset) * kRadToDeg;
  out->elbowDeg = (M_PI - elbowInner) * kRadToDeg;
  out->reachable = reachable;
  return true;
}

bool armApply(const ArmPose& pose) {
  const float shoulderUs = pulseFor(pose.shoulderDeg, ARM_SHOULDER_ZERO_US, ARM_SHOULDER_DIR);
  const float elbowUs = pulseFor(pose.elbowDeg, ARM_ELBOW_ZERO_US, ARM_ELBOW_DIR);

  float shoulderUnit = 0.0f;
  float elbowUnit = 0.0f;
  if (!unitFor(ARM_SHOULDER_CHANNEL, shoulderUs, &shoulderUnit)) return false;
  if (!unitFor(ARM_ELBOW_CHANNEL, elbowUs, &elbowUnit)) return false;

  pca9685().setUnit(ARM_SHOULDER_CHANNEL, shoulderUnit);
  pca9685().setUnit(ARM_ELBOW_CHANNEL, elbowUnit);
  return true;
}

bool armForward(float* xMm, float* yMm) {
  if (xMm == nullptr || yMm == nullptr) return false;

  uint16_t shoulderUs = 0;
  uint16_t elbowUs = 0;
  if (!pca9685().readBackUs(ARM_SHOULDER_CHANNEL, &shoulderUs)) return false;
  if (!pca9685().readBackUs(ARM_ELBOW_CHANNEL, &elbowUs)) return false;

  const float shoulderDeg = ARM_SHOULDER_DIR * (shoulderUs - ARM_SHOULDER_ZERO_US) / ARM_US_PER_DEG;
  const float elbowDeg = ARM_ELBOW_DIR * (elbowUs - ARM_ELBOW_ZERO_US) / ARM_US_PER_DEG;

  const float upper = shoulderDeg * kDegToRad;
  const float bend = upper - (180.0f - elbowDeg) * kDegToRad;

  *xMm = ARM_LINK_UPPER_MM * cosf(upper) + ARM_LINK_FORE_MM * cosf(bend);
  *yMm = ARM_LINK_UPPER_MM * sinf(upper) + ARM_LINK_FORE_MM * sinf(bend);
  return true;
}
