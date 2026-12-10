# P1.6 Global Regression Report

BRVD 0.1.0, RC2 ESP32-P4/C6, 2026-12-10. Tested source commit:
`79751d6392ef29bc0358a07249d16227dfead1c0`. Production code, tests and build
configuration were committed and unchanged during acceptance; the audit verified
all 39 build inputs tracked. P1.6 adds only audit tooling and documentation.

G0-G3 PASS. All twenty regression groups below have executed evidence.
Native final clean run: **25 executed, 25 passed, 0 failed, 0 skipped**.
The separate all-scenarios command passed ten scenarios. Scenario assertions,
twice-run determinism checks, CTest cases and regression groups are different
counts; none are inflated into additional tests.

| ID | Group / actual check and observed evidence | Result |
|---|---|---|
| R01 | Feature branch correct, main remains 0bc5714, no remotes, tracked inputs, git fsck --full exit 0; final HEAD/clean checks follow acceptance commit | PASS precommit |
| R02 | VERSION 0.1.0 equals generated native header and IDF project metadata; version_board execution passed | PASS |
| R03 | Fresh generated sdkconfig and project description select esp32p4; 16MB configured flash | PASS |
| R04 | Audit traversed seven component dependencies, no cycle/prohibited dependency; all nine portable sources compiled on host | PASS |
| R05 | Fresh UCRT64 GNU 16.2.0 configure/build exit 0; twelve native compilation units end in -std=c++17 | PASS |
| R06 | Fresh P4 set-target/fullclean/build each exit 0; twelve application compilation units, ELF32/RISC-V | PASS |
| R07 | lifecycle case: transitions, invalid order, init failure, disconnect/recover, terminal shutdown | PASS |
| R08 | clock case: deterministic advance, exact milliseconds, overflow rejection | PASS |
| R09 | allowlist plus S09: all six accepted; other modes/PIDs/AT/malformed/oversize/NUL rejected at boundary | PASS |
| R10 | framing/tokens: either hex case, echo, whitespace, CR/LF, prompt, informational vs terminal tokens | PASS |
| R11 | fragmentation: every split position and one-byte delayed delivery; correspondence rejects late old transaction | PASS |
| R12 | malformed/overflow: wrong PID, hex, lengths, CAN/ISO-TP, concatenation; 256 accepted, 257 rejected, safe reset | PASS |
| R13 | decoder: independent literal vectors for all formulas, lengths and capability bitmap | PASS |
| R14 | decoder, S04, S10: valid zeros, -40 coolant, all mathematical minima/maxima, fractional precision | PASS |
| R15 | validity and S04/S08: absence vs zero/history, invalid/unavailable status, no fabricated replacement | PASS |
| R16 | freshness and S05: independent PID timestamps, Valid 1999/Stale 2000, configurable threshold | PASS |
| R17 | correspondence, lifecycle, S05-S07: timeout, disconnect, reconnect alone remains unavailable, fresh response required | PASS |
| R18 | determinism case runs each scenario twice; signatures/outcomes/check counts equal, no sleeps/random input | PASS |
| R19 | Audit: bounded storage, fresh artifacts/hashes, partition/bootloader capacity, readelf architecture; size exit 0 with preserved accounting warning | PASS |
| R20 | Production API/dependency/secret scan, source review, SIMULATED-only source, contracts and required reports; final document/tracking check before commit | PASS precommit |

R01/R20 final repository/document verification and G4 finalization are performed
after report preparation and after the authorized local commit. This report
records the tested source commit; it cannot contain its own final commit hash.
Final actual hash/clean status is supplied in terminal output, per RC2 section 9.8.

## Native clean build evidence

New directory `build-host-acceptance` was verified absent and repository-local
before configuring. No previous objects/executables/CMake cache were reused.
Process PATH prepended D:\msys64\ucrt64\bin; host project is CXX-only. All steps
recorded immediate exit 0:

```powershell
cmake -S tests/host -B build-host-acceptance -G Ninja -DCMAKE_CXX_COMPILER=D:/msys64/ucrt64/bin/g++.exe -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build-host-acceptance
ctest --test-dir build-host-acceptance --output-on-failure --output-junit D:/BRV-Dashboard/Repository/build-host-acceptance/regression.xml
./build-host-acceptance/brvd_scenarios.exe --all
```

CTest observed time 0.94 seconds, 25/25 PASS. Registered/executed cases:
S01-S10, determinism, allowlist, framing, fragmentation, tokens, malformed,
overflow, correspondence, decoder, freshness, validity, version_board, lifecycle,
clock, transport. Audit independently read JUnit XML, checked exact names/count,
and rejected failures or skips. Raw XML and scenario trace remain ignored in the
acceptance directory. Trace SHA-256:
`05737CBE5164EAADF5DE4F8DA45AFFEEE39A067E92C82E73959DC995FE38BF30`.

