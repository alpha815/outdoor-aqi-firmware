#ifdef ARDUINO // host unit tests only use Sht4xCodec.h

#include "Sht4x.h"

namespace
{
  // Commands (SHT4x datasheet, table 7)
  constexpr uint8_t CMD_MEASURE_HIGH = 0xFD;
  constexpr uint8_t CMD_MEASURE_MED = 0xF6;
  constexpr uint8_t CMD_MEASURE_LOW = 0xE0;
  constexpr uint8_t CMD_SERIAL = 0x89;
  constexpr uint8_t CMD_SOFT_RESET = 0x94;
  constexpr uint8_t CMD_HEAT_200_1S = 0x39;
  constexpr uint8_t CMD_HEAT_200_100MS = 0x32;
  constexpr uint8_t CMD_HEAT_110_1S = 0x2F;
  constexpr uint8_t CMD_HEAT_110_100MS = 0x24;
  constexpr uint8_t CMD_HEAT_20_1S = 0x1E;
  constexpr uint8_t CMD_HEAT_20_100MS = 0x15;

  // Max durations from the datasheet, rounded up with margin.
  constexpr uint32_t T_MEASURE_HIGH_MS = 10; // 8.3 ms
  constexpr uint32_t T_MEASURE_MED_MS = 5;   // 4.5 ms
  constexpr uint32_t T_MEASURE_LOW_MS = 2;   // 1.6 ms
  constexpr uint32_t T_SERIAL_MS = 2;
  constexpr uint32_t T_RESET_MS = 2; // 1 ms
  constexpr uint32_t T_HEATER_TAIL_MS = 100; // pulse + final high-precision measurement

  // Heater duty limit 10 %: off-time ≥ 9 × on-time.
  constexpr uint32_t HEATER_OFF_FACTOR = 9;
}

bool Sht4x::begin(TwoWire &wire, uint8_t address)
{
  _wire = &wire;
  _addr = address;
  _pending = Pending::None;
  return probe();
}

bool Sht4x::probe()
{
  _wire->beginTransmission(_addr);
  bool ok = _wire->endTransmission() == 0;
  _err = ok ? Error::None : Error::I2cWrite;
  return ok;
}

bool Sht4x::sendCommand(uint8_t cmd)
{
  _wire->beginTransmission(_addr);
  _wire->write(cmd);
  if (_wire->endTransmission() != 0)
  {
    _err = Error::I2cWrite;
    return false;
  }
  return true;
}

bool Sht4x::readWords(uint16_t &w0, uint16_t &w1)
{
  uint8_t buf[6];
  if (_wire->requestFrom(_addr, (uint8_t)6) != 6)
  {
    _err = Error::I2cRead;
    return false;
  }
  for (uint8_t i = 0; i < 6; i++)
    buf[i] = (uint8_t)_wire->read();

  if (!sht4x::decodeWords(buf, w0, w1))
  {
    _err = Error::Crc;
    return false;
  }
  _err = Error::None;
  return true;
}

bool Sht4x::softReset()
{
  if (busy())
  {
    _err = Error::Busy;
    return false;
  }
  if (!sendCommand(CMD_SOFT_RESET))
    return false;
  delay(T_RESET_MS);
  _err = Error::None;
  return true;
}

bool Sht4x::readSerial(uint32_t &serial)
{
  if (busy())
  {
    _err = Error::Busy;
    return false;
  }
  if (!sendCommand(CMD_SERIAL))
    return false;
  delay(T_SERIAL_MS);
  uint16_t hi, lo;
  if (!readWords(hi, lo))
    return false;
  serial = ((uint32_t)hi << 16) | lo;
  return true;
}

// ---------------- Non-blocking ----------------

