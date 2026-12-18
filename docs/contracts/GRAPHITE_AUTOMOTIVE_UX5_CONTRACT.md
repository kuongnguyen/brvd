# Graphite Automotive UX5 contract (UX5.1 data layer + UI plan)

Status: **ACCEPTED ON HARDWARE & VEHICLE (2026-12-17) — ESP32-P4 (`BRVD_GRAPHITE_FIRMWARE`) + Vgate iCar Pro BLE + Honda BR-V live driving verified; see §11.**
Branch `feature/ux5-graphite-automotive` (from 2.7.A `abd3621`). Owner decisions are
recorded as ✔; everything else is marked ESTIMATE / UNVERIFIED.

## 1. Reference and owner decisions

- Reference = reconstructed demo `BRVD_Graphite_Automotive_RC1.html` + master prompt RC2 (outside repo). ✔ accepted.
- ✔ Cockpit layout replaces Drive Focus; 5 screens (Drive, My Vehicle, Journeys, Health, Settings), bottom nav, Dark + Light.
- ✔ Card radius: original 10 → `10×1.2 = 12` px (confirmed by owner 2026-12-16).
- ✔ Bold font (Montserrat Bold, OFL, generated with `lv_font_conv`; pin TTF hash + tool version when used).
- ✔ Dropped: instantaneous power, fuel price, acceleration, "Run demo scan".
- ✔ Real car photo supplied by owner (`honda-brv-2023-05.png.webp`, 800×366 RGBA); never self-rendered; converted
  once to an RGB565A8 C array (~340×171, ~170 KB ESTIMATE) by a stdlib-only script; light theme needs a neutral backing.
- ✔ VIN: read once from OBD-II (Mode 09 PID 02), RAM only, never hard-coded, logged, persisted or used as a fixture.
- The vehicle label "Honda BR-V" is an owner-configured profile, separate from the VIN read.

## 2. Tokens and geometry (800×480)

| Token | Dark | Light |
| --- | --- | --- |
| bg / panel | `#07111a` / `#0d1d29` | `#e8eef2` / `#ffffff` |
| text / muted | `#ebf3f7` / `#9cb3c0` | `#152b38` / `#506775` |
| accent / line | `#19cbe7` / `#29404e` | `#007c95` / `#c5d4dd` |

Header 48 px, bottom nav 60 px (buttons ≥ 48 px), content 372 px. Drive cockpit: 3 columns 180 | flex | 180.
Mandatory on every screen: source marker (`SIMULATED` or `LIVE OBD`, left) and compact icon-first status cluster (`BLE`, `Wi-Fi`, `Time` `HH:MM`, right; `Unavailable` whenever state/info is not yet available).
Avoid glyphs `·`, `×`, `●` unless verified in the font subset.

## 3. Data layer (implemented)

Source of truth: `brvd/catalog.hpp` (`components/brvd_obd/catalog.cpp`).

- **Allowlist** (`parse_request`): any catalog Mode 01 PID (42 PIDs incl. discovery `00/20/40/60/80`) and exactly
  Mode 09 PID `02` (`0902`). All else (Mode 03/04/07/0A, other Mode 09, AT, 22xx) rejected.
  `SimulatedObdTransport` still accepts only the 7-entry `kAllowedPids`, so scenarios S01–S10 are unchanged.
- **Scan evidence** (Car Scanner log, idle/stationary only, observed): protocol 7 (CAN 29-bit 500k); ECM `18DAF110`
  supports 36 PIDs; `0105/010F/0110/015E/012F` **not** supported (coolant = `0167`, IAT = `0168`); no odometer;
  `22F500` NO DATA. ECUs `0x1E`/`0xEF` also answer broadcasts; ECM wins.
- **Parser**: ISO-TP single/first/consecutive frames in `CanHeaders` mode (needed by `0168`, `019F`, `0902`);
  strict sequence/duplicate/truncation/flow-control rejection; payload ranges checked per PID; echo/mode/PID matched.
