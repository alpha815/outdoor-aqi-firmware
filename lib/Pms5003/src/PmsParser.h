#pragma once
// Byte-wise, non-blocking PMS5003 frame parser. Pure C++ (host-testable).
//
// Frame: 0x42 0x4D | len_hi len_lo (=28) | 13 × u16 data | u16 checksum (sum of bytes 0..29)
// Resynchronises on any header, length or checksum error.

#include <stdint.h>
#include "PmsFrame.h"

class PmsParser
{
public:
  static constexpr uint8_t kFrameLen = 32;

  struct Stats
  {
    uint32_t frames = 0;
    uint32_t checksumErrors = 0;
    uint32_t lengthErrors = 0;
    uint32_t bytesDiscarded = 0; // bytes skipped while hunting for a header
  };

  // Feed one byte. Returns true when this byte completed a valid frame (written to `out`).
  bool feed(uint8_t b, PmsFrame &out);

  void reset() { _idx = 0; }
  const Stats &stats() const { return _stats; }
  void clearStats() { _stats = Stats(); }

private:
  static void decode(const uint8_t *buf, PmsFrame &out);

  uint8_t _buf[kFrameLen];
  uint8_t _idx = 0;
  Stats _stats;
};
