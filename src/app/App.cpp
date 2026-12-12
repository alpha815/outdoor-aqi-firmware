#include <Arduino.h>

#include "App.h"
#include "AppAqiPoint.h"
#include "AppBatReader.h"
#include "AppConfig.h"
#include "AppLog.h"
#include "AppMeasCycle.h"
#include "AppNet.h"
#include "AppSensors.h"
#include "AppStatusLed.h"
#include "AppUplink.h"
#include "Board.h"

static uint32_t s_sync_seen;

app_err_t app_init(void)
{
  app_err_t ret = APP_OK;

  status_led_init();

  if (config_init() != CFG_OK)
    ret = APP_ERR_CFG;

  if (sensors_init() != SENS_OK)
    ret = APP_ERR_SHT4X;

  battery_init(BOARD_VBAT_PIN, BOARD_VBAT_DIVIDER);
  LOGI("bat", "%.2f V", battery_read_v());

  net_init(config_net(), config_device_id());

  if (uplink_init(config_net(), config_device_id()) != UPL_OK)
    ret = APP_ERR_UPLINK;

  cycle_init(config_app());
  return ret;
}

void app_run(void)
{
  aqi_point_t p;

  sensors_run();
  net_run();

  // Re-align the schedule to the wall clock on every NTP sync (first one included).
  uint32_t syncs = net_sync_count();
  if (syncs != s_sync_seen && net_time_valid())
  {
    s_sync_seen = syncs;
    cycle_align_to_clock(net_epoch_ms());
  }

  cycle_run();
  if (cycle_take_point(&p))
  {
    aqi_point_print(&p);
    uplink_submit(&p);
  }
  uplink_run();

  status_led_set(cycle_active());
}

void app_request_measure(void)
{
  cycle_request_measure();
}

void app_request_heater(void)
{
  cycle_request_heater();
}

void app_print_status(void)
{
  Serial.println("==== status ====");
  Serial.printf("fw %s, uptime %.1f s, heap free %lu B, min %lu B, vbat %.2f V\n", APP_FW_VERSION,
                millis() / 1000.0f, (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getMinFreeHeap(),
                battery_read_v());
  net_print_status();
  uplink_print_status();
  sensors_print_status();
  cycle_print_status();
}