- **Decoder**: generic per-PID, per-channel (`Ch`, 48 channels). Sensor-presence bits gate `0166/0167/0168/016C/019F`.
  EGR error (`012D`) raw `0xFF` (99.22 %) is kept as data but must not be shown as health.
- **Telemetry** (`Snapshot`): `signals[5]` unchanged + `channels[48]`, `support[5]` bitmaps, `readiness_since_clear`
  (0101) / `readiness_this_cycle` (0141) raw + `decode_readiness()`, `vin`. Disconnect clears everything, VIN included.
- **Freshness** per tier: Core 2000 ms (existing), Fast 8000 ms (tuned from 16.7 min Honda BR-V live drive logs where
  30 extended PIDs refreshed `0104` every ~5–5.5 s), Slow 30000 ms.
- **ATRV** (adapter/OBD-port voltage): only `parse_adapter_voltage()` exists; transport-level `ATRV` is *approved but not
  integrated*. ECU voltage (`0142`) and adapter voltage are separate, labelled values, never "battery voltage".

## 4. Screen → data mapping (display `--` when not Valid; never 0 or "healthy")

| Screen | Content | Source |
| --- | --- | --- |
| Drive | speed, RPM, coolant, throttle, ECU voltage, load, MAP, MAF, IAT, trims, trip (time/distance/fuel ESTIMATED) | core + `0104 010B 0166 0168 0106 0107`, derived |
| My Vehicle | photo, profile, VIN (once), live rows, odometer = NOT AVAILABLE | channels, `0902` |
| Journeys | current trip only (one boot = one trip, monotonic time); history/7-day chart = empty state (no storage, time unverified) | derived |
| Health | MIL, DTC count, readiness table (0101/0141), warm-ups, distance since clear, fuel system status, O2/trim; read-only | `0101 0141 0130 0131 01 03 …` |
| Settings | theme (real), brightness, Bluetooth manager, Wi-Fi STA manager + SNTP time (`Unverified` until synced), storage state | NVS, `brvd_ble`, `brvd_wifi`, `brvd_log` |

States per widget: normal, disconnected, stale, timeout, unsupported (`NOT SUPPORTED`), empty.

## 5. Estimated fuel/trip (owner-approved formulas)

Gasoline only (`0151 == 1`), needs fresh MAF (`0166` A):
`L/h = MAF·3600 / (14.7·λ·745)·k`, λ from `0144` (fallback λ = 1, flagged *reduced accuracy*), k = 1.00 default.
Fuel = ∫rate·dt, distance = ∫speed·dt, Δt capped at 2 s, ZOH on valid samples only. Instantaneous L/100 km only
when speed ≥ 5 km/h (~30 s smoothing, else `--`, never ∞). Average needs ≥ 0.1 km with fuel coverage.
Always labelled ESTIMATED. Known limits: DFCO overestimates, expected error ±5–15 % (**unmeasured**),
no fuel level, range or price. Implemented in `brvd/derived.hpp`.

## 6. Out of scope / remaining future work

- Mode 03 DTC list, transport-level `ATRV`, real-world fuel calibration vs pump (`FUEL (EST.)`), persistent 7-day
  Journeys history (requires RTC / time verification), and Windows desktop CMake build of `brvd_graphite_tests` remain
  outside UX5 acceptance.
- Raw Vgate logs contain BLE/ECU identifiers and must never be committed; test vectors use a synthetic `SAMPLE` VIN.

## 7. UI (implemented in `ui/graphite/`, UX5.3)

- `model.{hpp,cpp}`: pure formatting from `Snapshot` + `TripSummary` (no LVGL). `view.{hpp,cpp}`: LVGL 9.4 view
  (`brvd::gfx::View`), header + 5 pages + bottom nav, Dark/Light through shared styles. `theme.hpp`: palette, radius 12.
  Added tokens not in the demo: warn (`#f0b429`/`#9a5b00`), danger (`#ff6b6b`/`#c62828`), light-theme photo backing.
