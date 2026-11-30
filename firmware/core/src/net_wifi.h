#pragma once

#include <Arduino.h>
#include <IPAddress.h>

struct WifiStatus {
  bool sta = false;          // true = joined a router, false = own access point
  bool connected = false;    // link currently up
  String ssid;
  IPAddress ip;
  int32_t rssi = 0;
};

// Scans 2.4 GHz networks, then joins the first reachable candidate SSID from
// secrets.h. Falls back to a WPA2 access point (AP_SSID) when none work.
// Returns true when connected as a station.
bool wifiBegin(Stream& log);

// Keeps the station link alive; call from loop().
void wifiMaintain(Stream& log);

const WifiStatus& wifiStatus();