| Scenario | Checks (not test count) | State signature | Outcome |
|---|---:|---|---|
| S01 | 44 | 17344600963470586716 | PASS |
| S02 | 22 | 14097564768369074817 | PASS |
| S03 | 69 | 1257865556311635594 | PASS |
| S04 | 31 | 10144411106487428688 | PASS |
| S05 | 534 | 10258362682708122073 | PASS |
| S06 | 27 | 16937088383538151745 | PASS |
| S07 | 43 | 3053586687712342466 | PASS |
| S08 | 537 | 6805524987781063921 | PASS |
| S09 | 56 | 1016782294871450702 | PASS |
| S10 | 52 | 919073128169202170 | PASS |

Scenario definitions/expected values are in SIMULATOR_SCENARIOS.md; executable
orchestration is shared portable production source in brvd_app/scenarios.cpp.
Trace records ID, fake time, request/result, all measurements and per-signal
validity, connection and synthetic source; unavailable readings show --.

## Firmware clean build and resource evidence

A new `build-p4-acceptance` was configured; absolute path and CMake project/source
ownership were checked before fullclean. No historical sandbox was changed.
Actual commands used the installed venv Python and installed idf.py, with
process-only PYTHONUTF8=1. Each command below ran separately, with immediate exit
0. SDKCONFIG stays inside the dedicated acceptance build, so an intermediate
root sdkconfig cannot supply hidden configuration inputs.

```powershell
$Python = 'C:/Espressif/tools/python/v6.1.1/venv/Scripts/python.exe'
$Idf = 'D:/Espressif/.espressif/v6.1.1/esp-idf/tools/idf.py'
& $Python $Idf -B build-p4-acceptance '-DSDKCONFIG=D:/BRV-Dashboard/Repository/build-p4-acceptance/sdkconfig' set-target esp32p4
& $Python $Idf -B build-p4-acceptance '-DSDKCONFIG=D:/BRV-Dashboard/Repository/build-p4-acceptance/sdkconfig' fullclean
& $Python $Idf -B build-p4-acceptance '-DSDKCONFIG=D:/BRV-Dashboard/Repository/build-p4-acceptance/sdkconfig' '-DIDF_TARGET=esp32p4' build
& $Python $Idf -B build-p4-acceptance '-DSDKCONFIG=D:/BRV-Dashboard/Repository/build-p4-acceptance/sdkconfig' '-DIDF_TARGET=esp32p4' size
```

Exit markers: CLEAN_P4_TARGET_EXIT=0, CLEAN_P4_FULLCLEAN_EXIT=0,
CLEAN_P4_BUILD_EXIT=0, CLEAN_P4_SIZE_EXIT=0. IDF ccache was enabled by the accepted
environment; a fresh project output directory was used. Successful clean build
from tracked inputs is verified; byte-identical reproducibility was not tested
or asserted. Build timestamps, paths and generated SDK metadata/configuration
may affect binary hashes. Intermediate P1.5 output (179552 bytes) is not the
final acceptance artifact; final configuration was regenerated from defaults.

Final binary 179376 bytes; factory partition offset
65536, capacity 1048576, remaining
869200 bytes (83% reported free). Flash profile DIO / 80 MHz /
16 MB is compile-only vendor expectation, not detected physical capacity.
No PSRAM-dependent application behavior or production OTA/security layout.

Bootloader 23104 bytes at offset 8192;
partition table at 32768; capacity
24576; remaining 1472 bytes
(5.99%, SDK rounds to 6%). KI-006 remains: small headroom, future bootloader
configuration changes require reassessment. Positive margin passes this
compile-only foundation; no runtime boot verification is claimed.

| Size-tool memory type | Used bytes | Reported remaining | Reported total |
|---|---:|---:|---:|
| Flash sections | 120194 | not reported | not reported |
| DIRAM | 64750 | 590610 | 655360 |
| HP core RAM | 618 | 7574 | 8192 |
| LP RAM | 24 | 32744 | 32768 |

Flash .text 85770, .rodata 33932, .appdesc 256, .init_array 220, .tdata 16.
DIRAM .text 50576, .data 7862, .bss 6312. HP .text 546/.data 72.
LP .rtc_reserved 24. Size tool total image: 179030 bytes; binary may be padded.

Exact warning retained:

```text
WARNING: cannot assign memory region sram_seg to chip memory type
```

KI-005 is present; these figures are reported linker categories, not complete
memory accounting, runtime heap/PSRAM availability or performance. Numeric
output was readable despite console box-drawing character encoding artifacts;
no Windows language/codepage/security setting was changed. SDK Kconfig
unprefixed-hex deprecation notices (bootloader, P4 workaround, esp_mm) remain.
Earlier retained-default notifications did not recur in this fresh config.

`riscv32-esp-elf-readelf -h build-p4-acceptance/brvd.elf` exited 0:
ELF32, little endian, EXEC, RISC-V, entry 0x4ff20aa0, RVC/single-float ABI.
Actual final artifact inspection and SHA-256:

