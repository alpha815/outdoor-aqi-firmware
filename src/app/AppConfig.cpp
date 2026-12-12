#include <Arduino.h>
#include <Preferences.h>
#include <esp_mac.h>

#include "AppConfig.h"
#include "AppLog.h"

const app_cfg_t APP_CFG_DEFAULT = {
    .interval_s = APP_DEF_INTERVAL_S,
    .warmup_s = APP_DEF_WARMUP_S,
    .frames = APP_DEF_FRAMES,
    .sample_max_s = APP_DEF_SAMPLE_MAX_S,
    .pm_every_n = APP_DEF_PM_EVERY_N,
    .min_sleep_s = APP_DEF_MIN_SLEEP_S,
    .rh_flag = APP_DEF_RH_FLAG,
    .rh_skip_on = APP_DEF_RH_SKIP_ON,
    .rh_skip_off = APP_DEF_RH_SKIP_OFF,
    .heater_rh = APP_DEF_HEATER_RH,
    .heater_high_for_s = APP_DEF_HEATER_HIGH_FOR_S,
    .heater_repeat_s = APP_DEF_HEATER_REPEAT_S,
    .heater_settle_s = APP_DEF_HEATER_SETTLE_S,
};

const net_cfg_t NET_CFG_DEFAULT = {
    .wifi_ssid = SECRET_WIFI_SSID,
    .wifi_pass = SECRET_WIFI_PASS,
    .ifx_url = SECRET_INFLUX_URL,
    .ifx_org = SECRET_INFLUX_ORG,
    .ifx_bucket = SECRET_INFLUX_BUCKET,
    .ifx_token = SECRET_INFLUX_TOKEN,
    .ntp_server = APP_DEF_NTP_SERVER,
    .loc = APP_DEF_LOC,
};

typedef enum
{
  K_STR,
  K_U32,
  K_U8,
  K_F32,
} key_type_t;

typedef struct
{
  const char *name;
  key_type_t type;
  void *ptr;
  uint16_t size;
  bool secret;
} cfg_key_t;

static app_cfg_t s_app;
static net_cfg_t s_net;
static char s_dev_id[13];
static uint32_t s_boots;

static const cfg_key_t KEYS[] = {
    {"wifi_ssid", K_STR, s_net.wifi_ssid, sizeof(s_net.wifi_ssid), false},
    {"wifi_pass", K_STR, s_net.wifi_pass, sizeof(s_net.wifi_pass), true},
    {"ifx_url", K_STR, s_net.ifx_url, sizeof(s_net.ifx_url), false},
    {"ifx_org", K_STR, s_net.ifx_org, sizeof(s_net.ifx_org), false},
    {"ifx_bucket", K_STR, s_net.ifx_bucket, sizeof(s_net.ifx_bucket), false},
    {"ifx_token", K_STR, s_net.ifx_token, sizeof(s_net.ifx_token), true},
    {"ntp_server", K_STR, s_net.ntp_server, sizeof(s_net.ntp_server), false},
    {"loc", K_STR, s_net.loc, sizeof(s_net.loc), false},
    {"interval_s", K_U32, &s_app.interval_s, sizeof(s_app.interval_s), false},
    {"warmup_s", K_U32, &s_app.warmup_s, sizeof(s_app.warmup_s), false},
    {"frames", K_U8, &s_app.frames, sizeof(s_app.frames), false},
    {"sample_max_s", K_U32, &s_app.sample_max_s, sizeof(s_app.sample_max_s), false},
    {"pm_every_n", K_U8, &s_app.pm_every_n, sizeof(s_app.pm_every_n), false},
    {"min_sleep_s", K_U32, &s_app.min_sleep_s, sizeof(s_app.min_sleep_s), false},
    {"rh_flag", K_F32, &s_app.rh_flag, sizeof(s_app.rh_flag), false},
    {"rh_skip_on", K_F32, &s_app.rh_skip_on, sizeof(s_app.rh_skip_on), false},
    {"rh_skip_off", K_F32, &s_app.rh_skip_off, sizeof(s_app.rh_skip_off), false},
    {"heater_rh", K_F32, &s_app.heater_rh, sizeof(s_app.heater_rh), false},
    {"heater_high_for_s", K_U32, &s_app.heater_high_for_s, sizeof(s_app.heater_high_for_s), false},
    {"heater_repeat_s", K_U32, &s_app.heater_repeat_s, sizeof(s_app.heater_repeat_s), false},
    {"heater_settle_s", K_U32, &s_app.heater_settle_s, sizeof(s_app.heater_settle_s), false},
};
static const size_t KEY_COUNT = sizeof(KEYS) / sizeof(KEYS[0]);

// Clamps out-of-range values. Returns false if anything was changed.
static bool validate_app(app_cfg_t *c)
{
  bool ok = true;
  if (c->interval_s < APP_MIN_INTERVAL_S)
  {
    c->interval_s = APP_MIN_INTERVAL_S;
    ok = false;
  }
  if (c->frames < APP_MIN_FRAMES || c->frames > APP_MAX_FRAMES)
  {
    c->frames = c->frames < APP_MIN_FRAMES ? APP_MIN_FRAMES : APP_MAX_FRAMES;
    ok = false;
  }
  if (c->pm_every_n < 1)
  {
    c->pm_every_n = 1;
    ok = false;
  }
  if (c->sample_max_s < APP_MIN_SAMPLE_MAX_S)
  {
    c->sample_max_s = APP_MIN_SAMPLE_MAX_S;
    ok = false;
  }
  if (c->rh_skip_off > c->rh_skip_on)
  {
    c->rh_skip_off = c->rh_skip_on;
    ok = false;
  }
  return ok;
}

