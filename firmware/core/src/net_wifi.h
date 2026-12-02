#pragma once

#include <Arduino.h>
#include <IPAddress.h>

struct WifiStatus {
  bool sta = false;          // true = joined a router
  bool ap = false;           // true = our own access point is up
  bool connected = false;    // station link currently up
  String ssid;
  IPAddress ip;              // station address (0.0.0.0 while not joined)
  IPAddress apIp;            // 192.168.4.1 while the access point is up
  int32_t rssi = 0;
};

// Brings up the access point first (so the camera can join immediately), then
// joins the first reachable candidate SSID from secrets.h. Both stay up: the
// rover is a station at home and an access point in the yard at the same time.
// Returns true when the station link came up.
bool wifiBegin(Stream& log);

// Keeps the station link alive; call from loop().
void wifiMaintain(Stream& log);

const WifiStatus& wifiStatus();
