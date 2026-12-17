# Offline request allowlist

Only `0100`, `0105`, `010C`, `010D`, `0111`, `0142` are accepted at the
SimulatedObdTransport::submit boundary. Application also validates before
submission. Mode 01 only. No real ECU, adapter or arbitrary command console.

Input is at most 16 bytes including formatting. ASCII whitespace may surround
the request; spaces/tabs may separate complete bytes. Hex letters may use either
case. Intra-byte whitespace, internal CR/LF, extra bytes, non-hex, NULs, prompts,
concatenation, other services/PIDs and AT commands are rejected. Invalid requests
do not consume an ID or alter pending work. Busy does not replace a transaction.
Sequence IDs increase across reconnects and stop rather than wrap at uint64 max.

PID 00 describes only 01-20. PID 20/40 discovery remains excluded. Synthetic
PID 42 fixtures are allowed directly, not inferred from the 00 bitmap.
Request acceptance is not a claim of Honda BR-V ECU support.

## P2.6B Addendum — Read-Only PID `0167` & Live Transport Boundary

- `kAllowedPids` expands to 7 read-only Mode `01` PIDs:
  `0100`, `0105`, `010C`, `010D`, `0111`, `0142`, `0167` (Engine Coolant
  Temperature Sensor 1, SAE J1979, verified on Honda BR-V ECM `18DAF110`).
- Both `SimulatedObdTransport::submit()` and live `BleObdTransport::submit()`
  enforce this exact allowlist via `parse_request()` and reject all write,
  diagnostic clear (`04`), arbitrary AT, and non-allowlisted requests.
- Historical scenarios `S01`–`S10` continue polling the P1.6/P1.7 6-PID baseline
  so recorded scenario signatures remain unchanged.

## UX5 Addendum — catalog allowlist (supersedes the PID lists above for live/parser use)

- `parse_request()` (and therefore `BleObdTransport::submit()`) accepts any Mode `01` PID in the read-only catalog
  (`brvd/catalog.hpp`, including discovery `00/20/40/60/80`) and exactly Mode `09` PID `02` (`0902`, VIN).
  Everything else (other modes, other Mode 09 PIDs, AT commands, `22xx`) is still rejected.
- `SimulatedObdTransport` and `kAllowedPids` keep the 7-PID set so scenarios `S01`–`S10` are unchanged.
- Details: `GRAPHITE_AUTOMOTIVE_UX5_CONTRACT.md`. Request acceptance is not a claim of ECU support.