- Fonts `ui/graphite/fonts/brvd_bold_{14,16,22,28,88}.c`: Montserrat Bold (OFL), TTF SHA-256
  `bc6e854971cea46b463be6f9eef4d9cd52f51cfc1fc0dd90c9d3e6483dc0ec61`
  (`JulietaUla/Montserrat/fonts/ttf/Montserrat-Bold.ttf`), `lv_font_conv@1.5.3 --bpp 4 --format lvgl --no-compress`,
  ranges `0x20-0x7E` + `0xB0`; size 88 = digits and `-` only (speed). Regenerate with the same command.
- Photo `assets/honda_brv_photo.{png,c}`: owner-supplied photo, cropped to its alpha bounding box and resized once to
  340×171 (Pillow, premultiplied Lanczos); `tools/ux5-image-to-lvgl.py` writes RGB565A8 (174 420 B).
- Deviations from the demo (all intentional, owner-aligned): status badges in the header; "ECU VOLTAGE" (Mode 01 `0142`)
  instead of battery voltage; Drive "ENGINE LOAD" shows `--`/NO DATA on live data until the poller reads `0104`;
  Journeys has no history (storage not connected, time unverified) and shows only this-boot trip values labelled EST.;
  Health has no scan button, no DTC list (Mode 03 not implemented) and shows readiness since clear / this cycle;
  Settings holds Connectivity (Bluetooth manager OPEN button = callback only, Wi-Fi NOT IMPLEMENTED), Display (theme),
  system rows; nav button radius 8.
- Tests: host `ux5_model_*` (`tests/host/graphite_model_tests.cpp`) and emulator `UX5_*` (`desktop/graphite_tests.cpp`,
  fixtures `desktop/graphite_scene.hpp`: render all pages × themes × 5 scene kinds, state tags, badges, navigation +
  text-fit/overlap check, determinism, 20-cycle lifecycle with no LVGL heap growth).
- Observed 2026-12-16: host ctest 41/41; emulator cases render/states/badges/navigation/determinism/lifecycle PASS on a
  **Linux scratch build** (LVGL v9.4.0 pinned commit, SDL 2.30.0 dummy driver, `desktop/lv_conf.h`); captures reviewed by
  eye (Dark + Light, 5 pages). The repo's Windows `desktop/CMakeLists.txt` targets `brvd_graphite_tests`/`UX5_*` were
  added but **not built**. Old Drive Focus targets and tests are unchanged.

## 8. LivePoller extension (`firmware/brvd_ble/live_poller.*`)

- Core cycle unchanged (`010D 010C 0111 0167|0105 0142`, same order). After the first core cycle: discovery `0120→0180`
  (next range only while bit 0 of the previous bitmap is set; two failures stop discovery), then `0902` VIN once
  (max 3 attempts), then supported non-Core catalog PIDs, alternating Fast / Slow lists (built from the bitmaps; PIDs
  answered NO DATA are dropped). All requests are catalog/allowlist PIDs; no new command classes, no `ATRV` (not wired).
- Budget: extra requests run only while `(now − core_start) + tx_estimate ≤ kCorePeriodMs (1000 ms)`; `tx_estimate` is a
  decaying maximum of measured transaction time (initial 250 ms). Starvation guard: one extra request after 3 cycles
  with none. Extra-request failures never change ECU-online state; only core/probe errors do (3 NO DATA ⇒ offline).
- Effect (assumption, unmeasured): speed/RPM refresh up to ~1 s instead of back-to-back (~0.5 s); with slow
  transactions (>~200 ms) extended channels refresh rarely and show STALE (never a fake value).
- Tests: `G7-R16` in `ble_gatt_tests.cpp` (fake adapter, synthetic SAMPLE VIN): order, VIN once, allowlist for every
  request, core gap < 2000 ms in simulated time, ECU stays online, bitmaps/VIN/engine load decoded; `G7-R12` now loops
  until core PIDs detect the outage. Simulated time only — not a timing measurement.

## 9. Firmware integration UX5.6 (profile `BRVD_GRAPHITE_FIRMWARE`, entry `main/graphite_main.cpp`)

