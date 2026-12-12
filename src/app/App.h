#pragma once
// Application entry: loads settings, brings up the status LED, sensors, battery reader,
// network, uplink and measurement cycle, and runs them.

#include <stdbool.h>

typedef enum
{
  APP_OK = 0,
  APP_ERR_CFG,    // settings not loadable or corrected (running on defaults / clamped values)
  APP_ERR_SHT4X,  // SHT4x not detected (points carry rht_ok = false)
  APP_ERR_UPLINK, // cache, InfluxDB URL or uplink task problem (see log)
} app_err_t;

app_err_t app_init(void); // the app keeps running whatever this returns
void app_run(void);

void app_request_measure(void); // run a cycle now (queued if one is running)
void app_request_heater(void);  // one heater pulse now (duty guard may refuse)
void app_print_status(void);