bool Sht4x::startMeasurement(Precision precision)
{
  if (busy())
  {
    _err = Error::Busy;
    return false;
  }
  uint8_t cmd;
  switch (precision)
  {
  case Precision::Medium:
    cmd = CMD_MEASURE_MED;
    _waitMs = T_MEASURE_MED_MS;
    break;
  case Precision::Low:
    cmd = CMD_MEASURE_LOW;
    _waitMs = T_MEASURE_LOW_MS;
    break;
  default:
    cmd = CMD_MEASURE_HIGH;
    _waitMs = T_MEASURE_HIGH_MS;
    break;
  }
  if (!sendCommand(cmd))
    return false;
  _startedMs = millis();
  _pending = Pending::Measure;
  _err = Error::None;
  return true;
}

bool Sht4x::startHeater(HeaterPower power, HeaterDuration duration)
{
  if (busy())
  {
    _err = Error::Busy;
    return false;
  }
  if (heaterCooldownRemainingMs() > 0)
  {
    _err = Error::Cooldown;
    return false;
  }
  if (!sendCommand(heaterCommand(power, duration)))
    return false;

  uint32_t onMs = heaterDurationMs(duration);
  _startedMs = millis();
  _waitMs = onMs + T_HEATER_TAIL_MS;
  _pending = Pending::Heater;
  _heaterCount++;
  _heaterCooldownMs = onMs * HEATER_OFF_FACTOR;
  _err = Error::None;
  return true;
}

bool Sht4x::resultReady() const
{
  return busy() && (millis() - _startedMs) >= _waitMs;
}

bool Sht4x::readResult(Reading &out)
{
  if (!busy())
  {
    _err = Error::NotStarted;
    return false;
  }
  if (!resultReady())
  {
    _err = Error::Busy;
    return false;
  }

  bool wasHeater = _pending == Pending::Heater;
  _pending = Pending::None;
  if (wasHeater)
    _heaterEndMs = millis() | 1; // never 0 so "0 = never" stays unambiguous

  uint16_t rawT, rawRh;
  if (!readWords(rawT, rawRh))
    return false;

  out.temperature = sht4x::rawToCelsius(rawT);
  out.humidity = sht4x::rawToHumidity(rawRh);
  return true;
}

// ---------------- Blocking wrappers ----------------

bool Sht4x::measure(Reading &out, Precision precision)
{
  if (!startMeasurement(precision))
    return false;
  delay(_waitMs);
  return readResult(out);
}

bool Sht4x::heat(HeaterPower power, HeaterDuration duration, Reading *hotReading)
{
  if (!startHeater(power, duration))
    return false;
  delay(_waitMs);
  Reading r;
  bool ok = readResult(r);
  if (ok && hotReading)
    *hotReading = r;
  return ok;
}

// ---------------- Heater helpers ----------------

uint32_t Sht4x::heaterCooldownRemainingMs() const
{
  if (_pending == Pending::Heater)
    return UINT32_MAX;
  if (_heaterEndMs == 0)
    return 0;
  uint32_t since = millis() - _heaterEndMs;
  return since >= _heaterCooldownMs ? 0 : _heaterCooldownMs - since;
}

uint8_t Sht4x::heaterCommand(HeaterPower p, HeaterDuration d)
{
  bool longPulse = d == HeaterDuration::Long1s;
  switch (p)
  {
  case HeaterPower::P200mW:
    return longPulse ? CMD_HEAT_200_1S : CMD_HEAT_200_100MS;
  case HeaterPower::P110mW:
    return longPulse ? CMD_HEAT_110_1S : CMD_HEAT_110_100MS;
  default:
    return longPulse ? CMD_HEAT_20_1S : CMD_HEAT_20_100MS;
  }
}

uint32_t Sht4x::heaterDurationMs(HeaterDuration d)
{
  return d == HeaterDuration::Long1s ? 1000 : 100;
}

const char *Sht4x::errorName(Error e)
{
  switch (e)
  {
  case Error::None:
    return "none";
  case Error::I2cWrite:
    return "i2c-write";
  case Error::I2cRead:
    return "i2c-read";
  case Error::Crc:
    return "crc";
  case Error::Busy:
    return "busy";
  case Error::NotStarted:
    return "not-started";
  case Error::Cooldown:
    return "heater-cooldown";
  }
  return "?";
}

#endif // ARDUINO
