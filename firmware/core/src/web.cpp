#include "web.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <WiFiClient.h>

#include "config.h"
#include "net_wifi.h"
#include "secrets.h"

namespace {

// Panel configuration lives in LittleFS so a new browser gets the gamepad
// mapping, camera address and language without any manual setup.
const char* const kConfigPath = "/config.json";
const size_t kConfigMaxBytes = 2048;
const uint32_t kSnapshotMaxBytes = 900UL * 1024UL;

// The panel is a file in LittleFS, and ArduinoOTA only carries the application,
// so the picture-less case - a rover on its wheels with no cable - could not be
// given a new panel at all. POST /api/panel takes the gzipped bundle with the
// OTA password in a header, writes it beside the running one and swaps it in
// only after the whole file has arrived and starts with the gzip magic. A
// half-uploaded panel would otherwise be served to the next browser.
const char* const kPanelPath = "/index.html.gz";
const char* const kPanelTempPath = "/panel.new";
const char* const kPanelPlainPath = "/index.html";
const char* const kPanelPasswordHeader = "X-Ota-Password";
const size_t kPanelMinBytes = 8UL * 1024UL;
const size_t kPanelMaxBytes = 240UL * 1024UL;
const uint32_t kPanelRestartDelayMs = 800;

const char* modeName() {
  const WifiStatus& net = wifiStatus();
  if (net.sta && net.connected && net.ap) return "sta+ap";
  if (net.ap) return "ap";
  return "sta";
}

// The camera still lives on another origin, so the browser cannot read its
// pixels. Resolve the address here and let the rover relay the image.
bool cameraStillUrl(String& out) {
  if (!LittleFS.exists(kConfigPath)) return false;
  File file = LittleFS.open(kConfigPath, "r");
  if (!file) return false;
  JsonDocument doc;
  const DeserializationError err = deserializeJson(doc, file);
  file.close();
  if (err) return false;

  String still = doc["cam"]["snapshot"] | "";
  String stream = doc["cam"]["url"] | "";
  still.trim();
  stream.trim();
  if (still.startsWith("http://")) {
    out = still;
    return true;
  }
  if (!stream.startsWith("http://")) return false;
  const int authority = stream.indexOf("://") + 3;
  const int slash = stream.indexOf('/', authority);
  out = (slash > authority ? stream.substring(0, slash) : stream) + "/capture";
  return true;
}

}  // namespace

WebController::WebController(Drive& drive) : drive_(drive) {}

void WebController::begin() {
  // WebServer in Arduino-ESP32 3.x only collects the headers it is told about,
  // so Accept-Encoding has to be requested explicitly before we can honour it,
  // and the panel upload needs the password and the declared length.
  static const char* kCollectedHeaders[] = {
      "Accept-Encoding", kPanelPasswordHeader, "Content-Length"};
  http_.collectHeaders(kCollectedHeaders, 3);

  http_.on("/api/status", HTTP_GET, [this]() { handleStatus(); });
  http_.on("/api/config", HTTP_GET, [this]() { handleConfigGet(); });
  http_.on("/api/config", HTTP_POST, [this]() { handleConfigPost(); });
  http_.on("/api/snapshot", HTTP_GET, [this]() { handleSnapshot(); });
  http_.on("/api/panel", HTTP_POST, [this]() { handlePanelDone(); },
           [this]() { handlePanelUpload(); });
  http_.onNotFound([this]() { handleStatic(); });
  http_.begin();

  ws_.begin();
  ws_.onEvent([this](uint8_t client, WStype_t type, uint8_t* payload, size_t length) {
    onWsEvent(client, type, payload, length);
  });

  Serial.printf("[web] http=%u ws=%u\n", HTTP_PORT, WS_PORT);
}

