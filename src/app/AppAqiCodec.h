#pragma once
// Compact binary records for the offline cache, and their InfluxDB line-protocol form.
// No hardware access (host-testable).
//
// air record (13 B, or 37 B with PM):
//   [0] type=AQI_REC_AIR  [1..4] ts (u32 LE, epoch s)
//   [5] flags: bit0 manual, bit1 rht_ok, bit2 rh_hi, bits4-5 pm_state
//   [6] pm_frames  [7..8] t x100 (i16)  [9..10] rh x100 (u16)  [11..12] vbat mV (u16, 0 = none)
//   [13..36] 12 x u16 PMS values in frame order (only when pm_state == PM_OK)
// health record (26 B):
//   [0] type=AQI_REC_HEALTH  [1..4] ts  [5] rssi (i8)  then u32 LE: heap, heap_min, uptime_s,
//   cache_records, boot
//
// Lines: air,dev=..,loc=.. <fields> <ts>   health,dev=..,loc=.. <fields> <ts>

#include <stddef.h>
#include <stdint.h>
#include "AppAqiPoint.h"

enum
{
  AQI_REC_AIR = 1,
  AQI_REC_HEALTH = 2,
  AQI_REC_MAX = 40, // largest record
};

typedef struct
{
  uint32_t ts;
  int8_t rssi;
  uint32_t heap;
  uint32_t heap_min;
  uint32_t uptime_s;
  uint32_t cache_records;
  uint32_t boot;
} aqi_health_t;

typedef struct
{
  const char *dev;
  const char *loc;
  const char *fw;
} aqi_tags_t;

// Return the record length, 0 if cap is too small.
size_t aqi_encode_air(const aqi_point_t *p, uint32_t ts, uint8_t *out, size_t cap);
size_t aqi_encode_health(const aqi_health_t *h, uint8_t *out, size_t cap);

// Writes one '\n'-terminated line. Returns its length, 0 if the record is invalid or cap too small.
size_t aqi_record_to_line(const uint8_t *rec, size_t len, const aqi_tags_t *tags, char *out, size_t cap);
