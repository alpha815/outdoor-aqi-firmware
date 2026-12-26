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

// Saturation vapour pressure over water, hPa (Magnus, same constants as dew_point).
static float sat_vp(float t)
{
  return 6.112f * expf(17.62f * t / (243.12f + t));
}

void rht_correct(float t, float rh, float t_off, float rh_off, float *t_out, float *rh_out)
{
  const float tc = t - t_off;
  float r = t_off == 0.0f ? rh : rh * sat_vp(t) / sat_vp(tc);
  r -= rh_off;
  if (r < 0.0f)
    r = 0.0f;
  if (r > 100.0f)
    r = 100.0f;
  *t_out = tc;
  *rh_out = r;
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
