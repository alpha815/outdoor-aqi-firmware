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

// Active settings: loaded at boot, never changed while running (other tasks read them).
static app_cfg_t s_app;
static net_cfg_t s_net;
// Edited settings: what set/save/defaults work on; active after the next boot.
static app_cfg_t s_app_edit;
static net_cfg_t s_net_edit;
// config_snapshot() copy of the edited settings
static app_cfg_t s_app_snap;
static net_cfg_t s_net_snap;
static char s_dev_id[13];
static uint32_t s_boots;

static const cfg_key_t KEYS[] = {
    {"wifi_ssid", K_STR, s_net_edit.wifi_ssid, sizeof(s_net_edit.wifi_ssid), false},
    {"wifi_pass", K_STR, s_net_edit.wifi_pass, sizeof(s_net_edit.wifi_pass), true},
    {"ifx_url", K_STR, s_net_edit.ifx_url, sizeof(s_net_edit.ifx_url), false},
    {"ifx_org", K_STR, s_net_edit.ifx_org, sizeof(s_net_edit.ifx_org), false},
    {"ifx_bucket", K_STR, s_net_edit.ifx_bucket, sizeof(s_net_edit.ifx_bucket), false},
    {"ifx_token", K_STR, s_net_edit.ifx_token, sizeof(s_net_edit.ifx_token), true},
    {"ntp_server", K_STR, s_net_edit.ntp_server, sizeof(s_net_edit.ntp_server), false},
    {"loc", K_STR, s_net_edit.loc, sizeof(s_net_edit.loc), false},
    {"interval_s", K_U32, &s_app_edit.interval_s, sizeof(s_app_edit.interval_s), false},
    {"warmup_s", K_U32, &s_app_edit.warmup_s, sizeof(s_app_edit.warmup_s), false},
    {"frames", K_U8, &s_app_edit.frames, sizeof(s_app_edit.frames), false},
    {"sample_max_s", K_U32, &s_app_edit.sample_max_s, sizeof(s_app_edit.sample_max_s), false},
    {"pm_every_n", K_U8, &s_app_edit.pm_every_n, sizeof(s_app_edit.pm_every_n), false},
    {"min_sleep_s", K_U32, &s_app_edit.min_sleep_s, sizeof(s_app_edit.min_sleep_s), false},
    {"rh_flag", K_F32, &s_app_edit.rh_flag, sizeof(s_app_edit.rh_flag), false},
    {"rh_skip_on", K_F32, &s_app_edit.rh_skip_on, sizeof(s_app_edit.rh_skip_on), false},
    {"rh_skip_off", K_F32, &s_app_edit.rh_skip_off, sizeof(s_app_edit.rh_skip_off), false},
    {"heater_rh", K_F32, &s_app_edit.heater_rh, sizeof(s_app_edit.heater_rh), false},
    {"heater_high_for_s", K_U32, &s_app_edit.heater_high_for_s, sizeof(s_app_edit.heater_high_for_s), false},
    {"heater_repeat_s", K_U32, &s_app_edit.heater_repeat_s, sizeof(s_app_edit.heater_repeat_s), false},
    {"heater_settle_s", K_U32, &s_app_edit.heater_settle_s, sizeof(s_app_edit.heater_settle_s), false},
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
    memcpy(&s_app, &s_app_edit, sizeof(s_app));
    memcpy(&s_net, &s_net_edit, sizeof(s_net));
    return CFG_ERR_NVS;
  }

  s_boots = prefs.getUInt("boots", 0) + 1;
  prefs.putUInt("boots", s_boots);

  if (prefs.getUShort("ver", 0) == APP_CFG_VERSION && prefs.getBytesLength("app") == sizeof(s_app_edit) &&
      prefs.getBytesLength("net") == sizeof(s_net_edit))
  {
    prefs.getBytes("app", &s_app_edit, sizeof(s_app_edit));
    prefs.getBytes("net", &s_net_edit, sizeof(s_net_edit));
    terminate_strings();
    LOGI("cfg", "loaded from NVS (boot %lu)", (unsigned long)s_boots);
  }
  else
  {
    LOGI("cfg", "no stored settings for this version, using defaults (boot %lu)", (unsigned long)s_boots);
  }
  prefs.end();

  if (!validate_app(&s_app_edit))
  {
    LOGW("cfg", "stored values out of range, corrected");
    ret = CFG_ERR_CORRECTED;
  }
  memcpy(&s_app, &s_app_edit, sizeof(s_app));
  memcpy(&s_net, &s_net_edit, sizeof(s_net));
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
  memcpy(&s_app_edit, &APP_CFG_DEFAULT, sizeof(s_app_edit));
  memcpy(&s_net_edit, &NET_CFG_DEFAULT, sizeof(s_net_edit));
}