void WebController::loop() {
  const uint32_t entered = micros();
  http_.handleClient();
  ws_.loop();
  updateDrive();

  // A replaced panel is only picked up by a boot (LittleFS caches handles), and
  // the reply has to leave the socket first, so the restart is scheduled.
  if (panelRestartMs_ && millis() >= panelRestartMs_) {
    Serial.println("[panel] restarting for the new bundle");
    delay(50);
    ESP.restart();
  }

  if (armed_ && millis() - lastDriveMs_ > COMMAND_TIMEOUT_MS) {
    stopAll("command timeout");
  }

  // A panel that stopped talking (Wi-Fi drop, sleeping laptop, frozen tab)
  // cannot keep the sticks even while its socket still looks open: the next
  // newest panel takes over, and if there is none the control is simply free.
  if (controlOwner_ != 255 && millis() - ownerSeenMs_ > CONTROL_OWNER_TIMEOUT_MS) {
    const uint8_t silent = controlOwner_;
    const uint8_t next = newestClient(silent);
    controlOwner_ = 255;
    if (armed_) stopAll("control link lost");
    Serial.printf("[ctrl] client %u went silent\n", silent);
    if (next != 255) grantControl(next, "silent owner");
    else tellOthersWhoHasControl(255);
  }

  const uint32_t now = millis();
  if (now - lastTelemetryMs_ >= TELEMETRY_PERIOD_MS) {
    lastTelemetryMs_ = now;
    broadcastTelemetry();
  }

  // Loop load: accumulate the time we spend working, publish it once a second.
  // The 1 ms sleep below is what makes the figure meaningful - without it the
  // loop runs back to back and "busy" would always read ~100%.
  busyUs_ += micros() - entered;
  const uint32_t stamp = micros();
  if (windowStartUs_ == 0) windowStartUs_ = stamp;
  const uint32_t window = stamp - windowStartUs_;
  if (window >= 1000000UL) {
    const uint32_t load = static_cast<uint32_t>(
        (static_cast<uint64_t>(busyUs_) * 100ULL) / window);
    cpuPercent_ = static_cast<uint8_t>(load > 100 ? 100 : load);
    busyUs_ = 0;
    windowStartUs_ = stamp;
  }

  // Hands the CPU to the idle task for one tick; every timing above is in the
  // tens of milliseconds, so this costs nothing but keeps the board cooler.
  delay(1);
}

void WebController::updateDrive() {
  const uint32_t now = millis();
  if (now - lastDriveUpdateMs_ < DRIVE_UPDATE_PERIOD_MS) return;
  lastDriveUpdateMs_ = now;
  drive_.update();
}

void WebController::stopAll(const char* reason) {
  armed_ = false;
  fault_ = true;
  faultText_ = reason;
  throttle_ = 0.0f;
  steer_ = 0.0f;
  drive_.stop();
  drive_.enable(false);
  Serial.printf("[ctrl] STOP: %s\n", reason);

  JsonDocument doc;
  doc["type"] = "fault";
  doc["reason"] = reason;
  doc["armed"] = false;
  String out;
  serializeJson(doc, out);
  // A stop is exactly the wrong moment to block on a wedged socket.
  sendEveryone(out);
}

void WebController::handleStatus() {
  JsonDocument doc;
  doc["fw"] = FW_VERSION;
  doc["host"] = HOSTNAME;
  doc["ip"] = wifiStatus().ip.toString();
  doc["apIp"] = wifiStatus().apIp.toString();
  doc["mode"] = modeName();
  doc["ssid"] = wifiStatus().ssid;
  doc["rssi"] = wifiStatus().rssi;
  doc["uptime"] = millis() / 1000UL;
  doc["armed"] = armed_;
  doc["fault"] = fault_ ? faultText_ : "";
  doc["clients"] = static_cast<int>(ws_.connectedClients());
  doc["freeHeap"] = ESP.getFreeHeap();
  doc["wsPort"] = WS_PORT;
  String out;
  serializeJson(doc, out);
  http_.sendHeader("Cache-Control", "no-store");
  http_.send(200, "application/json", out);
}

// Panel configuration lives in LittleFS so a new browser gets the gamepad
// mapping, camera address and language without any manual setup.  (Paths are
// declared at the top of the file, next to the snapshot relay that reads them.)

void WebController::handleConfigGet() {
  http_.sendHeader("Cache-Control", "no-store");
  if (!LittleFS.exists(kConfigPath)) {
    http_.send(200, "application/json", "{}");
    return;
  }
  File file = LittleFS.open(kConfigPath, "r");
  if (!file) {
    http_.send(500, "application/json", "{\"error\":\"read\"}");
    return;
  }
  http_.streamFile(file, "application/json");
  file.close();
}

