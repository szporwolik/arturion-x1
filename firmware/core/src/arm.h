#pragma once

#include <stdint.h>

// Planar arm kinematics for the two joints that position the gripper in the vertical
// plane: the shoulder (channel 0 on this rover) and the elbow (channel 2). The base
// (channel 1) only rotates that plane, so it is handled separately and is not part of
// the solve.
//
// The interface the operator sees is a point: x = how far forward, y = how high, both
// in millimetres from the shoulder pivot. Everything between that point and a pulse
// width lives here, so the panel and the pad never deal in microseconds again.

struct ArmPose {
  float shoulderDeg;  // 0 = straight forward, positive = raising the upper arm
  float elbowDeg;     // 0 = forearm continuing the upper arm, positive = bending up
  bool reachable;     // false when the point is outside the two links
};

// Solves the two-link problem for a point in the shoulder's plane. An unreachable
// point is clamped to the nearest one the arm can reach, and reachable is cleared so
// the caller can tell the difference between "here" and "as close as possible".
bool armSolve(float xMm, float yMm, ArmPose* out);

// Turns a solved pose into pulses on the shoulder and elbow channels. Returns false if
// the pose falls outside a channel's calibrated window, in which case nothing is moved.
bool armApply(const ArmPose& pose);

// The reverse, for telemetry: what point is the arm at right now.
bool armForward(float* xMm, float* yMm);

// The base only rotates the plane the arm works in, so it is solved on its own.
bool armApplyBase(float deg);

// How far the arm can reach at all, for a panel that wants to draw the envelope.
float armMaxReachMm();
