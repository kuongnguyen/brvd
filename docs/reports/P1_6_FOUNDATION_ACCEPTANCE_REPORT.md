# P1.6 Foundation Acceptance Report

BR-V SMART DASHBOARD 0.1.0 — MASTER IMPLEMENTATION RC2, Integrated G0 Recovery R4.
Hardware baseline ESP32-P4/C6; firmware target esp32p4. Scope P1.3-P1.6 only.

## Acceptance and scope

G0, G1, G2, G3 PASS. Clean native suite 25/25 PASS, zero failures/skips;
R01-R20 precommit checks PASS; S01-S10 PASS; clean P4 build and artifact/resource/
safety audits PASS. Final G4 is established only after the authorized acceptance
commit and successful postcommit HEAD/branch/fsck/clean-tree verification.
That actual final hash/status is reported in terminal output; this report cannot
contain the hash of its own commit. No final acceptance is inferred from merely
preparing this document.

Delivered: modular C++17, explicit lifecycle, clocks/logging boundary, unverified
board metadata, simulated transport, bounded ELM327 parser, exact allowlist,
Mode 01 decoder, typed independent signal validity/freshness, ten reusable
deterministic scenarios, real native tests, P4 firmware and contracts/reports.
Data is always SIMULATED; no trip distance or live vehicle identity is invented.

## Verified environment and permissions

| Item | Actual in-Codex result |
|---|---|
| OS | Microsoft Windows 11 Pro, 10.0.26300, build 26300 |
| ESP-IDF | 6.1.1, D:\Espressif\.espressif\v6.1.1\esp-idf |
| Venv Python | 3.14.7, C:\Espressif\tools\python\v6.1.1\venv\Scripts\python.exe |
| Base Python | Venv sys._base_executable identifies C:\Users\Admin\AppData\Local\Python\pythoncore-3.14-64\python.exe; not substituted for venv |
| Native compiler | D:\msys64\ucrt64\bin\g++.exe, 16.2.0, x86_64-w64-mingw32 |
| Native C compiler | D:\msys64\ucrt64\bin\gcc.exe, 16.2.0; host is CXX-only |
| RISC-V GCC/G++ | 15.2.0, accepted C:\Espressif toolchain |
| RISC-V GDB | 17.1_20260402, accepted GDB directory |
| CMake / CTest | 4.0.3 / 4.0.3 |
| Ninja / Git | 1.12.1 / 2.55.0.windows.5 |
| Target / app dialect | esp32p4 / effective C++17 on every BRVD target |

G0 R4 measured C: 100392329216 and D: 185239269376 free bytes before builds.
Python default sandbox still returned access denied (exit 103); exact approved
version/venv/IDF commands succeeded. Later default exec setup failed after Git
initialization; approved commands worked. No general execution permission is
assumed. Per-command approvals were obtained for necessary execution. Native
runtime and GDB PATH additions and PYTHONUTF8 were process-local. Git trust was
per invocation for this verified repository; no global safe.directory, identity
or OS security configuration was changed. R4's successful prescribed native
probe does not prove a single root cause for historical R3 failure.

## Repository and tested state

Repository D:\BRV-Dashboard\Repository. Initial main commit:
`0bc571440bb37d8c16f4c10645b6eb4319215c55`. Main remains unchanged.
Active feature branch: `feature/p1-development-foundation`.

| Checkpoint | Commit |
|---|---|
| Baseline | 0bc571440bb37d8c16f4c10645b6eb4319215c55 |
| P1.3 foundation | 21acdd5e0d25a0a4b4c61cd78100adfbe7fe1ab1 |
| P1.4 architecture | 6c2cfa4e2e413a5779eb4d279614f4bff83a206c |
| P1.5 / final tested production source | 79751d6392ef29bc0358a07249d16227dfead1c0 |
| P1.6 acceptance | Created after these checks; actual hash verified in terminal |

All 39 production/test/configuration build inputs were tracked before clean
acceptance builds and unchanged from the tested source commit. P1.6 changes
only this evidence, audit tool and documentation. Git fsck passed precommit.
Generated outputs, SDK configuration, raw logs/binaries and secrets are ignored.
No remote is configured; no publication occurred. Final staging/document checks,
then commit and clean-tree/integrity verification follow. No report self-hash
amendment is performed.

## Results and artifacts