void WebController::handleConfigPost() {
  const String body = http_.arg("plain");
  if (body.length() == 0) {
    http_.send(400, "application/json", "{\"error\":\"empty\"}");
    return;
  }
  if (body.length() > kConfigMaxBytes) {
    http_.send(413, "application/json", "{\"error\":\"too large\"}");
    return;
  }

  JsonDocument doc;
  if (deserializeJson(doc, body) != DeserializationError::Ok) {
    http_.send(400, "application/json", "{\"error\":\"invalid json\"}");
    return;
  }

  File file = LittleFS.open(kConfigPath, "w");
  if (!file) {
    http_.send(500, "application/json", "{\"error\":\"write\"}");
    return;
  }
  serializeJson(doc, file);
  file.close();

  Serial.printf("[cfg] stored %u bytes\n", static_cast<unsigned>(body.length()));
  http_.sendHeader("Cache-Control", "no-store");
  http_.send(200, "application/json", "{\"ok\":true}");
}

// Relays the camera's still image over the rover's own origin. The panel can
// then read the pixels, so saved snapshots carry the frame and reticle overlay.
void WebController::handleSnapshot() {
  const uint32_t started = millis();
  http_.sendHeader("Cache-Control", "no-store");

  String url;
  if (!cameraStillUrl(url)) {
    http_.send(409, "application/json", "{\"error\":\"camera not configured\"}");
    return;
  }

  WiFiClient camera;
  HTTPClient client;
  static const char* kHeaders[] = {"Content-Type"};
  client.collectHeaders(kHeaders, 1);
  client.setConnectTimeout(4000);
  client.setTimeout(6000);

  bool ok = client.begin(camera, url);
  const int code = ok ? client.GET() : -1;
  if (code != HTTP_CODE_OK) {
    client.end();
    Serial.printf("[snap] camera %s failed (http %d)\n", url.c_str(), code);
    http_.send(502, "application/json", "{\"error\":\"camera unreachable\"}");
    return;
  }

  String type = client.header("Content-Type");
  if (!type.length()) type = "image/jpeg";

  http_.setContentLength(CONTENT_LENGTH_UNKNOWN);
  http_.send(200, type.c_str(), "");

  WiFiClient* stream = client.getStreamPtr();
  const int expected = client.getSize();
  uint8_t buffer[512];
  uint32_t sent = 0;
  uint32_t lastDataMs = millis();
  while (true) {
    const size_t available = stream->available();
    if (!available) {
      if (expected >= 0 && sent >= static_cast<uint32_t>(expected)) break;
      if (millis() - lastDataMs > 1500) break;
      if (millis() - started > 8000) break;
      delay(2);
      continue;
    }
    lastDataMs = millis();
    const size_t want = available < sizeof(buffer) ? available : sizeof(buffer);
    const int read = stream->readBytes(buffer, want);
    if (read <= 0) break;
    http_.sendContent(reinterpret_cast<const char*>(buffer), read);
    sent += static_cast<uint32_t>(read);
    if (sent > kSnapshotMaxBytes) break;
  }
  http_.sendContent("");
  client.end();
  Serial.printf("[snap] relayed %u bytes from %s in %u ms\n",
                static_cast<unsigned>(sent), url.c_str(),
                static_cast<unsigned>(millis() - started));

  // The relay blocks the main loop, so give the command watchdog the blocked
  // time back: a photo must not look like a stale drive command.
  lastDriveMs_ += millis() - started;
}

