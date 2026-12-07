// A host test for the optional AHT20 + BMP280 module (firmware/core/src/environment_sensor.cpp).
//
// Two chips on one board, each with its own life. The bug this replaces (found
// 2026-12-07): both kept a single "last good reading" timestamp, so a BMP280 that
// still answered made a silent AHT20 look current - and a chip that had stopped
// answering kept publishing its last number as if it were a new measurement. On a
// rover that runs for days that is a chart of the past drawn as the present.
//
// The I2C bus is scripted here rather than linked: this file supplies the I2cBus
// methods the sensor calls, so one chip can be made to answer while the other
// fails, which no real module can be asked to do on cue. The BMP280 numbers are
// the datasheet's own worked example, so the compensation is checked against Bosch
// and not against itself.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <ArduinoJson.h>

#include "environment_sensor.h"
#include "i2c_bus.h"

static int g_failures = 0;

// The firmware logs to Serial; nothing here reads it, but the symbol has to exist.
StubSerial Serial;

static void check(bool ok, const char *what) {
  std::printf("%s  %s\n", ok ? "  ok  " : "FAIL  ", what);
  if (!ok) g_failures += 1;
}

// ------------------------------------------------------------- the scripted bus

namespace {

const uint8_t kAht = 0x38;
const uint8_t kBmp = 0x76;

struct FakeModule {
  bool ahtFitted = true;
  bool bmpFitted = true;
  bool ahtFailing = false;    // the chip is there but answers no more
  bool bmpFailing = false;
  uint8_t ahtStatus = 0x18;   // calibrated, not busy
  uint32_t ahtHumidity = 419430;   // 20 bits -> 40.0 %
  uint32_t ahtTemp = 370000;       // 20 bits -> 20.57 C
  bool ahtPending = false;
  uint8_t calib[24] = {0};    // BMP280 coefficients, 0x88..0x9F
  int32_t adcP = 415148;      // datasheet example -> 100653 Pa
  int32_t adcT = 519888;      // datasheet example -> 25.08 C
};

FakeModule g_module;

void putU16(uint8_t *at, uint16_t value) {
  at[0] = static_cast<uint8_t>(value & 0xFF);
  at[1] = static_cast<uint8_t>(value >> 8);
}

void putS16(uint8_t *at, int16_t value) { putU16(at, static_cast<uint16_t>(value)); }

void buildCalibration() {
  putU16(g_module.calib + 0, 27504);    // dig_T1
  putS16(g_module.calib + 2, 26435);    // dig_T2
  putS16(g_module.calib + 4, -1000);    // dig_T3
  putU16(g_module.calib + 6, 36477);    // dig_P1
  putS16(g_module.calib + 8, -10685);   // dig_P2
  putS16(g_module.calib + 10, 3024);    // dig_P3
  putS16(g_module.calib + 12, 2855);    // dig_P4
  putS16(g_module.calib + 14, 140);     // dig_P5
  putS16(g_module.calib + 16, -7);      // dig_P6
  putS16(g_module.calib + 18, 15500);   // dig_P7
  putS16(g_module.calib + 20, -14600);  // dig_P8
  putS16(g_module.calib + 22, 6000);    // dig_P9
}

// The driver reads 0xF7..0xFC as two 20-bit values, so the test writes them the
// same way round.
void buildMeasurement(uint8_t *raw) {
  const int32_t p = g_module.adcP;
  const int32_t t = g_module.adcT;
  raw[0] = static_cast<uint8_t>(p >> 12);
  raw[1] = static_cast<uint8_t>(p >> 4);
  raw[2] = static_cast<uint8_t>(p << 4);
  raw[3] = static_cast<uint8_t>(t >> 12);
  raw[4] = static_cast<uint8_t>(t >> 4);
  raw[5] = static_cast<uint8_t>(t << 4);
}

}  // namespace

