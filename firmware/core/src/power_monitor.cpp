#include "power_monitor.h"

#include <math.h>

#include "i2c_bus.h"

namespace {

const PowerMonitor::Section kSections[3] = {
    PowerMonitor::Section::Drive, PowerMonitor::Section::Arm,
    PowerMonitor::Section::Navcam};

uint8_t indexOf(PowerMonitor::Section section) {
  return static_cast<uint8_t>(section);
}

}  // namespace

const char* PowerMonitor::name(Section section) {
  switch (section) {
    case Section::Drive: return "drive";
    case Section::Arm: return "arm";
    case Section::Navcam: return "navcam";
    default: return "?";
  }
}

const char* PowerMonitor::statusText(const Ina219& device, uint32_t nowMs) {
  switch (device.status(nowMs, POWER_STALE_MS)) {
    case Ina219::Status::Ok: return "ok";
    case Ina219::Status::Stale: return "stale";
    default: return "offline";
  }
}

void PowerMonitor::begin() {
  devices_[0].begin(INA219_ADDR_DRIVE, "drive");
  devices_[1].begin(INA219_ADDR_ARM, "arm");
  devices_[2].begin(INA219_ADDR_NAVCAM, "navcam");

  limits_[0].tripMa = POWER_TRIP_DRIVE_MA;
  limits_[1].tripMa = POWER_TRIP_ARM_MA;
  limits_[2].tripMa = POWER_TRIP_NAVCAM_MA;
  for (Limits& limit : limits_) {
    limit.warnMa = static_cast<uint16_t>(limit.tripMa * POWER_WARN_FRACTION);
  }

  // Probe once here, before anything reads the health mask: without this the
  // boot log announced "MISSING 0x41 0x44 0x45 - drive refused" on every start
  // (2026-12-03, three reboots in a row) and the panel's CHECK ENGINE appeared
  // for the first three seconds, because `present_` only becomes true inside the
  // first poll() of the loop.
  const uint32_t nowMs = millis();
  for (Ina219& device : devices_) device.poll(nowMs);
}

Ina219& PowerMonitor::device(Section section) { return devices_[indexOf(section)]; }
const Ina219& PowerMonitor::device(Section section) const {
  return devices_[indexOf(section)];
}
PowerMonitor::Limits& PowerMonitor::limits(Section section) {
  return limits_[indexOf(section)];
}
const PowerMonitor::Limits& PowerMonitor::limits(Section section) const {
  return limits_[indexOf(section)];
}
const PowerMonitor::Alarm& PowerMonitor::alarm(Section section) const {
  return alarms_[indexOf(section)];
}

void PowerMonitor::poll(uint32_t nowMs) {
  for (Ina219& device : devices_) device.poll(nowMs);
  evaluate(nowMs);
}

uint8_t PowerMonitor::missingMask() const {
  uint8_t mask = 0;
  for (uint8_t i = 0; i < static_cast<uint8_t>(Section::Count); i += 1) {
    if (!devices_[i].present()) mask |= static_cast<uint8_t>(1U << i);
  }
  return mask;
}

String PowerMonitor::missingList() const {
  String out;
  for (uint8_t i = 0; i < static_cast<uint8_t>(Section::Count); i += 1) {
    if (devices_[i].present()) continue;
    if (out.length()) out += ' ';
    char item[8];
    snprintf(item, sizeof(item), "0x%02X", devices_[i].address());
    out += item;
  }
  return out;
}

void PowerMonitor::blank(Section section, uint32_t nowMs) {
  const uint8_t i = indexOf(section);
  blanks_[i].start(nowMs, limits_[i].blankMs);
  overSinceMs_[i] = 0;
}

bool PowerMonitor::blanked(Section section, uint32_t nowMs) const {
  return blanks_[indexOf(section)].running(nowMs);
}

bool PowerMonitor::protectionActive(Section section, uint32_t nowMs) const {
  const uint8_t i = indexOf(section);
  if (limits_[i].tripMa == 0) return false;
  return devices_[i].status(nowMs, POWER_STALE_MS) == Ina219::Status::Ok;
}

void PowerMonitor::evaluate(uint32_t nowMs) {
  // The battery question is asked of the worst rail that is actually reporting.
  // One INA219 per circuit means three opinions about the same pack, and the
  // lowest one is the one with the least headroom left.
  bool anyValid = false;
  float worstMv = 0.0f;
  for (uint8_t i = 0; i < 3; i += 1) {
    if (devices_[i].status(nowMs, POWER_STALE_MS) != Ina219::Status::Ok) continue;
    const float mv = devices_[i].busVoltage() * 1000.0f;
    if (!anyValid || mv < worstMv) worstMv = mv;
    anyValid = true;
  }
  battery_.update(nowMs, worstMv, anyValid);

  for (uint8_t i = 0; i < 3; i += 1) {
    Alarm& alarm = alarms_[i];
    if (alarm.active) continue;  // latched until the operator resets it

    const Ina219& device = devices_[i];
    const Limits& limit = limits_[i];
    if (limit.tripMa == 0) continue;
    if (device.status(nowMs, POWER_STALE_MS) != Ina219::Status::Ok) {
      // A missing or stale reading is not an overload, and must not latch one:
      // the status pill already says the number is not live.
      overSinceMs_[i] = 0;
      continue;
    }
    if (blanked(static_cast<Section>(i), nowMs)) continue;

    const float current = fabsf(device.currentMa());
    if (current < static_cast<float>(limit.tripMa)) {
      overSinceMs_[i] = 0;
      continue;
    }
    if (overSinceMs_[i] == 0) overSinceMs_[i] = nowMs;
    if (nowMs - overSinceMs_[i] >= limit.tripMs) {
      alarm.active = true;
      alarm.ms = nowMs;
      alarm.peakMa = static_cast<uint16_t>(lroundf(device.peakMa()));
      snprintf(alarm.reason, sizeof(alarm.reason), "overcurrent %umA > %umA",
               static_cast<unsigned>(lroundf(current)),
               static_cast<unsigned>(limit.tripMa));
      overSinceMs_[i] = 0;
      Serial.printf("[power] %s alarm: %s\n", name(static_cast<Section>(i)),
                    alarm.reason);
    }
  }
}