- New CMake option alongside `BRVD_DRIVE_FOCUS_FIRMWARE` (mutually exclusive); the Drive Focus profile and its code are
  unchanged. Build (ESP-IDF v6.1.1, after `git submodule update --init --recursive third_party/esp_hosted` and the LVGL
  9.4.0 tree in `build-p17-deps/src/lvgl-9.4.0`): `idf.py -B build-ux5 -DBRVD_GRAPHITE_FIRMWARE=ON set-target esp32p4`
  then `idf.py -B build-ux5 build`. Never flashed by the agent.
- Reuses the accepted display/GT911 board, double-framebuffer present path, BLE manager, NVS saved peer and the extended
  `LivePoller`. `config/sdkconfig.ux5.defaults` (applied last): `LV_MEM_SIZE_KILOBYTES=256` (emulator used ~100 KB for the
  view alone; the Drive Focus value 128 KB would be too tight with the Bluetooth screen) and main task stack 16 KB.
  Partition table unchanged (2 MB factory slot).
- Bluetooth Device Manager (UX5.7): the Graphite profile uses `brvd::bluetooth::GraphiteBluetoothView`
  (`main/bluetooth_graphite_view.{hpp,cpp}`), opened from Settings → Bluetooth manager. It reuses the unchanged
  `Manager` (discovery, GATT, simulator, saved peer, auto-reconnect) and only changes the presentation: Graphite tokens
  with Dark/Light (theme taken from the main view on `open()`), Montserrat Bold 14/16/22, the same 48 px header with the
  mandatory `SIMULATED/BLE OFF/OBD MOCK` or `LIVE OBD/BLE ON/OBD LIVE` badges (updated through `set_badges()` on every
  model update), a content area (title + LIVE/SIM segmented source selector, discovery status card with SCAN, 4-row
  device list card with RSSI, pager, link card with state colour and ELM/GATT detail) and a 60 px bottom bar
  (BACK, FORGET SAVED when a peer is saved, primary action CONNECT / CANCEL / CONFIRM PAIRING / DISCONNECT / RETRY, all
  ≥ 48 px). States: empty list per radio state, scanning, failed/timeout (danger tone), connecting/pairing (warn tone),
  connected (accent tone). The Drive Focus `BluetoothView` and its tests are unchanged.
- SIMULATED mode (no saved peer, or "Use simulator"): scenario frames give the 5 core signals; the other channels,
  readiness and the synthetic SAMPLE VIN are overlaid from `desktop/graphite_scene.hpp` (Normal fixture) so every page is
  reviewable. The badges stay `SIMULATED / BLE OFF / OBD MOCK`; this overlay is never applied to LIVE data. Trip is reset
  on each scenario change and on each mode switch. The VIN is never written to the log (only `vin=READ/NOT_READ`).
- Theme (Dark/Light) is not persisted (storage not connected); the app starts Dark. Alert thresholds are persisted in NVS (§10).
- Swipe navigation (UX5.8): a horizontal swipe on the cockpit changes page — swipe left = next page, swipe right =
  previous (`View::step_page`), clamped (no wrap-around), in the page order Drive, My Vehicle, Journeys, Health,
  Settings. `LV_OBJ_FLAG_GESTURE_BUBBLE` is removed on `root_` so `LV_EVENT_GESTURE` lands there, and a press/drag
  displacement tracker (`|dx| >= 40 px`, `|dx| > 1.5 * |dy|`, once per touch) ensures responsive swiping even when GT911
  reports duplicate coordinates mid-drag. The bottom nav buttons remain. The Bluetooth manager screen has no swipe
  action (use BACK).
- Drive screen redesign (UX5.9, owner-approved Demo A + speedometer dial): removed the three lower status cards
  (CONNECTION, ENGINE, DATA); 3 columns `160 | 424 | 160` (`h = 347` hero, `3 × 109` side cards with mini bars on
  Coolant/Voltage/Load). The center hero card draws a 270° speedometer dial (`lv_arc` 135°–405°, width 12 px, 0–200 km/h
  scale with `lv_scale` ticks every 20 and labels every 40, reusing Montserrat Bold 88 inside the ring) with the 0–8K
  RPM bar underneath. When speed is not Valid, the numeral stays `--` and the arc sweep is 0 (neutral track only);
  only the sweep saturates at 200 km/h, never the displayed numeral.
