# Release Notes — v1.0.0

## Waveshare ESP32-S3 4.2″ RLCD Transit Board Module

Initial standalone production release of the **myBus / MUNICOM.premium / R&G PLUS Transit Board** module for the Waveshare ESP32-S3 4.2″ Reflective LCD (`ESP32-S3-WROOM-1-N16R8`).

### Highlights
- **Live SDIP Departure Board:** Real-time XML schedule & live GPS telemetry polling (`myBus online` / `MUNICOM.premium` / `R&G PLUS`), including route number, destination, countdown (`min` / scheduled time), vehicle fleet number (`nb`), live GPS indicator, and low-floor accessibility flag.
- **Two RLCD Display Views:**
  - **View 0 (Single Stop SDIP Board):** Full-screen 6-row departure board with header, server time, dispatcher message, indoor SHTC3 climate, and battery gauge.
  - **View 1 (Dual-Stop Split Board):** Simultaneous monitoring of two consecutive favorite stops side by side.
- **5 Configurable Favorite Stops:** Out-of-the-box example configured for Starachowice (`27-200`, `rozklad-jazdy.zecstar.pl`), customizable for any compatible myBus/MUNICOM.premium operator via the embedded Web Config Portal.
- **Onboard Sensors & RTC:** Live SHTC3 indoor temperature/humidity, PCF85063 hardware RTC synchronization, and filtered battery ADC gauge.
- **MultiBoot Loader Integration:** Full Dual-OTA Reboot Guard compliance (`app1` @ `0x390000`, `[KEY]` 1.8s hold, `/launcher`, and `LAUNCHER` serial command).
