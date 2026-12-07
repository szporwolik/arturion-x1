#include "safety.h"

#include "config.h"
#include "drive.h"

DriveWatchdog& driveWatchdog() {
  static DriveWatchdog instance;
  return instance;
}

void DriveWatchdog::begin() {
  if (started_) return;
  started_ = true;
  // Above the Arduino loop task (priority 1): when the window expires the brake
  // must happen even if the loop is busy, and this task runs for tens of
  // microseconds every 10 ms, so nothing else notices it.
  xTaskCreatePinnedToCore(taskEntry, "drive-safety", 2560, this, 2, nullptr, 1);
  Serial.printf("[safety] drive watchdog every %lu ms, window %lu ms\n",
                static_cast<unsigned long>(SAFETY_PERIOD_MS),
                static_cast<unsigned long>(COMMAND_TIMEOUT_MS));
}

void DriveWatchdog::feed(uint32_t nowMs) {
  feedMs_ = nowMs;
  armed_ = true;
  // A command that arrives after a trip means the operator is back; the loop
  // re-applies its own duty in the same pass, so the brake is released and not
  // held. This is the only place that lets go of it.
  tripped_ = false;
  driveReleaseBrake();
}

void DriveWatchdog::disarm() {
  armed_ = false;
  tripped_ = false;
  // A disarmed drive has other reasons to be in standby or coast, and those must be
  // able to reach the pins: the hold exists for the window, not for ever.
  driveReleaseBrake();
}

void DriveWatchdog::taskEntry(void* arg) {
  static_cast<DriveWatchdog*>(arg)->run();
}

// One pass: the whole rule, and the only place that decides to brake.
void DriveWatchdog::tick(uint32_t nowMs) {
  if (!armed_) {
    tripped_ = false;
    return;
  }
  if (!expired(true, feedMs_, nowMs)) {
    // The loop came back and caught up: hand the wheels back to it.
    tripped_ = false;
    return;
  }
  if (!tripped_) {
    tripAtMs_ = nowMs;
    tripGapMs_ = nowMs - feedMs_;
    tripped_ = true;
    trips_ = static_cast<uint16_t>(trips_ + 1);
    // Brake first, then say so: a log line costs time, and the wheels are the part
    // that matters.
    driveShortBrake();
    Serial.printf("[safety] no drive frame for %lu ms - short brake\n",
                  static_cast<unsigned long>(tripGapMs_));
    return;
  }
  // Held every pass, not once: a loop that is only half blocked could still write
  // a duty between two of our passes, and the brake is the last word.
  driveShortBrake();
}

void DriveWatchdog::run() {
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(SAFETY_PERIOD_MS));
    tick(millis());
  }
}

void DriveWatchdog::fillJson(JsonObject out) const {
  out["armed"] = armed_;
  out["tripped"] = tripped_;
  out["trips"] = trips_;
  out["gapMs"] = tripGapMs_;
  out["ageMs"] = tripAtMs_ == 0 ? 0 : millis() - tripAtMs_;
  out["periodMs"] = SAFETY_PERIOD_MS;
  out["timeoutMs"] = COMMAND_TIMEOUT_MS;
}
