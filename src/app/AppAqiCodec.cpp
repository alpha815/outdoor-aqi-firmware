#include <math.h>
#include <string.h>

#include "AppAqiCodec.h"
#include "AppHumidity.h"
#include "LineProtocol.h"

enum
{
  AIR_BASE_LEN = 13,
  AIR_PM_LEN = 13 + 2 * PmsFrame::kValueCount,
  HEALTH_LEN = 26,
  T_INVALID = INT16_MIN,
};

static const char *const PM_STATE_STR[] = {"ok", "skip_rh", "skip_sched", "err"};
static const char *const PM_KEYS[PmsFrame::kValueCount] = {"pm1c", "pm25c", "pm10c", "pm1", "pm25", "pm10",
                                                           "n03",  "n05",   "n10",   "n25", "n50",  "n100"};

static void put16(uint8_t *p, uint16_t v)
{
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
  put16(p, (uint16_t)v);
  put16(p + 2, (uint16_t)(v >> 16));
}

static uint16_t get16(const uint8_t *p)
{
  return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t get32(const uint8_t *p)
{
  return get16(p) | ((uint32_t)get16(p + 2) << 16);
}

static long lround_clamp(float v, long lo, long hi)
{
  long r = lroundf(v);
  return r < lo ? lo : (r > hi ? hi : r);
}

// ---------------- encode ----------------

size_t aqi_encode_air(const aqi_point_t *p, uint32_t ts, uint8_t *out, size_t cap)
{
  bool with_pm = p->pm_state == PM_OK;
  size_t len = with_pm ? AIR_PM_LEN : AIR_BASE_LEN;
  if (cap < len)
    return 0;

  out[0] = AQI_REC_AIR;
  put32(&out[1], ts);
  out[5] = (uint8_t)((p->manual ? 0x01 : 0) | (p->rht_ok ? 0x02 : 0) | (p->rh_hi ? 0x04 : 0) |
                     (((uint8_t)p->pm_state & 0x03) << 4));
  out[6] = p->pm_frames;
  put16(&out[7], (uint16_t)(int16_t)(p->rht_ok ? lround_clamp(p->t * 100.0f, -32767, 32767) : (long)T_INVALID));
  put16(&out[9], (uint16_t)(p->rht_ok ? lround_clamp(p->rh * 100.0f, 0, 10000) : 0));
  put16(&out[11], (uint16_t)(isnan(p->vbat) ? 0 : lround_clamp(p->vbat * 1000.0f, 0, 65535)));

  if (with_pm)
    for (int i = 0; i < PmsFrame::kValueCount; i++)
      put16(&out[13 + 2 * i], p->pm.*PmsFrame::kValues[i]);
  return len;
}

size_t aqi_encode_health(const aqi_health_t *h, uint8_t *out, size_t cap)
{
  if (cap < HEALTH_LEN)
    return 0;
  out[0] = AQI_REC_HEALTH;
  put32(&out[1], h->ts);
  out[5] = (uint8_t)h->rssi;
  put32(&out[6], h->heap);
  put32(&out[10], h->heap_min);
  put32(&out[14], h->uptime_s);
  put32(&out[18], h->cache_records);
  put32(&out[22], h->boot);
  return HEALTH_LEN;
}

// ---------------- decode to line protocol ----------------

static size_t air_to_line(const uint8_t *rec, size_t len, const aqi_tags_t *tags, char *out, size_t cap)
{
  if (len != AIR_BASE_LEN && len != AIR_PM_LEN)
    return 0;
  uint8_t flags = rec[5];
  uint8_t pm_state = (flags >> 4) & 0x03;
  bool rht_ok = flags & 0x02;
  if ((pm_state == PM_OK) != (len == AIR_PM_LEN))
    return 0;

  LineProtocol lp(out, cap);
  lp.measurement("air").tag("dev", tags->dev).tag("loc", tags->loc);

  if (pm_state == PM_OK)
  {
    for (int i = 0; i < PmsFrame::kValueCount; i++)
      lp.fieldInt(PM_KEYS[i], get16(&rec[13 + 2 * i]));
    lp.fieldInt("pm_n", rec[6]);
  }
  if (rht_ok)
  {
    float t = (int16_t)get16(&rec[7]) / 100.0f;
    float rh = get16(&rec[9]) / 100.0f;
    lp.field("t", t, 2).field("rh", rh, 2).field("dp", dew_point(t, rh), 2);
  }
  uint16_t mv = get16(&rec[11]);
  if (mv)
    lp.field("vbat", mv / 1000.0f, 3);
  lp.fieldStr("pm_state", PM_STATE_STR[pm_state]);
  lp.fieldBool("rh_hi", flags & 0x04);
  lp.fieldBool("man", flags & 0x01);
  lp.timestamp(get32(&rec[1]));
  return lp.end();
}

static size_t health_to_line(const uint8_t *rec, size_t len, const aqi_tags_t *tags, char *out, size_t cap)
{
  if (len != HEALTH_LEN)
    return 0;
  LineProtocol lp(out, cap);
  lp.measurement("health").tag("dev", tags->dev).tag("loc", tags->loc);
  lp.fieldInt("rssi", (int8_t)rec[5]);
  lp.fieldInt("heap", get32(&rec[6]));
  lp.fieldInt("heap_min", get32(&rec[10]));
  lp.fieldInt("up", get32(&rec[14]));
  lp.fieldInt("cache", get32(&rec[18]));
  lp.fieldInt("boot", get32(&rec[22]));
  lp.fieldStr("fw", tags->fw);
  lp.timestamp(get32(&rec[1]));
  return lp.end();
}

size_t aqi_record_to_line(const uint8_t *rec, size_t len, const aqi_tags_t *tags, char *out, size_t cap)
{
  if (len < 5)
    return 0;
  switch (rec[0])
  {
  case AQI_REC_AIR:
    return air_to_line(rec, len, tags, out, cap);
  case AQI_REC_HEALTH:
    return health_to_line(rec, len, tags, out, cap);
  default:
    return 0;
  }
}