// One chunk of POST /api/panel. The password has to be right before a single
// byte is written, so a stranger cannot fill the filesystem by guessing.
//
// This WebServer calls a handler's upload function for a raw body as well as
// for multipart, and tells the two apart with hasRaw()/hasUpload(); the state
// enums differ, so both are folded into the same four steps here.
void WebController::handlePanelUpload() {
  enum class Step { Start, Write, End, Abort };

  Step step = Step::Abort;
  const uint8_t* chunk = nullptr;
  size_t chunkSize = 0;

  if (http_.hasRaw()) {
    HTTPRaw& raw = http_.raw();
    chunk = raw.buf;
    chunkSize = raw.currentSize;
    step = raw.status == RAW_START    ? Step::Start
           : raw.status == RAW_WRITE  ? Step::Write
           : raw.status == RAW_END    ? Step::End
                                      : Step::Abort;
  } else if (http_.hasUpload()) {
    HTTPUpload& up = http_.upload();
    chunk = up.buf;
    chunkSize = up.currentSize;
    step = up.status == UPLOAD_FILE_START   ? Step::Start
           : up.status == UPLOAD_FILE_WRITE ? Step::Write
           : up.status == UPLOAD_FILE_END   ? Step::End
                                            : Step::Abort;
  } else {
    return;
  }

  if (step == Step::Start) {
    panelUploadOk_ = false;
    panelUploadBytes_ = 0;
    if (strlen(OTA_PASSWORD) == 0 ||
        http_.header(kPanelPasswordHeader) != OTA_PASSWORD) {
      Serial.println("[panel] refused: bad password");
      return;
    }
    // Refuse before touching the disk when there is no room for the new bundle
    // beside the running one: the plain, uncompressed copy is dropped for it if
    // that is what makes the difference.
    const size_t free = LittleFS.totalBytes() - LittleFS.usedBytes();
    const long declared = http_.header("Content-Length").toInt();
    const size_t need =
        (declared > 0 ? static_cast<size_t>(declared) : kPanelMaxBytes) + 8UL * 1024UL;
    size_t plainSize = 0;
    if (LittleFS.exists(kPanelPlainPath)) {
      File plain = LittleFS.open(kPanelPlainPath, "r");
      if (plain) {
        plainSize = plain.size();
        plain.close();
      }
    }
    if (free < need && free + plainSize < need) {
      Serial.printf("[panel] refused: %u B free, %u B needed\n",
                    static_cast<unsigned>(free), static_cast<unsigned>(need));
      return;
    }
    if (free < need) {
      Serial.println("[panel] dropping the plain panel copy to make room");
      LittleFS.remove(kPanelPlainPath);
    }
    if (LittleFS.exists(kPanelTempPath)) LittleFS.remove(kPanelTempPath);
    panelFile_ = LittleFS.open(kPanelTempPath, "w");
    if (!panelFile_) {
      Serial.println("[panel] refused: cannot open the temporary file");
      return;
    }
    panelUploadOk_ = true;
    Serial.printf("[panel] upload started, %ld declared\n", declared);
  }

  if (!panelUploadOk_) return;

  if (step == Step::Write && chunkSize > 0) {
    if (panelUploadBytes_ + chunkSize > kPanelMaxBytes) {
      Serial.println("[panel] aborted: bundle too large");
      panelUploadOk_ = false;
      panelFile_.close();
      LittleFS.remove(kPanelTempPath);
      return;
    }
    panelUploadBytes_ += panelFile_.write(chunk, chunkSize);
    return;
  }

  if (step == Step::End || step == Step::Abort) {
    if (panelFile_) panelFile_.close();
    if (step == Step::Abort) {
      panelUploadOk_ = false;
      LittleFS.remove(kPanelTempPath);
    }
  }
}

// The upload is on disk; decide whether it is a panel, and swap it in.
void WebController::handlePanelDone() {
  if (!panelUploadOk_) {
    if (LittleFS.exists(kPanelTempPath)) LittleFS.remove(kPanelTempPath);
    http_.send(403, "application/json",
               "{\"ok\":false,\"error\":\"password or size\"}");
    return;
  }
  panelUploadOk_ = false;

  File file = LittleFS.open(kPanelTempPath, "r");
  const size_t size = file ? file.size() : 0;
  uint8_t magic[2] = {0, 0};
  const bool complete = file && size == panelUploadBytes_;
  if (complete) file.read(magic, 2);
  if (file) file.close();

  if (!complete || size < kPanelMinBytes || magic[0] != 0x1f || magic[1] != 0x8b) {
    LittleFS.remove(kPanelTempPath);
    Serial.printf("[panel] rejected: %u B, gzip %02x%02x\n",
                  static_cast<unsigned>(size), magic[0], magic[1]);
    http_.send(400, "application/json",
               "{\"ok\":false,\"error\":\"not a complete gzipped panel\"}");
    return;
  }

  LittleFS.remove(kPanelPath);
  if (!LittleFS.rename(kPanelTempPath, kPanelPath)) {
    http_.send(500, "application/json", "{\"ok\":false,\"error\":\"rename\"}");
    return;
  }
  // A stale plain copy would be served to any client without gzip, and it also
  // costs the space the next upload needs.
  if (LittleFS.exists(kPanelPlainPath)) LittleFS.remove(kPanelPlainPath);

  char reply[96];
  snprintf(reply, sizeof(reply),
           "{\"ok\":true,\"bytes\":%u,\"free\":%u}", static_cast<unsigned>(size),
           static_cast<unsigned>(LittleFS.totalBytes() - LittleFS.usedBytes()));
  http_.send(200, "application/json", reply);
  Serial.printf("[panel] replaced with %u B, restarting\n", static_cast<unsigned>(size));
  panelRestartMs_ = millis() + kPanelRestartDelayMs;
  if (!panelRestartMs_) panelRestartMs_ = 1;
}

