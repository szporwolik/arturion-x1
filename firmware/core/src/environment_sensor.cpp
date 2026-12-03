#include "environment_sensor.h"

#include "config.h"
#include "i2c_bus.h"

namespace {

const uint8_t kAht20Address = 0x38;
const uint8_t kBmp280Addresses[] = {0x76, 0x77};
const uint8_t kBmp280IdRegister = 0xD0;
const uint8_t kBmp280Id = 0x58;

// The AHT20 answers 80 ms after the trigger; the BMP280 converts in the
// background and only has to be read. Two seconds is plenty for a room.
const uint32_t kPollPeriodMs = 2000UL;
const uint32_t kAht20WaitMs = 80UL;

}  // namespace

void EnvironmentSensor::begin() {
  I2cBus& bus = i2cBus();

  // AHT20: present if it acknowledges and reports itself as calibrated. The
  // calibration bit is what the datasheet asks to be awaited before the first
  // real measurement; if it is clear, the sensor is told to calibrate.
  if (bus.ping(kAht20Address)) {
    uint8_t status = 0;
    if (bus.readRegisters(kAht20Address, 0x71, &status, 1)) {
      aht20_ = true;
      if (!(status & 0x08)) {
        const uint8_t init[] = {0x08, 0x00};
        bus.writeRegisters(kAht20Address, 0xBE, init, sizeof(init));
      }
      Serial.printf("[env] aht20 at 0x%02X, status 0x%02X\n", kAht20Address, status);
    }
  }

  // BMP280: two possible addresses, and the chip has to say 0x58 - a BME280
  // (0x60) answers the same registers but its humidity needs a different driver.
  for (uint8_t address : kBmp280Addresses) {
    uint8_t id = 0;
    if (!bus.readRegisters(address, kBmp280IdRegister, &id, 1)) continue;
    if (id != kBmp280Id) {
      Serial.printf("[env] 0x%02X answered as 0x%02X, not a bmp280\n", address, id);
      continue;
    }
    bmp280_ = true;
    bmpAddress_ = address;
    break;
  }

  if (bmp280_) {
    uint8_t raw[24] = {0};
    if (bus.readRegisters(bmpAddress_, 0x88, raw, sizeof(raw))) {
      calib_.t1 = static_cast<uint16_t>(raw[0] | (raw[1] << 8));
      calib_.t2 = static_cast<int16_t>(raw[2] | (raw[3] << 8));
      calib_.t3 = static_cast<int16_t>(raw[4] | (raw[5] << 8));
      calib_.p1 = static_cast<uint16_t>(raw[6] | (raw[7] << 8));
      calib_.p2 = static_cast<int16_t>(raw[8] | (raw[9] << 8));
      calib_.p3 = static_cast<int16_t>(raw[10] | (raw[11] << 8));
      calib_.p4 = static_cast<int16_t>(raw[12] | (raw[13] << 8));
      calib_.p5 = static_cast<int16_t>(raw[14] | (raw[15] << 8));
      calib_.p6 = static_cast<int16_t>(raw[16] | (raw[17] << 8));
      calib_.p7 = static_cast<int16_t>(raw[18] | (raw[19] << 8));
      calib_.p8 = static_cast<int16_t>(raw[20] | (raw[21] << 8));
      calib_.p9 = static_cast<int16_t>(raw[22] | (raw[23] << 8));
    } else {
      bmp280_ = false;
    }
  }

  if (bmp280_) {
    // Standby 0.5 s, no IIR filter; then 2x pressure, 2x temperature, normal mode.
    bus.writeRegister(bmpAddress_, 0xF5, 0x00);
    bus.writeRegister(bmpAddress_, 0xF4, 0x93);
    Serial.printf("[env] bmp280 at 0x%02X, t1=%u p1=%u\n", bmpAddress_,
                  calib_.t1, calib_.p1);
  }

  if (!present()) Serial.println("[env] no aht20/bmp280 on the bus, card stays hidden");
  lastPollMs_ = 0;
}

void EnvironmentSensor::poll(uint32_t nowMs) {
  if (!present()) return;

  if (ahtPending_) {
    if (nowMs - ahtReadyMs_ < kAht20WaitMs) return;
    finishAht20(nowMs);
    return;
  }
  if (lastPollMs_ != 0 && nowMs - lastPollMs_ < kPollPeriodMs) return;
  lastPollMs_ = nowMs;

  if (bmp280_) readBmp280(nowMs);
  if (aht20_) startAht20(nowMs);
}

void EnvironmentSensor::startAht20(uint32_t nowMs) {
  const uint8_t trigger[] = {0x33, 0x00};
  if (!i2cBus().writeRegisters(kAht20Address, 0xAC, trigger, sizeof(trigger))) {
    errCount_ += 1;
    return;
  }
  ahtPending_ = true;
  ahtReadyMs_ = nowMs;
}

