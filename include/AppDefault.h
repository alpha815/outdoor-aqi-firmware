#pragma once
// Application configuration: settings struct, default values and fixed tuning constants.

#include <stdint.h>

// Wi-Fi / InfluxDB credentials: include/Secrets.h (git-ignored, see Secrets.example.h).
#if __has_include("Secrets.h")
#include "Secrets.h"
#else
#define SECRET_WIFI_SSID ""
#define SECRET_WIFI_PASS ""
#define SECRET_INFLUX_URL ""
#define SECRET_INFLUX_ORG ""
#define SECRET_INFLUX_BUCKET ""
#define SECRET_INFLUX_TOKEN ""
#endif

// ---------------- Defaults: measurement cycle ----------------
#define APP_DEF_INTERVAL_S 60   // one point per interval
#define APP_DEF_WARMUP_S 10     // PMS fan spin-up before data is trusted (datasheet >= 30 s)
#define APP_DEF_FRAMES 5        // PMS frames averaged per point (after dropping the first)
#define APP_DEF_SAMPLE_MAX_S 15 // give up sampling after this long (frames every ~0.2-2.3 s)
#define APP_DEF_PM_EVERY_N 1    // PM on every Nth scheduled cycle (RHT every cycle)
// The PMS is switched off after each measurement, unless the next one would switch it on again
// within this time: such short breaks save the fan and laser almost nothing.
#define APP_PM_MIN_SLEEP_S 15

// ---------------- Defaults: humidity ----------------
#define APP_DEF_RH_FLAG 80.0f               // points at or above this get rh_hi
#define APP_DEF_RH_SKIP_ON 95.0f            // skip PM at RH >= this (fog / near saturation)
#define APP_DEF_RH_SKIP_OFF 92.0f           // resume PM at RH <= this
#define APP_DEF_HEATER_RH 80.0f             // SHT4x anti-creep heater: RH threshold
#define APP_DEF_HEATER_HIGH_FOR_S (30 * 60) // RH high this long before the first pulse
#define APP_DEF_HEATER_REPEAT_S (30 * 60)   // min time between pulses
#define APP_DEF_HEATER_SETTLE_S 20          // after a pulse, reuse last ambient reading for this long

// ---------------- Defaults: SHT4x correction ----------------
// Applied to every reading before anything uses it (points, dew point, PM pause, heater).
#define APP_DEF_T_OFFSET 0.0f  // how much the SHT4x reads too warm, °C: subtracted; RH is
                               // recomputed for the corrected temperature (same dew point)
#define APP_DEF_RH_OFFSET 0.0f // how much it then still reads too high, % RH: subtracted

// ---------------- Setting limits ----------------
// A new value outside these is refused; a stored one (older firmware) is clamped at boot.
// Also: warmup_s + sample_max_s + APP_LEAD_MARGIN_MS must be shorter than interval_s, and
// rh_skip_off must not be above rh_skip_on.
#define APP_MIN_INTERVAL_S 10
#define APP_MAX_INTERVAL_S 3600
#define APP_MIN_WARMUP_S 0
#define APP_MAX_WARMUP_S 300
#define APP_MIN_FRAMES 1
#define APP_MAX_FRAMES 30
#define APP_MIN_SAMPLE_MAX_S 3
#define APP_MAX_SAMPLE_MAX_S 120
#define APP_MIN_PM_EVERY_N 1
#define APP_MAX_PM_EVERY_N 60
#define APP_MIN_RH 0.0f   // all RH thresholds, %
#define APP_MAX_RH 100.0f
#define APP_MIN_HEATER_HIGH_FOR_S 60
#define APP_MAX_HEATER_HIGH_FOR_S 86400
#define APP_MIN_HEATER_REPEAT_S 60 // keeps the SHT4x heater duty cycle low
#define APP_MAX_HEATER_REPEAT_S 86400
#define APP_MIN_HEATER_SETTLE_S 0
#define APP_MAX_HEATER_SETTLE_S 300
#define APP_MIN_T_OFFSET -10.0f
#define APP_MAX_T_OFFSET 10.0f
#define APP_MIN_RH_OFFSET -20.0f
#define APP_MAX_RH_OFFSET 20.0f

// ---------------- Fixed tuning ----------------
#define APP_LEAD_MARGIN_MS 1000       // cycle starts warmup + sample_max + this before its slot
#define APP_FIRST_CYCLE_DELAY_MS 2000 // extra delay before the first scheduled cycle after boot
#define APP_VBAT_SAMPLES 16           // ADC samples averaged per battery reading
#define APP_SERIAL_BAUD 115200
#define APP_LOOP_DELAY_MS 5 // loop() yield; all app timing is millis()-based

