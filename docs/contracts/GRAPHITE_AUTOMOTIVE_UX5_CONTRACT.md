# Graphite Automotive UX5 contract (UX5.1 data layer + UI plan)

Status: **data layer implemented and host-tested; UI not started; nothing run on a vehicle.**
Branch `feature/ux5-graphite-automotive` (from 2.7.A `abd3621`). Owner decisions are
recorded as ✔; everything else is marked ESTIMATE / UNVERIFIED.

## 1. Reference and owner decisions

- Reference = reconstructed demo `BRVD_Graphite_Automotive_RC1.html` + master prompt RC2 (outside repo). ✔ accepted.
- ✔ Cockpit layout replaces Drive Focus; 5 screens (Drive, My Vehicle, Journeys, Health, Settings), bottom nav, Dark + Light.
- ✔ Card radius: original 10 → `round(10×1.2) = 12` px (interpretation to be confirmed by owner).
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
Mandatory on every screen: source badges (`SIMULATED`/`BLE OFF`/`OBD MOCK` or `LIVE OBD`/`BLE ON`/`OBD LIVE`).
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
- **Freshness** per tier: Core 2000 ms (existing), Fast 5000 ms, Slow 30000 ms — **provisional, not measured on a vehicle.**
- **ATRV** (adapter/OBD-port voltage): only `parse_adapter_voltage()` exists; transport-level `ATRV` is *approved but not
  integrated*. ECU voltage (`0142`) and adapter voltage are separate, labelled values, never "battery voltage".

## 4. Screen → data mapping (display `--` when not Valid; never 0 or "healthy")

| Screen | Content | Source |
| --- | --- | --- |
| Drive | speed, RPM, coolant, throttle, ECU voltage, load, MAP, MAF, IAT, trims, trip (time/distance/fuel ESTIMATED) | core + `0104 010B 0166 0168 0106 0107`, derived |
| My Vehicle | photo, profile, VIN (once), live rows, odometer = NOT AVAILABLE | channels, `0902` |
| Journeys | current trip only (one boot = one trip, monotonic time); history/7-day chart = empty state (no storage, time unverified) | derived |
| Health | MIL, DTC count, readiness table (0101/0141), warm-ups, distance since clear, fuel system status, O2/trim; read-only | `0101 0141 0130 0131 01 03 …` |
| Settings | theme (real), Bluetooth manager (moved here), Wi-Fi etc. locked NOT IMPLEMENTED; Time: Unverified, Storage: Not connected | — |

States per widget: normal, disconnected, stale, timeout, unsupported (`NOT SUPPORTED`), empty.

## 5. Estimated fuel/trip (owner-approved formulas)

Gasoline only (`0151 == 1`), needs fresh MAF (`0166` A):
`L/h = MAF·3600 / (14.7·λ·745)·k`, λ from `0144` (fallback λ = 1, flagged *reduced accuracy*), k = 1.00 default.
Fuel = ∫rate·dt, distance = ∫speed·dt, Δt capped at 2 s, ZOH on valid samples only. Instantaneous L/100 km only
when speed ≥ 5 km/h (~30 s smoothing, else `--`, never ∞). Average needs ≥ 0.1 km with fuel coverage.
Always labelled ESTIMATED. Known limits: DFCO overestimates, expected error ±5–15 % (**unmeasured**),
no fuel level, range or price. Implemented in `brvd/derived.hpp`.

## 6. Not done / UNVERIFIED

- LivePoller still polls only the core 5 PIDs; discovery (`0120–0180`), `0902`, and extended-slot scheduling are **not
  wired**. `ATST32` ≈ 200 ms/transaction with 3 ECUs ⇒ extra slots risk core staleness; response-count / `ATSH` tricks
  are unverified. Needs a separate decision + on-vehicle test.
- Moving-vehicle behaviour, Mode 03 DTC list, ATRV in transport, per-tier freshness, fuel accuracy: not observed.
- UI (theme, components, screens, font generation, photo asset), emulator captures vs. demo, ESP-IDF/firmware build,
  desktop build and any hardware test are not done in this stage.
- Raw Vgate log contains VIN/Cal-ID/BLE IDs and must never be committed; test vectors use a synthetic `SAMPLE` VIN.
