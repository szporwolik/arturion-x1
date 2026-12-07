#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

// KY-006 passive buzzer.
//
// A passive element only makes a sound while a square wave reaches it, so this
// class owns one LEDC channel and decides what that channel plays. Three states,
// in priority order:
//
//   SILENT       - duty 0, nothing audible
//   WARNING_BEEP - 250 ms of 2.8 kHz at quarter duty, 750 ms of silence, repeating,
//                  while LB or RB is held (the operator has the engines live)
//   STRAIN       - three rising notes (1.2, 1.6, 2 kHz, 90 ms each) then 900 ms of
//                  quiet, repeating while the arm's current says it is fighting
//                  something. A shape rather than a pitch, so it cannot be mistaken
//                  for the beep below it or the horn above it.
//   TUNE         - "Wlazł kotek na płotek", note by note, while the D-pad's right
//                  key is held: the one sound on this rover that is not a signal
//                  but a song.
//   HAPPY / SAD  - eight one-shot interjections, one per D-pad key on each shoulder:
//                  four bright shapes with LB held, four drooping ones with RB held.
//   HORN         - a steady 2 kHz at half duty, which wins over both patterns; when
//                  it is released the pattern that stands resumes where it left off
//   BATTERY      - two soft notes (660, 520 Hz) at quarter duty, played once each
//                  time the rail stays under the low-battery threshold long enough.
//                  A shape rather than a pitch, and the quietest thing here, because
//                  it repeats for the rest of the mission and must not compete with
//                  the alarms: it sits below the horn and the strain alarm and above
//                  the music, so it is heard whatever else is going on.
//
// Priority is horn, then strain, then battery, then the tune, then the warning beep:
// the two alarms outrank everything, a flat pack outranks a song, and the music
// outranks the "engines live" reminder.
//
// 2 kHz is the loud one on this element: measured by ear on 2026-12-04 with both
// tones at half duty, so the horn gets the pitch that carries and the beep the
// quieter one. The numbers themselves live in config.h.
//
// Nothing here blocks: the pattern is a timestamp and two durations, and the only
// hardware calls are LEDC writes. The channel sits in the second speed group, so
// its timer is not the one driving the motors.
class Buzzer {
 public:
  enum class State : uint8_t { Silent, WarningBeep, Strain, Battery, Tune, Happy, Sad, Horn };

  // One melody step: a pitch and how long it lasts. 0 Hz is a rest.
  struct Note {
    uint16_t hz;
    uint16_t ms;
  };

  void begin();
  void loop(uint32_t nowMs);

  // All three are hold-to-sound: the panel repeats them while a button is down, and
  // a request that stops arriving expires on its own.
  void requestWarning(bool on, uint32_t nowMs);
  void requestHorn(bool on, uint32_t nowMs);
  void requestTune(bool on, uint32_t nowMs);
  // An interjection: one shot, no timeout, over as soon as its notes are. `dir` picks
  // which of the four motifs for that mood: 0 up, 1 down, 2 left, 3 right.
  void requestSay(bool happy, uint8_t dir);

  // "I am alive" and "I am ready", played while the rover is still starting up. This
  // one BLOCKS: it runs from setup, where there is nothing else to do, and the loop
  // must never wait for a tune.
  void jingle(bool ready);
  // Not a request: the rover's own measurement of its arm. It has no timeout,
  // because the current that raised it is also what drops it.
  void requestStrain(bool on, uint32_t nowMs);
  // One soft two-note chirp, played once and then forgotten. The low-battery watch
  // decides how often; this only makes the sound.
  void requestBattery();

  // Failsafe: everything off now, and nothing comes back until asked again.
  void silence(const char* reason);

  State state() const { return state_; }
  const char* stateName() const { return stateName(state_); }
  static const char* stateName(State state);
  bool sounding() const { return toneOn_; }
  // True while the panel keeps asking for the warning beep, which is what LB or RB
  // being held means. It expires on its own, so a lost release cannot leave it on.
  bool warningRequested() const { return warning_; }
  bool tuneRequested() const { return tune_; }
  uint16_t toneHz() const { return toneHz_; }
  uint16_t beeps() const { return beeps_; }

  void fillJson(JsonObject out, uint32_t nowMs) const;

 private:
  State wantedState() const;
  void setState(State next, uint32_t nowMs);
  bool applyTone(uint16_t hz);
  void gate(bool on);

  State state_ = State::Silent;
  bool warning_ = false;
  bool horn_ = false;
  bool tune_ = false;
  bool strain_ = false;
  bool battery_ = false;
  // 0 = nothing, 1 = happy, 2 = sad; sayDir_ picks which of the four motifs.
  uint8_t say_ = 0;
  uint8_t sayDir_ = 0;
  bool toneOn_ = false;
  bool attached_ = false;
  uint16_t toneHz_ = 0;
  uint32_t phaseMs_ = 0;
  uint32_t warningSeenMs_ = 0;
  uint32_t hornSeenMs_ = 0;
  uint32_t tuneSeenMs_ = 0;
  uint8_t strainStep_ = 0;
  uint8_t batteryStep_ = 0;
  uint8_t tuneStep_ = 0;
  uint8_t sayStep_ = 0;
  uint16_t beeps_ = 0;
};
