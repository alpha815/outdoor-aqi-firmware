#pragma once
// Plantower PMS5003 driver: UART transport + SET-pin sleep control.
//
// - Sensor runs in its default "active" mode and streams a frame every ~0.2–2.3 s while awake.
// - SET pin HIGH = running, LOW = sleep (fan and laser off).
// - Datasheet: data is only stable ≥ 30 s after wake (fan spin-up). Warm-up policy is the
//   caller's job; awakeForMs() gives the elapsed time.
// - poll() is non-blocking: call it often (RX buffer is 256 B ≈ 8 frames).

#include <Arduino.h>
#include "PmsFrame.h"
#include "PmsParser.h"

class Pms5003
{
public:
  // setPin / resetPin < 0 = not wired.
  void begin(HardwareSerial &serial, int8_t rxPin, int8_t txPin, int8_t setPin, int8_t resetPin = -1,
             uint32_t baud = 9600);

  void wake();
  void sleep();
  bool awake() const { return _awake; }
  uint32_t awakeForMs() const { return _awake ? millis() - _wakeMs : 0; }

  // Consumes available bytes until one valid frame is parsed. Returns true if `out` was filled.
  bool poll(PmsFrame &out);

  // Pulse RESET (if wired).
  void hardReset();

  uint32_t lastFrameMs() const { return _lastFrameMs; } // 0 = none yet
  uint32_t wakeCount() const { return _wakeCount; }
  const PmsParser::Stats &stats() const { return _parser.stats(); }

private:
  void flushInput();

  HardwareSerial *_serial = nullptr;
  int8_t _setPin = -1;
  int8_t _resetPin = -1;
  bool _awake = false;
  uint32_t _wakeMs = 0;
  uint32_t _lastFrameMs = 0;
  uint32_t _wakeCount = 0;
  PmsParser _parser;
};
