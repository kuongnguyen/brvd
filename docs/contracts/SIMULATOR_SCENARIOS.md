# Deterministic simulator scenarios

Portable run_scenario constructs FakeClock, SimulatedObdTransport and Application.
No sleeps, randomness, network or physical I/O. Raw synthetic fixtures pass
through the same parser/telemetry as the firmware demonstration. Scenario sources
are reusable by later UI integration.

| ID | Scenario | Assertions |
|---|---|---|
| S01 | Urban | varying 20/35/10 km/h, 2000/2500/1500 rpm, throttle changes, fresh updates |
| S02 | Idle | valid zero speed, 800 rpm |
| S03 | Highway | repeated 100 km/h, 2500 rpm, fractional throttle |
| S04 | Zeros | initially unavailable vs valid zeros for every measured signal |
| S05 | Timeout | dropped speed, 500 ms timeout; Valid at 1999, Stale at 2000, independently fresh RPM |
| S06 | Disconnect | lost connection, all readings unavailable |
| S07 | Recovery | reconnect does not validate history; only new speed/RPM restored |
| S08 | Malformed | bad hex, wrong PID, truncation, 257-byte overflow, missing prompt; no fabricated replacement, recovery |
| S09 | Unsupported | request allowlist, header/multiple-frame/ISO-TP/concatenation rejection and recovery |
| S10 | Boundaries | every mathematical min/max value and capability zero/full bitmaps |

CLI: `build-host/brvd_scenarios.exe S01`, `--all`, or `--determinism`. Only
named scenarios are accepted. Output gives ID, synthetic milliseconds, SIMULATED
source, request/result, connection, values/validity and valid timestamps;
noncurrent values are `--`. End records give checks, signature and PASS/FAIL.
Result codes are Status enum ordinals in core.hpp: 0 Ok, 5 Timeout,
6 InvalidResponse, 7 Overflow, 8 Unsupported, 9 WrongTransaction. These are
diagnostic codes, not ECU responses. Determinism runs every scenario twice and
compares result, check count and sampled-state signature; it is not a firmware
bitwise-reproducibility claim.

Transport has one transaction. Profiles copy at most 257 fixture bytes into
owned storage (one extra byte intentionally injects parser overflow), fragment
size 1-256, delay/gap 0-60000 ms, optional drop. Values/profiles cannot change
while pending. Chunk delivery is bounded per tick. Cancel/disconnect discard
remaining bytes. Production parser limit remains 256. Firmware cycles six
allowlisted synthetic requests on one yielding task; compilation does not
verify on-device execution or physical communication.
