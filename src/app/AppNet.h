#pragma once
// Wi-Fi (station + setup hotspot fallback) and wall-clock time.

#include <stdbool.h>
#include <stdint.h>
#include "AppDefault.h"

typedef struct
{
  bool up;
  const char *ssid;
  char ip[16];
  int8_t rssi;
  uint32_t connects;
  uint32_t down_ms; // while down
  bool ap;
  char ap_ip[16];
  bool time_valid;
  uint32_t epoch;
  uint32_t syncs;
} net_status_t;

void net_init(const net_cfg_t *cfg, const char *dev_id); // cfg must stay valid (static)
void net_run(void);
void net_status(net_status_t *out);
void net_print_status(void);
const char *net_hostname(void); // also the setup hotspot name and the mDNS name (.local)

bool net_is_up(void); // station connected (safe from any task)
int8_t net_rssi(void);

bool net_time_valid(void);
uint32_t net_epoch(void);       // 0 if not valid
uint64_t net_epoch_ms(void);    // 0 if not valid
uint32_t net_ms_to_epoch(uint32_t millis_value);
uint32_t net_sync_count(void);  // increments on every SNTP sync
