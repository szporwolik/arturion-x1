#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

#include "config.h"

// The drive failsafe, in its own task.
//
// The control loop can be held for seconds by a socket: the HTTP server waits up
// to HTTP_MAX_DATA_WAIT for a request body, and the WebSockets library sets a
// 5 s timeout on every socket it accepts and parses a header with it. A second
// client that dribbles a header therefore freezes the loop - and with it the
// 300 ms command timeout that is supposed to stop the wheels. Reordering the
// check inside the loop cannot help: the check itself is what does not run.
//
// So the one thing that must not wait for the network lives outside it. This
// task owns no state of the rover: it only reads two values the web path
// publishes (drive armed, when the last accepted drive frame arrived) and, when
// that window expires, writes the chip's short brake straight to the TB6612
// pins, again every SAFETY_PERIOD_MS until a fresh command or a disarm arrives.
// The loop keeps every decision: it is the loop that decides whether a stop is a
// fault or a release, sends the frame, and re-arms.
//
// It watches normal driving (`armed`). The bench test mode has its own window
// and its own ceiling, and is not for a child to drive with.
class DriveWatchdog {
 public:
  void begin();

  // A drive command was accepted: the operator is there and the window restarts.
  void feed(uint32_t nowMs);
  // The drive is no longer armed - deadman released, STOP, lost link, a test
  // taking over. Nothing to watch until the next feed.
  void disarm();

  // True while the task is holding the brake because the window expired. The
  // loop clears it by feeding a command (or by disarming) as it takes the stop
  // over; there is deliberately no separate "acknowledge", because two clocks for
  // one window is how a trip gets counted twice.
  bool tripped() const { return tripped_; }

  uint16_t trips() const { return trips_; }
  uint32_t lastTripMs() const { return tripAtMs_; }
  // How late the brake came: the age of the last command when the task acted.
  // 300-320 ms on a healthy loop, seconds when the loop was blocked - which is
  // exactly the number this task exists to keep off the wheels.
  uint32_t lastGapMs() const { return tripGapMs_; }

  bool armed() const { return armed_; }

  // One pass of the rule. The task calls it every SAFETY_PERIOD_MS; the host test
  // (tools/host-test) calls it with made-up times, which is why the brake is
  // observable without a scheduler.
  void tick(uint32_t nowMs);

  void fillJson(JsonObject out) const;

  // The rule itself, so it can be tested without a scheduler.
  static bool expired(bool armed, uint32_t feedMs, uint32_t nowMs) {
    return armed && static_cast<uint32_t>(nowMs - feedMs) > COMMAND_TIMEOUT_MS;
  }

 private:
  static void taskEntry(void* arg);
  void run();

  volatile bool armed_ = false;
  volatile uint32_t feedMs_ = 0;
  volatile bool tripped_ = false;
  volatile uint16_t trips_ = 0;
  volatile uint32_t tripAtMs_ = 0;
  volatile uint32_t tripGapMs_ = 0;
  bool started_ = false;
};

DriveWatchdog& driveWatchdog();