See P1_6_GLOBAL_REGRESSION_REPORT.md for R01-R20 individual checks/outcomes,
S01-S10 signatures, commands, immediate exits, test counts, memory accounting,
artifact hashes and safety review. All twenty groups have concrete evidence;
25 CTest cases are counted separately. Raw XML and scenario trace are in
build-host-acceptance. Audit data is reproduced by tools/audit-foundation.ps1.

Final binary 179376 bytes; factory app partition 1048576, remaining 869200.
Bootloader 23104; space before partition table 24576, remaining 1472 (5.99%).
ELF32 / RISC-V, little endian. Configured DIO/80 MHz/16 MB is an unverified
vendor expectation; physical flash, PSRAM and operation are not detected.
Reported Flash sections 120194, DIRAM 64750, HP core RAM 618, LP RAM 24 bytes.
Size-tool image 179030; padded binary is larger. Exact warning remains:
`WARNING: cannot assign memory region sram_seg to chip memory type`.
Do not treat linker categories as complete memory accounting or runtime memory.

| Final artifact | Bytes | SHA-256 |
|---|---:|---|
| `build-p4-acceptance/brvd.bin` | 179376 | `26883DF578FF1CF8E926528207E5F682766BB7353E56C75CB9910AFA64E5786C` |
| `build-p4-acceptance/brvd.elf` | 4880984 | `A7D054AF3D24F0C3DB636FE671F566FD36EBE1594CFA989F7AABB0550AE4CE99` |
| `build-p4-acceptance/brvd.map` | 3427670 | `16DE7C0F60F10372E0B280D1704F68CECA2BD666117A2CBDFA8E904E1E02AFA6` |
| `build-p4-acceptance/bootloader/bootloader.bin` | 23104 | `56745473F8A5750DC7AF86F858FE5A1876BFE3A76AD7E43FAF176645F6665F2E` |
| `build-p4-acceptance/partition_table/partition-table.bin` | 3072 | `7F00B6C042A89B15B0CAC534F82ED988CAF29278FF5700B0C511EB1B5BB7C820` |

Build reproducibility from tracked inputs and accepted tool versions is
verified. Byte-identical reproducibility was not measured; generated metadata,
timestamps, paths and configuration can change hashes. The fresh final profile
was regenerated from tracked defaults rather than the intermediate sdkconfig.
IDF ccache was enabled; stale executables were not used as execution evidence.

## Known issues and limitations

| ID / observation | Evidence / severity / disposition |
|---|---|
| PF-001 Python sandbox access | Historical denial persists by default; scoped approved venv/IDF operations verified. No installation/security repair claimed. |
| PF-002 disk measurement | Recovered using DriveInfo; actual free values recorded. |
| R3 native compile exit 1 | Preserved; R4 exact prescribed probe and subsequent native builds/tests pass. Single historical cause not proven. |
| PF-003 execution/Git ownership | Default setup refresh failure; approved Admin vs sandbox-owned .git required per-invocation trust. Operationally handled, sandbox itself not repaired. |
| P1.4 build defects | Generated include ordering, SDK GNU diagnostic scope and later SDK dialect override fixed locally; failures and successful reruns retained in stage report. |
| Audit array handling | Initial audit exit 1 was nested JSON-array handling, corrected without weakening count; full rerun PASS. |
| KI-001 Doctor reporting | Historical only; not reopened as builds work. |
| KI-002 SDK deprecations | Notices retained; nonblocking, no SDK source changes. |
| KI-003 old sandbox non-Git | Historical, not a new repository defect. |
| KI-004 GDB PATH | Verified with process-local prepend; no persistent change. |
| KI-005 size accounting | Actual sram_seg warning persists; static memory accounting is qualified. |
| KI-006 bootloader headroom | Actual 1472 bytes (about 6%); nonblocking for current build, reassess before future changes. |

NOT VERIFIED: physical P4 runtime/boot, actual flash/PSRAM capacities, LCD init,
landscape rotation, touch, C6 communication, ESP-Hosted, NimBLE Central,
Vgate interoperability, Honda BR-V ECU compatibility, runtime memory/power,
UI performance. Auxiliary speed never replaces the original cluster. Synthetic
boundary values are mathematical limits, not real/safe vehicle readings.

The foundation is ready for owner review of a later P1.7 LVGL desktop emulator,
using reusable snapshots/clocks/scenarios. P1.7 is not implemented or started.
STOP after final P1.6 verification. No merge, push, tag, release or flash.
