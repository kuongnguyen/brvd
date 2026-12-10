# P1.5 Offline OBD-II Simulator

**G3 PASS**. Source baseline before these changes:
`6c2cfa4e2e413a5779eb4d279614f4bff83a206c`. Parser, decoder, telemetry,
simulated transport and scenarios are portable production sources shared by
native tests and P4 compilation. app_main remains thin. Firmware cycles only
the six synthetic allowlisted requests and yields; no physical communication.

`cmake --build build-host` exited 0; `ctest --test-dir build-host --output-on-failure`
exited 0: **25 executed, 25 passed, 0 failed, 0 skipped** (0.97 seconds observed).
Ten scenario tests, ten protocol/model tests, four architecture smoke tests and
one determinism test are distinct registered CTest cases; assertion/check counts
inside them are not additional tests or regression groups.

| Scenario | Actual host outcome |
|---|---|
| S01 Urban | PASS |
| S02 Idle | PASS |
| S03 Highway | PASS |
| S04 Zero values | PASS |
| S05 Timeout / independent freshness | PASS |
| S06 Disconnect | PASS |
| S07 Recovery | PASS |
| S08 Malformed / overflow / recovery | PASS |
| S09 Unsupported / safe recovery | PASS |
| S10 Decoder boundaries | PASS |

Protocol cases: allowlist, framing, fragmentation (every split point and delayed
single-byte delivery), tokens, malformed, exact 256/257-byte overflow boundary,
late-response correspondence, decoder literal vectors/invalid lengths,
freshness at 1999/2000 and independent updates, validity/history/reconnect.
Determinism compared all scenarios twice including state signatures. Contracts
in docs/contracts define request normalization, buffering, status, timeout,
resynchronization, decoder units and noncurrent presentation.

The initial cross-build request was interrupted before a result. Continuation
checked for active BRVD processes (none) and found only P1.4 artifacts; it did
not substitute those for new evidence. The resumed installed-venv Python command
`idf.py -B build-p4 build` completed with **SDK_BUILD_EXIT=0**. It compiled all
new parser/decoder/scenario sources. brvd.bin is 0x2bd60 (179552) bytes, factory
partition 0x100000 (1048576), free 0xd42a0 (869024). Bootloader remains 23104
bytes, 1472 bytes (6%) spare. SDK Kconfig/default notifications remain preserved
from earlier stages. No firmware/scenario was executed on P4.

No real ECU compatibility, LCD/touch/C6/hosted BLE/Vgate interaction, PSRAM/runtime
memory, power or UI performance is verified. P1.7 excluded. Full clean-build,
resource, artifact and twenty-group acceptance follows at P1.6.