void config_snapshot(void)
{
  memcpy(&s_app_snap, &s_app_edit, sizeof(s_app_snap));
  memcpy(&s_net_snap, &s_net_edit, sizeof(s_net_snap));
}

void config_restore(void)
{
  memcpy(&s_app_edit, &s_app_snap, sizeof(s_app_edit));
  memcpy(&s_net_edit, &s_net_snap, sizeof(s_net_edit));
}

bool config_pending(void)
{
  return memcmp(&s_app, &s_app_edit, sizeof(s_app)) != 0 || memcmp(&s_net, &s_net_edit, sizeof(s_net)) != 0;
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
    strncpy((char *)k->ptr, value, k->size); // zero-fills the rest: edits compare cleanly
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
    if (end == value || *end || !isfinite(v))
      return CFG_ERR_VALUE;
    *(float *)k->ptr = v;
    break;
  }
  }
  return validate_app(&s_app_edit) ? CFG_OK : CFG_ERR_CORRECTED;
}

cfg_err_t config_save(void)
{
  Preferences prefs;
  if (!prefs.begin(APP_NVS_NAMESPACE, false))
    return CFG_ERR_NVS;
  bool ok = prefs.putBytes("app", &s_app_edit, sizeof(s_app_edit)) == sizeof(s_app_edit) &&
            prefs.putBytes("net", &s_net_edit, sizeof(s_net_edit)) == sizeof(s_net_edit) &&
            prefs.putUShort("ver", APP_CFG_VERSION) == sizeof(uint16_t);
  prefs.end();
  return ok ? CFG_OK : CFG_ERR_NVS;
}

cfg_err_t config_store_wifi(const char *ssid, const char *pass)
{
  if (strlen(ssid) >= sizeof(s_net.wifi_ssid) || strlen(pass) >= sizeof(s_net.wifi_pass))
    return CFG_ERR_VALUE;
  strncpy(s_net.wifi_ssid, ssid, sizeof(s_net.wifi_ssid));
  strncpy(s_net.wifi_pass, pass, sizeof(s_net.wifi_pass));
  strncpy(s_net_edit.wifi_ssid, ssid, sizeof(s_net_edit.wifi_ssid));
  strncpy(s_net_edit.wifi_pass, pass, sizeof(s_net_edit.wifi_pass));
  return config_save();
}

cfg_err_t config_erase(void)
{
  Preferences prefs;
  if (!prefs.begin(APP_NVS_NAMESPACE, false))
    return CFG_ERR_NVS;
  // The boot counter stays: it is a diagnostic, not a setting.
  prefs.remove("app");
  prefs.remove("net");
  prefs.remove("ver");
  prefs.end();
  config_load_defaults();
  return CFG_OK;
}

size_t config_key_count(void)
{
  return KEY_COUNT;
}

bool config_key(size_t i, cfg_key_info_t *out, char *value, size_t cap)
{
  if (i >= KEY_COUNT || cap == 0)
    return false;
  const cfg_key_t *k = &KEYS[i];
  out->name = k->name;
  out->secret = k->secret;
  out->max_len = k->type == K_STR ? k->size - 1 : 0;
  out->set = true;
  value[0] = '\0';
  switch (k->type)
  {
  case K_STR:
    out->type = CFG_TYPE_STR;
    out->set = ((const char *)k->ptr)[0] != '\0';
    if (!k->secret)
      snprintf(value, cap, "%s", (const char *)k->ptr);
    break;
  case K_U32:
    out->type = CFG_TYPE_INT;
    snprintf(value, cap, "%lu", (unsigned long)*(const uint32_t *)k->ptr);
    break;
  case K_U8:
    out->type = CFG_TYPE_INT;
    snprintf(value, cap, "%u", *(const uint8_t *)k->ptr);
    break;
  case K_F32:
    out->type = CFG_TYPE_FLOAT;
    snprintf(value, cap, "%g", *(const float *)k->ptr);
    break;
  }
  return true;
}

void config_print(void)
{
  Serial.printf("device id %s, boot %lu%s\n", s_dev_id, (unsigned long)s_boots,
                config_pending() ? ", edited values below apply after reboot" : "");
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
