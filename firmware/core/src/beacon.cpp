#include "beacon.h"

#include "pca9685.h"

Beacon& beacon() {
  static Beacon instance;
  return instance;
}

void Beacon::begin() {
  active_ = false;
  lit_ = false;
  phaseMs_ = 0;
  writeOk_ = true;
  if (!pca9685().present()) {
    Serial.println("[beacon] no PCA9685 - the yellow beacon stays dark");
    return;
  }
  // Start dark, and say where it lives: the PCA channel and the ULN input it
  // feeds are two different numbers, and the one in config.h is the first.
  write(false);
  Serial.printf("[beacon] PCA channel %u (ULN input %u), %ums on / %ums off while a joint is driven\n",
                static_cast<unsigned>(channel()), static_cast<unsigned>(channel()) + 1,
                static_cast<unsigned>(BEACON_ON_MS), static_cast<unsigned>(BEACON_OFF_MS));
}

void Beacon::write(bool on) {
  if (!pca9685().present()) return;
  writeOk_ = on ? pca9685().fullOn(channel()) : pca9685().fullOff(channel());
}

void Beacon::loop(uint32_t nowMs, bool servosActive) {
  if (!servosActive) {
    if (active_) {
      active_ = false;
      lit_ = false;
      write(false);
    }
    return;
  }
  if (!active_) {
    // First pass with the joints live: light up at once, so the lamp answers the
    // stick in the same frame the beep starts.
    active_ = true;
    lit_ = true;
    phaseMs_ = nowMs;
    write(true);
    return;
  }
  const uint32_t span = lit_ ? BEACON_ON_MS : BEACON_OFF_MS;
  if (nowMs - phaseMs_ < span) return;
  // Advance by the span rather than to "now": a pass that arrives late must not
  // stretch the rhythm, which is what makes the lamp look like it is stumbling.
  phaseMs_ += span;
  if (nowMs - phaseMs_ > BEACON_ON_MS + BEACON_OFF_MS) phaseMs_ = nowMs;
  lit_ = !lit_;
  write(lit_);
}

void Beacon::off(const char* reason) {
  if (!active_ && !lit_) return;
  active_ = false;
  lit_ = false;
  write(false);
  if (reason != nullptr && reason[0] != '\0') {
    Serial.printf("[beacon] dark (%s)\n", reason);
  }
}

void Beacon::fillJson(JsonObject out) const {
  out["channel"] = channel();
  out["active"] = active_;
  out["lit"] = lit_;
  out["onMs"] = BEACON_ON_MS;
  out["offMs"] = BEACON_OFF_MS;
  out["ok"] = writeOk_;
}
