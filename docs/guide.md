# User & Developer Guide

## On-Device Controls

| Button | Short Press | Long Press (>= 1.8s) |
|---|---|---|
| **`[KEY]` (GPIO 18)** | Switch display view (`Single-Stop SDIP` ↔ `Dual-Stop Split`) | Return to MultiBoot Loader (`app0`) |
| **`[BOOT]` (GPIO 0)** | Cycle active favorite stop (`1` → `5`) & force immediate refresh | — |

---

## Web Configuration Portal & API (Port 80)

Connect to the device's Wi-Fi IP address (or `192.168.4.1` in SoftAP fallback mode `RLCD-TransitBoard` / `12345678`):

- `GET /` — Web configuration portal showing live stop departures, indoor SHTC3 climate, battery %, and form to update City Name, myBus Base URL, Poll Interval (`10–180 s`), and 5 Favorite Stops (`ID` + `Label`).
- `POST /save` — Persists transit configuration to NVS (`"transit"` namespace) and triggers immediate network refresh.
- `GET /api/status` — Returns JSON telemetry (`city`, `url`, `stop_idx`, `stop_id`, `stop_name`, `server_time`, `departures`, `view`, `bat_pct`).
- `GET /launcher` — Arms `app0` OTA boot partition and restarts into MultiBoot Loader.

---

## USB-CDC Serial Console (`115200` baud)

Supported interactive commands:
- `STATUS` — Prints current view, city, active stop, server time, and up to 6 upcoming departures with GPS/fleet telemetry.
- `VIEW <0|1>` — Switches active display view (`0`: Single Stop, `1`: Dual-Stop Split) and persists it to NVS.
- `NEXT` / `STOP` — Cycles to the next favorite stop and triggers immediate refresh.
- `FETCH` — Queues immediate myBus XML network refresh.
- `DEMO` — Injects sample Starachowice departure data for offline display testing.
- `LAUNCHER` — Returns immediately to the MultiBoot Loader (`app0`).
