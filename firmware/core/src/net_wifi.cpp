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
bool g_startedAp = false;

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

void startFallbackAp(Stream& log) {
  log.println("[wifi] starting fallback access point");
  WiFi.mode(WIFI_AP);
  const bool ok = WiFi.softAP(AP_SSID, AP_PASSWORD, /*channel=*/6, /*hidden=*/0,
                              /*max_connection=*/4);
  g_startedAp = ok;
  g_status.sta = false;
  g_status.connected = ok;
  g_status.ssid = AP_SSID;
  g_status.ip = WiFi.softAPIP();
  g_status.rssi = 0;
  log.printf("[wifi] AP %s ip=%s %s\n", ok ? "up" : "FAILED",
             g_status.ip.toString().c_str(), ok ? "" : "(check AP_PASSWORD length)");
  startMdns(log);
}

}  // namespace

bool wifiBegin(Stream& log) {
  WiFi.persistent(false);
  WiFi.setHostname(HOSTNAME);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  delay(200);

  const auto candidates = scanCandidates(log);
  if (candidates.empty()) {
    startFallbackAp(log);
    return false;
  }

  uint8_t attempts = 0;
  for (const auto& candidate : candidates) {
    if (attempts >= 4) break;
    ++attempts;
    if (tryConnect(candidate, log)) {
      startMdns(log);
      return true;
    }
  }

  startFallbackAp(log);
  return false;
}

void wifiMaintain(Stream& log) {
  if (!g_status.sta) return;

  if (WiFi.status() == WL_CONNECTED) {
    g_status.connected = true;
    g_status.rssi = WiFi.RSSI();
    g_status.ip = WiFi.localIP();
    g_retryCount = 0;
    return;
  }

  g_status.connected = false;
  const uint32_t now = millis();
  if (now - g_lastRetryMs < WIFI_RETRY_INTERVAL_MS) return;
  g_lastRetryMs = now;
  ++g_retryCount;
  log.printf("[wifi] link lost, reconnect attempt %u\n", g_retryCount);
  WiFi.reconnect();
}

const WifiStatus& wifiStatus() { return g_status; }