- Persistent Vgate flash logger & USB Mass Storage (UX5.10, `firmware/brvd_log/`): adds a 4 MB FATFS wear-levelled
  partition (`brvd_log` at `0x210000` in `config/partitions.ux5.csv`) mounted at `/logs`, recording BLE GATT, ELM327
  init steps, Live OBD summaries and errors into rotating `vgate_NNN.log` files (max 256 KB each, 12 files kept) with
  ANSI stripping and VIN payload (`49 02` / `0902`) redaction. Exposed to a PC as a removable USB Mass Storage drive
  over the ESP32-P4 High-Speed USB OTG port (`USB3` on JC4880P443C_I_W) via `espressif/esp_tinyusb`; local file writes
  pause and close automatically when a PC claims the USB drive and resume on disconnect. `USB2` (USB-Serial-JTAG)
  remains dedicated to flashing and serial console. Settings → Storage reflects `Internal 4MB` / `USB PC Mode`.
- Display brightness control (UX5.11): Settings → DISPLAY AND SYSTEM includes a `Brightness` stepper (`-` / `10%–100%`
  / `+`, step `10%`, default `50%`; minimum `10%` prevents accidental blackout while driving). Changes apply immediately
  via `Board::backlight()` (LEDC 5 kHz PWM on GPIO23) and persist to NVS (`brvd_ux5`/`bright`) after a 2 s debounce.
- Wi-Fi Station manager & SNTP time sync (UX5.12, `firmware/brvd_wifi/`, `main/wifi_graphite_view.{hpp,cpp}`): adds
  Wi-Fi STA connectivity over the ESP32-C6 co-processor (`esp_wifi_remote` / `esp_hosted` SDIO, `WIFI_PS_MIN_MODEM`
  preserved for 2.4 GHz BLE OBD coexistence; OBD-II remains strictly on Vgate BLE, never Wi-Fi ELM327). Reached via
  Settings → Wi-Fi → `OPEN`: `ON`/`OFF` radio switch, paged AP scan (hidden SSIDs filtered, multi-BSSID deduplicated by
  strongest RSSI), 4-layer ASCII virtual keyboard (`0x20–0x7E`, 8–63 chars WPA/WPA2/WPA3 PSK; 802.1X marked
  unsupported), NVS persistence (`brvd_wifi`/`creds` + `enabled`, saved only after successful connection; passwords
  never logged to serial or flash), calm auto-reconnect (`5 s` initial, `15 s` steady), and SNTP sync (`pool.ntp.org`,
  UTC+7 `YYYY-MM-DD HH:MM`) updating Settings → Time (`Unverified` → `Syncing NTP...` → verified timestamp).
  `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP=y` routes dynamic Wi-Fi/lwIP buffers to external PSRAM first. Observed
  2026-12-17 (Linux): host CTest `46/46` (`ux5_wifi_manager` incl. production `wifi_manager.cpp` + NVS/privacy checks)
  and LVGL 9.4.0 emulator CTest `8/8` (`UX5_render`, `states`, `badges`, `navigation`, `alerts`, `wifi`, `determinism`,
  `lifecycle`) PASS. Unverified in this environment (ESP-IDF v6.1.1 toolchain not installed on host VM): `esp32p4`
  firmware binary build (`idf.py -B build-ux5 build`) and physical ESP32-P4/C6 Wi-Fi + live BLE OBD coexistence
  (subsequently hardware-verified by owner on 2026-12-18: `heap_I = 144,152 B`, `min_I = 141,560 B`, STA IP + `SNTP_SYNC PASS`).
