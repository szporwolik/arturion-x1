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

void Lights::loop(bool moving) {
  if (moving == moving_) return;
  moving_ = moving;
  // Dark while the wheels turn, lit the moment they stop. The operator's wording:
  // "normalnie swieca, a jak robot jedzie to gasna".
  stop_ = !moving;
  writeChannel(LIGHT_STOP_CHANNEL, stop_);
}

void Lights::fillJson(JsonObject out) const {
  out["position"] = position_;
  out["stop"] = stop_;
  out["head"] = head_;
  out["moving"] = moving_;
  out["ok"] = ok_;
  JsonObject regs = out["reg"].to<JsonObject>();
  for (uint8_t i = 0; i < kLampCount; ++i) {
    regs[kLamps[i].name] = g_regs[i];
  }
}