// ---------------- Network / time ----------------
#define APP_DEF_NTP_SERVER "pool.ntp.org"
#define APP_NTP_FALLBACK "time.cloudflare.com"
#define APP_DEF_LOC "outdoor"              // InfluxDB `loc` tag
#define APP_HOSTNAME_PREFIX "aqi-"       // + last 6 hex digits of the MAC
#define APP_AP_SSID_PREFIX "AQI-"        // setup hotspot: + <loc>-<last 6 hex digits of the MAC>
#define APP_DEF_AP_PASS "aqi-setup"      // setup hotspot password (8 to 63 chars), a setting
#define APP_AP_FALLBACK_S 120            // start the setup hotspot after Wi-Fi is down this long
#define APP_WIFI_RETRY_S 30              // explicit reconnect attempt interval while down
#define APP_WIFI_RETRY_AP_CLIENTS_S 180  // ...while a device is connected to the setup hotspot
#define APP_AP_CLOSE_DELAY_S 60          // hotspot stays this long after the station connects
#define APP_WIFI_JOIN_TIMEOUT_S 25       // web "join network": give up after this long
#define APP_WIFI_SCAN_MAX 20             // networks kept from a scan (strongest per name)
#define APP_CLOCK_VALID_EPOCH 1704067200 // 2024-01-01: anything earlier means "not set"
#define APP_NTP_SYNC_S 3600              // NTP re-sync interval (runs on its own, no browser needed)
#define APP_CLOCK_DRIFT_MAX_S 30         // browser time is taken only when the clock is off by more

// ---------------- Uplink / InfluxDB ----------------
#define APP_FW_VERSION "0.2.0"
#define APP_INFLUX_TIMEOUT_MS 4000
#define APP_HEALTH_EVERY_N 5          // health point every N air points
#define APP_UNSYNCED_MAX 120          // points held in RAM until the clock is set (oldest dropped)
#define APP_UPLINK_QUEUE_LEN 16
#define APP_UPLINK_TASK_STACK 8192
#define APP_UPLINK_TASK_PRIO 1
#define APP_UPLINK_TASK_CORE 0
#define APP_UPLINK_BATCH_RECORDS 100  // cache drain: records per POST
#define APP_UPLINK_BATCH_BYTES 8192   // cache drain: max POST body
#define APP_UPLINK_BACKOFF_MIN_S 5    // retry backoff after a failed write, doubles per failure
#define APP_UPLINK_BACKOFF_MAX_S 300
#define APP_UPLINK_CFG_RETRY_S 60     // retry interval after 401/403/404 (token/org/bucket wrong)

// ---------------- Offline cache ----------------
#define APP_FS_BASE "/littlefs"
#define APP_CACHE_DIR "/littlefs/cache"
#define APP_CACHE_KB 1024    // ~16 days at 1 point/min; keep ~128 KB of the fs partition free
#define APP_CACHE_SEG_KB 32  // segment file size

// ---------------- Web server / logs / firmware update ----------------
#define APP_WEB_PORT 80
#define APP_WEB_LOCK_MS 500      // a web request waits this long for the app loop, else 503 busy
#define APP_WEB_JSON_CAP 3072    // status / config response buffer
#define APP_WEB_STATUS_MS 2000   // "status" event period while a browser is listening
#define APP_WEB_LOG_BURST 20     // log events pushed per loop pass
#define APP_REBOOT_DELAY_MS 1000 // lets the HTTP response go out before a requested reboot
#define APP_LOG_LINES 100        // log lines kept in RAM for the web view
#define APP_LOG_LINE_LEN 128     // longer lines are truncated there (not on serial)
#define APP_OTA_CONFIRM_S 30     // updated firmware: Wi-Fi up this long without a reset -> keep it
#define APP_OTA_GIVEUP_S 600     // not confirmed this long after boot -> back to the previous one

// ---------------- Settings ----------------
#define APP_NVS_NAMESPACE "aqi"
#define APP_CFG_VERSION 2 // bump when app_cfg_t or net_cfg_t layout changes (stored copies reset)

typedef struct
{
  // cycle
  uint32_t interval_s;
  uint32_t warmup_s;
  uint8_t frames;
  uint32_t sample_max_s;
  uint8_t pm_every_n;
  // humidity
  float rh_flag;
  float rh_skip_on;
  float rh_skip_off;
  float heater_rh;
  uint32_t heater_high_for_s;
  uint32_t heater_repeat_s;
  uint32_t heater_settle_s;
  // New fields go at the end only: a stored copy from older firmware is read as far as it goes.
  // SHT4x correction
  float t_offset;
  float rh_offset;
} app_cfg_t;

typedef struct
{
  char wifi_ssid[33];
  char wifi_pass[65];
  char ifx_url[96]; // http://host:port
  char ifx_org[48];
  char ifx_bucket[48];
  char ifx_token[128];
  char ntp_server[64];
  char loc[32];
  // New fields go at the end only: a stored copy from older firmware is read as far as it goes.
  char ap_pass[64];
} net_cfg_t;

// Defaults: APP_DEF_* and Secrets.h. Defined in AppConfig.cpp.
extern const app_cfg_t APP_CFG_DEFAULT;
extern const net_cfg_t NET_CFG_DEFAULT;
