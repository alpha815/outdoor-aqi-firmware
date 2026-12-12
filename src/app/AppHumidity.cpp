#include "AppHumidity.h"

#include <math.h>

float dew_point(float t, float rh)
{
  const float a = 17.62f;
  const float b = 243.12f;
  if (rh < 0.1f)
    rh = 0.1f; // log(0) guard
  if (rh > 100.0f)
    rh = 100.0f;
  float g = logf(rh / 100.0f) + a * t / (b + t);
  return b * g / (a - g);
}

bool rh_skip_update(bool skipping, float rh, float on, float off)
{
  if (skipping)
    return rh > off;
  return rh >= on;
}

bool heater_policy_due(heater_policy_t *s, float rh, uint32_t now_ms, float threshold,
                       uint32_t high_for_ms, uint32_t repeat_ms)
{
  if (rh < threshold)
  {
    s->high = false;
    return false;
  }
  if (!s->high)
  {
    s->high = true;
    s->high_since_ms = now_ms;
    return false;
  }
  if (now_ms - s->high_since_ms < high_for_ms)
    return false;
  if (s->fired && now_ms - s->last_fire_ms < repeat_ms)
    return false;
  return true;
}

void heater_policy_fired(heater_policy_t *s, uint32_t now_ms)
{
  s->fired = true;
  s->last_fire_ms = now_ms;
}

uint32_t heater_policy_high_ms(const heater_policy_t *s, uint32_t now_ms)
{
  return s->high ? now_ms - s->high_since_ms : 0;
}
