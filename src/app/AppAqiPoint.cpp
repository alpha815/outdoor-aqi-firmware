#include <Arduino.h>
#include "AppAqiPoint.h"
#include "AppBatReader.h"

const char *pm_state_str(pm_state_t s)
{
  switch (s)
  {
  case PM_OK:
    return "ok";
  case PM_SKIP_RH:
    return "skip_rh";
  case PM_SKIP_SCHED:
    return "skip_sched";
  case PM_ERR:
    return "err";
  }
  return "?";
}

void aqi_point_print(const aqi_point_t *p)
{
  Serial.printf("---- point #%lu (%s) slot @ %.1f s ----\n", (unsigned long)p->seq,
                p->manual ? "manual" : "scheduled", p->slot_ms / 1000.0f);

  if (p->pm_state == PM_OK)
  {
    const PmsFrame &f = p->pm;
    Serial.printf("PM   atm 1.0=%u 2.5=%u 10=%u ug/m3 | cf1 %u/%u/%u | %u frames\n", f.pm1_atm, f.pm25_atm,
                  f.pm10_atm, f.pm1_cf1, f.pm25_cf1, f.pm10_cf1, p->pm_frames);
    Serial.printf("CNT  >0.3=%u >0.5=%u >1.0=%u >2.5=%u >5.0=%u >10=%u per 0.1L\n", f.n03, f.n05, f.n10, f.n25,
                  f.n50, f.n100);
  }
  else
  {
    Serial.printf("PM   %s\n", pm_state_str(p->pm_state));
  }

  if (p->rht_ok)
    Serial.printf("RHT  T=%.2f C  RH=%.1f %%  DP=%.1f C  rh_hi=%s\n", p->t, p->rh, p->dp,
                  p->rh_hi ? "yes" : "no");
  else
    Serial.println("RHT  read failed");

  Serial.printf("BAT  %.2f V (~%u %%, resting estimate)\n", p->vbat, battery_percent(p->vbat));
}
