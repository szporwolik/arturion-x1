#include "web.h"

#include <ArduinoJson.h>
#include <LittleFS.h>

#include "config.h"
#include "net_wifi.h"

namespace {

const char* modeName() { return wifiStatus().sta ? "sta" : "ap"; }

}  // namespace

WebController::WebController(Drive& drive) : drive_(drive) {}

void WebController::begin() {
  // WebServer in Arduino-ESP32 3.x only collects the headers it is told about,
  // so Accept-Encoding has to be requested explicitly before we can honour it.
  static const char* kCollectedHeaders[] = {"Accept-Encoding"};
  http_.collectHeaders(kCollectedHeaders, 1);

  http_.on("/api/status", HTTP_GET, [this]() { handleStatus(); });
  http_.on("/api/config", HTTP_GET, [this]() { handleConfigGet(); });
  http_.on("/api/config", HTTP_POST, [this]() { handleConfigPost(); });
  http_.onNotFound([this]() { handleStatic(); });
  http_.begin();

  ws_.begin();
  ws_.onEvent([this](uint8_t client, WStype_t type, uint8_t* payload, size_t length) {
    onWsEvent(client, type, payload, length);
  });

  Serial.printf("[web] http=%u ws=%u\n", HTTP_PORT, WS_PORT);
}

void WebController::loop() {
  http_.handleClient();
  ws_.loop();
  updateDrive();

  if (armed_ && millis() - lastDriveMs_ > COMMAND_TIMEOUT_MS) {
    stopAll("command timeout");
  }

  const uint32_t now = millis();
  if (now - lastTelemetryMs_ >= TELEMETRY_PERIOD_MS) {
    lastTelemetryMs_ = now;
    broadcastTelemetry();
  }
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
  ws_.broadcastTXT(out);
}

void WebController::handleStatus() {
  JsonDocument doc;
  doc["fw"] = FW_VERSION;
  doc["host"] = HOSTNAME;
  doc["ip"] = wifiStatus().ip.toString();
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
// mapping, camera address and language without any manual setup.
static const char* const kConfigPath = "/config.json";
static const size_t kConfigMaxBytes = 2048;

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
      JsonDocument doc;
      doc["type"] = "hello";
      doc["fw"] = FW_VERSION;
      doc["host"] = HOSTNAME;
      doc["wsPort"] = WS_PORT;
      doc["armed"] = armed_;
      String out;
      serializeJson(doc, out);
      ws_.sendTXT(client, out);
      break;
    }
    case WStype_DISCONNECTED:
      Serial.printf("[ws] client %u disconnected\n", client);
      if (client == controlOwner_) {
        controlOwner_ = 255;
        if (armed_) stopAll("control link lost");
      }
      break;
    case WStype_TEXT: {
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
    // A panel that vanished without closing its socket (Wi-Fi drop, closed tab,
    // sleeping laptop) must not lock out the next one. Owners send a heartbeat,
    // so silence for a few seconds means the claim can be taken over.
    const bool stale = controlOwner_ != 255
        && (millis() - ownerSeenMs_ > CONTROL_OWNER_TIMEOUT_MS);
    if (controlOwner_ == 255 || controlOwner_ == client || stale) {
      if (stale) {
        Serial.printf("[ctrl] client %u took over from silent client %u\n", client,
                      controlOwner_);
        controlOwner_ = client;
        ownerSeenMs_ = millis();
        if (armed_) stopAll("control link lost");
      }
      controlOwner_ = client;
      ownerSeenMs_ = millis();
      JsonDocument reply;
      reply["type"] = "claimed";
      reply["client"] = client;
      String out;
      serializeJson(reply, out);
      ws_.sendTXT(client, out);
      Serial.printf("[ctrl] client %u claimed control\n", client);
    } else {
      sendError(client, "another client owns control");
    }
    return;
  }

  if (strcmp(type, "release") == 0) {
    if (isOwner) {
      controlOwner_ = 255;
      if (armed_) stopAll("control released");
      sendAck(client, "release");
    }
    return;
  }

  if (!isOwner) {
    sendError(client, "not the control owner");
    return;
  }

  if (strcmp(type, "arm") == 0) {
    const bool want = doc["armed"] | false;
    if (want) {
      fault_ = false;
      faultText_ = "";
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

  if (strcmp(type, "stop") == 0) {
    stopAll("operator stop");
    sendAck(client, "stopped");
    return;
  }

  if (strcmp(type, "clear") == 0) {
    fault_ = false;
    faultText_ = "";
    sendAck(client, "cleared");
    return;
  }

  if (strcmp(type, "servo") == 0) {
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
  doc["ssid"] = wifiStatus().ssid;
  doc["clients"] = static_cast<int>(ws_.connectedClients());
  doc["control"] = controlOwner_ == 255 ? -1 : static_cast<int>(controlOwner_);
  doc["heap"] = ESP.getFreeHeap();
  doc["fw"] = FW_VERSION;

  // Not wired yet: reported as null so the UI shows "no reading" instead of 0.
  doc["distance"] = nullptr;
  JsonArray bump = doc["bump"].to<JsonArray>();
  bump.add(false);
  bump.add(false);

  JsonArray servos = doc["servos"].to<JsonArray>();
  for (float value : servos_) servos.add(value);

  JsonObject lights = doc["lights"].to<JsonObject>();
  lights["front"] = lightFront_;
  lights["rear"] = lightRear_;
  lights["beacon"] = lightBeacon_;

  String out;
  serializeJson(doc, out);
  ws_.broadcastTXT(out);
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
