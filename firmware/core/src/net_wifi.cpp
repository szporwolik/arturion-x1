#include "net_wifi.h"

#include <ESPmDNS.h>
#include <WiFi.h>

#include <algorithm>
#include <vector>

#include "config.h"
#include "secrets.h"

namespace {

WifiStatus g_status;
uint32_t g_lastRetryMs = 0;
uint8_t g_retryCount = 0;
uint8_t g_apChannel = 0;   // channel our own access point is beaconing on

struct Candidate {
  String ssid;
  int32_t rssi;
};

void startMdns(Stream& log) {
  if (MDNS.begin(HOSTNAME)) {
    MDNS.addService("http", "tcp", HTTP_PORT);
    log.printf("[mdns] http://%s.local/\n", HOSTNAME);
  } else {
    log.println("[mdns] start failed");
  }
}

std::vector<Candidate> scanCandidates(Stream& log) {
  log.println("[wifi] scanning 2.4 GHz networks...");
  const int count = WiFi.scanNetworks(/*async=*/false, /*show_hidden=*/false);
  if (count <= 0) {
    log.println("[wifi] no networks found");
    return {};
  }

  std::vector<Candidate> seen;
  seen.reserve(count);
  for (int i = 0; i < count; ++i) {
    const int32_t rssi = WiFi.RSSI(i);
    log.printf("[wifi] %2d. %-32s ch=%2d rssi=%4ld %s\n", i + 1,
               WiFi.SSID(i).c_str(), static_cast<int>(WiFi.channel(i)),
               static_cast<long>(rssi),
               WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "open" : "secured");
    seen.push_back({WiFi.SSID(i), rssi});
  }
  WiFi.scanDelete();

  // Preferred order: the explicit list from secrets.h, then any other SSID
  // that starts with the same prefix as the primary candidate, strongest first.
  std::vector<Candidate> ordered;
  for (const char* wanted : kSsidCandidates) {
    for (const auto& net : seen) {
      if (net.ssid == wanted) {
        ordered.push_back(net);
        break;
      }
    }
  }

  const String primary = kSsidCandidates[0];
  const String prefix = primary.substring(0, primary.indexOf('_') < 0 ? primary.length() : primary.indexOf('_'));
  std::vector<Candidate> extras;
  for (const auto& net : seen) {
    bool already = false;
    for (const auto& picked : ordered) {
      if (picked.ssid == net.ssid) {
        already = true;
        break;
      }
    }
    if (!already && net.ssid.startsWith(prefix)) extras.push_back(net);
  }
  std::sort(extras.begin(), extras.end(),
            [](const Candidate& a, const Candidate& b) { return a.rssi > b.rssi; });
  ordered.insert(ordered.end(), extras.begin(), extras.end());
  return ordered;
}

bool tryConnect(const Candidate& candidate, Stream& log) {
  log.printf("[wifi] connecting to \"%s\" (rssi %ld)...\n", candidate.ssid.c_str(),
             static_cast<long>(candidate.rssi));
  WiFi.disconnect(false, false);
  WiFi.begin(candidate.ssid.c_str(), WIFI_PASS);

  const uint32_t start = millis();
  while (millis() - start < WIFI_CONNECT_TIMEOUT_MS) {
    if (WiFi.status() == WL_CONNECTED) {
      g_status.sta = true;
      g_status.connected = true;
      g_status.ssid = candidate.ssid;
      g_status.ip = WiFi.localIP();
      g_status.rssi = WiFi.RSSI();
      log.printf("[wifi] connected: ip=%s rssi=%ld gw=%s\n",
                 g_status.ip.toString().c_str(), static_cast<long>(g_status.rssi),
                 WiFi.gatewayIP().toString().c_str());
      return true;
    }
    delay(100);
  }
  log.printf("[wifi] \"%s\" failed (status %d)\n", candidate.ssid.c_str(),
             static_cast<int>(WiFi.status()));
  WiFi.disconnect(false, false);
  return false;
}

void startAccessPoint(Stream& log, uint8_t channel) {
  log.printf("[wifi] starting access point " AP_SSID " on channel %u\n",
             static_cast<unsigned>(channel));
  const bool ok = WiFi.softAP(AP_SSID, AP_PASSWORD, channel, /*hidden=*/0,
                              /*max_connection=*/4);
  g_status.ap = ok;
  g_status.apIp = WiFi.softAPIP();
  if (ok) g_apChannel = channel;
  log.printf("[wifi] AP %s ip=%s %s\n", ok ? "up" : "FAILED",
             g_status.apIp.toString().c_str(), ok ? "" : "(check AP_PASSWORD length)");
}

// One radio cannot be on two channels. With the access point on 6 and the router
// on 1 the driver serves them in turns: measured on 2026-12-03 a 74 kB panel
// download took 5-11 s instead of 0.4-0.6 s, telemetry fell to 0.4-3 Hz in
// multi-second bursts, and the panel kept announcing a weak link and reconnecting.
// So the access point follows the station's channel as soon as there is one, and
// only when nobody is joined to it (restarting the AP drops its clients).
void alignAccessPoint(Stream& log) {
  if (!g_status.ap || !g_status.connected) return;
  const int32_t staChannel = WiFi.channel();
  if (staChannel <= 0 || staChannel > 14) return;
  if (static_cast<uint8_t>(staChannel) == g_apChannel) return;
  if (WiFi.softAPgetStationNum() > 0) return;   // do not drop a joined camera
  log.printf("[wifi] moving the access point from channel %u to %ld to match \"%s\"\n",
             static_cast<unsigned>(g_apChannel), static_cast<long>(staChannel),
             g_status.ssid.c_str());
  WiFi.softAPdisconnect(false);
  startAccessPoint(log, static_cast<uint8_t>(staChannel));
}

}  // namespace

