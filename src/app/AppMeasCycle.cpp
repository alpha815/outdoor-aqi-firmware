#include <Arduino.h>

#include "AppLog.h"
#include "AppBatReader.h"
#include "AppMeasCycle.h"
#include "AppHumidity.h"
#include "AppSensors.h"

typedef enum
{
  PH_IDLE,
  PH_PRE_READ,
  PH_WARMUP,
  PH_SAMPLE,
  PH_WAIT_SLOT,
  PH_FINAL_READ,
  PH_HEATER,
} phase_t;

static const char *const PHASE_STR[] = {"idle", "rht-pre-read", "pm-warmup", "pm-sample",
                                        "wait-slot", "rht-final-read", "rht-heater"};

static app_cfg_t s_cfg;
static phase_t s_phase;
static uint32_t s_phase_ms;
static uint32_t s_next_slot_ms;
static uint32_t s_sched_index; // scheduled cycles started, for pm_every_n
static uint32_t s_seq;
static bool s_measure_req;
static bool s_heater_req;

// wall-clock alignment request
static bool s_align_req;
static bool s_aligned; // the schedule follows the wall clock
static uint64_t s_align_epoch_ms;
static uint32_t s_align_at_ms;
static app_cfg_t s_new_cfg; // cycle_apply_config(): taken over when idle
static bool s_new_cfg_req;

// current cycle
static aqi_point_t s_cyc;
static bool s_pm_planned;
static uint32_t s_sample_start_ms;

// humidity state
static bool s_rh_skipping;
static heater_policy_t s_heater;
static bool s_have_ambient;
static rht_t s_ambient; // last trustworthy ambient reading (corrected)
static rht_t s_raw;     // last SHT4x reading as measured, before the offsets
static bool s_have_raw;

// output + stats
static aqi_point_t s_point;
static bool s_point_ready;
static uint32_t s_pm_err_cycles;
static uint32_t s_rh_skip_cycles;

// ---------------- helpers ----------------

static void set_phase(phase_t p)
{
  s_phase = p;
  s_phase_ms = millis();
}

static uint32_t lead_ms(void)
{
  return (s_cfg.warmup_s + s_cfg.sample_max_s) * 1000UL + APP_LEAD_MARGIN_MS;
}

// Done with the PM sensor for this cycle: switch it off, unless the next cycle needs it again
// within APP_PM_MIN_SLEEP_S (very short off-periods don't save the fan anything).
// The web page shows the same estimate (settings.js), keep the two in step.
static void release_pm_sensor(uint32_t now)
{
  if (!pm_is_on())
    return;
  bool next_needs_pm = (s_sched_index % s_cfg.pm_every_n) == 0 && !s_rh_skipping;
  int32_t until_next = (int32_t)((s_next_slot_ms - lead_ms()) - now);
  if (next_needs_pm && until_next < (int32_t)(APP_PM_MIN_SLEEP_S * 1000UL))
  {
    LOGD("pms", "kept on, next cycle in %.1f s", until_next / 1000.0f);
    return;
  }
  pm_power(false);
}

// Moves the schedule so slots land on wall-clock multiples of the interval (e.g. hh:mm:00).
static void align_schedule(uint32_t now)
{
  uint64_t epoch_ms = s_align_epoch_ms + (now - s_align_at_ms);
  uint32_t interval = s_cfg.interval_s * 1000UL;
  uint32_t next = now + (interval - (uint32_t)(epoch_ms % interval));
  if ((int32_t)((next - lead_ms()) - now) < 0)
    next += interval; // too close to prepare this slot: take the one after
  int32_t shift = (int32_t)(next - s_next_slot_ms);
  if (shift > 1000 || shift < -1000)
    LOGI("cycle", "aligned to clock, next point in %.1f s", (int32_t)(next - now) / 1000.0f);
  s_next_slot_ms = next;
  s_align_req = false;
  s_aligned = true;
}

static void log_config(void)
{
  LOGI("cycle", "interval %lus, warm-up %lus, %u frames (max %lus), PM every %u cycle(s)",
       (unsigned long)s_cfg.interval_s, (unsigned long)s_cfg.warmup_s, s_cfg.frames,
       (unsigned long)s_cfg.sample_max_s, s_cfg.pm_every_n);
  LOGI("cycle", "skip PM at RH >= %.0f %% (resume <= %.0f %%), heater after %lu min at RH >= %.0f %%",
       s_cfg.rh_skip_on, s_cfg.rh_skip_off, (unsigned long)(s_cfg.heater_high_for_s / 60), s_cfg.heater_rh);
}

