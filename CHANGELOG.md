# Changelog

## UX5 (unreleased, branch `feature/ux5-graphite-automotive`)

Data layer: read-only PID catalog (42 Mode 01 PIDs + Mode 09 `0902`), ISO-TP multi-frame parsing, per-channel
telemetry, readiness decode, RAM-only VIN, estimated fuel/trip derivation, host tests (`ux5_*`).
UI: Graphite Automotive view (Drive cockpit, My Vehicle, Journeys, Health, Settings; Dark/Light) in `ui/graphite/`
with Montserrat Bold fonts and the owner's car photo, emulator tests `UX5_*`. LivePoller: bitmap discovery, one-time VIN and budgeted extended PIDs (host-tested only). Firmware profile `BRVD_GRAPHITE_FIRMWARE` (builds; not flashed or run).
UX5.7: speed/RPM colour alerts (amber/red, text marker at red, cold-engine rule, hysteresis), Settings panel, NVS-persisted thresholds (contract §10; host + emulator tested, not run on device). Owner tentatively accepted UX5.6 pending live data.
Hardware behavior is unverified; see `docs/contracts/GRAPHITE_AUTOMOTIVE_UX5_CONTRACT.md`.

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
