#pragma once

#include <Arduino.h>
#include <IPAddress.h>

struct WifiStatus {
  bool connected = false;    // station link currently up
  String ssid;
  IPAddress ip;              // station address (0.0.0.0 while not joined)
  int32_t rssi = 0;
};

// Joins the first reachable candidate SSID from secrets.h. There is no access
// point: the rover is a client of a router at home and of a phone hotspot
// everywhere else. Returns true when the station link came up.
bool wifiBegin(Stream& log);

// Keeps the station link alive; call from loop().
void wifiMaintain(Stream& log);

// Rejoins when the link claims to be up but nothing has reached the rover for
// WIFI_IDLE_REJOIN_MS. Call from loop() with WebController::lastInboundMs().
void wifiIdleRejoin(Stream& log, uint32_t lastInboundMs, bool expectTraffic);

const WifiStatus& wifiStatus();
