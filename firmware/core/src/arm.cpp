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

// Both arm servos were measured over 180 degrees, so the conversion is the window's
// own span divided by 180 - not one constant for the whole arm. The shoulder window is
// 2400 us wide and the elbow's is 2300, so a shared 12.8 us/deg would put the shoulder's
// ends 60 us outside its own travel; deriving it per channel means a re-calibrated
// window cannot disagree with the angles that are solved from it. What still differs per
// joint is the pulse that means zero degrees and which way it turns.
float usPerDeg(uint8_t channel) {
  const float span = static_cast<float>(pca9685().maxUs(channel) - pca9685().minUs(channel));
  return span / 180.0f;
}

float pulseFor(uint8_t channel, float deg, float zeroUs, float dir) {
  return zeroUs + dir * deg * usPerDeg(channel);
}

float degFor(uint8_t channel, float us, float zeroUs, float dir) {
  return dir * (us - zeroUs) / usPerDeg(channel);
}

bool pulseInsideWindow(uint8_t channel, float us) {
  return us >= static_cast<float>(pca9685().minUs(channel)) &&
         us <= static_cast<float>(pca9685().maxUs(channel));
}

// Every pulse the kinematics produces is checked against the window before it is
// written: a solved pose that needs more travel than the joint has must be refused
// by the caller, not silently clamped into a different pose.
bool writePulse(uint8_t channel, float us) {
  if (!pulseInsideWindow(channel, us)) return false;
  return pca9685().setPulse(channel, static_cast<uint16_t>(us + 0.5f));
}

}  // namespace

float armMaxReachMm() { return ARM_LINK_UPPER_MM + ARM_LINK_FORE_MM; }

bool armApplyBase(float deg) {
  const float us = ARM_BASE_ZERO_US + ARM_BASE_DIR * deg * ARM_BASE_US_PER_DEG;
  return writePulse(ARM_BASE_CHANNEL, us);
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
  //
  // elbowInner IS the servo's elbow angle: 180 degrees is the straight arm, which is
  // what armForward() expects (bend = upper - (180 - elbow)). Reporting the supplement
  // instead - 180 - elbowInner - made the solver and the forward model disagree, so a
  // solved pose landed somewhere else and `where` never matched the point asked for.
  const float cosElbow = clampf((l1 * l1 + l2 * l2 - reach * reach) / (2.0f * l1 * l2), -1.0f, 1.0f);
  const float elbowInner = acosf(cosElbow);
  const float cosShoulder = clampf((l1 * l1 + reach * reach - l2 * l2) / (2.0f * l1 * reach), -1.0f, 1.0f);
  const float shoulderOffset = acosf(cosShoulder);
  const float bearing = atan2f(yMm, xMm);

  out->shoulderDeg = (bearing + shoulderOffset) * kRadToDeg;
  out->elbowDeg = elbowInner * kRadToDeg;
  out->reachable = reachable;
  return true;
}

bool armApply(const ArmPose& pose) {
  const float shoulderUs = pulseFor(ARM_SHOULDER_CHANNEL, pose.shoulderDeg, ARM_SHOULDER_ZERO_US,
                                    ARM_SHOULDER_DIR);
  const float elbowUs = pulseFor(ARM_ELBOW_CHANNEL, pose.elbowDeg, ARM_ELBOW_ZERO_US, ARM_ELBOW_DIR);

  // The kinematics live in the pulse domain - pulseFor() and armForward() both speak
  // microseconds - so the result is written as a pulse and not through setUnit().
  // setUnit() mirrors the value for a channel whose SERVO_INVERT_n is 1, which is
  // right for the panel (it sends a normalised 0..1 meaning "one end of the window")
  // and wrong here: it would silently flip the shoulder, the one joint that carries
  // the inversion flag. Two inversions, one of them invisible, is exactly how a solved
  // pose ends up as its own mirror image.
  const bool shoulderOk = writePulse(ARM_SHOULDER_CHANNEL, shoulderUs);
  const bool elbowOk = writePulse(ARM_ELBOW_CHANNEL, elbowUs);
  if (!shoulderOk || !elbowOk) {
    // Name the pulses and the windows: a refused pose is a calibration question, and
    // "nothing moved" alone leaves the operator guessing which joint ran out of travel.
    Serial.printf("[arm] needs shoulder %.0f us (window %u-%u)%s and elbow %.0f us "
                  "(window %u-%u)%s\n",
                  shoulderUs, pca9685().minUs(ARM_SHOULDER_CHANNEL),
                  pca9685().maxUs(ARM_SHOULDER_CHANNEL), shoulderOk ? "" : " - outside",
                  elbowUs, pca9685().minUs(ARM_ELBOW_CHANNEL),
                  pca9685().maxUs(ARM_ELBOW_CHANNEL), elbowOk ? "" : " - outside");
  }
  return shoulderOk && elbowOk;
}

bool armForward(float* xMm, float* yMm) {
  if (xMm == nullptr || yMm == nullptr) return false;

  uint16_t shoulderUs = 0;
  uint16_t elbowUs = 0;
  if (!pca9685().readBackUs(ARM_SHOULDER_CHANNEL, &shoulderUs)) return false;
  if (!pca9685().readBackUs(ARM_ELBOW_CHANNEL, &elbowUs)) return false;

  const float shoulderDeg = degFor(ARM_SHOULDER_CHANNEL, shoulderUs, ARM_SHOULDER_ZERO_US,
                                   ARM_SHOULDER_DIR);
  const float elbowDeg = degFor(ARM_ELBOW_CHANNEL, elbowUs, ARM_ELBOW_ZERO_US, ARM_ELBOW_DIR);

  const float upper = shoulderDeg * kDegToRad;
  const float bend = upper - (180.0f - elbowDeg) * kDegToRad;

  *xMm = ARM_LINK_UPPER_MM * cosf(upper) + ARM_LINK_FORE_MM * cosf(bend);
  *yMm = ARM_LINK_UPPER_MM * sinf(upper) + ARM_LINK_FORE_MM * sinf(bend);
  return true;
}
