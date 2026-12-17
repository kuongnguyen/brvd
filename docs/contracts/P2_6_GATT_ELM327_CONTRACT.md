# P2.6 BLE GATT Client and ELM327 Contract

## Scope split (Lean v1.0)

P2.6 introduces real BLE GATT communication to verified ELM327 adapters in two
bounded stages:

- **P2.6A (this stage — GATT Link & Read-Only ELM327 Init):** Connects from
  ESP32-P4/C6 (NimBLE over ESP-Hosted SDIO) to a discovered BLE OBD-II adapter,
  negotiates ATT MTU, discovers the OBD serial GATT service/characteristics,
  enables notifications, and executes a fixed read-only ELM327 initialization
  sequence with CAN headers enabled (`ATH1`) plus `0100` / `ATDPN` read-only
  probing. Drive Focus remains on offline simulated scenarios; `Use simulator`
  mode in Bluetooth Device Manager remains unchanged.
- **P2.6B (deferred until P2.6A hardware verification):** Adds PID `0167`
  coolant decoding, `Source::Live` telemetry, sequential Mode `01` polling, and
  live Drive Focus binding.

## Observed hardware baseline (2026-12-16)

Measured on Honda BR-V (2nd gen, EOBD) with Vgate iCar Pro BLE 4.0 and
ESP32-P4 `P2.5.3 RC2`:

| Item | Observed value |
|---|---|
| BLE local name | `IOS-Vlink` |
| BLE MAC / type | `D2:E0:2F:8D:56:06`, `BLE_ADDR_RANDOM (1)` (Random Static, `-53 dBm`) |
| Pairing / bonding | None required (direct connect) |
| Adapter banner | `ATZ` -> `ELM327 v2.3`; `VTI` -> `IcarPro v2.3`; `STI` -> `?` |
| GATT OBD Service | `0x18F0` (`000018f0-0000-1000-8000-00805f9b34fb`) |
| GATT RX (Notify) | `0x2AF0` (`00002af0-0000-1000-8000-00805f9b34fb`), CCCD `0x2902` |
| GATT TX (Write) | `0x2AF1` (`00002af1-0000-1000-8000-00805f9b34fb`) |
| Framing | Request terminated by `\r` (`0x0D`); response terminated by `>` (`0x3E`) |
| Vehicle protocol | Protocol `7` (`ATDPN = A7`): ISO 15765-4 CAN 29-bit, 500 kbps |
| Responding ECUs | 3 ECUs on functional Mode `01`: `18DAF110` (`ECM - EngineControl`), `18DAF11E` (`TCM - TransmisCtrl`), `18DAF1EF` (`GWM - Gateway`) |
| ECM PID support | `0100`=`B63CA813` (PID `0105` bit = 0; `010C`, `010D`, `0111` present); `0140`=`72C08C01` (`0142` present); `0160`=`07100001` (`0167` single-frame `41 67 03 7D 6E`) |
| Ignition-OFF sequence | `NO DATA` -> `SEARCHING... UNABLE TO CONNECT` -> BLE disconnect/sleep |

Unverified until P2.6A hardware capture: exact `0x2AF1` characteristic property
bits (`WRITE` vs `WRITE_NO_RSP`), negotiated NimBLE ATT MTU on ESP32-C6, and
round-trip latency over ESP-Hosted SDIO.

## GATT Client state machine & threading boundary

- NimBLE GAP/GATT callbacks execute strictly on the NimBLE host task. LVGL and
  `BluetoothView` never invoke NimBLE directly or hold NimBLE types.
- Commands (`start`, `disconnect`) cross from the UI task to NimBLE via
  `ble_npl_eventq_put()` on the default NimBLE event queue.
- Shared link state uses short `portMUX_TYPE` critical sections without logging
  or NimBLE API calls inside the lock.
- Active discovery is cancelled (`ble_gap_disc_cancel()`) before calling
  `ble_gap_connect()` using the exact `ble_addr_t` (preserving `addr.type`).
