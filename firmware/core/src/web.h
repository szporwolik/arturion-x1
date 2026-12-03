#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <FS.h>
#include <WebServer.h>
#include <WebSocketsServer.h>

#include "buzzer.h"
#include "config.h"
#include "drive.h"
#include "environment_sensor.h"
#include "i2c_bus.h"
#include "power_monitor.h"
#include "range_sensor.h"

// The frame writer in the Arduino core can wait a full second per retry - ten
// retries - for a socket to become writable, so one congested client stalls the
// control loop for seconds. On a weak link that happens with no misbehaving peer
// at all: the peer's window is simply closed. The socket itself is private to
// WebSocketsServer, so ask for it through a subclass just deep enough to hand it
// out, and skip a frame rather than wait for it.
class RoverWebSockets : public WebSocketsServer {
 public:
  RoverWebSockets() : WebSocketsServer(WS_PORT) {}
  WEBSOCKETS_NETWORK_CLASS* socketOf(uint8_t client) const {
    if (client >= WEBSOCKETS_SERVER_CLIENT_MAX) return nullptr;
    return _clients[client].tcp;
  }
};

// Serves the mission-control panel from LittleFS and owns the control socket.
//
// Protocol (JSON over WebSocket, port WS_PORT):
//   client -> rover : hello, claim, release, arm, drive, stop, servo, light, ping
//   rover -> client : hello, claimed, owner, ack, error, pong, telemetry (10 Hz)
//
// Control: exactly one panel holds the sticks. The newest panel takes it when it
// connects, so a child who just opened the page can drive; every other panel is
// told who has it (`owner`) and shows a full-page hand-over notice.
class WebController {
 public:
  WebController(Drive& drive, PowerMonitor& power, RangeMonitor& range, Buzzer& buzzer,
                EnvironmentSensor& env);

  void begin();
  void loop();
  void logSummary(Stream& log);

  // For the status LED: who is listening, and whether the wheels are live.
  bool panelConnected() { return ws_.connectedClients() > 0; }
  bool armed() const { return armed_; }

 private:
  void handleStatic();
  void handleStatus();
  void handleConfigGet();
  void handleConfigPost();
  void handlePanelUpload();
  void handlePanelDone();
  void onWsEvent(uint8_t client, WStype_t type, uint8_t* payload, size_t length);
  void handleCommand(uint8_t client, const char* type, JsonVariantConst doc);
  void handleTestArm(uint8_t client, JsonVariantConst doc);
  void handleTestDrive(uint8_t client, JsonVariantConst doc);
  void handlePowerCommand(uint8_t client, JsonVariantConst doc);
  void handleDriveConfig(uint8_t client, JsonVariantConst doc);
  void handleSoundCommand(uint8_t client, JsonVariantConst doc);
  void stopTest(const char* reason);
  void broadcastTelemetry();
  void sendEveryone(String& out, bool force = false);
  bool socketHasRoom(uint8_t client, size_t bytes);
  bool sendTelemetryTo(uint8_t client, String& out, bool force = false);
  void updateDrive();
  void stopAll(const char* reason);
  void sendError(uint8_t client, const char* message);
  void sendAck(uint8_t client, const char* what);
  void grantControl(uint8_t client, const char* why);
  void tellOthersWhoHasControl(uint8_t newOwner);
  uint8_t newestClient(uint8_t exceptClient);
  String mimeFor(const String& path) const;

  Drive& drive_;
  PowerMonitor& power_;
  RangeMonitor& range_;
  Buzzer& buzzer_;
  EnvironmentSensor& env_;
  WebServer http_{HTTP_PORT};
  RoverWebSockets ws_;

  bool armed_ = false;
  bool fault_ = false;
  String faultText_;
  float throttle_ = 0.0f;
  float steer_ = 0.0f;

  uint8_t controlOwner_ = 255;  // 255 = nobody
  uint32_t ownerSeenMs_ = 0;    // last message from the owner, for stale detection
  // Who the other panels are, so the hand-over notice can name the one that has
  // control instead of saying "somebody".
  String clientIp_[WEBSOCKETS_SERVER_CLIENT_MAX];
  String clientName_[WEBSOCKETS_SERVER_CLIENT_MAX];
  uint32_t clientConnectMs_[WEBSOCKETS_SERVER_CLIENT_MAX] = {0};
  // Telemetry is pushed, not polled. A client that stops talking (frozen tab,
  // sleeping laptop) is also a client that stops reading, and a blocking write
  // to it stalls this whole loop - so remember when each one last spoke and
  // leave the quiet ones out.
  uint32_t clientSeenMs_[WEBSOCKETS_SERVER_CLIENT_MAX] = {0};
  uint8_t clientMisses_[WEBSOCKETS_SERVER_CLIENT_MAX] = {0};
  // Counters for the frame we did not send because the socket had no room and
  // the one that took too long anyway: they are what turns "the panel fell into
  // simulation on a bad link" into a number.
  uint32_t txSkipped_ = 0;
  uint32_t txSlow_ = 0;
  uint16_t txMaxMs_ = 0;
  uint32_t lastLoopMs_ = 0;      // start of the previous pass, for stall detection
  uint16_t loopStalls_ = 0;
  int16_t socketRoom_ = -3;                              // last writability probe
  uint8_t clientSkipFrames_[WEBSOCKETS_SERVER_CLIENT_MAX] = {0};
  // The last refusal sent to each client: a queue of frames the rover has
  // already said "no" to must not become a queue of blocking writes.
  uint32_t clientErrMs_[WEBSOCKETS_SERVER_CLIENT_MAX] = {0};
  // Telemetry rate governor: 1 = every frame (10 Hz) ... 5 = one frame in five.
  uint8_t telemetryDivider_ = 1;
  uint8_t telemetryTick_ = 0;
  uint32_t governorMs_ = 0;
  uint32_t governorSlow_ = 0;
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

  // Motor test mode: a separate diagnostic that never runs at the same time as
  // normal driving. Hold-to-run, capped in duty and in time.
  bool testArmed_ = false;
  float testMax_ = TEST_MAX_PWM_DEFAULT;
  float testLeft_ = 0.0f;
  float testRight_ = 0.0f;
  uint32_t testStartMs_ = 0;
  // Power rides every second telemetry frame: 5 Hz for a 60 s trend is plenty,
  // and the frame is the biggest thing on the link after the video.
  uint8_t powerFrameTick_ = 0;

  // POST /api/panel: the file is written as it arrives and only swapped in once
  // it is whole, so these live across the chunks of one upload.
  fs::File panelFile_;
  bool panelUploadOk_ = false;
  size_t panelUploadBytes_ = 0;
  uint32_t panelRestartMs_ = 0;
};
