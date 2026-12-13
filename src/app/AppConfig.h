#pragma once
// Settings: loaded from NVS at boot (defaults when absent or from an older layout).
// config_app()/config_net() return the settings this boot runs on; they never change while
// running, except the Wi-Fi credentials (config_store_wifi(), after a successful live join).
// set/defaults/save work on a separate edited copy, which takes effect after a reboot.
// Not thread-safe: call from the app loop (web handlers hold the app lock).

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "AppDefault.h"

typedef enum
{
  CFG_OK = 0,
  CFG_ERR_NVS,       // NVS not usable: running on defaults
  CFG_ERR_CORRECTED, // stored or given values were out of range and were clamped
  CFG_ERR_KEY,       // unknown key
  CFG_ERR_VALUE,     // value not parseable / too long
} cfg_err_t;

cfg_err_t config_init(void); // also increments the boot counter
const app_cfg_t *config_app(void);
const net_cfg_t *config_net(void);
const char *config_device_id(void); // 12 lowercase hex digits of the Wi-Fi MAC
uint32_t config_boot_count(void);

typedef enum
{
  CFG_TYPE_STR,
  CFG_TYPE_INT,
  CFG_TYPE_FLOAT,
} cfg_type_t;

typedef struct
{
  const char *name;
  cfg_type_t type;
  bool secret;      // value is never given out
  bool set;         // strings: non-empty (the only thing known about a secret)
  uint16_t max_len; // strings: longest accepted value
} cfg_key_info_t;

cfg_err_t config_set(const char *key, const char *value); // edited copy
cfg_err_t config_save(void);                              // edited copy -> NVS
void config_load_defaults(void);                          // edited copy; config_save() to keep
bool config_pending(void);                                // edited copy differs from the running one
void config_snapshot(void); // remember the edited copy (one level)...
void config_restore(void);  // ...and go back to it, e.g. when one of several changes is invalid
void config_print(void);                                  // edited copy; secrets are not printed

// Wi-Fi credentials the network layer has just joined with: running and edited copies, saved.
// (Also saves any other unsaved edits.)
cfg_err_t config_store_wifi(const char *ssid, const char *pass);
// Factory reset: deletes the stored settings (the next boot runs on the firmware defaults).
cfg_err_t config_erase(void);

// Key list of the edited copy, in a fixed order. value gets the text form ("" for secrets).
size_t config_key_count(void);
bool config_key(size_t i, cfg_key_info_t *out, char *value, size_t cap);
