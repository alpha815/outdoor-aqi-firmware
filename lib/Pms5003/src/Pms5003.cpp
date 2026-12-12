#ifdef ARDUINO // host unit tests only use PmsParser / PmsFrame

#include "Pms5003.h"

void Pms5003::begin(HardwareSerial &serial, int8_t rxPin, int8_t txPin, int8_t setPin, int8_t resetPin,
                    uint32_t baud)
{
  _serial = &serial;
  _setPin = setPin;
  _resetPin = resetPin;

  if (_resetPin >= 0)
  {
    pinMode(_resetPin, OUTPUT);
    digitalWrite(_resetPin, HIGH);
  }
  if (_setPin >= 0)
    pinMode(_setPin, OUTPUT);

  _serial->begin(baud, SERIAL_8N1, rxPin, txPin);

  // Start asleep; the application decides when to run the fan.
  sleep();
}

void Pms5003::wake()
{
  if (_awake)
    return;
  if (_setPin >= 0)
    digitalWrite(_setPin, HIGH);
  _awake = true;
  _wakeMs = millis();
  _wakeCount++;
  flushInput();
}

void Pms5003::sleep()
{
  if (_setPin >= 0)
    digitalWrite(_setPin, LOW);
  else
    return; // can't sleep without SET wired: stay awake and keep parsing
  _awake = false;
  flushInput();
}

void Pms5003::hardReset()
{
  if (_resetPin < 0)
    return;
  digitalWrite(_resetPin, LOW);
  delay(10);
  digitalWrite(_resetPin, HIGH);
  _wakeMs = millis(); // fan restarts: warm-up starts over
  flushInput();
}

bool Pms5003::poll(PmsFrame &out)
{
  if (!_serial)
    return false;
  while (_serial->available() > 0)
  {
    int c = _serial->read();
    if (c < 0)
      break;
    if (_parser.feed((uint8_t)c, out))
    {
      _lastFrameMs = millis() | 1;
      return true;
    }
  }
  return false;
}

void Pms5003::flushInput()
{
  if (_serial)
    while (_serial->available() > 0)
      _serial->read();
  _parser.reset();
}

#endif // ARDUINO
