#pragma once
// Measurement cycle (docs/SPEC.md §2-3).
//
// Scheduled cycle for slot T, lead = warmup_s + sample_max_s + APP_LEAD_MARGIN_MS:
//   T - lead   RHT pre-read -> PM policy (schedule + humidity) -> PM sensor on, or skip PM
//   +warmup    PMS fan spin-up
//   sample     drop first frame, average `frames` frames (give up after sample_max_s)
//   T          final RHT + battery read -> point ready (cycle_take_point)
//   after T    optional SHT4x heater pulse (anti-creep)
// Manual cycles run the same sequence immediately and don't shift the schedule.
// Nothing blocks: call cycle_run() as often as possible (after sensors_run()).

#include <stdbool.h>
#include <stdint.h>
#include "AppDefault.h"
#include "AppAqiPoint.h"

void cycle_init(const app_cfg_t *cfg); // cfg must already be validated
// New (validated) settings: taken over once the running cycle or heater pulse has finished.
void cycle_apply_config(const app_cfg_t *cfg);
void cycle_run(void);

bool cycle_take_point(aqi_point_t *out); // true once per finished cycle
void cycle_request_measure(void);        // run a cycle now (queued if one is running)
void cycle_request_heater(void);         // one heater pulse now (duty guard may refuse)
// Align scheduled slots to wall-clock multiples of interval_s. Applied when the cycle is idle.
void cycle_align_to_clock(uint64_t epoch_ms);
bool cycle_active(void);              // a cycle or heater pulse is in progress

typedef struct
{
  const char *phase;
  uint32_t phase_ms;     // time in the current phase
  int32_t next_point_ms; // until the next scheduled slot (during a cycle: the one after it)
  bool in_cycle;         // a measurement is running (fields below describe it)
  bool manual;
  int32_t point_ms;      // until this cycle's point is taken
  const char *pm;        // pending / running / ok / skip_rh / skip_sched / err
  uint16_t frames;       // PM frames collected so far
  uint32_t cycles;
  uint32_t pm_err_cycles;
  uint32_t rh_skip_cycles;
  bool pm_paused;      // humidity policy is skipping PM
  uint32_t rh_high_ms; // RH continuously >= heater_rh this long
  bool raw_ok;         // a SHT4x reading has been taken since boot
  float raw_t, raw_rh; // the last one as measured, before the offsets
} cycle_status_t;

void cycle_status(cycle_status_t *out);
bool cycle_last_point(aqi_point_t *out); // false before the first point
void cycle_print_status(void);