| Artifact | Bytes | SHA-256 |
|---|---:|---|
| `build-p4-acceptance/brvd.bin` | 179376 | `26883DF578FF1CF8E926528207E5F682766BB7353E56C75CB9910AFA64E5786C` |
| `build-p4-acceptance/brvd.elf` | 4880984 | `A7D054AF3D24F0C3DB636FE671F566FD36EBE1594CFA989F7AABB0550AE4CE99` |
| `build-p4-acceptance/brvd.map` | 3427670 | `16DE7C0F60F10372E0B280D1704F68CECA2BD666117A2CBDFA8E904E1E02AFA6` |
| `build-p4-acceptance/bootloader/bootloader.bin` | 23104 | `56745473F8A5750DC7AF86F858FE5A1876BFE3A76AD7E43FAF176645F6665F2E` |
| `build-p4-acceptance/partition_table/partition-table.bin` | 3072 | `7F00B6C042A89B15B0CAC534F82ED988CAF29278FF5700B0C511EB1B5BB7C820` |
| `build-p4-acceptance/flasher_args.json` | 931 | `37FCE49DF184CB3ABE964CC0D0751AE9F48E6C88BB6F5889A818BF6B352B2024` |
| `build-p4-acceptance/flash_args` | 149 | `DDC005CCFE7AA8DF3C1B778FB2D82B72AFC5FFCC965BC7A80E3AA247A65D4192` |
| `build-p4-acceptance/sdkconfig` | 66023 | `F2FA5DBAE59FBBF95689598AADF0DD0022E70FA7F25C69E24F525CB9DD8BB691` |

## Architecture, safety and evidence audit

`tools/audit-foundation.ps1` completed with FOUNDATION_AUDIT_EXIT=0. Initial
audit attempt exited 1 because @() around ConvertFrom-Json produced a nested
array in Windows PowerShell; independent inspection found all twelve firmware
units. The audit was corrected to enumerate parsed arrays properly, retaining
the exact twelve-unit requirement, and reran successfully. No firmware defect
or acceptance criterion was hidden or waived.

Nine portable production .cpp files are present exactly once in native
compilation. All twelve BRVD firmware and twelve native compilation units end
with -std=c++17; mandatory __cplusplus assertions also passed. SDK dialects
remain untouched. Seven-component graph is acyclic; telemetry depends on OBD,
simulator on OBD/platform, and app on all its boundaries. SDK-only composition
and clock files are excluded from portable host library.

Source/API/dependency scan plus source review found no physical BLE/ESP-Hosted/
Wi-Fi transport, UART/CAN ECU transmission, DTC clearing, actuator control,
arbitrary diagnostic console, OTA calls, display/UI implementation or secrets.
Rejected command strings in tests are negative synthetic fixtures. Incidental
SDK libraries (e.g. app_update, GPIO/crypto support) are not application use of
their features. Main calls the bounded offline firmware composition only.

Production storage: parser 256 bytes, response chunk 256, simulated response and
owned fault fixture 257 each, frame payload 4, request boundary 16 bytes.
The extra fixture byte only tests overflow; parser limit is unchanged. One
pending transaction; each application tick receives at most one chunk. No
application dynamic queues, allocation calls or uncontrolled randomness; fake
time controls host scenarios. SDK task yields 100 ms, no second task or pinning.

Audit verifies original pre-R4 16828-byte prefix SHA-256
`2ADC3B2D1FCB777D257F1D30138E8EB716EED3EB5B2451D822A45770C6E8375A`.
The subsequent preflight append additionally checks the entire R4 report prefix.
That closeout preserved all 38895 prior bytes, verified the prior full report
SHA-256 F4A4FF6E2D0210E60007866BFE21A7D125F24EC0D0EA5BB4EA3814391DF7C0BB,
and returned appended report SHA-256
F262AABFD7BDBD10AEB167AD7AC38740DE45DB5AC40D931F13F30B7F1765370A.
Six reports, nine contracts and three architecture documents were confirmed
present/nonempty as applicable; final staging verifies they are tracked.
No tool installation, SDK source repair, ACL/AV/security/permanent PATH change,
sandbox disabling, unrelated-project edit, merge/push/tag/flash or P1.7 occurred.

## Limitations and disposition

NOT VERIFIED: physical P4 execution, detected flash/PSRAM, LCD initialization,
landscape rotation, touch, C6 communication, ESP-Hosted, NimBLE Central, Vgate
interoperability, Honda BR-V ECU compatibility, runtime memory/power and UI
performance. Mathematical scenario extremes are not vehicle safety limits.
Recommendation is owner review of P1.7 LVGL desktop emulator readiness only.
No LVGL, desktop renderer or other next-stage implementation is included.
Final G4 depends on the postcommit checks recorded in terminal output.
