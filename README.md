# Outdoor AQI monitor firmware

Firmware for an outdoor air-quality monitor: a LOLIN D32 (ESP32) with a Plantower PMS5003 particle
sensor and a Sensirion SHT4x humidity/temperature sensor. It measures once a minute (configurable), writes to
InfluxDB 2.x on the local network, caches on flash while the database can't be reached, and has a
small built-in web interface (live readings, Wi-Fi setup, settings, logs, firmware update).

It is part of a bigger project, the work-in-progress Helia display
([helia-firmware](https://github.com/alpha815/helia-firmware)), which is where the sensor data
gets displayed.

<p align="center">
  <img src="docs/images/image-1.jpeg" alt="The outdoor monitor in its 3D-printed enclosure, side view" width="360">
  <img src="docs/images/image-2.jpeg" alt="The outdoor monitor mounted on an outside wall" width="310">
</p>

Built with PlatformIO (pioarduino platform, Arduino-ESP32 3.x / ESP-IDF 5.5).

## Hardware

| Part | Connection |
|---|---|
| PMS5003 | UART2: PMS TX → GPIO16, PMS RX ← GPIO17, SET → GPIO18 (HIGH run, LOW sleep). 5 V supply |
| SHT4x | I²C: SDA GPIO21, SCL GPIO22 (address 0x44) |
| Battery sense | VBAT → 100k/100k divider → GPIO35 |
| Status LED | GPIO5 (on-board, active-low): on while a measurement runs |

Pins are in `include/Board.h`. Put the SHT4x in a radiation shield, away from the board and the PMS exhaust.

## Build and flash

1. Copy `include/Secrets.example.h` to `include/Secrets.h` (git-ignored) and fill it in. These are
   the defaults for a device with no stored settings; settings saved on the device take precedence.
2. Flash over USB:
   ```
   pio run -t upload
   ```
3. Later updates can go over Wi-Fi (the device keeps the new image only after 30 s of working
   Wi-Fi, otherwise it rolls back):
   ```
   pio run -e lolin_d32_ota -t upload --upload-port aqi-xxxxxx.local
   ```
   or upload `.pio/build/lolin_d32/firmware.bin` on the web Firmware page.

## First setup

- With no Wi-Fi configured, or after Wi-Fi has been down for 2 minutes, the device opens a setup
  hotspot named `AQI-<location>-XXXXXX` (location tag, then the last 6 hex digits of the MAC), for
  example `AQI-outdoor-4C7D38`; password `aqi-setup`. Change the password on the **Network** page;
  it applies at once (an open hotspot restarts with it).
  Join it and open http://192.168.4.1/.
- On the **Network** page, scan and pick the network. The device tries it straight away and saves
  it only if it connects; otherwise it returns to the previous one.
- On **Settings**, set the InfluxDB URL (an IP address is more reliable than a `.local` name), org,
  bucket and token. Measurement and humidity settings are checked and applied when saved;
  InfluxDB, NTP and location after a restart.
- Once connected, the device is at `http://aqi-xxxxxx.local/`.

## Data

Every interval (default 60 s, aligned to the clock) the device writes one `air` point; every 5th
point also a `health` point. Tags: `dev` (MAC id) and `loc` (location setting).

- `air`: `pm1`, `pm25`, `pm10` (µg/m³, ambient), `pm1c`, `pm25c`, `pm10c` (CF=1), `n03`…`n100`
  (particles per 0.1 L), `pm_n` (frames averaged), `t`, `rh`, `dp` (°C, %, °C), `vbat` (V),
  `pm_state` (`ok`, `skip_rh`, `skip_sched`, `err`), `rh_hi`, `man`.
- `health`: `rssi`, `heap`, `heap_min`, `up`, `cache`, `boot`, `fw`.

PM is skipped at very high humidity (fog makes the readings meaningless); temperature and humidity
are always recorded. While InfluxDB or Wi-Fi is unavailable, points go to a 1 MB cache on flash
(about 16 days) and are sent, oldest first, once writes succeed again.

The clock comes from NTP (re-synced hourly). Without internet, the web page offers the browser's
time when it opens; the device takes it only if its clock isn't set or is more than 30 s off.

## Web interface

![Web interface: overview page with the PM2.5 AQI and the latest readings](docs/images/dashboard.png)

The page is built from `web/` and embedded in the firmware as `src/app/AppWebPage.cpp` (generated,
committed so the firmware builds without Node).

```
cd web
npm install
npm run mock                            # UI against a simulated device, http://localhost:5173/
npm run dev -- --device 192.168.1.61    # UI from source against a real device
npm run build                           # dist/ + src/app/AppWebPage.cpp, then rebuild the firmware
```

Simulated scenarios: `--mock=offline`, `--mock=humid`, `--mock=setup`.

## Serial console (115200 baud)

`m` measure now · `h` heater pulse · `s` status · `cfg` show settings · `set KEY VALUE` ·
`save` · `defaults` · `flush` / `clear` the cache · `factory` (erase stored settings, keep the
cache) · `reboot` · `help`

## Tests

Host tests for the hardware-free parts (parsers, codecs, line protocol, cache, humidity policy):

```
pio test -e native
```

## Layout

| Path | Contents |
|---|---|
| `include/` | `AppDefault.h` (all defaults and limits), `Board.h` (pins), `Secrets.h` |
| `src/app/` | The application: plain C modules (`App*`), each with init/run |
| `lib/` | Reusable libraries: `DeviceCore` (Wi-Fi, time, OTA guard, uplink task), `DeviceWeb` (web server, JSON, log ring), `InfluxLite`, `PointCache`, sensor drivers `Pms5003`, `Sht4x` |
| `web/` | Web interface source, build and dev tools |
| `test/` | Host unit tests |
| `partitions.csv` | Two 1.375 MB app slots (OTA), 1.125 MB LittleFS for the cache |
