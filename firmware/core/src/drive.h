#pragma once

#include <Arduino.h>

#include "config.h"

// TB6612FNG motor driver.
//
// Both channels take a normalized command in [-1, 1]: positive is forward, and
// a per-side inversion flips that if the motor is wired the other way round.
// Duty is ramped towards the command so the gearboxes never see a step, and a
// side that reverses stops and waits at zero first: flipping the inputs at
// speed brakes hard through the windings and pulls a current spike.
//
// The bridge state is explicit, because "stopped" has three different meanings
// on this chip: standby (STBY low, outputs high-Z, logic reset), coast
// (STBY high, both inputs low) and brake (STBY high, both inputs high).
enum class DriveMode : uint8_t { Standby, Coast, Brake, Run };

class Drive {
 public:
  void begin();

  // Advance the duty ramp. Call at DRIVE_UPDATE_PERIOD_MS.
  void update();

  // Normalized command per side, positive = forward.
  void setTargets(float left, float right);

  // Zero the targets; the ramp brings the duty down.
  void stop();

  // Zero the duty this instant, keeping the current mode. Used where the ramp
  // must not be part of the answer: a stalled loop, or a release that has to be
  // a stop and not a glide.
  void cut();

  // Short the windings (STBY high, both inputs high) so the rover stops where it
  // is instead of rolling on. This is what a released deadman and a stop ask for;
  // standby would let the wheels coast and the rover keep moving.
  void brake();

  // Zero now, inputs low, back to standby. Used for faults and emergencies.
  void emergencyStop();

  void setMode(DriveMode mode);
  DriveMode mode() const { return mode_; }
  const char* modeName() const;
  void enable(bool on);
  bool enabled() const { return mode_ == DriveMode::Run; }

  void setInverted(bool left, bool right);
  bool leftInverted() const { return invertLeft_; }
  bool rightInverted() const { return invertRight_; }

  void setMaxDuty(float fraction);
  float maxDuty() const { return maxDuty_; }
  void setSlewPerSec(float perSecond);
  float slewPerSec() const { return slewPerSec_; }
  void setSoftStartPerSec(float perSecond);
  float softStartPerSec() const { return softStartPerSec_; }

  float leftCommand() const { return left_.target; }
  float rightCommand() const { return right_.target; }
  // Signed duty actually applied, -1..1.
  float leftDuty() const { return left_.duty; }
  float rightDuty() const { return right_.duty; }
  // Raw LEDC compare value actually written (0..PWM_MAX_DUTY).
  uint16_t leftRaw() const { return leftRaw_; }
  uint16_t rightRaw() const { return rightRaw_; }
  // -1, 0 or 1: which way the bridge is driving that side right now.
  int8_t leftDirection() const { return directionOf(left_.duty); }
  int8_t rightDirection() const { return directionOf(right_.duty); }

 private:
  struct Side {
    float target = 0.0f;
    float duty = 0.0f;
    bool waitingAtZero = false;
    uint32_t zeroSinceMs = 0;
  };

  void step(Side& side, bool inverted, uint32_t nowMs, float dt);
  void applyOutputs();
  // The mode's levels, written with no regard for the failsafe hold: only
  // applyOutputs() calls it, while holding the output lock.
  void writeOutputsLocked();
  static int8_t directionOf(float value);
  static uint16_t toDuty(float magnitude);

  Side left_;
  Side right_;
  DriveMode mode_ = DriveMode::Standby;
  bool invertLeft_ = false;
  bool invertRight_ = false;
  float maxDuty_ = DRIVE_MAX_DUTY;
  float slewPerSec_ = DRIVE_SLEW_PER_SEC;
  // The slower ramp used while a side is still setting off; see config.h.
  float softStartPerSec_ = DRIVE_SOFT_START_PER_SEC;
  uint16_t leftRaw_ = 0;
  uint16_t rightRaw_ = 0;
  uint32_t lastUpdateMs_ = 0;
};

// The short brake, written straight to the pins by whoever must not wait for the
// loop: four direction inputs high, both PWM channels zero. It touches no ramp state
// on purpose - the control loop still believes whatever it believed. Called from the
// drive watchdog task (src/safety.cpp) when the command window expires while the loop
// is stuck in a socket.
//
// It also *holds*: every later write to the bridge produces the brake instead of a
// duty, so a loop that comes back cannot undo it between two passes of the failsafe.
// driveReleaseBrake() is called for exactly one reason - a fresh command was
// accepted, so the operator is demonstrably there again.
void driveShortBrake();
void driveReleaseBrake();
bool driveBrakeHeld();
