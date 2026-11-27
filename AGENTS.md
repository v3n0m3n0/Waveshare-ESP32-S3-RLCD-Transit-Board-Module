# AGENTS.md — Developer & AI Architecture Guide

This document describes the architecture, hardware contracts, and build/release conventions for **Waveshare ESP32-S3 4.2″ RLCD Transit Board Module**.

## Project Layout

- `include/board_pins.h` — Authoritative GPIO mapping for ST7305 RLCD, I²C (`SDA=13`, `SCL=14`), `PA_ENABLE=46`, `BOOT=0`, `KEY=18`, `BAT_ADC=4`.
- `include/config.h` — Default city (`Starachowice 27-200`), myBus base URL (`http://rozklad-jazdy.zecstar.pl`), polling interval (`20` s), SoftAP credentials (`RLCD-TransitBoard` / `12345678`), `MAX_DEPARTURES = 14`, and `FAV_STOPS_COUNT = 5`.
- `src/main.cpp` — Main application: myBus XML parser, FreeRTOS `netWorkerTask`, Single-Stop & Dual-Stop Split RLCD views, button handling, WebServer, Serial commands, and MultiBoot Reboot Guard.
- `src/ST7305_U8g2.cpp/.h` — Custom 1-bit `400×300` reflective LCD driver integrated with U8g2 (`U8G2_R1`).
- `src/adc_bsp.cpp/.h` — Battery ADC measurement (`ADC1_CH3`).
- `src/shtc3.cpp/.h` — SHTC3 temperature & relative humidity I²C driver.
- `src/pcf85063.cpp/.h` — PCF85063 hardware RTC I²C driver.
- `partitions.csv` — 16 MB Dual-OTA layout (`app0` @ `0x10000`, `app1` @ `0x390000`, `storage` @ `0x710000`).

## MultiBoot Loader Contract

1. **OTA Partition Target:** Built to run in `app1` (`0x390000`) or standalone `app0` (`0x10000`).
2. **Reboot Guard:** Calls `esp_ota_set_boot_partition()` pointing to `ESP_PARTITION_SUBTYPE_APP_OTA_0` (`app0`) on startup and in `returnToLauncher()` (triggered by holding `[KEY]` >= 1.8s, `GET /launcher`, or serial `LAUNCHER`).
3. **Shared NVS Wi-Fi & Config:** Reads `ssid` and `pass` from NVS namespaces `"radio"` and `"wifi"` before falling back to SoftAP (`RLCD-TransitBoard`). Persists transit URL, city, poll interval, favorite stops, active stop index, and active view in NVS namespace `"transit"`.

## Views & Controls

- **View 0:** `Single-Stop SDIP Board` — Header with stop name, server time, indoor SHTC3 climate, battery gauge, up to 6 departure rows (line, destination, countdown/time, GPS/low-floor indicators), and dispatcher message.
- **View 1:** `Dual-Stop Split Board` — Simultaneous split view of two consecutive favorite stops.
- **`[KEY]` (GPIO 18):** Short press toggles `activeView` (`0` ↔ `1`); hold >= 1.8s returns to MultiBoot Loader.
- **`[BOOT]` (GPIO 0):** Cycles `activeStopIdx` (`0..4`) and triggers immediate myBus XML refresh.

## Build & Release

```bash
pio run -e esp32-s3-rlcd-transit-board
python tools/build_release.py
python tools/publish_release.py
```
