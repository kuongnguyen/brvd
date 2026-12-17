# Telemetry snapshot contract

Source is always Source::Simulated. Connection is explicitly Connected or
Disconnected. Signals are speed, RPM, coolant, throttle and control module
voltage; no invented vehicle identity or trip distance. Each signal holds value,
last valid timestamp, has_history, validity, transaction status and unsupported
indication. Zero is a value; has_history/validity express absence. Bitmap,
capability validity and timestamp are separate from measured signals.

Unavailable means no currently presentable reading (initial, disconnected or
terminal unavailable response). Valid requires a fresh validated response since
connection. Stale means age >=2000 ms by default; 1999 is still Valid. Invalid
means rejected data for that signal. Historical value/time are retained on
errors but never become current through retention. Consumers show `--` unless
Valid; do not render historical values as live.

Only the responding PID refreshes its timestamp. Timeout records Timeout and
lets an existing valid value age normally into Stale; no value/time replacement.
Malformed data marks the targeted signal Invalid. NoData/Unsupported mark
unavailable and unsupported; Stopped/UnableToConnect mark unavailable with
explicit status. Fresh success clears prior errors. An injected monotonic clock
controls ages; development stale threshold is configurable.

Disconnect marks every signal/capability unavailable and status Disconnected.
Reconnect changes connection only; each signal needs a new valid response.
Updates while disconnected or with backward timestamps are rejected. Capability
freshness is independent too. PID 00 covers only 01-20, never establishes real
ECU support or PID 42 support. last_status reports the most recent synthetic
connection/transaction outcome. No live transport exists.

## P2.6B Addendum — `Source::Live` & PID `0167` Coolant Mapping

- `Source` includes `Source::Simulated` (default) and `Source::Live` (used only
  when Drive Focus is driven by the live BLE GATT `BleObdTransport` + `LivePoller`).
- `signal_id()` maps both PID `0x05` and PID `0x67` to `SignalId::Coolant`.
- Live sessions preserve all P1.6/P1.7 freshness (`Stale >= 2000 ms`),
  disconnect-to-`Unavailable`, and `--` presentation safety guarantees.
  Disconnecting a live BLE session does not silently revert Drive Focus to
  simulated numbers; returning to simulated playback requires explicit selection
  of `Use simulator`.
