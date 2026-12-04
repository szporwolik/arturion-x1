#include "net_wifi.h"

#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiUdp.h>

#include <algorithm>
#include <vector>

#include "config.h"
#include "secrets.h"

namespace {

WifiStatus g_status;
uint32_t g_lastRetryMs = 0;
uint8_t g_retryCount = 0;
uint32_t g_lastRejoinMs = 0;
uint32_t g_lastKeepAliveMs = 0;
WiFiUDP g_keepAlive;
uint32_t g_lastScanMs = 0;
// An SSID this rover has already been told about: while one is remembered a
// reconnect is a single call, so the scan below only runs when there is nothing
// to reconnect to or once every WIFI_SCAN_RETRY_MS, which is what finds a
// hotspot that was switched on after the rover booted.
bool g_haveCandidate = false;
String g_lastSsid;

// The network that worked last time, kept in NVS so a power cycle can join it
// without a scan: scanning plus joining used to be the slowest part of the boot.
String rememberedSsid() {
  Preferences prefs;
  if (!prefs.begin("wifi", /*readOnly=*/true)) return String();
  const String ssid = prefs.getString("ssid", "");
  prefs.end();
  return ssid;
}

void rememberSsid(const String& ssid) {
  if (ssid.length() == 0) return;
  Preferences prefs;
  if (!prefs.begin("wifi", /*readOnly=*/false)) return;
  prefs.putString("ssid", ssid);
  prefs.end();
}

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

// Marks the link live and keeps the numbers the panel and the LED use current.
// `announce` is only true when the link has just come up: refreshing this every
// second must not print a line every second.
void markConnected(const String& ssid, Stream& log, bool announce) {
  const bool wasConnected = g_status.connected;
  const IPAddress ip = WiFi.localIP();
  // "Associated" and "usable" are not the same thing: a station that never got a
  // lease reports WL_CONNECTED with 0.0.0.0, and the panel would then be told an
  // address that does not exist.
  if (ip == IPAddress(0, 0, 0, 0)) {
    g_status.connected = false;
    return;
  }
  g_status.connected = true;
  g_status.ssid = ssid;
  g_status.ip = ip;
  g_status.rssi = WiFi.RSSI();
  g_retryCount = 0;
  g_lastScanMs = millis();
  if (announce && !wasConnected) {
    log.printf("[wifi] connected: ssid=\"%s\" ip=%s rssi=%ld gw=%s\n", ssid.c_str(),
               g_status.ip.toString().c_str(), static_cast<long>(g_status.rssi),
               WiFi.gatewayIP().toString().c_str());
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

  // Preferred order: the explicit list from secrets.h, then any other SSID that
  // starts with the same prefix as the primary candidate, strongest first.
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

// Joins one candidate and waits for it. The SSID is remembered even when the
// attempt fails: it is what a later reconnect uses.
bool tryConnect(const Candidate& candidate, uint32_t timeoutMs, Stream& log) {
  log.printf("[wifi] connecting to \"%s\" (rssi %ld)...\n", candidate.ssid.c_str(),
             static_cast<long>(candidate.rssi));
  WiFi.disconnect(false, false);
  WiFi.begin(candidate.ssid.c_str(), WIFI_PASS);
  g_lastSsid = candidate.ssid;
  g_haveCandidate = true;

  const uint32_t start = millis();
  while (millis() - start < timeoutMs) {
    if (WiFi.status() == WL_CONNECTED) {
      rememberSsid(candidate.ssid);
      markConnected(candidate.ssid, log, true);
      return true;
    }
    delay(100);
  }
  log.printf("[wifi] \"%s\" failed (status %d)\n", candidate.ssid.c_str(),
             static_cast<int>(WiFi.status()));
  WiFi.disconnect(false, false);
  return false;
}

// Scans and joins the best known network. Returns true when a link came up.
bool joinBestCandidate(uint32_t timeoutMs, Stream& log) {
  const auto candidates = scanCandidates(log);
  if (candidates.empty()) {
    log.println("[wifi] no known network in range");
    return false;
  }
  uint8_t attempts = 0;
  for (const auto& candidate : candidates) {
    if (attempts >= 4) break;
    ++attempts;
    if (tryConnect(candidate, timeoutMs, log)) return true;
  }
  return false;
}

}  // namespace

// Station only: there is no access point any more. One radio cannot be a client
// and an access point on two channels at once, and on 2026-12-03 that cost every
// transfer a 5-11 second stall (see the README). Away from home the rover joins a
// hotspot from a phone, whose SSID is one more entry in kSsidCandidates.
bool wifiBegin(Stream& log) {
  WiFi.persistent(false);
  WiFi.setHostname(HOSTNAME);
  // Modem sleep is the default and it is what makes this board look slow: the
  // radio wakes for the beacon, so an answer waits 100-300 ms and a burst of
  // telemetry arrives late enough to look like a stall. Measured on the same
  // network: camera (sleep off) answers ping in 1-4 ms, the rover (sleep on) in
  // 39-309 ms. A rover with a 10 W power bank does not need the savings.
  WiFi.setSleep(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);   // again after the mode: that is what actually applies it
  WiFi.setAutoReconnect(true);

  // Fast path: whatever worked before this power cycle, without a scan. A scan
  // costs three seconds and the join up to fifteen, which used to be the longest
  // part of a cold start.
  bool joined = false;
  const String remembered = rememberedSsid();
  if (remembered.length() > 0) {
    log.printf("[wifi] trying the network from last time: \"%s\"\n", remembered.c_str());
    joined = tryConnect({remembered, 0}, WIFI_REMEMBERED_TIMEOUT_MS, log);
    if (!joined) log.println("[wifi] that one is not there, scanning instead");
  }
  if (!joined) joined = joinBestCandidate(WIFI_CONNECT_TIMEOUT_MS, log);

  startMdns(log);
  if (joined) {
    log.printf("[wifi] station link up\n");
  } else {
    log.println("[wifi] no link yet - the rover keeps looking while it runs");
    // Retry on the first pass of the loop rather than after the first interval.
    g_lastRetryMs = millis() - WIFI_RETRY_INTERVAL_MS;
  }
  return joined;
}

void wifiMaintain(Stream& log) {
  if (WiFi.status() == WL_CONNECTED) {
    // Refreshed every second: the panel shows rssi and the address, and the
    // rover may have roamed to another access point.
    markConnected(WiFi.SSID(), log, false);
    // One small packet to the gateway, on a port nobody listens on. The access
    // point counts frames *from* the station for its inactivity timer, and a
    // rover with no panel attached sends nothing at all: on 2026-12-04 the
    // router logged "Disassociated due to inactivity (4)" for this board and
    // dropped it while the driver still reported the link as up. A UDP send
    // needs no socket state and never blocks the loop.
    const uint32_t now = millis();
    if (now - g_lastKeepAliveMs >= WIFI_KEEPALIVE_MS) {
      g_lastKeepAliveMs = now;
      const IPAddress gateway = WiFi.gatewayIP();
      if (gateway != IPAddress(0, 0, 0, 0)) {
        g_keepAlive.beginPacket(gateway, WIFI_KEEPALIVE_PORT);
        g_keepAlive.write(static_cast<uint8_t>(0));
        g_keepAlive.endPacket();
      }
    }
    return;
  }

  g_status.connected = false;
  g_status.ip = IPAddress(0, 0, 0, 0);
  const uint32_t now = millis();
  if (now - g_lastRetryMs < WIFI_RETRY_INTERVAL_MS) return;
  g_lastRetryMs = now;
  ++g_retryCount;

  // Cheap path first: the driver remembers the last network, so asking for it
  // again is one call and no waiting. A scan is what finds a hotspot that was
  // switched on after the rover booted, so it runs once every
  // WIFI_SCAN_RETRY_MS - and it blocks for seconds, which costs nothing while
  // there is no link to serve.
  const bool scanDue = now - g_lastScanMs > WIFI_SCAN_RETRY_MS;
  if (g_haveCandidate && !scanDue) {
    log.printf("[wifi] link lost, reconnect attempt %u to \"%s\"\n", g_retryCount,
               g_lastSsid.c_str());
    WiFi.begin(g_lastSsid.c_str(), WIFI_PASS);
    return;
  }
  log.printf("[wifi] scanning for a network, attempt %u\n", g_retryCount);
  g_lastScanMs = now;
  joinBestCandidate(WIFI_RECONNECT_TIMEOUT_MS, log);
}

const WifiStatus& wifiStatus() { return g_status; }

void wifiIdleRejoin(Stream& log, uint32_t lastInboundMs, bool expectTraffic) {
  if (!g_status.connected) return;
  // An idle rover is silent by design and the keep-alive in wifiMaintain() is
  // what holds the link up, so the zombie check only applies while somebody is
  // actually supposed to be talking to us.
  if (!expectTraffic) return;
  const uint32_t now = millis();
  // A link can be associated, carry beacons and move its RSSI while not carrying
  // a single packet - 2026-12-03 the board printed a healthy ip=arturion-x1.local over
  // the cable while ping, HTTP and OTA were all dead, and on 2026-12-04 the
  // router showed why: "Disassociated due to inactivity (4)", after which the
  // driver kept claiming the link for ten more minutes. A panel is connected and
  // nothing at all has reached the rover for this long: rejoin, which is the only
  // cure that needs no sockets and cannot stall the loop.
  if (now - lastInboundMs < WIFI_IDLE_REJOIN_MS) return;
  if (g_lastRejoinMs != 0 && now - g_lastRejoinMs < WIFI_IDLE_REJOIN_MS) return;
  const String ssid = g_lastSsid.length() > 0 ? g_lastSsid : WiFi.SSID();
  if (ssid.length() == 0) return;
  g_lastRejoinMs = now;
  log.printf("[wifi] nothing has reached the rover for %lu s - rejoining \"%s\"\n",
             static_cast<unsigned long>(WIFI_IDLE_REJOIN_MS / 1000UL), ssid.c_str());
  WiFi.disconnect(false, false);
  WiFi.begin(ssid.c_str(), WIFI_PASS);
  // The clock restarts from this attempt, not from the last packet: the rejoin
  // itself may take a few seconds to show up as traffic.
  g_lastScanMs = now;
}
