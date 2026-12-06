#include "ina219.h"

#include "config.h"
#include "i2c_bus.h"

namespace {

// Register map (INA219 datasheet, section 5).
const uint8_t REG_CONFIG = 0x00;
const uint8_t REG_SHUNT = 0x01;
const uint8_t REG_BUS = 0x02;
const uint8_t REG_POWER = 0x03;
const uint8_t REG_CURRENT = 0x04;
const uint8_t REG_CALIBRATION = 0x05;

// Calibration for a 0.1 ohm shunt:
//   current_lsb = 100 uA  ->  calibration = 0.04096 / (lsb * R) = 4096
//   power_lsb   = 20 * current_lsb = 2 mW
// With the PGA at /8 (+-320 mV) that tops out at 3.2 A, which is the widest
// window this shunt allows. 3.2 A is where the measurement stops, not a
// continuous rating of the module or of anything attached to it.
const float CURRENT_LSB_MA = 0.1f;
const float POWER_LSB_MW = 2.0f;
const uint16_t CALIBRATION = 4096;
// BRNG = 16 V, PGA = /8, 4-sample averaging on both channels, continuous.
const uint16_t CONFIG_VALUE = 0x199F;
const uint16_t BUS_OVF = 0x0001;
const uint16_t CURRENT_CLAMPED = 0x7FFF;

}  // namespace

void Ina219::begin(uint8_t address, const char* name) {
  address_ = address;
  name_ = name;
  present_ = false;
  configured_ = false;
  valid_ = false;
  nextPollMs_ = 0;
  nextProbeMs_ = 0;
  lastGoodMs_ = 0;
  lastSampleMs_ = 0;
}

float Ina219::fullScaleMa() { return CURRENT_LSB_MA * 32767.0f; }

uint32_t Ina219::ageMs(uint32_t nowMs) const {
  if (lastGoodMs_ == 0) return UINT32_MAX;
  return nowMs - lastGoodMs_;
}

Ina219::Status Ina219::status(uint32_t nowMs, uint32_t staleMs) const {
  if (!present_) return Status::Offline;
  if (lastGoodMs_ == 0 || nowMs - lastGoodMs_ > staleMs) return Status::Stale;
  return Status::Ok;
}

void Ina219::resetEnergy() {
  chargeMah_ = 0.0f;
  energyWh_ = 0.0f;
}

bool Ina219::writeWord(uint8_t reg, uint16_t value) {
  // Big endian on the wire, like every INA219 register pair.
  const uint8_t payload[2] = {static_cast<uint8_t>(value >> 8),
                              static_cast<uint8_t>(value & 0xFF)};
  return i2cBus().writeRegisters(address_, reg, payload, sizeof(payload));
}

bool Ina219::readWord(uint8_t reg, uint16_t* value) {
  uint8_t raw[2] = {0, 0};
  if (!i2cBus().readRegisters(address_, reg, raw, sizeof(raw))) return false;
  *value = static_cast<uint16_t>((raw[0] << 8) | raw[1]);
  return true;
}

bool Ina219::configure(uint32_t nowMs) {
  if (!i2cBus().ping(address_)) {
    configured_ = false;
    return false;
  }
  if (!writeWord(REG_CALIBRATION, CALIBRATION)) {
    configured_ = false;
    return false;
  }
  if (!writeWord(REG_CONFIG, CONFIG_VALUE)) {
    configured_ = false;
    return false;
  }
  configured_ = true;
  // The first conversion after a reconfiguration is worth waiting for: with
  // 4-sample averaging the chip needs about 2 ms, and asking sooner returns
  // the previous (possibly zeroed) result.
  nextPollMs_ = nowMs + 5;
  return true;
}

bool Ina219::poll(uint32_t nowMs) {
  if (!configured_) {
    if (static_cast<int32_t>(nowMs - nextProbeMs_) < 0) return false;
    nextProbeMs_ = nowMs + POWER_RETRY_PERIOD_MS;
    if (!configure(nowMs)) {
      present_ = false;
      valid_ = false;
      return false;
    }
    present_ = true;
  }

  if (static_cast<int32_t>(nowMs - nextPollMs_) < 0) return false;
  nextPollMs_ = nowMs + POWER_SAMPLE_PERIOD_MS;
  return readSample(nowMs);
}

bool Ina219::readSample(uint32_t nowMs) {
  uint16_t rawShunt = 0;
  uint16_t rawBus = 0;
  uint16_t rawCurrent = 0;
  uint16_t rawPower = 0;

  // One register after another: four short transfers, each bounded by the bus
  // timeout, so a device that disappears mid-read costs microseconds.
  if (!readWord(REG_BUS, &rawBus) || !readWord(REG_SHUNT, &rawShunt) ||
      !readWord(REG_CURRENT, &rawCurrent) || !readWord(REG_POWER, &rawPower)) {
    errors_ += 1;
    consecutiveFailures_ += 1;
    if (consecutiveFailures_ >= 3) {
      // Three misses in a row is a device that is gone, not a glitch: stop
      // reporting its last numbers as if they were live, and start probing.
      present_ = false;
      configured_ = false;
      valid_ = false;
      nextProbeMs_ = nowMs + POWER_RETRY_PERIOD_MS;
    }
    return false;
  }
  consecutiveFailures_ = 0;
  present_ = true;

  if (rawBus & BUS_OVF) {
    overflows_ += 1;
    invalidReads_ += 1;
    valid_ = false;
    return false;
  }

  const float busV = static_cast<float>(rawBus >> 3) * 0.004f;
  const float shuntMv = static_cast<float>(static_cast<int16_t>(rawShunt)) * 0.01f;
  const int16_t currentRaw = static_cast<int16_t>(rawCurrent);
  const float currentMa = static_cast<float>(currentRaw) * CURRENT_LSB_MA;
  const float powerMw = static_cast<float>(rawPower) * POWER_LSB_MW;

  // A reading pinned at full scale means the real current is above what this
  // shunt and gain can resolve; it is not a number worth integrating.
  if (currentRaw >= static_cast<int16_t>(CURRENT_CLAMPED) ||
      currentRaw <= -static_cast<int16_t>(CURRENT_CLAMPED)) {
    overflows_ += 1;
    invalidReads_ += 1;
    valid_ = false;
    return false;
  }

  const uint32_t dt = lastSampleMs_ ? nowMs - lastSampleMs_ : 0;
  lastSampleMs_ = nowMs;

  busV_ = busV;
  shuntMv_ = shuntMv;
  currentMa_ = currentMa;
  powerMw_ = powerMw;
  valid_ = true;
  lastGoodMs_ = nowMs;

  const float magnitude = fabsf(currentMa);
  if (magnitude > peakMa_) peakMa_ = magnitude;
  // The lowest bus voltage since boot, the twin of the peak current: a lamp that
  // flickers with the arm is either being rewritten or being starved, and this is
  // the number that says which.
  if (!hasMin_ || busV_ < minV_) {
    minV_ = busV_;
    hasMin_ = true;
  }

  // Integrate only over a sane interval: after a long stall the elapsed time
  // says nothing about what the load was doing in between.
  if (dt > 0 && dt <= 2000) {
    const float hours = static_cast<float>(dt) / 3600000.0f;
    const float amps = currentMa / 1000.0f;
    chargeMah_ += amps * 1000.0f * hours;
    energyWh_ += busV * amps * hours;
  }
  return true;
}