bool PowerMonitor::resetAlarm(Section section) {
  const uint8_t i = indexOf(section);
  alarms_[i].active = false;
  alarms_[i].reason[0] = '\0';
  alarms_[i].peakMa = 0;
  alarms_[i].ms = 0;
  overSinceMs_[i] = 0;
  return true;
}

bool PowerMonitor::resetPeak(Section section) {
  const uint8_t i = indexOf(section);
  if (!devices_[i].present()) return false;
  devices_[i].resetPeak();
  return true;
}

bool PowerMonitor::resetEnergy(Section section) {
  const uint8_t i = indexOf(section);
  if (!devices_[i].present()) return false;
  devices_[i].resetEnergy();
  return true;
}

void PowerMonitor::resetAllPeaks() {
  for (Ina219& device : devices_) device.resetPeak();
}

void PowerMonitor::resetAllEnergy() {
  for (Ina219& device : devices_) device.resetEnergy();
}

void PowerMonitor::resetAllAlarms() {
  for (uint8_t i = 0; i < 3; i += 1) resetAlarm(static_cast<Section>(i));
}

void PowerMonitor::fillJson(JsonObject root, uint32_t nowMs) const {
  for (Section section : kSections) {
    const uint8_t i = indexOf(section);
    const Ina219& device = devices_[i];
    const Limits& limit = limits_[i];
    const Alarm& alarm = alarms_[i];
    const bool live = device.status(nowMs, POWER_STALE_MS) == Ina219::Status::Ok;

    JsonObject out = root[name(section)].to<JsonObject>();
    out["status"] = statusText(device, nowMs);
    out["present"] = device.present();
    out["valid"] = live;
    // Numbers are only sent while they mean something; a section that is not
    // answering reports null so the panel shows a dash and never a stale value
    // dressed up as live.
    if (live) {
      out["mv"] = lroundf(device.busVoltage() * 1000.0f);
      out["minMv"] = isnan(device.minV()) ? 0 : lroundf(device.minV() * 1000.0f);
      out["ma"] = lroundf(device.currentMa());
      out["mw"] = lroundf(device.powerMw());
      out["shunt"] = lroundf(device.shuntMillivolts() * 100.0f) / 100.0f;
    } else {
      out["mv"] = nullptr;
      out["ma"] = nullptr;
      out["mw"] = nullptr;
      out["shunt"] = nullptr;
    }
    out["peakMa"] = lroundf(device.peakMa());
    out["mah"] = lroundf(device.chargeMah() * 10.0f) / 10.0f;
    out["wh"] = lroundf(device.energyWh() * 1000.0f) / 1000.0f;
    out["ageMs"] = device.lastGoodMs() ? static_cast<uint32_t>(nowMs - device.lastGoodMs())
                                       : 0;
    out["err"] = device.errors();
    out["bad"] = device.invalidReads();
    out["ovf"] = device.overflows();

    JsonObject l = out["limit"].to<JsonObject>();
    l["warnMa"] = limit.warnMa;
    l["tripMa"] = limit.tripMa;
    l["tripMs"] = limit.tripMs;
    l["rangeMa"] = lroundf(Ina219::fullScaleMa());
    // A blanked inrush window is the one honest reason the threshold is not being
    // judged right now, so it is reported rather than left to be guessed at. `active`
    // is the answer to "is this threshold being watched at all".
    const bool inrush = blanked(section, nowMs);
    l["blank"] = inrush;
    l["active"] = protectionActive(section, nowMs) && !inrush;

    JsonObject a = out["alarm"].to<JsonObject>();
    a["active"] = alarm.active;
    a["reason"] = alarm.reason;
    a["peakMa"] = alarm.peakMa;
    a["ms"] = alarm.ms;
  }

  // One verdict for the whole pack, next to the three sections it is made of: the
  // panel draws its BAT plate from this, and the buzzer chirps because of it.
  JsonObject battery = root["battery"].to<JsonObject>();
  battery_.fillJson(battery, nowMs);

  JsonObject bus = root["bus"].to<JsonObject>();
  bus["devices"] = static_cast<uint32_t>(i2cBus().transfers());
  bus["errors"] = static_cast<uint32_t>(i2cBus().failures());
  bus["timeouts"] = static_cast<uint32_t>(i2cBus().timeouts());
}
