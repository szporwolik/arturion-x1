#include "lights.h"

#include "config.h"
#include "pca9685.h"

namespace {

// The four lamps in the order they are reported. `channel` is the PCA9685 channel,
// and g_regs holds the four LEDn registers as they read back after the last write -
// the same trick the beacon uses, because a lamp that stays lit while the chip was
// told to switch it off is a wiring answer and this is what tells the two apart.
struct Lamp {
  const char* name;
  uint8_t channel;
};

const Lamp kLamps[] = {
    {"posA", LIGHT_POSITION_A_CHANNEL},
    {"posB", LIGHT_POSITION_B_CHANNEL},
    {"stop", LIGHT_STOP_CHANNEL},
    {"head", LIGHT_HEAD_CHANNEL},
};

constexpr uint8_t kLampCount = sizeof(kLamps) / sizeof(kLamps[0]);

char g_regs[kLampCount][9] = {"", "", "", ""};

}  // namespace

Lights& lamps() {
  static Lights instance;
  return instance;
}

void Lights::writeChannel(uint8_t channel, bool on) {
  if (!pca9685().present()) {
    ok_ = false;
    return;
  }
  const bool level = LIGHT_ACTIVE_LOW ? !on : on;
  ok_ = (level ? pca9685().fullOn(channel) : pca9685().fullOff(channel)) && ok_;
  for (uint8_t i = 0; i < kLampCount; ++i) {
    if (kLamps[i].channel != channel) continue;
    uint8_t regs[4] = {0, 0, 0, 0};
    pca9685().readChannelRegs(channel, regs);
    snprintf(g_regs[i], sizeof(g_regs[i]), "%02X%02X%02X%02X", regs[0], regs[1], regs[2],
             regs[3]);
    break;
  }
}

void Lights::begin() {
  ok_ = true;
  // The stop lamp starts lit: the rover is standing still at boot, which is exactly
  // what the lamp is for. Headlights start dark, like a car parked with its lights
  // off - the operator switches them on.
  stop_ = true;
  head_ = false;
  moving_ = false;
  if (!pca9685().present()) {
    Serial.println("[lights] no PCA9685 - the lamps stay dark");
    ok_ = false;
    return;
  }
  setPosition(true);
  writeChannel(LIGHT_STOP_CHANNEL, stop_);
  writeChannel(LIGHT_HEAD_CHANNEL, head_);
  Serial.printf("[lights] position %u+%u always on, stop %u (lit while standing), head %u\n",
                static_cast<unsigned>(LIGHT_POSITION_A_CHANNEL),
                static_cast<unsigned>(LIGHT_POSITION_B_CHANNEL),
                static_cast<unsigned>(LIGHT_STOP_CHANNEL),
                static_cast<unsigned>(LIGHT_HEAD_CHANNEL));
}

void Lights::setPosition(bool on) {
  position_ = on;
  writeChannel(LIGHT_POSITION_A_CHANNEL, on);
  writeChannel(LIGHT_POSITION_B_CHANNEL, on);
}

void Lights::setHead(bool on) {
  if (on == head_) return;
  head_ = on;
  writeChannel(LIGHT_HEAD_CHANNEL, on);
  Serial.printf("[lights] headlights %s\n", on ? "on" : "off");
}

