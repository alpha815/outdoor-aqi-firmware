#include <Arduino.h>

#include "AppLog.h"
#include "AppNet.h"
#include "NetManager.h"
#include "TimeSync.h"

static NetManager s_net;
static TimeSync s_time;
static char s_hostname[24];
static const net_cfg_t *s_cfg;

static bool s_was_up;
static bool s_was_ap;
static bool s_was_valid;

void net_init(const net_cfg_t *cfg, const char *dev_id)
{
  s_cfg = cfg;
  snprintf(s_hostname, sizeof(s_hostname), "%s%s", APP_HOSTNAME_PREFIX, dev_id + 6);

  NetManager::Config nc = {
      .ssid = cfg->wifi_ssid,
      .pass = cfg->wifi_pass,
      .hostname = s_hostname,
      .apSsid = s_hostname,
      .apPass = APP_AP_PASS,
      .apFallbackMs = APP_AP_FALLBACK_S * 1000UL,
      .retryMs = APP_WIFI_RETRY_S * 1000UL,
      .httpPort = APP_WEB_PORT,
  };
  s_net.begin(nc);
  s_time.begin(cfg->ntp_server[0] ? cfg->ntp_server : APP_DEF_NTP_SERVER, APP_NTP_FALLBACK,
               APP_CLOCK_VALID_EPOCH);

  if (cfg->wifi_ssid[0])
    LOGI("net", "hostname %s, connecting to \"%s\"", s_hostname, cfg->wifi_ssid);
  else
    LOGW("net", "no Wi-Fi configured: use the setup hotspot or `set wifi_ssid ...`");
}

void net_run(void)
{
  s_net.run();

  bool up = s_net.connected();
  if (up != s_was_up)
  {
    if (up)
      LOGI("net", "connected, ip %s, rssi %d dBm", s_net.ip().toString().c_str(), s_net.rssi());
    else
      LOGW("net", "Wi-Fi lost");
    s_was_up = up;
  }

  bool ap = s_net.apActive();
  if (ap != s_was_ap)
  {
    if (ap)
      LOGI("net", "setup hotspot \"%s\" up, ip %s", s_hostname, s_net.apIp().toString().c_str());
    else
      LOGI("net", "setup hotspot closed");
    s_was_ap = ap;
  }

  bool valid = s_time.valid();
  if (valid && !s_was_valid)
  {
    time_t t = (time_t)s_time.now();
    struct tm tm;
    gmtime_r(&t, &tm);
    LOGI("time", "clock set: %04d-%02d-%02d %02d:%02d:%02d UTC", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
         tm.tm_hour, tm.tm_min, tm.tm_sec);
  }
  s_was_valid = valid;
}

void net_status(net_status_t *out)
{
  out->up = s_net.connected();
  out->ssid = s_cfg->wifi_ssid;
  snprintf(out->ip, sizeof(out->ip), "%s", out->up ? s_net.ip().toString().c_str() : "");
  out->rssi = s_net.rssi();
  out->connects = s_net.connects();
  out->down_ms = out->up ? 0 : millis() - s_net.downSinceMs();
  out->ap = s_net.apActive();
  snprintf(out->ap_ip, sizeof(out->ap_ip), "%s", out->ap ? s_net.apIp().toString().c_str() : "");
  out->time_valid = s_time.valid();
  out->epoch = s_time.now();
  out->syncs = s_time.syncCount();
}

const char *net_hostname(void)
{
  return s_hostname;
}

void net_print_status(void)
{
  if (s_net.connected())
    Serial.printf("wifi connected to \"%s\", ip %s, rssi %d dBm, connects %lu\n", s_cfg->wifi_ssid,
                  s_net.ip().toString().c_str(), s_net.rssi(), (unsigned long)s_net.connects());
  else
    Serial.printf("wifi down for %lu s (\"%s\")\n", (unsigned long)((millis() - s_net.downSinceMs()) / 1000),
                  s_cfg->wifi_ssid);
  if (s_net.apActive())
    Serial.printf("setup hotspot \"%s\" at %s\n", s_hostname, s_net.apIp().toString().c_str());
  Serial.printf("clock %s, ntp \"%s\", syncs %lu\n", s_time.valid() ? "set" : "NOT SET",
                s_cfg->ntp_server, (unsigned long)s_time.syncCount());
}

bool net_is_up(void)
{
  return s_net.connected();
}

int8_t net_rssi(void)
{
  return s_net.rssi();
}

bool net_time_valid(void)
{
  return s_time.valid();
}

uint32_t net_epoch(void)
{
  return s_time.now();
}

uint64_t net_epoch_ms(void)
{
  return s_time.nowMs();
}

uint32_t net_ms_to_epoch(uint32_t millis_value)
{
  return s_time.msToEpoch(millis_value);
}

uint32_t net_sync_count(void)
{
  return s_time.syncCount();
}
