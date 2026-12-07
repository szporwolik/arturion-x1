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
#include "safety.h"

// The frame writer in the Arduino core can wait a full second per retry - ten
// retries - for a socket to become writable, so one congested client stalls the
// control loop for seconds. On a weak link that happens with no misbehaving peer
// at all: the peer's window is simply closed. So the frames this class sends are
// framed here and written with MSG_DONTWAIT instead of through the library; only
// the socket handle is needed, which is why it is asked for through a subclass
// just deep enough to hand it out.
class RoverWebSockets : public WebSocketsServer {
 public:
  RoverWebSockets() : WebSocketsServer(WS_PORT) {}
  WEBSOCKETS_NETWORK_CLASS* socketOf(uint8_t client) const {
    if (client >= WEBSOCKETS_SERVER_CLIENT_MAX) return nullptr;
    return _clients[client].tcp;
  }
};

// Which way the board last restarted, straight from the ROM: "brownout" during a
// drive is a power problem, "panic" or a watchdog is a firmware one, and the
// difference is invisible from the panel unless the rover says it.
const char* resetReasonName();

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

  // Parks the two camera joints in the middle of their windows at boot and marks them
  // as driven, so the ramp and the hold timeout leave them alone: this is a starting
  // pose, not a command that has to be refreshed 25 times a second. Returns false when
  // there is no servo driver to talk to.
  bool centreCameraAtBoot();

  // For the status LED: who is listening, and whether the wheels are live.
  bool panelConnected() const {
    for (uint8_t i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i += 1) {
      if (clientReady_[i]) return true;
    }
    return false;
  }
  bool armed() const { return armed_; }
  // True while any joint is still being refreshed, which is the same condition
  // that keeps the warning beep going: the arm (and the camera head) are live.
  // The beacon on the roof reads this, so a glance from across the yard says
  // "something on this rover is being driven" without listening for the sound.
  bool servosActive() const {
    for (uint8_t i = 0; i < 6; i += 1) {
      if (servoDriven_[i]) return true;
    }
    return false;
  }
  // The last time anything at all arrived from the network (a WebSocket frame or
  // an HTTP request). net_wifi uses it to tell "nobody is using me" from "the
  // link claims to be up but carries nothing".
  uint32_t lastInboundMs() const { return lastInboundMs_; }

 private:
  void handleStatic();
  void handleStatus();
  void handleConfigGet();
  void handleConfigPost();
  void handlePanelUpload();
  void handlePanelDone();
  // Repairs a swap that a restart interrupted: the previous panel is renamed back if
  // the new one never made it into place.
  void panelRecoverSwap();
  void onWsEvent(uint8_t client, WStype_t type, uint8_t* payload, size_t length);
  void handleCommand(uint8_t client, const char* type, JsonVariantConst doc);
  void handleTestArm(uint8_t client, JsonVariantConst doc);
  void handleTestDrive(uint8_t client, JsonVariantConst doc);
  void handlePowerCommand(uint8_t client, JsonVariantConst doc);
  void handleDriveConfig(uint8_t client, JsonVariantConst doc);
  void handleServoConfig(uint8_t client, JsonVariantConst doc);
  void handleSoundCommand(uint8_t client, JsonVariantConst doc);
  void stopTest(const char* reason);
  void broadcastTelemetry();
  void sendEveryone(String& out, bool force = false);
  // Every frame the rover sends leaves through this queue. `critical` frames
  // (a fault, a hand-over, an ack) are worth waiting for and are appended;
  // telemetry is worth replacing, because the next tick has fresher numbers.
  bool queueFrame(uint8_t client, const String& payload, bool critical);
  void pumpSends();
  void resetSend(uint8_t client);
  bool flushClient(uint8_t client, uint32_t nowMs);
  // A client that can be talked to: TCP accepted *and* WebSocket upgraded.
  bool canSend(uint8_t client) const {
    return client < WEBSOCKETS_SERVER_CLIENT_MAX && clientReady_[client];
  }
  void updateDrive();
  void stopAll(const char* reason);
  // Stop and disarm without latching a fault: a dropped control link is not an
  // operator error and must not need a manual clear before driving again.
  void releaseDrive(const char* reason);
  // Walks every driven joint towards its target, one pulse per SERVO_RAMP_MS.
  void rampServos();
  // Cancels an unfinished ramp at the position already written to the chip.
  void freezeServos();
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
  // Whether the WebSocket handshake has finished. WebSocketsServer's
  // clientIsConnected() answers true from the moment the TCP socket is accepted
  // (status WSC_HEADER), and a frame written into a socket that is still
  // negotiating destroys the HTTP 101 the browser is waiting for - the panel then
  // fails with "Expected HTTP/" and never connects at all. Nothing may be sent to
  // a client that has not completed the upgrade.
  bool clientReady_[WEBSOCKETS_SERVER_CLIENT_MAX] = {false};
  // Counters for the frames the link would not take: they are what turns "the
  // panel fell into simulation on a bad link" into a number.
  uint32_t txSkipped_ = 0;
  uint32_t txSlow_ = 0;
  uint16_t txMaxMs_ = 0;
  uint32_t governorSlow_ = 0;      // txSlow_ at the last governor tick
  uint32_t governorSkipped_ = 0;   // txSkipped_ at the last governor tick
  uint32_t lastLoopMs_ = 0;      // start of the previous pass, for stall detection
  uint16_t loopStalls_ = 0;
  uint16_t stallMaxMs_ = 0;      // worst pass gap since the last governor tick
  uint16_t stallWindowMs_ = 0;   // ...and the one published in `net`
  int16_t socketRoom_ = -3;                              // last writability probe
  // The send queue, one slot set per client: the frame being written (with how
  // far into it the socket has got) and one frame waiting behind it. Two slots,
  // not a ring: a rover state is not a stream of records, and a panel that is
  // behind wants the newest reading rather than every reading.
  String sendHead_[WEBSOCKETS_SERVER_CLIENT_MAX];
  size_t sendOff_[WEBSOCKETS_SERVER_CLIENT_MAX] = {0};
  // When the frame in the head slot began to go on the wire: its age is what the
  // whole frame cost, which is the governor's input.
  uint32_t sendStartMs_[WEBSOCKETS_SERVER_CLIENT_MAX] = {0};
  // When this client last took a byte: its age answers "has this peer stopped
  // reading", which is a different question from the one above.
  uint32_t sendSinceMs_[WEBSOCKETS_SERVER_CLIENT_MAX] = {0};
  String sendNext_[WEBSOCKETS_SERVER_CLIENT_MAX];
  bool sendNextCritical_[WEBSOCKETS_SERVER_CLIENT_MAX] = {false};
  // Closes found while flushing are done after the pass: ws_.disconnect() calls
  // back into this class, and re-entering the send loop from inside it is how the
  // same slot gets touched twice.
  bool closePending_[WEBSOCKETS_SERVER_CLIENT_MAX] = {false};
  bool pumping_ = false;
  uint32_t lastInboundMs_ = 0;
  // Reused by every telemetry frame: the heap on this board is one pool shared
  // with lwIP, and rebuilding 1.4 kB of JSON ten times a second fragmented it
  // until large TCP transfers stopped working (2026-12-04).
  JsonDocument telemetryDoc_;
  String telemetryOut_;
  // The last refusal sent to each client: a queue of frames the rover has
  // already said "no" to must not become a queue of blocking writes.
  uint32_t clientErrMs_[WEBSOCKETS_SERVER_CLIENT_MAX] = {0};
  // Telemetry rate governor: 1 = every frame (10 Hz) ... 5 = one frame in five.
  uint8_t telemetryDivider_ = 1;
  uint8_t telemetryTick_ = 0;
  uint32_t governorMs_ = 0;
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
  // `servos_` is where the operator wants the joint, `servoOut_` where it is being
  // driven now and `servoApplied_` the value the chip was last given (-1 = no pulse
  // yet, so the joint is slack). A joint is only ramped once something has been
  // asked of it: nothing may move on boot.
  float servoOut_[6] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
  float servoApplied_[6] = {-1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f};
  bool servoDriven_[6] = {false, false, false, false, false, false};
  // When each channel was last told to hold. The arm is only powered while somebody is
  // holding a button: the panel repeats its servo frames while held, and a channel that
  // has not been refreshed within SERVO_HOLD_TIMEOUT_MS is released rather than left
  // humming against gravity. Same rule the buzzer uses.
  uint32_t servoHoldMs_[6] = {0, 0, 0, 0, 0, 0};
  // pca9685().generation() as of the last ramp pass. A change means the chip was
  // rebuilt and holds nothing, so servoApplied_ stops being true and every driven
  // joint is written again.
  uint16_t servoGeneration_ = 0;
  float servoSlewPerSec_ = SERVO_SLEW_PER_SEC;
  uint32_t lastServoRampMs_ = 0;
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
  // Received and written are counted apart on purpose: adding only what the write
  // reported let a short write shrink both the file and the expectation, so a
  // truncated upload could satisfy "size == bytes". One number says what arrived,
  // the other what reached the disk, and they have to agree.
  size_t panelReceived_ = 0;
  size_t panelWritten_ = 0;
  long panelDeclared_ = 0;   // Content-Length, 0 when the client did not say
  const char* panelError_ = "";
  uint32_t panelRestartMs_ = 0;
};
