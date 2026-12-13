#pragma once
// Sensor management: owns the SHT4x and PMS5003 drivers and exposes them as plain functions.
//
// RHT (SHT4x):  rht_start() then poll rht_fetch() until it stops returning SENS_PENDING.
//               rht_heater_start() / rht_heater_fetch() run a 200 mW / 1 s anti-creep pulse;
//               the hot reading taken at the end of the pulse is discarded.
// PM (PMS5003): pm_power() switches fan + laser. pm_collect_start() averages the frames that
//               arrive after it (the first one is dropped); pm_collect_result() stops and returns
//               the mean.
// sensors_run() must be called often: it drains the PMS UART.

#include <stdbool.h>
#include <stdint.h>
#include "PmsFrame.h"

typedef enum
{
  SENS_OK = 0,
  SENS_PENDING,     // result not ready yet
  SENS_ERR_RHT,     // SHT4x absent, I2C or CRC error
  SENS_ERR_HEATER,  // heater refused (duty-cycle cooldown or sensor busy)
  SENS_ERR_NO_DATA, // no valid PM frame collected
} sens_err_t;

typedef struct
{
  float t;  // °C
  float rh; // %
} rht_t;

typedef struct
{
  bool rht_present;
  uint32_t rht_serial;
  uint32_t heater_pulses;
  uint32_t heater_cooldown_ms;
  bool pm_on;
  uint32_t pm_on_ms;
  uint32_t pm_wakes;
  uint32_t pm_frames;
  uint32_t pm_checksum_errors;
  uint32_t pm_length_errors;
} sens_status_t;

sens_err_t sensors_init(void); // SENS_ERR_RHT if the SHT4x is not detected (PM still usable)
void sensors_run(void);
void sensors_status(sens_status_t *out);
void sensors_print_status(void);

// RHT
sens_err_t rht_start(void);
sens_err_t rht_fetch(rht_t *out);
sens_err_t rht_heater_start(void);
sens_err_t rht_heater_fetch(void);
uint32_t rht_heater_end_ms(void);      // millis() when the last pulse ended, 0 = never
uint32_t rht_heater_cooldown_ms(void); // 0 = a pulse is allowed now
const char *rht_error_str(void);       // last driver error

// PM
void pm_power(bool on);
bool pm_is_on(void);
uint32_t pm_on_ms(void); // time since power-on, 0 when off
void pm_collect_start(void);
uint16_t pm_collected(void);
sens_err_t pm_collect_result(PmsFrame *mean, uint8_t *frames);
