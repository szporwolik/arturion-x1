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
  const bool level = BEACON_ACTIVE_LOW ? !on : on;
  writeOk_ = level ? pca9685().fullOn(channel()) : pca9685().fullOff(channel());
  // Read the four registers back straight away: a lamp that stays lit while
  // the chip was told to switch it off is a wiring answer, not a software one,
  // and this is what tells the two apart from the desk.
  pca9685().readChannelRegs(channel(), regs_);
}

// Two rhythms, one lamp:
//   idle   - a single short flash every five seconds. Not decoration: it is the
//            only sign, from across the room, that the software is alive.
//   active - blinking in step with the warning beep while any joint is driven.
// Nothing here waits; the phase is a timestamp and the chip is only written when
// the phase changes.
void Beacon::force(int level) {
  forced_ = level < 0 ? -1 : (level ? 1 : 0);
  if (forced_ >= 0) {
    active_ = false;
    lit_ = forced_ == 1;
    write(lit_);
    Serial.printf("[beacon] forced %s (channel %u)\n", lit_ ? "on" : "off",
                  static_cast<unsigned>(channel()));
  } else {
    Serial.println("[beacon] back to automatic");
    active_ = false;
    lit_ = false;
    phaseMs_ = millis();
    write(false);
  }
}

void Beacon::loop(uint32_t nowMs, bool servosActive) {
  if (forced_ >= 0) return;   // a wiring check owns the lamp until it is handed back
  if (servosActive) {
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
    return;
  }

  if (active_) {
    // The joints stopped: dark, and the heartbeat starts from this moment.
    active_ = false;
    lit_ = false;
    phaseMs_ = nowMs;
    write(false);
    return;
  }
  const uint32_t since = nowMs - phaseMs_;
  if (lit_) {
    if (since < BEACON_IDLE_ON_MS) return;
    lit_ = false;
    phaseMs_ = nowMs;
    write(false);
    return;
  }
  if (since < BEACON_IDLE_PERIOD_MS) return;
  lit_ = true;
  phaseMs_ = nowMs;
  write(true);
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
  out["forced"] = forced_;
  char hex[13];
  snprintf(hex, sizeof(hex), "%02X%02X%02X%02X", regs_[0], regs_[1], regs_[2], regs_[3]);
  out["reg"] = hex;

}