// New settings, between cycles. The next slot moves with the interval: back onto the clock
// grid when aligned, else one new interval after the previous slot (or as soon as the sensor
// can be ready).
static void take_new_config(uint32_t now)
{
  uint32_t old_interval = s_cfg.interval_s * 1000UL;
  s_cfg = s_new_cfg;
  s_new_cfg_req = false;
  LOGI("cycle", "settings changed");
  log_config();

  if (s_aligned)
  {
    align_schedule(now);
    return;
  }
  uint32_t next = s_next_slot_ms - old_interval + s_cfg.interval_s * 1000UL;
  if ((int32_t)((next - lead_ms()) - now) < 0)
    next = now + lead_ms();
  s_next_slot_ms = next;
  LOGI("cycle", "next point in %.1f s", (int32_t)(next - now) / 1000.0f);
}

// ---------------- cycle steps ----------------

// Decides whether this cycle measures PM (schedule, then humidity) and moves on to the PM
// warm-up or straight to waiting for the slot.
static void apply_pm_policy(const rht_t *ambient, uint32_t now)
{
  if (!s_pm_planned)
  {
    s_cyc.pm_state = PM_SKIP_SCHED;
    release_pm_sensor(now);
    set_phase(PH_WAIT_SLOT);
    return;
  }

  if (ambient)
  {
    bool was = s_rh_skipping;
    s_rh_skipping = rh_skip_update(s_rh_skipping, ambient->rh, s_cfg.rh_skip_on, s_cfg.rh_skip_off);
    if (s_rh_skipping && !was)
      LOGI("cycle", "RH %.1f %% >= %.0f %%: PM paused (fog / near saturation)", ambient->rh, s_cfg.rh_skip_on);
    else if (!s_rh_skipping && was)
      LOGI("cycle", "RH %.1f %% <= %.0f %%: PM resumed", ambient->rh, s_cfg.rh_skip_off);

    if (s_rh_skipping)
    {
      s_cyc.pm_state = PM_SKIP_RH;
      pm_power(false);
      set_phase(PH_WAIT_SLOT);
      return;
    }
  }
  else
  {
    LOGW("cycle", "RH unknown: measuring PM anyway");
  }

  pm_power(true);
  set_phase(PH_WARMUP);
}

static void begin_cycle(bool manual, uint32_t now)
{
  memset(&s_cyc, 0, sizeof(s_cyc));
  s_cyc.seq = ++s_seq;
  s_cyc.manual = manual;
  s_cyc.t = s_cyc.rh = s_cyc.dp = NAN;

  if (manual)
  {
    s_cyc.slot_ms = now; // final read as soon as sampling is done
    s_pm_planned = true;
  }
  else
  {
    // Loop stalled past whole intervals: realign instead of emitting a burst of stale cycles.
    uint32_t interval = s_cfg.interval_s * 1000UL;
    uint32_t late = now - (s_next_slot_ms - lead_ms());
    if (late > interval)
    {
      uint32_t skipped = late / interval;
      s_next_slot_ms += skipped * interval;
      LOGW("cycle", "late by %lu ms, skipped %lu slot(s)", (unsigned long)late, (unsigned long)skipped);
    }
    s_cyc.slot_ms = s_next_slot_ms;
    s_next_slot_ms += interval;
    s_pm_planned = (s_sched_index++ % s_cfg.pm_every_n) == 0;
  }

  LOGI("cycle", "#%lu start (%s, point in %.1f s, PM %s)", (unsigned long)s_cyc.seq,
       manual ? "manual" : "scheduled", (int32_t)(s_cyc.slot_ms - now) / 1000.0f,
       s_pm_planned ? "planned" : "not scheduled");

  // Right after a heater pulse the die is still warm: reuse the last ambient reading.
  uint32_t heater_end = rht_heater_end_ms();
  if (heater_end != 0 && now - heater_end < s_cfg.heater_settle_s * 1000UL && s_have_ambient)
  {
    LOGD("sht4x", "heater settling, using last ambient reading (%.1f %%)", s_ambient.rh);
    apply_pm_policy(&s_ambient, now);
    return;
  }

  if (rht_start() == SENS_OK)
  {
    set_phase(PH_PRE_READ);
    return;
  }
  LOGW("sht4x", "pre-read start failed: %s", rht_error_str());
  apply_pm_policy(NULL, now);
}

