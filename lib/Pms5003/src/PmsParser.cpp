#include "PmsParser.h"

namespace
{
  constexpr uint8_t START1 = 0x42;
  constexpr uint8_t START2 = 0x4D;
  constexpr uint16_t DATA_LEN = 28; // PMS5003 (PMS7003 also 28; PMS3003 is 20)
}

bool PmsParser::feed(uint8_t b, PmsFrame &out)
{
  switch (_idx)
  {
  case 0:
    if (b != START1)
    {
      _stats.bytesDiscarded++;
      return false;
    }
    break;

  case 1:
    if (b != START2)
    {
      if (b == START1)
      {
        // 0x42 0x42 0x4D …: drop the first 0x42, this one may be the real start (_idx stays 1).
        _stats.bytesDiscarded++;
        return false;
      }
      _stats.bytesDiscarded += 2;
      _idx = 0;
      return false;
    }
    break;

  case 3:
  {
    uint16_t len = (uint16_t)((_buf[2] << 8) | b);
    if (len != DATA_LEN)
    {
      _stats.lengthErrors++;
      _idx = 0;
      return false;
    }
    break;
  }
  }

  _buf[_idx++] = b;
  if (_idx < kFrameLen)
    return false;

  _idx = 0;

  uint16_t sum = 0;
  for (uint8_t i = 0; i < kFrameLen - 2; i++)
    sum += _buf[i];
  uint16_t rx = (uint16_t)((_buf[30] << 8) | _buf[31]);
  if (sum != rx)
  {
    _stats.checksumErrors++;
    return false;
  }

  decode(_buf, out);
  _stats.frames++;
  return true;
}

void PmsParser::decode(const uint8_t *buf, PmsFrame &out)
{
  // Data words start at byte 4.
  for (int i = 0; i < PmsFrame::kValueCount; i++)
  {
    const uint8_t *p = &buf[4 + 2 * i];
    out.*PmsFrame::kValues[i] = (uint16_t)((p[0] << 8) | p[1]);
  }
  out.version = buf[28];
  out.errorCode = buf[29];
}