String WebController::mimeFor(const String& path) const {
  if (path.endsWith(".html")) return "text/html";
  if (path.endsWith(".css")) return "text/css";
  if (path.endsWith(".js")) return "text/javascript";
  if (path.endsWith(".json")) return "application/json";
  if (path.endsWith(".svg")) return "image/svg+xml";
  if (path.endsWith(".png")) return "image/png";
  if (path.endsWith(".ico")) return "image/x-icon";
  if (path.endsWith(".woff2")) return "font/woff2";
  return "application/octet-stream";
}

void WebController::handleStatic() {
  String path = http_.uri();
  if (path.endsWith("/")) path += "index.html";

  if (path.indexOf("..") >= 0) {
    http_.sendHeader("Cache-Control", "no-store");
    http_.send(400, "text/plain", "bad path");
    return;
  }

  // Prefer the pre-compressed asset when the client accepts it.
  const bool acceptsGzip = http_.header("Accept-Encoding").indexOf("gzip") >= 0;
  String servePath = path;
  if (acceptsGzip && LittleFS.exists(path + ".gz")) servePath = path + ".gz";

  if (!LittleFS.exists(servePath)) {
    http_.sendHeader("Cache-Control", "no-store");
    http_.send(404, "text/plain", "not found");
    return;
  }

  File file = LittleFS.open(servePath, "r");
  if (!file) {
    http_.send(500, "text/plain", "read error");
    return;
  }

  const bool isHtml = path.endsWith(".html");
  http_.sendHeader("Cache-Control", isHtml ? "no-cache" : "public, max-age=300");
  http_.sendHeader("Vary", "Accept-Encoding");
  // Note: WebServer::_streamFileCore adds Content-Encoding: gzip itself when the
  // streamed file name ends with .gz. Adding it here as well would emit the
  // header twice and browsers reject that with ERR_CONTENT_DECODING_FAILED.
  http_.streamFile(file, mimeFor(path));
  file.close();
}

void WebController::onWsEvent(uint8_t client, WStype_t type, uint8_t* payload,
                              size_t length) {
  switch (type) {
    case WStype_CONNECTED: {
      const auto* ip = reinterpret_cast<const char*>(payload);
      Serial.printf("[ws] client %u connected from %s\n", client, ip ? ip : "?");
      if (client < WEBSOCKETS_SERVER_CLIENT_MAX) {
        clientSeenMs_[client] = millis();
        clientMisses_[client] = 0;
        clientConnectMs_[client] = millis();
        clientIp_[client] = ip ? ip : "";
        clientName_[client] = "";
      }
      JsonDocument doc;
      doc["type"] = "hello";
      doc["fw"] = FW_VERSION;
      doc["host"] = HOSTNAME;
      doc["wsPort"] = WS_PORT;
      doc["armed"] = armed_;
      String out;
      serializeJson(doc, out);
      ws_.sendTXT(client, out);
      // The panel that just opened takes the sticks: the child holding the new
      // phone should not have to hunt for a button, and the panel that loses it
      // is told so, by name, instead of quietly doing nothing.
      grantControl(client, "new panel");
      break;
    }
    case WStype_DISCONNECTED:
      Serial.printf("[ws] client %u disconnected\n", client);
      if (client < WEBSOCKETS_SERVER_CLIENT_MAX) {
        clientSeenMs_[client] = 0;
        clientMisses_[client] = 0;
        clientConnectMs_[client] = 0;
        clientIp_[client] = "";
        clientName_[client] = "";
      }
      if (client == controlOwner_) {
        controlOwner_ = 255;
        if (armed_) stopAll("control link lost");
        // Hand the sticks to the most recently opened panel that is still here.
        const uint8_t next = newestClient(255);
        if (next != 255) grantControl(next, "previous owner left");
        else tellOthersWhoHasControl(255);
      }
      break;
    case WStype_TEXT: {
      // Any frame proves the browser is still reading its socket, which is what
      // decides whether it is worth pushing telemetry to it.
      if (client < WEBSOCKETS_SERVER_CLIENT_MAX) {
        clientSeenMs_[client] = millis();
        clientMisses_[client] = 0;
      }
      if (length > 1024) {
        sendError(client, "command too large");
        return;
      }
      JsonDocument doc;
      const DeserializationError err = deserializeJson(doc, payload, length);
      if (err) {
        sendError(client, "invalid json");
        return;
      }
      const char* cmd = doc["type"] | "";
      handleCommand(client, cmd, doc.as<JsonVariantConst>());
      break;
    }
    default:
      break;
  }
}

