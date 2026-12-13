#pragma once
// Web interface: the device core routes (sys, logs, events, firmware update, reboot) plus
// the AQI monitor API.
//
//   GET  /api/status          dashboard data: device, network, battery, cycle, sensors,
//                             last point, uplink + cache
//   GET  /api/config          settings (edited copy) as [{key,type,value|set,...}]
//   POST /api/config          form-encoded key=value pairs; saved when all are valid.
//                             Applied after POST /api/reboot.
//   POST /api/config/defaults reset all settings to defaults (saved)
//   POST /api/measure         measure now
//   POST /api/heater          SHT4x heater pulse
//   POST /api/cache/flush     send cached records now
//   POST /api/cache/clear     delete cached records
// Events on /api/events: "status" (same as /api/status, every APP_WEB_STATUS_MS while
// someone listens), "point" (each new point), "log" (each log line).

#include "AppAqiPoint.h"

typedef enum
{
  WEB_OK = 0,
  WEB_ERR_START, // server could not be created
} web_err_t;

web_err_t web_init(void); // after net_init()
void web_run(void);       // from the loop, without the app lock held
void web_point(const aqi_point_t *p); // a new point to announce (app lock held)