- State progression: `Idle` -> `Connecting` -> `ExchangingMtu` ->
  `DiscoveringSvc (0x18F0)` -> `DiscoveringChr (0x2AF0, 0x2AF1)` ->
  `SubscribingCccd (0x2902 = 0x0001)` -> `ElmInit` -> `Ready`.
- Write mode on `0x2AF1` is selected dynamically from `chr->properties`:
  prefer `ble_gattc_write_flat()` when `BLE_GATT_CHR_PROP_WRITE` is set, else
  `ble_gattc_write_no_rsp_flat()` when `BLE_GATT_CHR_PROP_WRITE_NO_RSP` is set.
- Incoming `BLE_GAP_EVENT_NOTIFY_RX` chunks are accumulated in a bounded
  256-byte buffer until prompt `>` (`0x3E`) arrives; buffer overflow aborts the
  active transaction cleanly.
- Spontaneous `BLE_GAP_EVENT_DISCONNECT` or NimBLE host `reset_cb` immediately
  clears the active connection handle and transitions the UI link state to
  `Link::Disconnected` / `Link::Failed`.

## Fixed read-only ELM327 init sequence (Direction 2: `ATH1` + CAN headers)

No arbitrary user AT console exists. Only the fixed internal sequence below is
sent during `ElmInit`:

1. `ATZ\r` (timeout `2500 ms`) — must contain `ELM327` (case-insensitive)
2. `ATE0\r` (timeout `1000 ms`) — must contain `OK`
3. `ATL0\r` (timeout `1000 ms`) — must contain `OK`
4. `ATS0\r` (timeout `1000 ms`) — must contain `OK`
5. `ATH1\r` (timeout `1000 ms`) — must contain `OK` (keep CAN headers for multi-ECU and multi-vehicle support)
6. `ATSP0\r` (timeout `1000 ms`) — must contain `OK` (auto protocol detection)
7. `ATST32\r` (timeout `1000 ms`) — must contain `OK` (`200 ms` CAN wait)
8. `0100\r` (timeout `10000 ms`, allowing full `ATSP0` auto-protocol search across
   legacy and CAN protocols on real ELM327 v2.3 adapters) — read-only ECU capability probe:
   - Valid CAN-headed `4100` frame(s) -> record primary ECM header (`18DAF110`
     preferred for 29-bit CAN, `7E8` preferred for 11-bit CAN, else first valid
     ECU) and `01-20` bitmap, then proceed to step 9.
   - `UNABLE TO CONNECT` or `NO DATA` (e.g., bench power or ignition OFF) ->
     mark adapter ready with `ecu_online = false` (`Link::Connected`, explicit
     `ecu=OFFLINE` log).
9. `ATDPN\r` (timeout `1000 ms`) — record detected OBD protocol identifier
   (e.g., `A7`, `A6`) and complete `ElmInit` (`ecu_online = true`).

## Multi-ECU CAN header filtering (`HeaderMode::CanHeaders`)

- Default `Elm327Parser` remains `HeaderMode::Headerless` so all existing
  P1.6/P1.7 contracts and tests stay unchanged.
- In `HeaderMode::CanHeaders`, `Elm327Parser` accepts single-frame CAN responses
  with either:
  - 29-bit ISO 15765-4 response headers (`18DAF1xx`, 8 hex chars + 1-byte PCI)
  - 11-bit ISO 15765-4 response headers (`7E8`..`7EF`, 3 hex chars + 1-byte PCI)
- ISO-TP multi-frame PCI bytes (`(pci & 0xF0) != 0`) are rejected as
  `Status::Unsupported`.
- When multiple ECUs reply to the same Mode `01` request, the parser selects
  deterministically: explicit `preferred_ecu` if configured, else `0x18DAF110`,
  else `0x7E8`, else the first valid ECU response. Duplicate frames from the
  same ECU are rejected as `Status::InvalidResponse`.

## P2.6B Live Mode `01` Polling & Drive Focus Binding

