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
void cycle_run(void);

bool cycle_take_point(aqi_point_t *out); // true once per finished cycle
void cycle_request_measure(void);        // run a cycle now (queued if one is running)
void cycle_request_heater(void);         // one heater pulse now (duty guard may refuse)
// Align scheduled slots to wall-clock multiples of interval_s. Applied when the cycle is idle.
void cycle_align_to_clock(uint64_t epoch_ms);
bool cycle_active(void);              // a cycle or heater pulse is in progress
void cycle_print_status(void);
