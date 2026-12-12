#pragma once
// Result of one measurement cycle.

#include <stdbool.h>
#include <stdint.h>
#include "PmsFrame.h"

typedef enum
{
  PM_OK,         // averaged frames available
  PM_SKIP_RH,    // skipped by humidity policy (fog / near saturation)
  PM_SKIP_SCHED, // skipped by pm_every_n
  PM_ERR,        // PMS ran but gave no valid frame
} pm_state_t;

typedef struct
{
  uint32_t seq;
  uint32_t slot_ms; // millis() of the slot this point belongs to
  bool manual;

  pm_state_t pm_state;
  PmsFrame pm; // valid only when pm_state == PM_OK
  uint8_t pm_frames;

  bool rht_ok;
  float t;  // °C
  float rh; // %
  float dp; // dew point °C
  bool rh_hi;

  float vbat; // V
} aqi_point_t;

const char *pm_state_str(pm_state_t s);
void aqi_point_print(const aqi_point_t *p); // to Serial
