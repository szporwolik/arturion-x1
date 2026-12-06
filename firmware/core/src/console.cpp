#include "console.h"

#include <math.h>
#include <string.h>

#include "config.h"
#include "arm.h"
#include "i2c_bus.h"
#include "net_wifi.h"
#include "pca9685.h"
#include "power_monitor.h"
#include "range_sensor.h"

// The power monitor lives in main.cpp; the console only reads it.
namespace {

const size_t kLineMax = 64;
char g_line[kLineMax];
size_t g_length = 0;

float armMilliAmps() {
  const Ina219& arm = g_power.device(PowerMonitor::Section::Arm);
  return arm.valid() ? arm.currentMa() : -1000.0f;
}

void printHelp() {
  Serial.println("[con] bench console commands:");
  Serial.println("[con]   help                      this text");
  Serial.println("[con]   stat                      uptime, link, heap, driver, currents");
  Serial.println("[con]   scan                      I2C scan");
  Serial.println("[con]   servo <id> <us>           raw pulse inside that channel's window");
  Serial.println("[con]                             (a pulse outside the window is refused, nothing moves)");
  Serial.println("[con]   pct <id> <0..100>         percent of that channel's window");
  Serial.println("[con]   deg <id> <0..180>         the same, in the joint's own degrees");
  Serial.println("[con]   win                       show all six windows");
  Serial.println("[con]   win <id> <minUs> <maxUs>  set one window, e.g. win 0 600 2400");
  Serial.println("[con]   off                       stop pulses on every channel");
  Serial.println("[con]   off <id>                  stop pulses on one joint");
  Serial.println("[con]   sb <id> <from> <to> <step> <dwellMs>");
  Serial.println("[con]                             step one joint, print the arm current per step");
  Serial.println("[con]   arm <x> <y>               reach for x mm forward, y mm up (shoulder+elbow)");
  Serial.println("[con]   where                     the point the arm is at right now");
  Serial.println("[con]   same <src> <dst>          put one channel where another one is right now");
}

void printWindows() {
  // Printed by joint, with the channel it actually lives on: the panel and the console
  // speak joint numbers (0 base ... 5 tilt) while the chip speaks channels 8-13, and a
  // listing that shows only one of the two is how the two get confused.
  for (uint8_t joint = 0; joint < SERVO_COUNT; ++joint) {
    const uint8_t ch = SERVO_CHANNEL(joint);
    Serial.printf("[con] joint %u (ch%u) window %u-%u us\n", joint, ch, pca9685().minUs(ch),
                  pca9685().maxUs(ch));
  }
}

void printStat() {
  const WifiStatus& wifi = wifiStatus();
  Serial.printf("[con] fw %s up %lu s heap %lu pca %s\n", FW_VERSION,
                static_cast<unsigned long>(millis() / 1000UL),
                static_cast<unsigned long>(ESP.getFreeHeap()),
                pca9685().present() ? "present" : "absent");
  Serial.printf("[con] wifi %s ip %s rssi %ld\n", wifi.connected ? "up" : "down",
                wifi.ip.toString().c_str(), static_cast<long>(wifi.rssi));
  for (uint8_t i = 0; i < 3; ++i) {
    const PowerMonitor::Section section = static_cast<PowerMonitor::Section>(i);
    const Ina219& device = g_power.device(section);
    if (device.valid()) {
      Serial.printf("[con] %-7s %.3f V %6.0f mA peak %6.0f mA\n", PowerMonitor::name(section),
                    device.busVoltage(), device.currentMa(), device.peakMa());
    } else {
      Serial.printf("[con] %-7s no reading\n", PowerMonitor::name(section));
    }
  }
}

void runSweep(int joint, int fromUs, int toUs, int stepUs, int dwellMs) {
  const uint8_t channel = SERVO_CHANNEL(joint);
  const int lo = pca9685().minUs(channel);
  const int hi = pca9685().maxUs(channel);
  if (fromUs < lo || toUs > hi) {
    Serial.printf("[con] joint %d (ch%u) window is %d..%d us - the sweep runs inside it only\n",
                  joint, channel, lo, hi);
    fromUs = max(fromUs, lo);
    toUs = min(toUs, hi);
  }
  Serial.printf("[con] sweep joint %d (ch%u) %d..%d us, step %d, %d ms per step\n", joint,
                channel, fromUs, toUs, stepUs, dwellMs);
  for (int us = fromUs; us <= toUs; us += stepUs) {
    pca9685().setPulse(channel, static_cast<uint16_t>(us));
    // The INA219 converts 20 times a second; keep the worst sample of the dwell,
    // because a joint jammed against a stop is a peak and not an average.
    float peak = -1000.0f;
    const uint32_t until = millis() + static_cast<uint32_t>(dwellMs);
    while (static_cast<int32_t>(until - millis()) > 0) {
      g_power.poll(millis());
      const float ma = armMilliAmps();
      if (ma > peak) peak = ma;
      delay(20);
    }
    Serial.printf("[con]   %4d us  %6.0f mA\n", us, peak);
  }
  Serial.println("[con] sweep done - the joint still holds; 'off' releases it");
}

void handleLine(char* line) {
  int id = 0;
  int a = 0;
  int b = 0;
  int c = 0;
  int d = 0;
  float x = 0.0f;
  float y = 0.0f;

  if (strcmp(line, "help") == 0 || strcmp(line, "?") == 0) {
    printHelp();
    return;
  }
  if (strcmp(line, "stat") == 0) {
    printStat();
    return;
  }
  if (strcmp(line, "scan") == 0) {
    uint8_t devices[I2cBus::kMaxDevices];
    const uint8_t count = i2cBus().scan(devices, I2cBus::kMaxDevices);
    Serial.printf("[con] %u device(s): %s\n", count, i2cBus().describe().c_str());
    return;
  }
  if (strcmp(line, "win") == 0) {
    printWindows();
    return;
  }
  if (strcmp(line, "sonar") == 0) {
    // Does this wire do anything at all? Trigger read-back, edge count since boot and
    // one blocking pulseIn(), printed where a cable can be watched.
    JsonDocument out;
    JsonObject test = out.to<JsonObject>();
    g_range.front().selftest(test, millis());
    Serial.printf("[con] sonar %s trig=%u echo=%u trigHigh=%d trigLow=%d echoLevel=%d edges=%u\n",
                  test["name"] | "?", static_cast<unsigned>(test["trigPin"] | 0),
                  static_cast<unsigned>(test["echoPin"] | 0), test["trigHigh"] | -1,
                  test["trigLow"] | -1, test["echoLevel"] | -1,
                  static_cast<unsigned>(test["edges"] | 0));
    Serial.printf("[con] echo wire: %ld mV (raw %u) - 0 mV is a line held low, a jittery\n",
                  static_cast<long>(test["echoMv"] | -1L),
                  static_cast<unsigned>(test["echoRaw"] | 0));
    Serial.println("[con]   number is a floating or disconnected pin");
    Serial.printf("[con] pulseIn %ld us (%s) ok=%u timeout=%u status=%s\n",
                  static_cast<long>(test["pulseUs"] | -1L),
                  test["pulseCm"].is<float>() ? "echo" : "no echo",
                  static_cast<unsigned>(test["ok"] | 0),
                  static_cast<unsigned>(test["timeout"] | 0), test["status"] | "?");
    return;
  }

  if (strcmp(line, "echo") == 0) {
    // Twenty looks at the echo wire, 100 ms apart, so a hand can move a probe and
    // watch the number answer. This is how the wire from the sensor to the divider is
    // told apart from the sensor itself without a scope.
    const uint8_t pin = SONAR_ECHO_PIN;
    Serial.printf("[con] echo pin %u: level and millivolts, 20 samples\n", pin);
    for (uint8_t i = 0; i < 20; ++i) {
      Serial.printf("[con]   %2u  level %d  %4ld mV\n", i, digitalRead(pin),
                    static_cast<long>(analogReadMilliVolts(pin)));
      delay(100);
    }
    return;
  }

  if (strcmp(line, "off") == 0) {
    pca9685().allOff();
    Serial.println("[con] all pulses off");
    return;
  }
  if (sscanf(line, "off %d", &id) == 1 && id >= 0 && id < SERVO_COUNT) {
    pca9685().off(SERVO_CHANNEL(id));
    Serial.printf("[con] joint %d (ch%u) pulse off\n", id, SERVO_CHANNEL(id));
    return;
  }
  if (sscanf(line, "win %d %d %d", &id, &a, &b) == 3) {
    if (id < 0 || id >= SERVO_COUNT) {
      Serial.println("[con] joint id must be 0..5 (baza 0, bark 1, lokiec 2, chwytak 3, pan 4, tilt 5)");
    } else if (pca9685().setRange(SERVO_CHANNEL(id), static_cast<uint16_t>(a),
                                  static_cast<uint16_t>(b))) {
      Serial.printf("[con] joint %d (ch%u) window %d-%d us (RAM only - edit config.h to keep it)\n",
                    id, SERVO_CHANNEL(id), a, b);
    } else {
      Serial.println("[con] rejected: need min < max, both inside 200..2700 us");
    }
    return;
  }
  if (sscanf(line, "servo %d %d", &id, &a) == 2) {
    if (id < 0 || id >= SERVO_COUNT) {
      Serial.println("[con] joint id must be 0..5 (baza 0, bark 1, lokiec 2, chwytak 3, pan 4, tilt 5)");
    } else if (!pca9685().present()) {
      Serial.println("[con] no servo driver on the bus");
    } else if (a < 0 || a > 65535) {
      Serial.println("[con] pulse must be a positive number of microseconds");
    } else {
      const uint8_t channel = SERVO_CHANNEL(id);
      const uint16_t lo = pca9685().minUs(channel);
      const uint16_t hi = pca9685().maxUs(channel);
      if (a < lo || a > hi) {
        Serial.printf("[con] joint %d (ch%u) %d us is outside its window %u-%u us, nothing "
                      "moved ('win %d <minUs> <maxUs>' changes the window)\n",
                      id, channel, a, lo, hi, id);
      } else {
        const bool ok = pca9685().setPulse(channel, static_cast<uint16_t>(a));
        uint16_t back = 0;
        pca9685().readBackUs(channel, &back);
        Serial.printf("[con] joint %d (ch%u) <- %d us %s, chip says %u us, arm %.0f mA\n", id,
                      channel, a, ok ? "ok" : "FAILED", back, armMilliAmps());
      }
    }
    return;
  }
  if (sscanf(line, "deg %d %d", &id, &a) == 2) {
    if (id < 0 || id >= SERVO_COUNT) {
      Serial.println("[con] joint id must be 0..5 (baza 0, bark 1, lokiec 2, chwytak 3, pan 4, tilt 5)");
    } else if (a < 0 || a > 180) {
      Serial.println("[con] degrees must be 0..180 - that is the whole window");
    } else {
      const uint8_t channel = SERVO_CHANNEL(id);
      // 0 degrees is one end of the channel's window and 180 the other, which is what
      // the joint's own travel spans. Inversion is part of "which end is zero", so the
      // number the operator reads here is the number the panel's slider shows - the
      // same 0..180 the arm is measured in, with none of the microseconds to convert.
      pca9685().setUnit(channel, a / 180.0f);
      uint16_t back = 0;
      pca9685().readBackUs(channel, &back);
      Serial.printf("[con] joint %d (ch%u) <- %d deg (%d%% of %u-%u us), chip says %u us, "
                    "arm %.0f mA\n",
                    id, channel, a, static_cast<int>(a * 100.0f / 180.0f + 0.5f),
                    pca9685().minUs(channel), pca9685().maxUs(channel), back, armMilliAmps());
    }
    return;
  }
  if (sscanf(line, "pct %d %d", &id, &a) == 2) {
    if (id < 0 || id >= SERVO_COUNT) {
      Serial.println("[con] joint id must be 0..5 (baza 0, bark 1, lokiec 2, chwytak 3, pan 4, tilt 5)");
    } else {
      const uint8_t channel = SERVO_CHANNEL(id);
      pca9685().setUnit(channel, a / 100.0f);
      uint16_t back = 0;
      pca9685().readBackUs(channel, &back);
      Serial.printf("[con] joint %d (ch%u) <- %d%% of %u-%u us, chip says %u us, arm %.0f mA\n",
                    id, channel, a, pca9685().minUs(channel), pca9685().maxUs(channel), back,
                    armMilliAmps());
    }
    return;
  }
  if (sscanf(line, "sb %d %d %d %d %d", &id, &a, &b, &c, &d) == 5) {
    if (id < 0 || id >= SERVO_COUNT || c <= 0 || d < 40) {
      Serial.println("[con] usage: sb <id> <fromUs> <toUs> <stepUs> <dwellMs>=40");
    } else {
      runSweep(id, a, b, c, d);
    }
    return;
  }
  if (sscanf(line, "arm %f %f", &x, &y) == 2) {
    ArmPose pose;
    armSolve(x, y, &pose);
    const bool applied = armApply(pose);
    Serial.printf("[con] arm x=%.0f y=%.0f -> shoulder %.1f deg, elbow %.1f deg, %s\n", x, y,
                  pose.shoulderDeg, pose.elbowDeg,
                  applied ? "pulses set" : "outside a calibrated window, nothing moved");
    if (!pose.reachable) {
      Serial.println("[con]   that point is out of reach - solved for the nearest one instead");
    }
    return;
  }
  if (strcmp(line, "where") == 0) {    float wx = 0.0f;
    float wy = 0.0f;
    if (armForward(&wx, &wy)) {
      Serial.printf("[con] arm is at x=%.0f mm, y=%.0f mm (reach %.0f mm/%.0f mm)\n", wx, wy,
                    sqrtf(wx * wx + wy * wy), armMaxReachMm());
    } else {
      Serial.println("[con] cannot read the arm pulses back");
    }
    return;
  }
  int src = -1;
  int dst = -1;
  if (sscanf(line, "same %d %d", &src, &dst) == 2) {
    if (src < 0 || src >= SERVO_COUNT || dst < 0 || dst >= SERVO_COUNT) {
      Serial.println("[con] same needs two joint numbers 0..5");
      return;
    }
    const uint16_t us = pca9685().lastMicros(SERVO_CHANNEL(src));
    if (us == 0) {
      Serial.printf("[con] joint %d has no pulse on it, nothing copied\n", src);
      return;
    }
    const uint16_t lo = pca9685().minUs(SERVO_CHANNEL(dst));
    const uint16_t hi = pca9685().maxUs(SERVO_CHANNEL(dst));
    if (us < lo || us > hi) {
      Serial.printf("[con] joint %d is at %u us, outside joint %d's window %u-%u us - nothing "
                    "moved\n", src, us, dst, lo, hi);
      return;
    }
    pca9685().setPulse(SERVO_CHANNEL(dst), us);
    Serial.printf("[con] joint %d is at %u us -> joint %d now %u us\n", src, us, dst,
                  pca9685().lastMicros(SERVO_CHANNEL(dst)));
    return;
  }
  Serial.printf("[con] unknown: %s (try help)\n", line);
}

}  // namespace

void consoleBegin() {
  g_length = 0;
  Serial.println("[con] bench console ready - 'help' lists the commands");
}

void consoleLoop() {
  while (Serial.available() > 0) {
    const int raw = Serial.read();
    if (raw < 0) break;
    const char c = static_cast<char>(raw);
    if (c == '\r') continue;
    if (c != '\n') {
      if (g_length + 1 < kLineMax) g_line[g_length++] = c;
      continue;
    }
    g_line[g_length] = '\0';
    const size_t used = g_length;
    g_length = 0;
    if (used == 0) continue;
    handleLine(g_line);
  }
}
