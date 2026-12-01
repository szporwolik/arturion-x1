#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <WebServer.h>
#include <WebSocketsServer.h>

#include "config.h"
#include "drive.h"

// Serves the mission-control panel from LittleFS and owns the control socket.
//
// Protocol (JSON over WebSocket, port WS_PORT):
//   client -> rover : hello, claim, release, arm, drive, stop, servo, light, ping
//   rover -> client : hello, claimed, ack, error, pong, telemetry (10 Hz)
class WebController {
 public:
  explicit WebController(Drive& drive);

  void begin();
  void loop();
  void logSummary(Stream& log);

 private:
  void handleStatic();
  void handleStatus();
  void handleConfigGet();
  void handleConfigPost();
  void handleSnapshot();
  void onWsEvent(uint8_t client, WStype_t type, uint8_t* payload, size_t length);
  void handleCommand(uint8_t client, const char* type, JsonVariantConst doc);
  void broadcastTelemetry();
  void updateDrive();
  void stopAll(const char* reason);
  void sendError(uint8_t client, const char* message);
  void sendAck(uint8_t client, const char* what);
  String mimeFor(const String& path) const;

  Drive& drive_;
  WebServer http_{HTTP_PORT};
  WebSocketsServer ws_{WS_PORT};

  bool armed_ = false;
  bool fault_ = false;
  String faultText_;
  float throttle_ = 0.0f;
  float steer_ = 0.0f;

  uint8_t controlOwner_ = 255;  // 255 = nobody
  uint32_t ownerSeenMs_ = 0;    // last message from the owner, for stale detection
  // Telemetry is pushed, not polled. A client that stops talking (frozen tab,
  // sleeping laptop) is also a client that stops reading, and a blocking write
  // to it stalls this whole loop - so remember when each one last spoke and
  // leave the quiet ones out.
  uint32_t clientSeenMs_[WEBSOCKETS_SERVER_CLIENT_MAX] = {0};
  uint8_t clientMisses_[WEBSOCKETS_SERVER_CLIENT_MAX] = {0};
  uint32_t lastDriveMs_ = 0;
  uint32_t lastTelemetryMs_ = 0;
  uint32_t lastDriveUpdateMs_ = 0;
  uint32_t lastSeq_ = 0;
  uint32_t commands_ = 0;

  // Load estimate: the share of wall time spent inside this loop, sampled once
  // per second. Cheap enough to keep at 10 Hz telemetry.
  uint32_t busyUs_ = 0;
  uint32_t windowStartUs_ = 0;
  uint8_t cpuPercent_ = 0;

  float servos_[6] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
  bool lightFront_ = false;
  bool lightRear_ = false;
  bool lightBeacon_ = false;
};