void WebController::handleCommand(uint8_t client, const char* type,
                                  JsonVariantConst doc) {
  const bool isOwner = (client == controlOwner_);
  if (isOwner) ownerSeenMs_ = millis();

  if (strcmp(type, "ping") == 0) {
    JsonDocument reply;
    reply["type"] = "pong";
    reply["t"] = doc["t"] | 0;
    reply["ms"] = millis();
    String out;
    serializeJson(reply, out);
    ws_.sendTXT(client, out);
    return;
  }

  if (strcmp(type, "hello") == 0) {
    // A panel may introduce itself: the name is what the other panels show in
    // their hand-over notice, so it is worth accepting at any time.
    const char* name = doc["name"] | "";
    if (client < WEBSOCKETS_SERVER_CLIENT_MAX && name[0]) {
      clientName_[client] = String(name).substring(0, 32);
    }
    JsonDocument reply;
    reply["type"] = "hello";
    reply["fw"] = FW_VERSION;
    reply["host"] = HOSTNAME;
    reply["wsPort"] = WS_PORT;
    reply["armed"] = armed_;
    String out;
    serializeJson(reply, out);
    ws_.sendTXT(client, out);
    return;
  }

  if (strcmp(type, "claim") == 0) {
    const char* name = doc["name"] | "";
    bool named = false;
    if (client < WEBSOCKETS_SERVER_CLIENT_MAX && name[0]) {
      const String wanted = String(name).substring(0, 32);
      named = clientName_[client] != wanted;
      clientName_[client] = wanted;
    }
    // Asking for the sticks always works: two children arguing over the rover
    // must be able to settle it, and the panel that lets go is told who took
    // over. The drive itself is stopped first, so nothing keeps moving under a
    // panel that no longer has control.
    grantControl(client, "claim");
    // A panel introduces itself in the same frame it claims, which arrives a
    // moment after the connect-time hand-over: announce again so the other
    // panels' notice shows the name and not just an address.
    if (named && client == controlOwner_) tellOthersWhoHasControl(client);
    return;
  }

  if (strcmp(type, "release") == 0) {
    if (isOwner) {
      controlOwner_ = 255;
      if (armed_) stopAll("control released");
      sendAck(client, "release");
      const uint8_t next = newestClient(client);
      if (next != 255) grantControl(next, "owner released");
      else tellOthersWhoHasControl(255);
    }
    return;
  }

  // Emergency stop belongs to everybody: a panel that is only watching must
  // still be able to stop the rover, and reaching it must not need control.
  if (strcmp(type, "stop") == 0) {
    stopAll("operator stop");
    sendAck(client, "stopped");
    return;
  }

  if (!isOwner) {
    sendError(client, "not the control owner");
    return;
  }

  if (strcmp(type, "arm") == 0) {
    const bool want = doc["armed"] | false;
    if (want) {
      // A latched fault (operator stop, timeout, lost link) must be cleared on
      // purpose; arming is not a back door out of it.
      if (fault_) {
        sendError(client, "fault latched, clear first");
        return;
      }
      armed_ = true;
      drive_.enable(true);
      lastDriveMs_ = millis();
      throttle_ = steer_ = 0.0f;
      drive_.setTargets(0, 0);
      Serial.println("[ctrl] armed");
    } else {
      armed_ = false;
      drive_.stop();
      drive_.enable(false);
      throttle_ = steer_ = 0.0f;
      Serial.println("[ctrl] disarmed");
    }
    sendAck(client, want ? "armed" : "disarmed");
    return;
  }

  if (strcmp(type, "drive") == 0) {
    if (!armed_) {
      sendError(client, "not armed");
      return;
    }
    const float t = constrain(doc["t"] | 0.0f, -1.0f, 1.0f);
    const float s = constrain(doc["s"] | 0.0f, -1.0f, 1.0f);
    throttle_ = t;
    steer_ = s;
    drive_.setTargets(constrain(t + s, -1.0f, 1.0f), constrain(t - s, -1.0f, 1.0f));
    lastDriveMs_ = millis();
    lastSeq_ = doc["seq"] | lastSeq_;
    ++commands_;
    return;
  }

  if (strcmp(type, "clear") == 0) {
    fault_ = false;
    faultText_ = "";
    sendAck(client, "cleared");
    return;
  }

  if (strcmp(type, "servo") == 0) {
    if (fault_) {
      // Servos stay where the emergency stop left them until the fault clears.
      sendError(client, "fault latched, clear first");
      return;
    }
    const int id = doc["id"] | -1;
    if (id < 0 || id > 5) {
      sendError(client, "servo id out of range");
      return;
    }
    servos_[id] = constrain(doc["value"] | 0.5f, 0.0f, 1.0f);
    sendAck(client, "servo");
    return;
  }

  if (strcmp(type, "light") == 0) {
    const char* id = doc["id"] | "";
    const bool on = doc["on"] | false;
    if (strcmp(id, "front") == 0) {
      lightFront_ = on;
    } else if (strcmp(id, "rear") == 0) {
      lightRear_ = on;
    } else if (strcmp(id, "beacon") == 0) {
      lightBeacon_ = on;
    } else {
      sendError(client, "unknown light");
      return;
    }
    sendAck(client, "light");
    return;
  }

  sendError(client, "unknown command");
}

