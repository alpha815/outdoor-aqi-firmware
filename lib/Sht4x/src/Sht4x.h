#pragma once
// Sensirion SHT4x temperature / humidity driver.
//
// - Blocking (measure / heat) and non-blocking (start* + resultReady + readResult) APIs.
//   The non-blocking API lets a state machine run a 1 s heater pulse without stalling the loop.
// - Heater duty is limited to 10 % (datasheet maximum): after a pulse of length d, the next
//   pulse is refused until 9·d has passed.
// - The reading returned at the end of a heater pulse is taken while the die is hot and is
//   NOT an ambient value. Callers must discard it.

#include <Arduino.h>
#include <Wire.h>
#include "Sht4xCodec.h"

class Sht4x
{
public:
  enum class Precision : uint8_t
  {
    High,
    Medium,
    Low
  };

  enum class HeaterPower : uint8_t
  {
    P200mW,
    P110mW,
    P20mW
  };

  enum class HeaterDuration : uint8_t
  {
    Long1s,
    Short100ms
  };

  enum class Error : uint8_t
  {
    None,
    I2cWrite,   // command not ACKed
    I2cRead,    // short read / NACK on read
    Crc,        // CRC mismatch in response
    Busy,       // a command is still in progress
    NotStarted, // readResult() without a started command
    Cooldown,   // heater refused: duty-cycle guard
  };

  struct Reading
  {
    float temperature; // °C
    float humidity;    // %RH, 0..100
  };

  static constexpr uint8_t kDefaultAddress = 0x44;

  bool begin(TwoWire &wire = Wire, uint8_t address = kDefaultAddress);

  // True if the device ACKs its address.
  bool probe();
  bool softReset();
  bool readSerial(uint32_t &serial);

  // ---- Blocking ----
  bool measure(Reading &out, Precision precision = Precision::High);
  // Runs a heater pulse and waits for it. `hotReading` (optional) receives the reading taken
  // at the end of the pulse (die is hot: not an ambient value).
  bool heat(HeaterPower power, HeaterDuration duration, Reading *hotReading = nullptr);

  // ---- Non-blocking ----
  bool startMeasurement(Precision precision = Precision::High);
  bool startHeater(HeaterPower power, HeaterDuration duration);
  bool busy() const { return _pending != Pending::None; }
  bool resultReady() const; // conversion / heater time has elapsed
  bool readResult(Reading &out);
  bool pendingIsHeater() const { return _pending == Pending::Heater; }

  // ---- Heater bookkeeping ----
  uint32_t heaterCooldownRemainingMs() const;
  uint32_t heaterActivations() const { return _heaterCount; }
  uint32_t lastHeaterEndMs() const { return _heaterEndMs; } // 0 = never

  Error lastError() const { return _err; }
  static const char *errorName(Error e);

private:
  enum class Pending : uint8_t
  {
    None,
    Measure,
    Heater
  };

  bool sendCommand(uint8_t cmd);
  bool readWords(uint16_t &w0, uint16_t &w1);
  static uint8_t heaterCommand(HeaterPower p, HeaterDuration d);
  static uint32_t heaterDurationMs(HeaterDuration d);

  TwoWire *_wire = nullptr;
  uint8_t _addr = kDefaultAddress;
  Error _err = Error::None;

  Pending _pending = Pending::None;
  uint32_t _startedMs = 0;
  uint32_t _waitMs = 0;

  uint32_t _heaterCount = 0;
  uint32_t _heaterEndMs = 0;      // when the last pulse finished (0 = never)
  uint32_t _heaterCooldownMs = 0; // required off-time after the last pulse
};
