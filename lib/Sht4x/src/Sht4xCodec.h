#pragma once
// Pure (hardware-free) helpers for the SHT4x: CRC and raw → physical conversion.
// Kept separate from the I2C driver so they can be unit-tested on the host.

#include <stdint.h>

namespace sht4x
{

  // Sensirion CRC-8: polynomial 0x31, init 0xFF, no reflection, no final XOR.
  inline uint8_t crc8(const uint8_t *data, uint8_t len)
  {
    uint8_t crc = 0xFF;
    for (uint8_t i = 0; i < len; i++)
    {
      crc ^= data[i];
      for (uint8_t bit = 0; bit < 8; bit++)
        crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
    }
    return crc;
  }

  // Datasheet: T[°C] = -45 + 175 * S_T / (2^16 - 1)
  inline float rawToCelsius(uint16_t raw)
  {
    return -45.0f + 175.0f * (float)raw / 65535.0f;
  }

  // Datasheet: RH[%] = -6 + 125 * S_RH / (2^16 - 1), then cropped to 0..100.
  inline float rawToHumidity(uint16_t raw)
  {
    float rh = -6.0f + 125.0f * (float)raw / 65535.0f;
    if (rh < 0.0f)
      rh = 0.0f;
    if (rh > 100.0f)
      rh = 100.0f;
    return rh;
  }

  // Validates the two CRC-protected words of a 6-byte response and extracts them.
  inline bool decodeWords(const uint8_t buf[6], uint16_t &w0, uint16_t &w1)
  {
    if (crc8(&buf[0], 2) != buf[2] || crc8(&buf[3], 2) != buf[5])
      return false;
    w0 = (uint16_t)((buf[0] << 8) | buf[1]);
    w1 = (uint16_t)((buf[3] << 8) | buf[4]);
    return true;
  }

} // namespace sht4x