bool wifiBegin(Stream& log) {
  WiFi.persistent(false);
  WiFi.setHostname(HOSTNAME);
  // Modem sleep is the default and it is what makes this board look slow: the
  // radio wakes for the beacon, so an answer waits 100-300 ms and a burst of
  // telemetry arrives late enough to look like a stall. Measured on the same
  // network: camera (sleep off) answers ping in 1-4 ms, the rover (sleep on) in
  // 39-309 ms. A rover with a 10 W power bank does not need the savings.
  WiFi.setSleep(false);

  // APSTA from the start: the camera has to be able to join our access point
  // even when no router is in range, and it must not wait for the scan below.
  WiFi.mode(WIFI_AP_STA);
  WiFi.setSleep(false);   // again after the mode: that is what actually applies it
  startAccessPoint(log, AP_DEFAULT_CHANNEL);

  WiFi.setAutoReconnect(true);
  delay(200);

  g_status.sta = true;
  const auto candidates = scanCandidates(log);
  if (candidates.empty()) {
    log.println("[wifi] no router in range - access point only");
    g_status.sta = false;
    startMdns(log);
    return false;
  }

  uint8_t attempts = 0;
  for (const auto& candidate : candidates) {
    if (attempts >= 4) break;
    ++attempts;
    if (tryConnect(candidate, log)) {
      // The access point was started on a guess: put it on the router's channel
      // before anything joins it, or the radio serves two channels in turns.
      alignAccessPoint(log);
      startMdns(log);
      return true;
    }
  }

  log.println("[wifi] router join failed - access point only");
  g_status.sta = false;
  startMdns(log);
  return false;
}

void wifiMaintain(Stream& log) {
  if (!g_status.ap) startAccessPoint(log, AP_DEFAULT_CHANNEL);
  if (!g_status.sta) {
    // Nothing else to do: the rover keeps serving its own network. A reboot or
    // a later scan finds the router again.
    if (WiFi.status() == WL_CONNECTED) {
      g_status.sta = true;
    } else {
      return;
    }
  }

  if (WiFi.status() == WL_CONNECTED) {
    g_status.connected = true;
    g_status.rssi = WiFi.RSSI();
    g_status.ip = WiFi.localIP();
    g_retryCount = 0;
    // A router that came back on another channel leaves the access point behind.
    alignAccessPoint(log);
    return;
  }

  g_status.connected = false;
  g_status.ip = IPAddress(0, 0, 0, 0);
  const uint32_t now = millis();
  if (now - g_lastRetryMs < WIFI_RETRY_INTERVAL_MS) return;
  g_lastRetryMs = now;
  ++g_retryCount;
  log.printf("[wifi] link lost, reconnect attempt %u\n", g_retryCount);
  WiFi.reconnect();
}

const WifiStatus& wifiStatus() { return g_status; }