// The firmware calls i2cBus(); these definitions stand in for i2c_bus.cpp and are
// the only part of the driver that is not the real thing.
I2cBus &i2cBus() {
  static I2cBus bus;
  return bus;
}

bool I2cBus::ping(uint8_t address) {
  if (address == kAht) return g_module.ahtFitted;
  if (address == kBmp) return g_module.bmpFitted;
  return false;
}

bool I2cBus::readRegisters(uint8_t address, uint8_t reg, uint8_t *buffer, size_t length) {
  if (address == kAht) {
    if (!g_module.ahtFitted || g_module.ahtFailing) return false;
    if (reg == 0x71 && length == 1) {
      buffer[0] = g_module.ahtStatus;
      return true;
    }
    return false;
  }
  if (address == kBmp) {
    if (!g_module.bmpFitted || g_module.bmpFailing) return false;
    if (reg == 0xD0 && length == 1) {
      buffer[0] = 0x58;
      return true;
    }
    if (reg == 0x88 && length == 24) {
      std::memcpy(buffer, g_module.calib, 24);
      return true;
    }
    if (reg == 0xF7 && length == 6) {
      buildMeasurement(buffer);
      return true;
    }
  }
  return false;
}

bool I2cBus::readBytes(uint8_t address, uint8_t *buffer, size_t length) {
  if (address != kAht || length != 7) return false;
  if (!g_module.ahtFitted || g_module.ahtFailing || !g_module.ahtPending) return false;
  g_module.ahtPending = false;
  buffer[0] = g_module.ahtStatus;
  buffer[1] = static_cast<uint8_t>(g_module.ahtHumidity >> 12);
  buffer[2] = static_cast<uint8_t>(g_module.ahtHumidity >> 4);
  buffer[3] = static_cast<uint8_t>((g_module.ahtHumidity << 4) | (g_module.ahtTemp >> 16));
  buffer[4] = static_cast<uint8_t>(g_module.ahtTemp >> 8);
  buffer[5] = static_cast<uint8_t>(g_module.ahtTemp);
  buffer[6] = 0;
  return true;
}

bool I2cBus::writeRegister(uint8_t address, uint8_t, uint8_t) {
  if (address == kBmp) return g_module.bmpFitted && !g_module.bmpFailing;
  return false;
}

bool I2cBus::writeRegisters(uint8_t address, uint8_t reg, const uint8_t *, size_t) {
  if (address == kAht && reg == 0xAC) {
    if (!g_module.ahtFitted || g_module.ahtFailing) return false;
    g_module.ahtPending = true;
    return true;
  }
  if (address == kBmp) return g_module.bmpFitted && !g_module.bmpFailing;
  return false;
}

// ------------------------------------------------------------------- the checks

// One poll pass plus the follow-up that collects the AHT20 answer 80 ms later.
static void pollAt(EnvironmentSensor &env, uint32_t nowMs) {
  env.poll(nowMs);
  env.poll(nowMs + 100);
}

static bool near(double a, double b, double tolerance) { return std::fabs(a - b) <= tolerance; }

static bool noData(const EnvironmentSensor &env) {
  return std::isnan(env.temperatureC()) && std::isnan(env.humidityPct())
      && std::isnan(env.pressureHpa());
}