void Lights::loop(uint32_t nowMs, bool moving) {
  // A wiring check owns its channel for as long as it runs: blink it, leave every
  // other lamp alone, and put the logic back in charge when it expires.
  if (checkChannel_ >= 0) {
    if (nowMs >= checkUntilMs_) {
      Serial.printf("[lights] check %s expired\n", checkName_);
      checkChannel_ = -1;
      checkName_[0] = '\0';
      writeAll();
    } else {
      if (nowMs - checkPhaseMs_ >= LIGHT_CHECK_BLINK_MS) {
        checkPhaseMs_ = nowMs + (nowMs - checkPhaseMs_ - LIGHT_CHECK_BLINK_MS);
        checkLit_ = !checkLit_;
        writeChannel(static_cast<uint8_t>(checkChannel_), checkLit_);
      }
      return;
    }
  }

  if (moving != moving_) {
    moving_ = moving;
    // Dark while the wheels turn, lit the moment they stop. The operator's wording:
    // "normalnie swieca, a jak robot jedzie to gasna".
    stop_ = !moving;
    writeChannel(LIGHT_STOP_CHANNEL, stop_);
  }

  // The chip is checked on a slow beat, not trusted: a PCA9685 that loses its supply
  // for a moment comes back asleep with every output dark, and the beacon is the only
  // light that survives that because it rewrites itself while it blinks. A lamp
  // written once at boot does not - measured 2026-12-06: the position lamps and the
  // headlights read full on in the registers this firmware had written, and were dark
  // on the rover. Re-asserting the four of them costs four bus reads a second.
  if (nowMs - checkMs_ < LIGHT_REFRESH_MS) return;
  checkMs_ = nowMs;
  for (uint8_t i = 0; i < kLampCount; ++i) {
    uint8_t regs[4] = {0, 0, 0, 0};
    if (!pca9685().readChannelRegs(kLamps[i].channel, regs)) continue;
    snprintf(g_regs[i], sizeof(g_regs[i]), "%02X%02X%02X%02X", regs[0], regs[1], regs[2], regs[3]);
    const bool on = wanted(kLamps[i].channel);
    const bool chipOn = (regs[1] & 0x10) != 0;   // LEDn_ON_H bit 4 = full on
    if (on == chipOn) continue;
    rewrites_ += 1;
    // What the channel held when it was wrong. All four bytes zero is a reset; the
    // full-off bit is somebody switching it off; anything else is a pulse that came
    // through the servo path.
    const bool allZero = regs[0] == 0 && regs[1] == 0 && regs[2] == 0 && regs[3] == 0;
    const bool fullOff = regs[3] == 0x10;
    if (allZero) {
      lostReset_ += 1;
      // All four registers zero is the whole chip losing its file, not this channel
      // being switched off: the sleep bit and the prescaler went too, so rebuild it
      // and let every owner re-assert from scratch. Measured on this rover on
      // 2026-12-06: thirty times in one session while six servos worked and the arm
      // rail dipped to 4.71 V with 1.44 A peaks.
      if (!rebuilding_) {
        rebuilding_ = true;
        if (pca9685().recover()) recoveries_ += 1;
        rebuilding_ = false;
      }
    } else if (fullOff) {
      lostOff_ += 1;
    } else {
      lostPwm_ += 1;
    }
    snprintf(lastFix_, sizeof(lastFix_), "%s", kLamps[i].name);
    snprintf(lastFixReg_, sizeof(lastFixReg_), "%s", g_regs[i]);
    lastFixMs_ = nowMs;
    if (rewrites_ <= 3 || rewrites_ % 60 == 0) {
      Serial.printf("[lights] %s was %s in the chip, putting it back %s (%u: reset %u off %u pwm %u)\n",
                    kLamps[i].name, g_regs[i], on ? "on" : "off",
                    static_cast<unsigned>(rewrites_), static_cast<unsigned>(lostReset_),
                    static_cast<unsigned>(lostOff_), static_cast<unsigned>(lostPwm_));
    }
    writeChannel(kLamps[i].channel, on);
  }
}

bool Lights::wanted(uint8_t channel) const {
  switch (channel) {
    case LIGHT_POSITION_A_CHANNEL:
    case LIGHT_POSITION_B_CHANNEL: return position_;
    case LIGHT_STOP_CHANNEL: return stop_;
    case LIGHT_HEAD_CHANNEL: return head_;
    default: return false;
  }
}

void Lights::writeAll() {
  setPosition(position_);
  writeChannel(LIGHT_STOP_CHANNEL, stop_);
  writeChannel(LIGHT_HEAD_CHANNEL, head_);
}

bool Lights::check(const char* which, uint32_t nowMs) {
  if (which == nullptr || which[0] == '\0' || strcmp(which, "off") == 0) {
    if (checkChannel_ >= 0) {
      Serial.printf("[lights] check %s done\n", checkName_);
    }
    checkChannel_ = -1;
    checkName_[0] = '\0';
    checkUntilMs_ = 0;
    writeAll();
    return true;
  }
  int8_t channel = -1;
  for (uint8_t i = 0; i < kLampCount; ++i) {
    if (strcmp(which, kLamps[i].name) == 0) channel = static_cast<int8_t>(kLamps[i].channel);
  }
  if (channel < 0) return false;
  checkChannel_ = channel;
  snprintf(checkName_, sizeof(checkName_), "%s", which);
  checkLit_ = false;
  checkPhaseMs_ = nowMs;
  checkUntilMs_ = nowMs + LIGHT_CHECK_MS;
  Serial.printf("[lights] check: blinking %s on channel %d for %lu s\n", checkName_,
                static_cast<int>(channel), static_cast<unsigned long>(LIGHT_CHECK_MS / 1000UL));
  return true;
}

void Lights::fillJson(JsonObject out) const {
  out["position"] = position_;
  out["stop"] = stop_;
  out["head"] = head_;
  out["moving"] = moving_;
  out["ok"] = ok_;
  out["rewrites"] = rewrites_;
  out["lost"] = String(lostReset_) + "/" + lostOff_ + "/" + lostPwm_;
  out["lostReset"] = lostReset_;
  out["lostOff"] = lostOff_;
  out["lostPwm"] = lostPwm_;
  out["recoveries"] = recoveries_;
  if (lastFix_[0] != '\0') {
    JsonObject last = out["lastFix"].to<JsonObject>();
    last["lamp"] = lastFix_;
    last["reg"] = lastFixReg_;
    last["ageMs"] = millis() - lastFixMs_;
  }
  if (checkChannel_ >= 0) out["check"] = checkName_;
  JsonObject regs = out["reg"].to<JsonObject>();
  for (uint8_t i = 0; i < kLampCount; ++i) {
    regs[kLamps[i].name] = g_regs[i];
  }
}