void WebController::grantControl(uint8_t client, const char* why) {
  const bool changed = (controlOwner_ != client);
  controlOwner_ = client;
  ownerSeenMs_ = millis();

  if (changed) {
    // Whatever the previous panel had moving stops here: control changing hands
    // is not a reason for the wheels to keep turning.
    if (armed_) stopAll("control taken over");
    tellOthersWhoHasControl(client);
    Serial.printf("[ctrl] %s: client %u now owns control\n", why, client);
  }

  // Always confirm, so a panel that asks again is not left waiting.
  JsonDocument reply;
  reply["type"] = "claimed";
  reply["client"] = client;
  String out;
  serializeJson(reply, out);
  ws_.sendTXT(client, out);
}

// Tells every panel except the owner who holds the sticks. The name comes from
// the panel itself, the address from the socket, so the notice can say
// "Szymon-laptop (192.168.1.20)" instead of "somebody".
void WebController::tellOthersWhoHasControl(uint8_t newOwner) {
  JsonDocument doc;
  doc["type"] = "owner";
  if (newOwner == 255) {
    doc["name"] = "";
    doc["ip"] = "";
    doc["client"] = -1;
  } else {
    doc["name"] = clientName_[newOwner];
    doc["ip"] = clientIp_[newOwner];
    doc["client"] = newOwner;
  }
  String out;
  serializeJson(doc, out);
  for (uint8_t i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i += 1) {
    if (i == newOwner || !ws_.clientIsConnected(i)) continue;
    ws_.sendTXT(i, out);
  }
}

uint8_t WebController::newestClient(uint8_t exceptClient) {
  uint8_t best = 255;
  uint32_t bestMs = 0;
  for (uint8_t i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i += 1) {
    if (i == exceptClient || !ws_.clientIsConnected(i)) continue;
    if (best == 255 || clientConnectMs_[i] >= bestMs) {
      bestMs = clientConnectMs_[i];
      best = i;
    }
  }
  return best;
}