- `BleObdTransport` (`brvd::IObdTransport`) bridges `brvd::Application` to the
  active BLE GATT link (`0x2AF1` TX / `0x2AF0` RX) only while `GattPhase::Ready`:
  - `submit()` enforces `parse_request()` (7 read-only Mode `01` PIDs only),
    appends `\r`, assigns a monotonic `transaction_id`, and dispatches GATT TX
    on the NimBLE host event queue.
  - `receive()` returns chunked RX bytes tagged with the active `transaction_id`
    (discarding late bytes after `cancel()` and flagging `Status::Overflow` if
    a single transaction exceeds `kResponseLimit = 256` bytes).
  - Any BLE disconnect or NimBLE reset immediately clears the active OBD session
    so `connected()` returns `false` and Drive Focus transitions all 5 readings
    to `--` (`LIVE DISCONNECTED`).
- `LivePoller` drives `brvd::Application` in `Source::Live` +
  `HeaderMode::CanHeaders` (`preferred_ecu` from `ElmInit`, `1000 ms` per-PID
  timeout):
  - Selects `0105` if the `0100` capability bitmap sets bit `0x08000000`, else
    selects `0167` (Honda BR-V ECM `18DAF110` bitmap `0xB63CA813` -> `0167`).
  - Cycles sequentially through `010D` (Speed), `010C` (RPM), `0111` (Throttle),
    `0167`/`0105` (Coolant), and `0142` (Control Module Voltage) with a `20 ms`
    inter-frame gap so all 5 signals refresh well within the `2000 ms` `Stale`
    threshold.
  - On `ecu_online == false` or `>= 3` consecutive `NO DATA` /
    `UNABLE TO CONNECT` / `STOPPED` replies (ignition OFF), switches to a
    `2000 ms` backoff probing `0100` until the ECU comes back online.
- Drive Focus (`ui/drive_focus/view.cpp`, `main/drive_focus_main.cpp`) preserves
  the exact 46-object LVGL layout (`SIMULATED` / `BLE OFF` / `OBD MOCK` on boot
  and in `Use simulator` mode), and updates existing badges in place to
  `LIVE OBD` / `BLE ON` / `OBD LIVE` / `LIVE CONNECTED` (or `LIVE DISCONNECTED`
  with `--` readings) once a live BLE session connects.

## P2.7A Saved Adapter (NVS) & Auto-Reconnect Contract

- `PeerStore` (`firmware/brvd_ble/device_manager.hpp`) decouples saved-peer
  persistence from `Manager` so desktop/simulator tests (`PeerStore* == nullptr`)
  remain completely stateless and unaffected.
- `NvsPeerStore` (`firmware/brvd_ble/ble_manager.cpp`) persists a versioned
  `StoredPeer` blob (`magic = 0x42525644`, `version = 1`, validated MAC +
  `address_type <= 1` + device name) under NVS namespace `"brvd_ble"`, key
  `"peer"` upon successful live GATT + ELM327 connection. Corrupted or partial
  blobs are rejected cleanly.
- Direct boot auto-connect & backoff:
  - When a saved peer is loaded from NVS at boot, `drive_focus_main.cpp` starts
    Drive Focus directly in Live Standby (`LIVE OBD`, `LIVE DISCONNECTED`, `--`)
    so simulated numbers are never shown on vehicle startup.
  - Once NimBLE reaches `Radio::Scanning` or `Radio::Ready`, `Manager` starts
    direct connection to the saved peer (canceling the initial 15 s scan inside
    `start_connect()`).
  - Spontaneous disconnects (e.g., ignition OFF / Vgate auto-sleep) or failed
    auto-connect attempts schedule retries with backoff (`5000 ms` first retry,
    then `10000 ms` steady retry).
  - Explicit user actions (`Disconnect`, `Cancel`, `Scan / Rescan`, `Select`,
    `Use simulator`, or `Forget saved`) pause auto-reconnect so firmware never
    fights manual user control. `Forget saved` clears NVS immediately.