int main() {
  buildCalibration();
  EnvironmentSensor env;
  env.begin();
  check(env.present() && env.hasAht20() && env.hasBmp280(), "both chips are found at boot");

  pollAt(env, 1000);
  check(near(env.temperatureC(), 20.6, 0.1), "temperature comes from the AHT20 (20.6 C)");
  check(near(env.humidityPct(), 40.0, 0.2), "humidity comes from the AHT20 (40.0 %)");
  check(near(env.pressureHpa(), 1006.53, 0.1),
        "pressure comes from the BMP280, as the datasheet example says (1006.5 hPa)");

  JsonDocument doc;
  JsonObject out = doc.to<JsonObject>();
  env.fillJson(out, 1200);
  check(!out["tempC"].isNull() && !out["humPct"].isNull() && !out["hPa"].isNull(),
        "telemetry carries all three while both chips answer");

  // ------------------------------------------ the AHT20 goes quiet, the BMP280 does not
  // The reported failure: the BMP280 kept refreshing the shared timestamp, so a
  // humidity that had not been measured for hours looked as fresh as the pressure.
  g_module.ahtFailing = true;
  for (uint32_t t = 3000; t <= 9000; t += 2000) pollAt(env, t);

  check(std::isnan(env.humidityPct()), "a silent AHT20 publishes no humidity");
  check(near(env.temperatureC(), 25.08, 0.05),
        "the temperature falls back to the BMP280's own (25.1 C)");
  check(near(env.pressureHpa(), 1006.53, 0.1), "the pressure never went missing");

  JsonDocument stale;
  JsonObject staleOut = stale.to<JsonObject>();
  env.fillJson(staleOut, 9000);
  check(staleOut["humPct"].isNull(),
        "telemetry says null for the missing humidity, not an old number");
  check(!staleOut["tempC"].isNull() && !staleOut["hPa"].isNull(),
        "while the fields the BMP280 still feeds stay present");

  g_module.ahtFailing = false;
  pollAt(env, 11000);
  check(near(env.humidityPct(), 40.0, 0.2), "humidity returns when the AHT20 answers again");
  check(near(env.temperatureC(), 20.6, 0.1), "and the AHT20 is the thermometer again");

  // ------------------------------------------- the BMP280 goes quiet, the AHT20 does not
  g_module.bmpFailing = true;
  for (uint32_t t = 13000; t <= 19000; t += 2000) pollAt(env, t);
  check(std::isnan(env.pressureHpa()), "a silent BMP280 publishes no pressure");
  check(near(env.humidityPct(), 40.0, 0.2), "the humidity carries on as normal");
  check(near(env.temperatureC(), 20.6, 0.1), "and so does the temperature");

  // ------------------------------------------------- the whole module stops answering
  const uint32_t lastGood = 19000;
  g_module.ahtFailing = true;
  for (uint32_t t = lastGood + 2000; t <= lastGood + 12000; t += 2000) pollAt(env, t);
  check(noData(env), "a module that stopped answering turns every field to no-data");

  JsonDocument dead;
  JsonObject deadOut = dead.to<JsonObject>();
  env.fillJson(deadOut, lastGood + 12000);
  check(deadOut["tempC"].isNull() && deadOut["humPct"].isNull() && deadOut["hPa"].isNull(),
        "and the panel is told null for all three, so it draws a gap");
  check(deadOut["present"].as<bool>(),
        "the card itself stays: the module is still wired, only quiet");

  g_module.ahtFailing = false;
  g_module.bmpFailing = false;
  pollAt(env, lastGood + 14000);
  check(!noData(env), "recovery is automatic once the chips answer again");

  // ------------------------------------------------ a module with no AHT20 at all
  const FakeModule saved = g_module;
  g_module.ahtFitted = false;
  EnvironmentSensor onlyBmp;
  onlyBmp.begin();
  check(onlyBmp.present() && !onlyBmp.hasAht20() && onlyBmp.hasBmp280(),
        "a board without its AHT20 is still a working module");
  pollAt(onlyBmp, 1000);
  check(std::isnan(onlyBmp.humidityPct()), "with no humidity to give, and none invented");
  check(near(onlyBmp.pressureHpa(), 1006.53, 0.1), "but a real pressure");
  check(near(onlyBmp.temperatureC(), 25.08, 0.05),
        "and the BMP280's temperature, because it is the only thermometer left");
  g_module = saved;

  std::printf("\n%s (%d failure%s)\n", g_failures == 0 ? "PASS" : "FAILED", g_failures,
              g_failures == 1 ? "" : "s");
  return g_failures == 0 ? 0 : 1;
}
