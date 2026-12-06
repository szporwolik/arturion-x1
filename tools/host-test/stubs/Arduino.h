#pragma once

// A stub of the Arduino API, enough to compile the real firmware sources on a
// Windows host for the tests in tools/host-test. It is not an emulator: nothing
// here schedules a task or drives a pin. What it does is record every write, so a
// test can ask "did the failsafe brake, and did it write the right levels".
//
// Deliberately no `ARDUINO` define: ArduinoJson then compiles as plain C++
// without String/Stream support, which is all these files need.

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#define HIGH 1
#define LOW 0
#define OUTPUT 1
#define INPUT 0

#define constrain(x, lo, hi) ((x) < (lo) ? (lo) : ((x) > (hi) ? (hi) : (x)))

typedef uint8_t byte;

// ---------------------------------------------------------------- test hooks

struct PinWrite {
  int pin;
  int level;
};

struct PinLog {
  PinWrite writes[8192];
  int count = 0;
  int pwmLedc[64] = {0};   // last duty written per pin, by pin number
  void clear() {
    count = 0;
    std::memset(pwmLedc, 0, sizeof(pwmLedc));
  }
};

PinLog& pinLog();
void pinLogClear();

// ------------------------------------------------------------------- Arduino

unsigned long millis();
void delay(unsigned long ms);
void pinMode(uint8_t pin, uint8_t mode);
void digitalWrite(uint8_t pin, uint8_t level);
int digitalRead(uint8_t pin);

// Arduino-ESP32 3.x LEDC API: the pin is the handle.
bool ledcAttach(uint8_t pin, uint32_t freq, uint8_t resolution);
bool ledcWrite(uint8_t pin, uint32_t duty);

// ---------------------------------------------------------------------- Serial

class StubSerial {
 public:
  void begin(unsigned long) {}
  int printf(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    const int written = std::vprintf(fmt, args);
    va_end(args);
    return written;
  }
  void println(const char* text) { std::printf("%s\n", text); }
  void println() { std::printf("\n"); }
  void print(const char* text) { std::printf("%s", text); }
};

extern StubSerial Serial;

// --------------------------------------------------------------------- FreeRTOS

typedef void* TaskHandle_t;
typedef uint32_t TickType_t;

#define pdMS_TO_TICKS(ms) (static_cast<TickType_t>(ms))

// The test never runs the task; it calls one pass directly with made-up times.
int xTaskCreatePinnedToCore(void (*fn)(void*), const char* name, uint32_t stack,
                            void* arg, int priority, TaskHandle_t* handle, int core);
void vTaskDelay(TickType_t ticks);

// --------------------------------------------------------------------- helpers

// Simulated clock, so a test can drive time instead of waiting for it.
void setMillis(unsigned long value);
