# Changelog

## UX5 Graphite Automotive (2026-12-17, branch `feature/ux5-graphite-automotive`, ACCEPTED)

- **Data layer & LivePoller:** read-only PID catalog (42 Mode 01 PIDs + Mode 09 `0902`), ISO-TP multi-frame parsing,
  per-channel telemetry (`Tier::Fast` tuned to `8000 ms` from live vehicle logs), readiness decode, RAM-only VIN,
  estimated fuel/trip derivation, bitmap discovery, budgeted extended PIDs, and NVS saved-peer auto-reconnect.
- **Graphite Automotive UI (`BRVD_GRAPHITE_FIRMWARE`):** 5-page Dark/Light cockpit (Drive with 270° speedometer dial,
  My Vehicle with owner Honda BR-V photo, Journeys, Health, Settings), horizontal swipe navigation, Graphite-styled
  Bluetooth Device Manager, speed/RPM colour alerts with NVS-persisted thresholds, and Settings brightness stepper
  (`10–100%` LEDC PWM on GPIO23, NVS-persisted).
- **Persistent Vgate flash logger & display stability:** 4 MB wear-levelled FATFS partition (`brvd_log`) exposed as a
  USB Mass Storage drive on the ESP32-P4 High-Speed USB OTG port (`USB3`) with VIN redaction and NimBLE write noise
  filtering; `CONFIG_LCD_DSI_ISR_CACHE_SAFE=y` eliminates Dark Mode single-frame flashes during SPI flash writes.
- **Live vehicle acceptance (2026-12-17):** verified on GUITION JC4880P443C_I_W (ESP32-P4 + ESP32-C6) + Vgate iCar Pro
  BLE in a moving Honda BR-V (16m 43s continuous log, `4,992` core + `1,194` extended polls, 0 errors, 0 disconnects,
  flat heap/LVGL memory over `6,217` frames), plus owner verification of alerts, brightness, swipe, USB logs, and
  ignition OFF → ON auto-reconnect. See `docs/contracts/GRAPHITE_AUTOMOTIVE_UX5_CONTRACT.md` §11.

## P2.5.3 RC2 (2026-12-16)

Drive Focus opens the Bluetooth Device Manager from the header. Live discovery
uses the existing NimBLE host over ESP-Hosted SDIO (ESP32-C6) for 15-second
scans, with `scan_start_pending` guarding reset/resync scan transitions. Choose
**Use simulator** and **Scan / Rescan** to exercise normal connection, pairing
confirmation, timeout, and retry. All connection actions use the simulated
transport.

Verification on 2026-12-16: host `G6_ble_registry` (`G6-R01..G6-R09`,
`G6-R10.1..G6-R10.8`) and desktop `P253_device_manager` (`BM01-BM10` on the
800x480 LVGL view) passed. On ESP32-P4 (`COM6`, `build-p253-rc2`), flash hash
verification, ESP32-C6 SDIO/VHCI NimBLE sync, and 15-second live BLE discovery
(`devices=6`, `overflow=0`, `BLE_DISCOVERY PASS`) passed; the owner confirmed
Scan/Rescan, pagination, and simulator mode on the physical display. Vgate
discovery/interoperability, real GATT connections, and ECU/OBD communication
remain unverified and outside this phase.

## 0.1.0

- P1.6 foundation acceptance covers the ESP32-P4 compile-only profile, native
  diagnostics checks, and ten offline synthetic scenarios.
- P1.7 Drive Focus RC1 passed technical and owner visual acceptance in the
  Windows LVGL desktop emulator with offline simulator playback.
- Physical hardware and vehicle interoperability remain unverified.
