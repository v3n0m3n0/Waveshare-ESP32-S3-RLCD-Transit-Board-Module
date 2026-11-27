# Waveshare ESP32-S3 4.2″ RLCD Transit Board Module

[![Version: v1.0.0](https://img.shields.io/badge/Release-v1.0.0-blue.svg)](https://github.com/v3n0m3n0/Waveshare-ESP32-S3-RLCD-Transit-Board-Module/releases/tag/v1.0.0)
[![License: GPL-3.0](https://img.shields.io/badge/License-GPL--3.0-green.svg)](LICENSE)
[![Hardware: ESP32-S3R8](https://img.shields.io/badge/Hardware-ESP32--S3R8-orange.svg)](https://www.waveshare.com/wiki/ESP32-S3-RLCD-4.2)
[![Display: ST7305 RLCD](https://img.shields.io/badge/Display-ST7305%20400%C3%97300-black.svg)](https://www.waveshare.com/wiki/ESP32-S3-RLCD-4.2)
[![Platform: PlatformIO](https://img.shields.io/badge/Platform-PlatformIO-yellow.svg)](platformio.ini)
[![Ecosystem: MultiBoot](https://img.shields.io/badge/Ecosystem-MultiBoot%20Compliant-purple.svg)](https://github.com/v3n0m3n0/Waveshare-ESP32-S3-RLCD-MultiBoot-Loader)

An autonomous, daylight-readable **Live Public Transit Departure Board (SDIP)** designed specifically for the **Waveshare / Luckfox ESP32-S3 4.2″ Reflective LCD (RLCD) Development Board** (`ESP32-S3-WROOM-1-N16R8`, ST7305 monochrome 1-bit `400×300`, Sensirion SHTC3 climate sensor, PCF85063 RTC, 8 MB Octal PSRAM).

This application runs as a native guest module within the [**Waveshare ESP32-S3 RLCD MultiBoot Loader**](https://github.com/v3n0m3n0/Waveshare-ESP32-S3-RLCD-MultiBoot-Loader) ecosystem (residing in partition `app1` at `0x390000`), or as a standalone single-app firmware.

---

## Architecture & Ecosystem Integration

```mermaid
flowchart TB
    subgraph MultiBootLoader["MultiBoot Loader Ecosystem"]
        MB["MultiBoot Loader (app0 @ 0x10000)"]
        SD["MicroSD (/firmware/rlcd-transit-board.bin)"]
        MB -.->|"Flashes selected module"| APP1
    end

    subgraph GuestModule["Transit Board Module (This Repository)"]
        APP1["app1 Partition (0x390000)"]
        CORE["ESP32-S3 Dual-Core Engine"]
        RLCD["ST7305 400x300 Reflective Display"]
        FEEDS["myBus online / MUNICOM.premium / R&G PLUS"]
        WEB["Web Config & JSON API (Port 80)"]
        SENSORS["SHTC3 Climate + PCF85063 RTC + Battery ADC"]

        APP1 --> CORE
        CORE --> RLCD
        CORE --> FEEDS
        CORE --> WEB
        CORE --> SENSORS
    end

    APP1 -.->|"Reboot Guard: Hold KEY / /launcher / RST returns to"| MB
```

### MultiBoot Reboot Guard Contract
To preserve device stability and user control, this firmware strictly adheres to the MultiBoot contract:
- Upon boot, it automatically re-arms the OTA boot pointer to `app0` (the MultiBoot Loader).
- Pressing `RST`, triggering `/launcher` in the Web UI, sending `LAUNCHER` over Serial, or holding `[KEY]` for 1.8 seconds **always safely returns the device to the MultiBoot Loader menu**.

---

## Key Features

- **Live SDIP Departure Board (`myBus online` / `MUNICOM.premium` / `R&G PLUS`):**
  - Real-time XML schedule & live GPS vehicle telemetry polling (`veh="T"` / onboard computer fleet number `nb`), countdown (`min` / scheduled `HH:MM`), low-floor accessibility flag (`vuw="N"`), and operator dispatcher announcements.
  - Built-in Polish UTF-8 to ASCII transliteration for crisp U8g2 rendering on the `400×300` reflective display.
- **Two Dedicated RLCD Views:**
  - **View 0 — Single-Stop SDIP Board:** Full-screen 6-row departure board with stop header, server time, dispatcher ticker, indoor SHTC3 temperature/humidity, and battery gauge.
  - **View 1 — Dual-Stop Split Board:** Side-by-side split monitoring of two consecutive favorite stops simultaneously.
- **5 Configurable Favorite Stops:**
  - Out-of-the-box example configured for **Starachowice (`27-200`, `rozklad-jazdy.zecstar.pl`)**, easily customizable to any compatible myBus/MUNICOM.premium municipal transit operator via the Web Config Portal.
  - Cycle active stop directly on-device with `[BOOT]`, or switch between Single/Split views with `[KEY]`.
- **Web Config Portal & JSON API (Port 80):**
  - Embedded web interface to configure City Name, myBus Base URL, Poll Interval (`10–180 s`), and all 5 Favorite Stops (`ID` + `Label`), plus `GET /api/status` telemetry.
  - Automatic SoftAP fallback (`RLCD-TransitBoard` / `12345678`) if no shared Wi-Fi credentials are present in NVS.

---

## Hardware Pinout (ESP32-S3-WROOM-1-N16R8)

| Subsystem | Signal | GPIO | Notes |
|---|---|---|---|
| **ST7305 RLCD (400×300)** | `SCK` / `MOSI` / `DC` / `CS` / `RST` | `11` / `12` / `5` / `40` / `41` | SPI bus; U8g2 `U8G2_R1` landscape |
| **Buttons** | `BOOT` / `KEY` | `0` / `18` | `[BOOT]`: cycle stop; `[KEY]`: switch view / 1.8 s hold → MultiBoot |
| **Battery ADC** | `BAT_ADC` | `4` | `ADC1_CH3` resistor divider |
| **Audio Amp (PA)** | `PA_ENABLE` | `46` | Held `LOW` (muted to save power) |
| **I²C Sensor Bus** | `SDA` / `SCL` | `13` / `14` | SHTC3 climate sensor & PCF85063 RTC |

---

## Flashing Prebuilt Release (`v1.0.0`)

Prebuilt binaries live in [`release/`](release/) (see [`release/README.md`](release/README.md) for offsets and `SHA256SUMS.txt`).

### Option A: MicroSD Card via MultiBoot Loader (Recommended)
1. Download `rlcd-transit-board-v1.0.0.bin` from the [v1.0.0 Release](https://github.com/v3n0m3n0/Waveshare-ESP32-S3-RLCD-Transit-Board-Module/releases/tag/v1.0.0).
2. Copy it to `/firmware/rlcd-transit-board.bin` on your MicroSD card (or upload via the MultiBoot Web Device Hub).

### Option B: Automated Windows Flasher (`app1` Dual-Boot)
```powershell
.\release\flash.ps1 -Port COM11
```
*(Pass `-Standalone` to flash as a standalone app into `app0` at `0x10000`.)*

---

## Building from Source

```bash
git clone https://github.com/v3n0m3n0/Waveshare-ESP32-S3-RLCD-Transit-Board-Module.git
cd Waveshare-ESP32-S3-RLCD-Transit-Board-Module

# Compile with PlatformIO
pio run -e esp32-s3-rlcd-transit-board

# Stage release binaries & SHA256SUMS.txt
python tools/build_release.py
```

---

## Documentation Links
- [**User & Developer Guide (`docs/guide.md`)**](docs/guide.md)
- [**Release Notes (`RELEASE_NOTES.md`)**](RELEASE_NOTES.md) & [**`v1.0.0` Details**](docs/releases/v1.0.0.md)
- [**Release Policy (`RELEASE.md`)**](RELEASE.md)
- [**Developer & AI Architecture Guide (`AGENTS.md`)**](AGENTS.md)

---

## License & Attribution
- **License:** GNU General Public License v3.0 (`GPL-3.0`). See [`LICENSE`](LICENSE) and [`NOTICE`](NOTICE).
- **Author:** Kamil Brokowski ([@v3n0m3n0](https://github.com/v3n0m3n0)).