- BLE iPhone Current Time Service boot sync & Vgate handoff (UX5.13, `firmware/brvd_ble/`, `main/bluetooth_graphite_view.{hpp,cpp}`):
  enables NimBLE Peripheral + Broadcaster + NVS bond persistence (`CONFIG_BT_NIMBLE_ROLE_PERIPHERAL=y`,
  `CONFIG_BT_NIMBLE_ROLE_BROADCASTER=y`, `CONFIG_BT_NIMBLE_NVS_PERSIST=y`) alongside Central Vgate OBD-II with zero
  concurrent BLE links during driving. Reached via Settings → Bluetooth manager → `OPEN` (`PAIR PHONE` / `SYNC PHONE` /
  `STOP PAIR` + `UNPAIR PHONE`): advertises `"BRVD"` (`0x1811` + `0x1805` CTS solicitation + `ANCS` solicitation for iOS
  Settings visibility and background auto-reconnect), bonds via SMP Just Works (`ENC` + `ID`/IRK keys persisted in NVS),
  discovers/reads iOS GATT `0x1805` → `0x2A2B` (`Current Time`, 10-byte local clock), sets system UTC clock
  (`settimeofday`), updates Settings → Time (`YYYY-MM-DD HH:MM`), and immediately stops advertising + terminates the
  iPhone BLE link before opening the saved Vgate (`IOS-Vlink`) BLE connection. On subsequent boots with a bonded phone
  and unverified clock, BRVD waits up to `8 s` (`kPhoneBootWaitMs = 8000`) for iPhone auto-sync and switches immediately
  to Vgate upon time sync or `8 s` timeout. Observed 2026-12-18 (Linux): `55/55` CTest checks (`46/46` host incl.
  `G7-R16..R19` + `9/9` LVGL 9.4.0 incl. `UX5_bluetooth` & `UX5_lifecycle`) PASS. Unverified in this VM: `esp32p4`
  ESP-IDF v6.1.1 cross-compile and physical iPhone + Vgate hardware handoff.
- Shared icon-first top status bar (UX5.14, `ui/graphite/status_bar.{hpp,cpp}`, `ui/graphite/assets/status_icons.c`):
  unifies the 48 px header across all 5 main pages, `GraphiteBluetoothView`, and `GraphiteWifiView`. Left retains
  `BRVD` • `HONDA BR-V` + `SIMULATED` / `LIVE OBD` source marker; right dynamically packs 5 anti-aliased `18×18`
  `LV_COLOR_FORMAT_A8` vector icons (`brvd_icon_{ble,ble_off,wifi,wifi_off,clock}`, `1.6 KB` flash, `0 B` RAM) for
  **BLE**, **Wi-Fi**, and **Time**: active/off BLE & Wi-Fi collapse to icon-only, transitional states add short tags
  (`PHONE` / `...`), synced time renders clock icon + `HH:MM`, and any item whose state/info is not yet available
  renders its muted icon + `Unavailable`. Observed 2026-12-18 (Linux): `55/55` CTest checks (`UX5_badges` Dark/Light
  icon + `Unavailable`/`HH:MM` assertions + bounds/non-overlap across all views) PASS; `esp32p4` build unverified in VM.
- Observed 2026-12-16 (Linux, ESP-IDF v6.1.1, esp32p4): both profiles configure and **build** — Graphite
  `brvd.bin` 0x14B040 B (35 % of the 2 MB slot free), Drive Focus 0x14F0D0 B; emulator `render` still passes after the one
  format-cast fix in `view.cpp`. Not observed: boot, display, touch, BLE, timing, free internal heap, LVGL pool use
  on hardware, readability in the car. Owner acceptance review on the device is the next step.

## 10. Speed / RPM colour alerts (UX5.7, owner-approved 2026-12-16)

Advisory only; the original instrument cluster stays authoritative. Read-only: no new OBD requests. Policy is pure and
host-tested in `ui/graphite/alert.hpp`; the view applies it on every `View::update()`.

- **Levels:** Normal (unchanged colour) → Caution (amber, palette `warn`) → Alarm (red, palette `danger`). Colour is applied
  to the speed number, RPM number and RPM bar. At Alarm a text marker is added so the level is not colour-only:
  `! OVER LIMIT` (speed card) and `! HIGH RPM` (RPM). No blinking or flashing.
- **Speed:** user limit L (default 80 km/h; presets 50/60/80/90/100 plus ±5, range 30–200). Caution ≥ L − 5, Alarm ≥ L.
  `LIMIT <L>` / `ALERTS OFF` is shown on the speed card. OBD `010D` is integer km/h and may differ from the cluster.
