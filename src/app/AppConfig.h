#pragma once
// Settings: loaded from NVS at boot (defaults when absent or from an older layout), edited by
// key, saved back to NVS. Changes take effect after a reboot.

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

cfg_err_t config_set(const char *key, const char *value);
cfg_err_t config_save(void);
void config_load_defaults(void); // in RAM; config_save() to keep
void config_print(void);          // secrets are not printed