static void begin_sampling(uint32_t now)
{
  pm_collect_start();
  s_sample_start_ms = now;
  set_phase(PH_SAMPLE);
}

static void end_sampling(uint32_t now)
{
  if (pm_collect_result(&s_cyc.pm, &s_cyc.pm_frames) == SENS_OK)
  {
    s_cyc.pm_state = PM_OK;
    if (s_cyc.pm_frames < s_cfg.frames)
      LOGW("pms", "only %u/%u frames within %lu s", s_cyc.pm_frames, s_cfg.frames,
           (unsigned long)s_cfg.sample_max_s);
  }
  else
  {
    s_cyc.pm_state = PM_ERR;
  }
  release_pm_sensor(now);
  set_phase(PH_WAIT_SLOT);
}

static void begin_heater_pulse(const char *why, uint32_t now)
{
  if (rht_heater_start() != SENS_OK)
  {
    LOGW("sht4x", "heater refused: %s (cooldown %lu ms)", rht_error_str(),
         (unsigned long)rht_heater_cooldown_ms());
    return;
  }
  heater_policy_fired(&s_heater, now);
  LOGI("sht4x", "heater pulse 200 mW / 1 s (%s)", why);
  set_phase(PH_HEATER);
}

static void end_cycle(uint32_t now)
{
  s_cyc.vbat = battery_read_v();
  if (s_cyc.pm_state == PM_ERR)
    s_pm_err_cycles++;
  if (s_cyc.pm_state == PM_SKIP_RH)
    s_rh_skip_cycles++;

  s_point = s_cyc;
  s_point_ready = true;
  set_phase(PH_IDLE);

  if (s_cyc.rht_ok &&
      heater_policy_due(&s_heater, s_cyc.rh, now, s_cfg.heater_rh, s_cfg.heater_high_for_s * 1000UL,
                        s_cfg.heater_repeat_s * 1000UL))
    begin_heater_pulse("anti-creep, RH high", now);
}

static void begin_final_read(uint32_t now)
{
  if (rht_start() == SENS_OK)
  {
    set_phase(PH_FINAL_READ);
    return;
  }
  LOGW("sht4x", "final read start failed: %s", rht_error_str());
  end_cycle(now);
}

// ---------------- public ----------------

void cycle_init(const app_cfg_t *cfg)
{
  s_cfg = *cfg;
  s_next_slot_ms = millis() + lead_ms() + APP_FIRST_CYCLE_DELAY_MS;
  log_config();
  LOGI("cycle", "first scheduled point in %.0f s", (s_next_slot_ms - millis()) / 1000.0f);
  set_phase(PH_IDLE);
}

// Offsets from the settings; s_raw keeps the reading as measured, for the Sensors page.
static void correct(rht_t *r)
{
  s_raw = *r;
  s_have_raw = true;
  rht_correct(r->t, r->rh, s_cfg.t_offset, s_cfg.rh_offset, &r->t, &r->rh);
}

void cycle_run(void)
{
  uint32_t now = millis();
  rht_t r;
  sens_err_t err;

  switch (s_phase)
  {
  case PH_IDLE:
    if (s_new_cfg_req)
      take_new_config(now);
    if (s_align_req)
      align_schedule(now);
    if (s_heater_req)
    {
      s_heater_req = false;
      begin_heater_pulse("manual", now);
      if (s_phase != PH_IDLE)
        break;
    }
    if ((int32_t)(now - (s_next_slot_ms - lead_ms())) >= 0)
      begin_cycle(false, now);
    else if (s_measure_req)
    {
      s_measure_req = false;
      begin_cycle(true, now);
    }
    break;

  case PH_PRE_READ:
    err = rht_fetch(&r);
    if (err == SENS_PENDING)
      break;
    if (err == SENS_OK)
    {
      correct(&r);
      s_ambient = r;
      s_have_ambient = true;
      apply_pm_policy(&r, now);
    }
    else
    {
      LOGW("sht4x", "pre-read failed: %s", rht_error_str());
      apply_pm_policy(NULL, now);
    }
    break;

  case PH_WARMUP:
    if (pm_on_ms() >= s_cfg.warmup_s * 1000UL)
      begin_sampling(now);
    break;

  case PH_SAMPLE:
    if (pm_collected() >= s_cfg.frames || now - s_sample_start_ms >= s_cfg.sample_max_s * 1000UL)
      end_sampling(now);
    break;

  case PH_WAIT_SLOT:
    if ((int32_t)(now - s_cyc.slot_ms) >= 0)
      begin_final_read(now);
    break;

  case PH_FINAL_READ:
    err = rht_fetch(&r);
    if (err == SENS_PENDING)
      break;
    if (err == SENS_OK)
    {
      correct(&r);
      s_cyc.rht_ok = true;
      s_cyc.t = r.t;
      s_cyc.rh = r.rh;
      s_cyc.dp = dew_point(r.t, r.rh);
      s_cyc.rh_hi = r.rh >= s_cfg.rh_flag;
      s_ambient = r;
      s_have_ambient = true;
    }
    else
    {
      LOGW("sht4x", "final read failed: %s", rht_error_str());
    }
    end_cycle(now);
    break;

  case PH_HEATER:
    err = rht_heater_fetch();
    if (err == SENS_PENDING)
      break;
    if (err != SENS_OK)
      LOGW("sht4x", "heater pulse read failed: %s", rht_error_str());
    set_phase(PH_IDLE);
    break;
  }
}