void EnvironmentSensor::finishAht20(uint32_t nowMs) {
  ahtPending_ = false;
  uint8_t raw[7] = {0};
  if (!i2cBus().readBytes(kAht20Address, raw, sizeof(raw))) {
    errCount_ += 1;
    return;
  }
  // Bit 7 of the status byte means "busy": the answer is not ready yet and this
  // pass simply leaves the previous value in place.
  if (raw[0] & 0x80) {
    errCount_ += 1;
    return;
  }
  const uint32_t humidityRaw = (static_cast<uint32_t>(raw[1]) << 12)
      | (static_cast<uint32_t>(raw[2]) << 4) | (raw[3] >> 4);
  const uint32_t tempRaw = ((static_cast<uint32_t>(raw[3]) & 0x0F) << 16)
      | (static_cast<uint32_t>(raw[4]) << 8) | raw[5];
  humidityPct_ = (static_cast<float>(humidityRaw) * 100.0f) / 1048576.0f;
  // The AHT20 is the better thermometer of the two when it is present: its
  // temperature is measured on the same die as the humidity, so the pair on the
  // card comes from one sensor instead of two, and the BMP280 keeps the pressure
  // job it is good at.
  temperatureC_ = (static_cast<float>(tempRaw) * 200.0f) / 1048576.0f - 50.0f;
  lastOkMs_ = nowMs;
  okCount_ += 1;
}

void EnvironmentSensor::readBmp280(uint32_t nowMs) {
  uint8_t raw[6] = {0};
  if (!i2cBus().readRegisters(bmpAddress_, 0xF7, raw, sizeof(raw))) {
    errCount_ += 1;
    return;
  }
  const int32_t rawPress = (static_cast<int32_t>(raw[0]) << 12)
      | (static_cast<int32_t>(raw[1]) << 4) | (raw[2] >> 4);
  const int32_t rawTemp = (static_cast<int32_t>(raw[3]) << 12)
      | (static_cast<int32_t>(raw[4]) << 4) | (raw[5] >> 4);
  if (rawPress == 0x80000 || rawTemp == 0x80000) {
    // The chip reports "no measurement" with this pattern right after a mode
    // change; it is not an error worth counting.
    return;
  }
  if (!bmp280Compensate(rawTemp, rawPress)) {
    errCount_ += 1;
    return;
  }
  // t_fine is not degrees: the BMP280 dataset divides it by 5120 for the
  // temperature (the BME280's identical-looking variable is divided by 100).
  const float temp = tempFine_ / 5120.0f;
  pressureHpa_ = pressurePa_ / 100.0f;
  // Humidity comes from the AHT20; when it is absent the BMP280 is the only
  // thermometer there is.
  if (!aht20_) temperatureC_ = temp;
  lastOkMs_ = nowMs;
  okCount_ += 1;
}

// Bosch's own float compensation, straight from the BMP280 datasheet. Kept in
// floating point because the rover has no reason to save the microseconds the
// fixed-point version trades for integer overflow traps.
bool EnvironmentSensor::bmp280Compensate(int32_t rawTemp, int32_t rawPress) {
  if (calib_.t1 == 0 || calib_.p1 == 0) return false;

  const float t1 = calib_.t1, t2 = calib_.t2, t3 = calib_.t3;
  float var1 = (static_cast<float>(rawTemp) / 16384.0f - t1 / 1024.0f) * t2;
  float var2 = (static_cast<float>(rawTemp) / 131072.0f - t1 / 8192.0f);
  var2 = var2 * var2 * t3;
  tempFine_ = var1 + var2;

  const float p1 = calib_.p1, p2 = calib_.p2, p3 = calib_.p3, p4 = calib_.p4;
  const float p5 = calib_.p5, p6 = calib_.p6, p7 = calib_.p7, p8 = calib_.p8;
  const float p9 = calib_.p9;
  float v1 = tempFine_ / 2.0f - 64000.0f;
  float v2 = v1 * v1 * p6 / 32768.0f;
  v2 = v2 + v1 * p5 * 2.0f;
  v2 = v2 / 4.0f + p4 * 65536.0f;
  v1 = (p3 * v1 * v1 / 524288.0f + p2 * v1) / 524288.0f;
  v1 = (1.0f + v1 / 32768.0f) * p1;
  if (v1 == 0.0f) return false;   // a broken p1 would divide by zero
  float p = 1048576.0f - static_cast<float>(rawPress);
  p = (p - v2 / 4096.0f) * 6250.0f / v1;
  v1 = p9 * p * p / 2147483648.0f;
  v2 = p * p8 / 32768.0f;
  p = p + (v1 + v2 + p7) / 16.0f;
  pressurePa_ = p;
  return pressurePa_ > 30000.0f && pressurePa_ < 110000.0f;
}

uint32_t EnvironmentSensor::ageMs(uint32_t nowMs) const {
  if (lastOkMs_ == 0) return UINT32_MAX;
  return nowMs - lastOkMs_;
}

void EnvironmentSensor::fillJson(JsonObject out, uint32_t nowMs) const {
  out["present"] = present();
  out["aht20"] = aht20_;
  out["bmp280"] = bmp280_;
  // A sensor that never answered in this boot has nothing to say: the fields
  // are null, never a zero, so the panel cannot mistake "no data" for a value.
  if (!isnan(temperatureC_)) out["tempC"] = roundf(temperatureC_ * 10.0f) / 10.0f;
  else out["tempC"] = nullptr;
  if (aht20_ && !isnan(humidityPct_)) out["humPct"] = roundf(humidityPct_ * 10.0f) / 10.0f;
  else out["humPct"] = nullptr;
  if (bmp280_ && !isnan(pressureHpa_)) out["hPa"] = roundf(pressureHpa_ * 10.0f) / 10.0f;
  else out["hPa"] = nullptr;
  const uint32_t age = ageMs(nowMs);
  out["ageMs"] = age == UINT32_MAX ? 0 : static_cast<uint32_t>(age);
  out["ok"] = okCount_;
  out["err"] = errCount_;
}
