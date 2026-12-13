#include <Arduino.h>
#include <Wire.h>

#include "Pms5003.h"
#include "Sht4x.h"
#include "AppLog.h"
#include "Board.h"
#include "AppSensors.h"

static Sht4x s_sht;
static Pms5003 s_pms;
static PmsAverager s_avg;
static uint32_t s_sht_serial;
static bool s_sht_present;
static bool s_collecting;
static bool s_drop_next;

static void on_pm_frame(const PmsFrame *f)
{
  if (!s_collecting)
    return; // warm-up or stray frames
  if (f->errorCode)
    LOGW("pms", "frame reports error code 0x%02X", f->errorCode);
  if (s_drop_next)
  {
    s_drop_next = false;
    return;
  }
  s_avg.add(*f);
  LOGD("pms", "frame %u: pm2.5 atm=%u cf1=%u", s_avg.count(), f->pm25_atm, f->pm25_cf1);
}

// ---------------- module ----------------

sens_err_t sensors_init(void)
{
  sens_err_t ret = SENS_OK;

  Wire.begin(BOARD_I2C_SDA, BOARD_I2C_SCL);
  Wire.setClock(BOARD_I2C_HZ);
  s_sht_present = s_sht.begin(Wire);
  if (!s_sht_present)
  {
    LOGE("sht4x", "not detected at 0x%02X", Sht4x::kDefaultAddress);
    ret = SENS_ERR_RHT;
  }
  else if (s_sht.readSerial(s_sht_serial))
  {
    LOGI("sht4x", "detected, serial 0x%08lX", (unsigned long)s_sht_serial);
  }
  else
  {
    LOGW("sht4x", "detected, serial read failed: %s", rht_error_str());
  }

  s_pms.begin(Serial2, BOARD_PMS_RX, BOARD_PMS_TX, BOARD_PMS_SET);
  LOGI("pms", "UART2 rx=%d tx=%d set=%d, off", BOARD_PMS_RX, BOARD_PMS_TX, BOARD_PMS_SET);
  return ret;
}

void sensors_run(void)
{
  PmsFrame f;
  while (s_pms.poll(f))
    on_pm_frame(&f);
}

void sensors_status(sens_status_t *out)
{
  const PmsParser::Stats &st = s_pms.stats();
  out->rht_present = s_sht_present;
  out->rht_serial = s_sht_serial;
  out->heater_pulses = s_sht.heaterActivations();
  out->heater_cooldown_ms = s_sht.busy() ? 0 : s_sht.heaterCooldownRemainingMs();
  out->pm_on = s_pms.awake();
  out->pm_on_ms = s_pms.awake() ? s_pms.awakeForMs() : 0;
  out->pm_wakes = s_pms.wakeCount();
  out->pm_frames = st.frames;
  out->pm_checksum_errors = st.checksumErrors;
  out->pm_length_errors = st.lengthErrors;
}

void sensors_print_status(void)
{
  const PmsParser::Stats &st = s_pms.stats();
  Serial.printf("pms %s (%.1f s), wakes %lu, frames %lu, cksum err %lu, len err %lu, discarded %lu B\n",
                s_pms.awake() ? "on" : "off", s_pms.awakeForMs() / 1000.0f, (unsigned long)s_pms.wakeCount(),
                (unsigned long)st.frames, (unsigned long)st.checksumErrors, (unsigned long)st.lengthErrors,
                (unsigned long)st.bytesDiscarded);
  Serial.printf("sht4x serial 0x%08lX, heater pulses %lu, heater cooldown %lu ms\n", (unsigned long)s_sht_serial,
                (unsigned long)s_sht.heaterActivations(),
                (unsigned long)(s_sht.busy() ? 0 : s_sht.heaterCooldownRemainingMs()));
}

// ---------------- RHT ----------------

sens_err_t rht_start(void)
{
  return s_sht.startMeasurement(Sht4x::Precision::High) ? SENS_OK : SENS_ERR_RHT;
}

sens_err_t rht_fetch(rht_t *out)
{
  if (!s_sht.busy())
    return SENS_ERR_RHT; // nothing started
  if (!s_sht.resultReady())
    return SENS_PENDING;
  Sht4x::Reading r;
  if (!s_sht.readResult(r))
    return SENS_ERR_RHT;
  out->t = r.temperature;
  out->rh = r.humidity;
  return SENS_OK;
}

sens_err_t rht_heater_start(void)
{
  if (!s_sht.startHeater(Sht4x::HeaterPower::P200mW, Sht4x::HeaterDuration::Long1s))
    return SENS_ERR_HEATER;
  return SENS_OK;
}

sens_err_t rht_heater_fetch(void)
{
  rht_t hot;
  sens_err_t err = rht_fetch(&hot);
  if (err == SENS_OK)
    LOGI("sht4x", "heater pulse done (hot reading %.1f C / %.1f %%, discarded)", hot.t, hot.rh);
  return err;
}

uint32_t rht_heater_end_ms(void)
{
  return s_sht.lastHeaterEndMs();
}

uint32_t rht_heater_cooldown_ms(void)
{
  return s_sht.heaterCooldownRemainingMs();
}

const char *rht_error_str(void)
{
  return Sht4x::errorName(s_sht.lastError());
}

// ---------------- PM ----------------

void pm_power(bool on)
{
  if (on == s_pms.awake())
    return;
  if (on)
  {
    s_pms.wake();
    LOGD("pms", "on");
  }
  else
  {
    uint32_t on_ms = s_pms.awakeForMs();
    s_collecting = false;
    s_pms.sleep();
    LOGD("pms", "off (was on %.1f s)", on_ms / 1000.0f);
  }
}

bool pm_is_on(void)
{
  return s_pms.awake();
}

uint32_t pm_on_ms(void)
{
  return s_pms.awakeForMs();
}

void pm_collect_start(void)
{
  s_avg.reset();
  s_drop_next = true;
  s_collecting = true;
}

uint16_t pm_collected(void)
{
  return s_avg.count();
}

sens_err_t pm_collect_result(PmsFrame *mean, uint8_t *frames)
{
  s_collecting = false;
  *frames = (uint8_t)s_avg.count();
  if (*frames == 0)
  {
    const PmsParser::Stats &st = s_pms.stats();
    LOGW("pms", "no valid frame (wiring? 5 V?) parser: %lu ok, %lu cksum, %lu len, %lu B discarded",
         (unsigned long)st.frames, (unsigned long)st.checksumErrors, (unsigned long)st.lengthErrors,
         (unsigned long)st.bytesDiscarded);
    return SENS_ERR_NO_DATA;
  }
  *mean = s_avg.mean();
  return SENS_OK;
}