static void terminate_strings(void)
{
  for (size_t i = 0; i < KEY_COUNT; i++)
    if (KEYS[i].type == K_STR)
      ((char *)KEYS[i].ptr)[KEYS[i].size - 1] = '\0';
}

static void make_device_id(void)
{
  uint8_t mac[6] = {};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(s_dev_id, sizeof(s_dev_id), "%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4],
           mac[5]);
}

// ---------------- public ----------------

cfg_err_t config_init(void)
{
  cfg_err_t ret = CFG_OK;
  Preferences prefs;

  make_device_id();
  config_load_defaults();

  if (!prefs.begin(APP_NVS_NAMESPACE, false))
  {
    LOGE("cfg", "NVS not available, using defaults");
    return CFG_ERR_NVS;
  }

  s_boots = prefs.getUInt("boots", 0) + 1;
  prefs.putUInt("boots", s_boots);

  if (prefs.getUShort("ver", 0) == APP_CFG_VERSION && prefs.getBytesLength("app") == sizeof(s_app) &&
      prefs.getBytesLength("net") == sizeof(s_net))
  {
    prefs.getBytes("app", &s_app, sizeof(s_app));
    prefs.getBytes("net", &s_net, sizeof(s_net));
    terminate_strings();
    LOGI("cfg", "loaded from NVS (boot %lu)", (unsigned long)s_boots);
  }
  else
  {
    LOGI("cfg", "no stored settings for this version, using defaults (boot %lu)", (unsigned long)s_boots);
  }
  prefs.end();

  if (!validate_app(&s_app))
  {
    LOGW("cfg", "stored values out of range, corrected");
    ret = CFG_ERR_CORRECTED;
  }
  LOGI("cfg", "device id %s", s_dev_id);
  return ret;
}

const app_cfg_t *config_app(void)
{
  return &s_app;
}

const net_cfg_t *config_net(void)
{
  return &s_net;
}

const char *config_device_id(void)
{
  return s_dev_id;
}

uint32_t config_boot_count(void)
{
  return s_boots;
}

void config_load_defaults(void)
{
  s_app = APP_CFG_DEFAULT;
  s_net = NET_CFG_DEFAULT;
}

cfg_err_t config_set(const char *key, const char *value)
{
  const cfg_key_t *k = NULL;
  for (size_t i = 0; i < KEY_COUNT; i++)
    if (strcmp(KEYS[i].name, key) == 0)
      k = &KEYS[i];
  if (!k)
    return CFG_ERR_KEY;

  char *end = NULL;
  switch (k->type)
  {
  case K_STR:
    if (strlen(value) >= k->size)
      return CFG_ERR_VALUE;
    strcpy((char *)k->ptr, value);
    return CFG_OK;
  case K_U32:
  case K_U8:
  {
    unsigned long v = strtoul(value, &end, 10);
    if (end == value || *end || (k->type == K_U8 && v > 255))
      return CFG_ERR_VALUE;
    if (k->type == K_U8)
      *(uint8_t *)k->ptr = (uint8_t)v;
    else
      *(uint32_t *)k->ptr = (uint32_t)v;
    break;
  }
  case K_F32:
  {
    float v = strtof(value, &end);
    if (end == value || *end)
      return CFG_ERR_VALUE;
    *(float *)k->ptr = v;
    break;
  }
  }
  return validate_app(&s_app) ? CFG_OK : CFG_ERR_CORRECTED;
}

cfg_err_t config_save(void)
{
  Preferences prefs;
  if (!prefs.begin(APP_NVS_NAMESPACE, false))
    return CFG_ERR_NVS;
  bool ok = prefs.putBytes("app", &s_app, sizeof(s_app)) == sizeof(s_app) &&
            prefs.putBytes("net", &s_net, sizeof(s_net)) == sizeof(s_net) &&
            prefs.putUShort("ver", APP_CFG_VERSION) == sizeof(uint16_t);
  prefs.end();
  return ok ? CFG_OK : CFG_ERR_NVS;
}

void config_print(void)
{
  Serial.printf("device id %s, boot %lu\n", s_dev_id, (unsigned long)s_boots);
  for (size_t i = 0; i < KEY_COUNT; i++)
  {
    const cfg_key_t *k = &KEYS[i];
    switch (k->type)
    {
    case K_STR:
      if (k->secret)
        Serial.printf("  %-18s %s\n", k->name, ((const char *)k->ptr)[0] ? "(set)" : "(empty)");
      else
        Serial.printf("  %-18s \"%s\"\n", k->name, (const char *)k->ptr);
      break;
    case K_U32:
      Serial.printf("  %-18s %lu\n", k->name, (unsigned long)*(const uint32_t *)k->ptr);
      break;
    case K_U8:
      Serial.printf("  %-18s %u\n", k->name, *(const uint8_t *)k->ptr);
      break;
    case K_F32:
      Serial.printf("  %-18s %.1f\n", k->name, *(const float *)k->ptr);
      break;
    }
  }
}
