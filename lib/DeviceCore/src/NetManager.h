#pragma once
// Wi-Fi station with reconnect and a setup hotspot fallback.
//
// - Connects as a station; the core's auto-reconnect plus an explicit reconnect every retryMs
//   while down.
// - No credentials, or down for apFallbackMs: also opens a soft AP (AP+STA) so the device can be
//   reached for setup. The station keeps retrying; the AP closes once the station is connected.
// - mDNS: answers as <hostname>.local and advertises _http._tcp when httpPort is set.
// - Call run() regularly from one task.

#include <Arduino.h>
#include <WiFi.h>

class NetManager
{
public:
  struct Config
  {
    const char *ssid; // empty: AP only
    const char *pass;
    const char *hostname;
    const char *apSsid;
    const char *apPass; // >= 8 chars, or empty for an open AP
    uint32_t apFallbackMs;
    uint32_t retryMs;
    uint16_t httpPort; // 0: don't advertise a web server
  };

  void begin(const Config &cfg);
  void run();

  bool connected() const { return WiFi.isConnected(); }
  bool apActive() const { return _apActive; }
  bool mdnsActive() const { return _mdns; }
  int8_t rssi() const { return connected() ? (int8_t)WiFi.RSSI() : 0; }
  IPAddress ip() const { return WiFi.localIP(); }
  IPAddress apIp() const { return WiFi.softAPIP(); }
  uint32_t connects() const { return _connects; }     // successful station connections
  uint32_t downSinceMs() const { return _downSinceMs; } // millis() when the link went down (valid while down)

private:
  void startAp();
  void stopAp();

  Config _cfg = {};
  bool _apActive = false;
  bool _mdns = false;
  bool _wasConnected = false;
  uint32_t _downSinceMs = 0;
  uint32_t _lastRetryMs = 0;
  uint32_t _connects = 0;
};
