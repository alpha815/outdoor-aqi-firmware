#include "NetManager.h"

#include <ESPmDNS.h>

void NetManager::begin(const Config &cfg)
{
  _cfg = cfg;
  _downSinceMs = millis();
  _lastRetryMs = millis();

  WiFi.persistent(false); // credentials live in our own settings, not in the Wi-Fi NVS area
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(_cfg.hostname);
  WiFi.setAutoReconnect(true);

  if (_cfg.ssid && _cfg.ssid[0])
    WiFi.begin(_cfg.ssid, _cfg.pass);
  else
    startAp();

  _mdns = MDNS.begin(_cfg.hostname);
  if (_mdns && _cfg.httpPort)
    MDNS.addService("http", "tcp", _cfg.httpPort);
}

void NetManager::run()
{
  const uint32_t now = millis();
  const bool up = connected();

  if (up && !_wasConnected)
    _connects++;
  if (!up && _wasConnected)
    _downSinceMs = now;
  _wasConnected = up;

  if (up)
  {
    if (_apActive)
      stopAp();
    return;
  }

  if (!_cfg.ssid || !_cfg.ssid[0])
    return; // AP only

  if (now - _lastRetryMs >= _cfg.retryMs)
  {
    _lastRetryMs = now;
    WiFi.reconnect();
  }

  if (!_apActive && now - _downSinceMs >= _cfg.apFallbackMs)
    startAp();
}

void NetManager::startAp()
{
  WiFi.mode(WIFI_AP_STA);
  const char *pass = (_cfg.apPass && strlen(_cfg.apPass) >= 8) ? _cfg.apPass : nullptr;
  _apActive = WiFi.softAP(_cfg.apSsid, pass);
}

void NetManager::stopAp()
{
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  _apActive = false;
}