void WebController::broadcastTelemetry() {
  JsonDocument doc;
  doc["type"] = "telemetry";
  doc["ms"] = millis();
  doc["uptime"] = millis() / 1000UL;
  doc["armed"] = armed_;
  doc["fault"] = fault_ ? faultText_ : "";
  doc["throttle"] = throttle_;
  doc["steer"] = steer_;
  doc["left"] = drive_.leftDuty();
  doc["right"] = drive_.rightDuty();
  doc["seq"] = lastSeq_;
  doc["cmd"] = commands_;
  doc["rssi"] = wifiStatus().rssi;
  doc["mode"] = modeName();
  doc["ip"] = wifiStatus().ip.toString();
  doc["apIp"] = wifiStatus().apIp.toString();
  doc["ssid"] = wifiStatus().ssid;
  doc["clients"] = static_cast<int>(ws_.connectedClients());
  doc["control"] = controlOwner_ == 255 ? -1 : static_cast<int>(controlOwner_);
  // Who that is, so a panel that is only watching can name the one that drives.
  doc["controlName"] = controlOwner_ == 255 ? "" : clientName_[controlOwner_];
  doc["controlIp"] = controlOwner_ == 255 ? "" : clientIp_[controlOwner_];
  doc["fw"] = FW_VERSION;

  JsonObject heap = doc["heap"].to<JsonObject>();
  heap["free"] = ESP.getFreeHeap();
  heap["total"] = ESP.getHeapSize();
  JsonObject fs = doc["fs"].to<JsonObject>();
  fs["used"] = LittleFS.usedBytes();
  fs["total"] = LittleFS.totalBytes();
  doc["cpu"] = cpuPercent_;
  // Die temperature from the internal sensor; it reads a few degrees above the
  // surrounding air and is not calibrated per chip.
  doc["temp"] = temperatureRead();

  // Not wired yet: reported as null so the UI shows "no reading" instead of 0
  // and never claims the bumpers are clear when nothing is connected. The panel
  // draws the sonar beam and the four bumper pads from these two fields, so they
  // stay in the frame even though the telemetry card no longer lists them.
  doc["distance"] = nullptr;
  // Four bumpers: front-left, front-right, rear-left, rear-right.
  doc["bump"] = nullptr;
  // Supply voltage needs a divider on an ADC pin; until one is fitted the panel
  // keeps the Voltage row hidden instead of showing a made-up number.
  doc["volt"] = nullptr;

  JsonArray servos = doc["servos"].to<JsonArray>();
  for (float value : servos_) servos.add(value);

  JsonObject lights = doc["lights"].to<JsonObject>();
  lights["front"] = lightFront_;
  lights["rear"] = lightRear_;
  lights["beacon"] = lightBeacon_;

  String out;
  serializeJson(doc, out);
  sendEveryone(out);
}

// One frame to every client that is still listening. broadcastTXT writes to
// them in turn and blocks when one has stopped reading (frozen tab, sleeping
// laptop, dead Wi-Fi): the control loop then stalls, the 300 ms drive watchdog
// fires and HTTP responses get cut. So send by hand, skip anyone who has gone
// quiet, and drop a client that refuses three frames in a row.
void WebController::sendEveryone(String& out) {
  const uint32_t now = millis();
  for (uint8_t i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i += 1) {
    if (!ws_.clientIsConnected(i)) continue;
    const bool quiet = clientSeenMs_[i] != 0
        && now - clientSeenMs_[i] > TELEMETRY_CLIENT_TIMEOUT_MS;
    if (quiet) continue;
    if (!ws_.sendTXT(i, out)) {
      clientMisses_[i] += 1;
      if (clientMisses_[i] >= 3) {
        Serial.printf("[ws] dropping silent client %u\n", i);
        ws_.disconnect(i);
        clientMisses_[i] = 0;
      }
    } else {
      clientMisses_[i] = 0;
    }
  }
}

void WebController::sendAck(uint8_t client, const char* what) {
  JsonDocument doc;
  doc["type"] = "ack";
  doc["what"] = what;
  String out;
  serializeJson(doc, out);
  ws_.sendTXT(client, out);
}

void WebController::sendError(uint8_t client, const char* message) {
  JsonDocument doc;
  doc["type"] = "error";
  doc["message"] = message;
  String out;
  serializeJson(doc, out);
  ws_.sendTXT(client, out);
}

void WebController::logSummary(Stream& log) {
  log.printf("[stat] mode=%s ssid=%s ip=%s rssi=%d clients=%u armed=%d fault=%s heap=%u\n",
             modeName(), wifiStatus().ssid.c_str(),
             wifiStatus().ip.toString().c_str(), static_cast<int>(wifiStatus().rssi),
             static_cast<unsigned>(ws_.connectedClients()), armed_ ? 1 : 0,
             fault_ ? faultText_.c_str() : "-",
             static_cast<unsigned>(ESP.getFreeHeap()));
}
