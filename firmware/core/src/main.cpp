#include <Arduino.h>
#include <LittleFS.h>

#include "config.h"
#include "drive.h"
#include "net_wifi.h"
#include "ota.h"
#include "web.h"

namespace {

Drive g_drive;
WebController g_web(g_drive);
uint32_t g_lastStatMs = 0;
uint32_t g_lastWifiMs = 0;

void mountFilesystem() {
  // The custom partition table names the data partition "littlefs", so the
  // label has to be passed explicitly; "spiffs" stays as a fallback.
  bool mounted = LittleFS.begin(true, "/littlefs", 10, "littlefs");
  if (!mounted) mounted = LittleFS.begin(true);
  if (mounted) {
    Serial.printf("[fs] littlefs ok: %u of %u bytes used\n",
                  static_cast<unsigned>(LittleFS.usedBytes()),
                  static_cast<unsigned>(LittleFS.totalBytes()));
  } else {
    Serial.println("[fs] littlefs mount FAILED - panel will not load");
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.printf("\n[boot] %s firmware %s\n", HOSTNAME, FW_VERSION);

  g_drive.begin();
  mountFilesystem();

  const bool station = wifiBegin(Serial);
  Serial.printf("[wifi] ap=%s sta=%s\n", wifiStatus().apIp.toString().c_str(),
                station ? wifiStatus().ip.toString().c_str() : "brak routera");

  g_web.begin();
  otaBegin(g_drive, Serial);

  const WifiStatus& net = wifiStatus();
  Serial.printf("[web] mission control: http://%s/  (AP: http://%s/)\n",
                station ? net.ip.toString().c_str() : net.apIp.toString().c_str(),
                net.apIp.toString().c_str());
}

void loop() {
  g_web.loop();
  otaLoop();

  const uint32_t now = millis();
  if (now - g_lastWifiMs >= 1000UL) {
    g_lastWifiMs = now;
    wifiMaintain(Serial);
  }
  if (now - g_lastStatMs >= 10000UL) {
    g_lastStatMs = now;
    g_web.logSummary(Serial);
  }
}
