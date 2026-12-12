#pragma once
// Timestamped serial logging: [uptime s] level tag message

#include <Arduino.h>

#define APP_LOG(lvl, tag, fmt, ...) \
  Serial.printf("[%9.3f] %c %-6s " fmt "\n", millis() / 1000.0f, lvl, tag, ##__VA_ARGS__)

#define LOGD(tag, fmt, ...) APP_LOG('D', tag, fmt, ##__VA_ARGS__)
#define LOGI(tag, fmt, ...) APP_LOG('I', tag, fmt, ##__VA_ARGS__)
#define LOGW(tag, fmt, ...) APP_LOG('W', tag, fmt, ##__VA_ARGS__)
#define LOGE(tag, fmt, ...) APP_LOG('E', tag, fmt, ##__VA_ARGS__)
