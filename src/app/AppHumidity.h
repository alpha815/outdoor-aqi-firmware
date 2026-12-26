#pragma once
// Humidity decisions. No hardware access (host-testable).

#include <stdbool.h>
#include <stdint.h>

// Dew point in °C (Magnus formula, a = 17.62, b = 243.12 °C).
float dew_point(float t, float rh);

// SHT4x correction. t_off: how much it reads too warm (subtracted); the humidity is recomputed
// for the corrected temperature so the dew point stays the same. rh_off: how much the humidity
// then still reads too high (subtracted). The result is kept within 0..100 %.
void rht_correct(float t, float rh, float t_off, float rh_off, float *t_out, float *rh_out);

// PM skip with hysteresis: start skipping at rh >= on, stop at rh <= off.
// Returns the new skipping state.
bool rh_skip_update(bool skipping, float rh, float on, float off);

// SHT4x anti-creep heater timing: a pulse is due once rh >= threshold continuously for
// high_for_ms, then at most every repeat_ms while it stays high. Zero-initialise before use.
typedef struct
{
  bool high;
  uint32_t high_since_ms;
  bool fired;
  uint32_t last_fire_ms;
} heater_policy_t;

// Feed each valid ambient reading. Returns true if a pulse is due now.
bool heater_policy_due(heater_policy_t *s, float rh, uint32_t now_ms, float threshold,
                       uint32_t high_for_ms, uint32_t repeat_ms);
// Call when a pulse was actually started.
void heater_policy_fired(heater_policy_t *s, uint32_t now_ms);
// How long rh has been continuously high, 0 if not high.
uint32_t heater_policy_high_ms(const heater_policy_t *s, uint32_t now_ms);
