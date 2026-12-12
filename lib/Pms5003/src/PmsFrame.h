#pragma once
// PMS5003 data frame + averaging. Pure C++, no Arduino dependency.

#include <stdint.h>

struct PmsFrame
{
  // "CF=1" (standard particle, factory-calibration) concentrations, µg/m³
  uint16_t pm1_cf1;
  uint16_t pm25_cf1;
  uint16_t pm10_cf1;
  // "Atmospheric environment" concentrations, µg/m³
  uint16_t pm1_atm;
  uint16_t pm25_atm;
  uint16_t pm10_atm;
  // Particle counts per 0.1 L of air, diameter ≥ given size
  uint16_t n03;
  uint16_t n05;
  uint16_t n10;
  uint16_t n25;
  uint16_t n50;
  uint16_t n100;
  // Reserved word of the frame: firmware version + error code
  uint8_t version;
  uint8_t errorCode;

  static constexpr int kValueCount = 12;
  // Member pointers in frame order, for generic loops (averaging, printing).
  static constexpr uint16_t PmsFrame::*kValues[kValueCount] = {
      &PmsFrame::pm1_cf1, &PmsFrame::pm25_cf1, &PmsFrame::pm10_cf1,
      &PmsFrame::pm1_atm, &PmsFrame::pm25_atm, &PmsFrame::pm10_atm,
      &PmsFrame::n03, &PmsFrame::n05, &PmsFrame::n10,
      &PmsFrame::n25, &PmsFrame::n50, &PmsFrame::n100};
};

// Arithmetic mean of N frames, rounded to nearest. Version/error code come from the last frame.
class PmsAverager
{
public:
  void reset()
  {
    for (auto &s : _sum)
      s = 0;
    _n = 0;
  }

  void add(const PmsFrame &f)
  {
    for (int i = 0; i < PmsFrame::kValueCount; i++)
      _sum[i] += f.*PmsFrame::kValues[i];
    _last = f;
    _n++;
  }

  uint16_t count() const { return _n; }

  // Undefined (zeros) when count() == 0.
  PmsFrame mean() const
  {
    PmsFrame out = _last;
    for (int i = 0; i < PmsFrame::kValueCount; i++)
      out.*PmsFrame::kValues[i] = _n ? (uint16_t)((_sum[i] + _n / 2) / _n) : 0;
    return out;
  }

private:
  uint32_t _sum[PmsFrame::kValueCount] = {};
  uint16_t _n = 0;
  PmsFrame _last = {};
};