bool cycle_take_point(aqi_point_t *out)
{
  if (!s_point_ready)
    return false;
  *out = s_point;
  s_point_ready = false;
  return true;
}

void cycle_request_measure(void)
{
  s_measure_req = true;
}

void cycle_request_heater(void)
{
  s_heater_req = true;
}

void cycle_apply_config(const app_cfg_t *cfg)
{
  s_new_cfg = *cfg;
  s_new_cfg_req = true;
}

void cycle_align_to_clock(uint64_t epoch_ms)
{
  s_align_epoch_ms = epoch_ms;
  s_align_at_ms = millis();
  s_align_req = true;
}

bool cycle_active(void)
{
  return s_phase != PH_IDLE;
}

void cycle_status(cycle_status_t *out)
{
  uint32_t now = millis();
  out->phase = PHASE_STR[s_phase];
  out->phase_ms = now - s_phase_ms;
  out->next_point_ms = (int32_t)(s_next_slot_ms - now);
  out->in_cycle = s_phase != PH_IDLE && s_phase != PH_HEATER;
  out->manual = out->in_cycle && s_cyc.manual;
  out->point_ms = out->in_cycle ? (int32_t)(s_cyc.slot_ms - now) : 0;
  out->frames = s_phase == PH_SAMPLE ? pm_collected() : (out->in_cycle ? s_cyc.pm_frames : 0);
  switch (s_phase)
  {
  case PH_PRE_READ:
    out->pm = "pending";
    break;
  case PH_WARMUP:
  case PH_SAMPLE:
    out->pm = "running";
    break;
  case PH_WAIT_SLOT:
  case PH_FINAL_READ:
    out->pm = pm_state_str(s_cyc.pm_state);
    break;
  default:
    out->pm = "";
    break;
  }
  out->cycles = s_seq;
  out->pm_err_cycles = s_pm_err_cycles;
  out->rh_skip_cycles = s_rh_skip_cycles;
  out->pm_paused = s_rh_skipping;
  out->rh_high_ms = heater_policy_high_ms(&s_heater, now);
  out->raw_ok = s_have_raw;
  out->raw_t = s_raw.t;
  out->raw_rh = s_raw.rh;
}

bool cycle_last_point(aqi_point_t *out)
{
  if (s_point.seq == 0)
    return false;
  *out = s_point;
  return true;
}

void cycle_print_status(void)
{
  uint32_t now = millis();
  Serial.printf("phase %s for %.1f s, next point in %.1f s\n", PHASE_STR[s_phase], (now - s_phase_ms) / 1000.0f,
                (int32_t)(s_next_slot_ms - now) / 1000.0f);
  Serial.printf("cycles %lu (pm err %lu, rh skip %lu), PM %s, RH >= %.0f %% for %lu s\n", (unsigned long)s_seq,
                (unsigned long)s_pm_err_cycles, (unsigned long)s_rh_skip_cycles,
                s_rh_skipping ? "PAUSED (humidity)" : "enabled", s_cfg.heater_rh,
                (unsigned long)(heater_policy_high_ms(&s_heater, now) / 1000));
  if (s_point.seq > 0)
    aqi_point_print(&s_point); // last finished point
}