- **RPM (warm):** Caution ≥ 3500, Alarm ≥ 5000 (editable ±100, Alarm ≥ Caution + 100, max 8000). The RPM bar scale stays
  0–8000 (the owner's dial layout, UX5.9) and two zone marks under the bar follow the active thresholds.
- **Cold engine rule** (switch, default ON): known coolant < 60 °C → thresholds become min(configured, 2500 / 3500).
  Unknown coolant uses the warm thresholds.
- **Hysteresis:** raise at the threshold, lower only after falling 100 RPM / 2 km/h below it.
- **Unknown data:** a Field that is not current (STALE/INVALID/NO DATA/disconnected) never raises or holds a level and is
  shown grey as before; alerts never display "normal" for unknown values.
- **Settings → Speed/RPM alerts → OPEN** shows the panel (master switch, speed limit, RPM amber/red, cold rule, BACK);
  leaving Settings closes it. Changes notify `on_alerts_changed`; `graphite_main.cpp` debounces 2 s and stores one NVS blob
  (`brvd_ux5/alerts`, `AlertConfig`, version 1). Load applies `sanitize()` (unknown version → defaults, fields clamped).
  This is the first persisted setting; theme is still not persisted.
- Evidence (2026-12-16, Linux): host `ux5_model_alert_{levels,hysteresis,cold,config}` and `ux5_model_formatting`
  pass; emulator case `alerts` (colours Dark/Light, hysteresis, cold rule, stale grey, disabled, panel controls and bounds,
  panel closes on page change) passes with `render/states/badges/navigation/determinism/lifecycle`.

## 11. On-device & live vehicle acceptance (2026-12-17)

Owner-verified on GUITION JC4880P443C_I_W (ESP32-P4 + ESP32-C6) with Vgate iCar Pro BLE (`IOS-Vlink`) in a live
moving Honda BR-V (16 min 43 s continuous session recorded via the internal 4 MB FATFS USB Mass Storage logger,
`vgate_014..016.log`, plus owner verification of follow-up checks):

- **Boot & NVS persistence:** restored saved BLE peer (`LIVE_STANDBY`), display brightness (`40%`), and speed/RPM alert
  thresholds across power cycles.
- **BLE GATT & ELM327 init:** connected at `t = 4.0 s` (`MTU = 247`), completed full read-only init (`ATZ..ATDPN`) at
  `t = 11.7 s` (`ELM327 v2.3`, `proto=A7`, `0x18daf110`, `cpid=0x67`), discovered 30 extended PIDs (`disc=DONE`) at
  `t = 17.3 s`, and read VIN (`vin=READ`) at `t = 18.4 s` with zero VIN bytes written to flash logs.
- **Moving-vehicle polling reliability:** `4,992 / 4,992` core polls and `1,194 / 1,194` extended polls (`6,186`
  consecutive OBD transactions, ~160 ms avg, **0 errors, 0 timeouts, 0 BLE disconnects**) across `0–43 km/h`,
  `713–1,830 RPM`, `83–87 °C` coolant, and `11.8–14.7 V` ECU voltage.
- **Display, memory & stability:** zero heap/LVGL leak over `6,217` frames (`heap_I = 46,292 B`, `min_I = 39,424 B`,
  `heap_E = 31.2 MB`, `lvgl_free = 169,448 B`, `objects = 314`). Enabling `CONFIG_LCD_DSI_ISR_CACHE_SAFE=y` eliminated
  the periodic Dark Mode single-frame flash during SPI flash sector erases.
- **Owner-confirmed UI & follow-up checks:** Graphite Bluetooth Device Manager, horizontal swipe navigation, Demo A
  270° speedometer dial, Settings brightness stepper (`10–100%`), USB Mass Storage log retrieval (`USB3`), `Tier::Fast`
  `8000 ms` freshness (eliminating `0104` stale dips), speed/RPM colour alerts, and ignition OFF → ON auto-reconnect
  all passed owner acceptance on 2026-12-17.
