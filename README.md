# BR-V Smart Dashboard (BRVD)

ESP32-P4/C6 RC2 foundation for an independent auxiliary Honda BR-V display.
The original ESP32-S3 baseline is superseded. This repository implements only
offline synthetic diagnostics; it never replaces the original instrument cluster.

`VERSION` is the sole application version authority. Development uses ESP-IDF
6.1.1, RISC-V GCC 15.2.0 and Windows MSYS2 UCRT64 GCC 16.2.0.

P1.6 foundation acceptance and P1.7 Drive Focus RC1 acceptance are complete.
P1.7 passed technical and owner visual acceptance. The Windows LVGL desktop
emulator runs Drive Focus with the offline simulator and its ten synthetic
scenarios. See the [emulator guide](desktop/README.md) and the
[P1.7 acceptance record](docs/reports/P1_7G_RC1_ACCEPTANCE_REPORT.md).

P2.2-P2.4 acceptance covers physical P4 boot/memory, LCD/touch and offline
Drive Focus operation within the recorded runtime windows. Vehicle/adapter
interoperability, wireless connectivity and longer endurance remain unverified.
BRVD remains supplementary to the original instrument cluster.

## Current roadmap

| Stage | Status |
|---|---|
| P2.2 hardware bring-up | ACCEPTED & CLOSED |
| P2.3 LCD/touch bring-up | ACCEPTED & CLOSED |
| P2.4 RC1 firmware integration | ACCEPTED & CLOSED; checkpoint `p2.4-rc1-accepted` |
| P2.5.3 RC2 Bluetooth Device Manager | VERIFIED ON P4 (live BLE discovery + simulated link UI); checkpoint on `feature/p2-hardware-bringup` |
| P2.6 BLE GATT, ELM327 `ATH1`, PID `0167` & Live Drive Focus | ACCEPTED ON P4 + HONDA BR-V (stationary live 5/5 `VALID`); branch `feature/p2-6-gatt-elm327` |
| P2.7+ (auto-reconnect NVS, Trip, endurance) | PENDING; not started, require owner authorization |

Historical records below retain their stage-time dispositions. The current
roadmap and latest acceptance entry supersede earlier pending-status statements.

See `docs/reports/P1_PREFLIGHT_REPORT.md` for preserved G0 recovery evidence.

For the historical compile-only foundation profile, activate the accepted
ESP-IDF environment and run each command separately
and stop on a nonzero exit:

```powershell
idf.py -B build-p4 set-target esp32p4
idf.py -B build-p4 build
```

This is a compile-only 16 MB flash profile based on unverified vendor capacity.
No PSRAM or physical communications are required. Never execute a flash command.
SDK Kconfig notices are recorded in stage reports rather than repaired in SDK.

Native C++17 tests use the installed MSYS2 UCRT64 runtime directory on the
process PATH. The host project is CXX-only:

```powershell
$env:PATH = 'D:\msys64\ucrt64\bin;' + $env:PATH
cmake -S tests/host -B build-host -G Ninja -DCMAKE_CXX_COMPILER=D:/msys64/ucrt64/bin/g++.exe -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build-host
ctest --test-dir build-host --output-on-failure
./build-host/brvd_scenarios.exe --all
```

Stop after each failed command. Scenarios accept only S01-S10, --all or
--determinism. Output is explicitly SIMULATED; missing/noncurrent values are
`--`. See `docs/contracts/SIMULATOR_SCENARIOS.md` and the other protocol/model
contracts. No production polling rate, ECU capability or safety threshold is
inferred from synthetic fixtures. `VERSION` supplies both native and SDK builds.

P1.6 acceptance uses fresh ignored `build-host-acceptance` and
`build-p4-acceptance` directories. The P4 configuration explicitly places
SDKCONFIG at `D:/BRV-Dashboard/Repository/build-p4-acceptance/sdkconfig` and
passes IDF_TARGET=esp32p4 after fullclean. Clean only a verified repository-local
generated build owned by this project; never clean accepted external sandboxes.
Run `idf.py ... set-target`, `fullclean`, `build`, and `size` separately, checking
each exit. Host acceptance uses the same native configure/build/test commands
with the fresh directory name, plus CTest JUnit XML and scenario trace output.

After those executions, `./tools/audit-foundation.ps1` reads their evidence and
checks branch/main integrity, tracked inputs, versions, effective dialects,
component graph, test/scenario completeness, safety patterns, report prefix,
partition/bootloader capacity, ELF and artifact hashes. It does not run builds,
flash, change Git/OS settings or independently replace test execution. Acceptance
reports record actual commands/results and limitations; raw build files remain
ignored.

## P2.2-B RC1 boot and memory diagnostic

The opt-in `BRVD_BOOT_MEMORY_DIAGNOSTIC` CMake option selects
`main/memory_diagnostic.cpp` instead of the normal BRVD entry point. The normal
application and desktop emulator sources remain unchanged. The diagnostic uses
only installed IDF components; no BSP or managed dependencies are imported.
CPU/flash/PSRAM observations and a two-pattern, 64 KiB allocation check are logged,
followed by a five-second heartbeat and internal/external free-heap readings.
The public CPU clock query is described in the
[IDF v6.1.1 clock-tree API](https://docs.espressif.com/projects/esp-idf/en/v6.1.1/esp32p4/api-reference/peripherals/clk_tree.html).

Build from the repository root in the prepared ESP-IDF v6.1.1 environment:

```powershell
$env:PYTHONUTF8 = '1'
$env:PYTHONDONTWRITEBYTECODE = '1'
$env:IDF_COMPONENT_MANAGER = '0'
python D:/Espressif/.espressif/v6.1.1/esp-idf/tools/idf.py -B build-p22b-rc1-verified -DIDF_TARGET=esp32p4 -DBRVD_BOOT_MEMORY_DIAGNOSTIC=ON build
```

The separate generated sdkconfig is inside that build directory. The tracked
diagnostic defaults select P4 v3 hardware, minimum v3.1, CPU 400 MHz, DIO flash
at 80 MHz/16 MB, USB Serial/JTAG console, and HEX PSRAM at 200 MHz. Boot memory
testing is enabled; instruction/rodata XIP is disabled. PSRAM uses explicit
capability allocations. Missing PSRAM permits diagnostic startup but logs failure;
IDF aborts on a failed boot memory test before the application starts. Allocation
and read/write failures also remain failures in every subsequent heartbeat.
Detected capacity comes from `esp_psram_get_size()`; 32 MiB remains an expectation.
The bounded check does not establish full-memory or long-duration stability.

Recovery on 2026-12-14 observed branch `feature/p2-hardware-bringup`, clean tree
and HEAD `2bd3b6d066fc7964fe9c8d0057cbc53c0a81a1ca` before editing. Python resolved
and executed from `C:/Espressif/tools/python/v6.1.1/venv/Scripts/python.exe`
(3.14.7); IDF target enumeration included `esp32p4`.
Accepted prior backup evidence was reused, without rehashing or modifying it:
`D:/BRV-Dashboard/Hardware-Backup/ESP32-P4/ESP32-P4_Factory_16MB_20261214-113513.bin`,
16,777,216 bytes, SHA256
`2E6CBD3C386B2A5B5158B35399B39F0726AD136BFF3F0B68A61F7BE5A8A9E354`.

G0-G5 preparation: **PASS; READY FOR OWNER FLASH AUTHORIZATION**. Physical
runtime acceptance is pending. The first build failed because IDF's separate
early dependency scan did not receive the diagnostic option. Passing it as an
IDF build property fixed the selection; the fresh `build-p22b-rc1-verified`
build then completed successfully, exit 0. No unknown diagnostic Kconfig symbols
or compiler warnings/errors were found in that successful build log. SDK hex
literal deprecation notices were left unchanged. Effective diagnostic compilation
ends in `-std=c++17`, also enforced by a source static assertion.
Both application and bootloader headers report P4 revision v3.1-v3.99
(`CONFIG_ESP_REV_MIN_FULL=301`, `CONFIG_ESP_REV_MAX_FULL=399`), encompassing v3.2;
both image checksums/hashes passed offline esptool inspection.
Existing native suite: rebuilt once and **25/25 PASS**, including S01-S10;
no failures. No desktop or physical runtime acceptance was repeated or inferred.

| Image | Size (bytes) | Written bytes (inclusive) | Erased sectors (inclusive) |
|---|---:|---|---|
| Bootloader | 23,232 | `0x2000-0x7ABF` | `0x2000-0x7FFF` |
| Partition table | 3,072 | `0x8000-0x8BFF` | `0x8000-0x8FFF` |
| Diagnostic application | 187,232 | `0x10000-0x3DB5F` | `0x10000-0x3DFFF` |

Generated partitions: NVS `0x9000`, 24 KiB; phy_init `0xF000`, 4 KiB;
factory application `0x10000`, 1 MiB. IDF size checks passed: bootloader
headroom 1,344 bytes (5%); app headroom 861,344 bytes (82%). Existing factory
data outside the listed diagnostic erase sectors is retained by the proposed flash.
Diagnostic application SHA256:
`7DCE0D113C3BD724EBA5DB156E16D5A92D5F33B0845BA40D93E5C740C4E51777`.
HEAD and main remain at the accepted baseline; no commit was authorized or created.
LCD/backlight/touch/C6/SDIO/network/OBD initialization is absent from the diagnostic.

### Proposed device commands: owner authorization required

These commands are prepared only. None has been executed. Run from the repository
root with the same ESP-IDF environment. Stop on any nonzero exit.

Diagnostic flash (only the three generated images):

```powershell
python -m esptool --chip esp32p4 --port COM6 --baud 460800 --before default-reset --after hard-reset write-flash --flash-mode dio --flash-freq 80m --flash-size 16MB 0x2000 build-p22b-rc1-verified/bootloader/bootloader.bin 0x8000 build-p22b-rc1-verified/partition_table/partition-table.bin 0x10000 build-p22b-rc1-verified/brvd.bin
```

Monitor (Ctrl+] exits; `--no-reset` preserves the current execution):

```powershell
python D:/Espressif/.espressif/v6.1.1/esp-idf/tools/idf.py -B build-p22b-rc1-verified -p COM6 monitor --no-reset
```

Expected, not observed: IDF boot PSRAM detection/test logs; diagnostic identity
`BRVD P2.2-B RC1 BOOT_MEMORY_DIAGNOSTIC firmware=0.1.0 IDF=v6.1.1`;
ESP32-P4 model 18, revision v3.2, CPU 400000000 Hz, detected flash 16777216 bytes;
PSRAM initialized status and actual capacity; bounded test result and heap bytes;
then `Heartbeat=1 bounded_checks=OK` and subsequent five-second heartbeats when
all checks succeed. Heap sizes and PSRAM capacity must be measured, not invented.
Late monitor attachment can miss initial boot logs; capture a subsequent owner
controlled reset if complete startup evidence is needed. No runtime PASS is claimed.

Factory restoration, only under separate owner authorization: first recheck the
backup length and SHA256 above, then write the complete raw backup at address 0.
Keep its original image header settings. `--after no-reset` keeps factory software
from booting and changing persistent data before verification.

```powershell
python -m esptool --chip esp32p4 --port COM6 --baud 460800 --before default-reset --after no-reset write-flash --flash-mode keep --flash-freq keep --flash-size keep 0x0 D:/BRV-Dashboard/Hardware-Backup/ESP32-P4/ESP32-P4_Factory_16MB_20261214-113513.bin
python -m esptool --chip esp32p4 --port COM6 --baud 460800 --before default-reset --after no-reset verify-flash --flash-mode keep --flash-freq keep --flash-size keep 0x0 D:/BRV-Dashboard/Hardware-Backup/ESP32-P4/ESP32-P4_Factory_16MB_20261214-113513.bin
python -m esptool --chip esp32p4 --port COM6 --baud 460800 --before default-reset --after no-reset read-flash 0x0 0x1000000 build-p22b-rc1-verified/factory-restored-readback.bin
Get-Item -LiteralPath build-p22b-rc1-verified/factory-restored-readback.bin | Select-Object Length
Get-FileHash -Algorithm SHA256 -LiteralPath build-p22b-rc1-verified/factory-restored-readback.bin
```

Require verify-flash success, readback length 16,777,216 and exactly the accepted
SHA256 before owner controlled reset/power cycle and factory boot observation.
This restores P4 flash `0x000000-0xFFFFFF`, including partition/data contents;
it does not restore eFuses or C6 firmware. No erase-all, security override or C6
operation is part of the procedure. Syntax was checked using installed esptool
5.7.0 offline help; physical restoration remains unexecuted and unverified.

## P2.2-C RC1 physical runtime acceptance — 2026-12-14

**PASS — P2.2-C PHYSICAL RUNTIME ACCEPTANCE COMPLETE.** G6-G9 and HW01-HW09
passed for boot and memory only. This supersedes earlier unverified runtime
status within that scope; LCD/touch/C6/connectivity/OBD remain unverified.

G6 reused accepted Git/device/backup evidence. The remaining environment guard
passed after process-local activation with `IDF_PATH=D:/Espressif/.espressif/v6.1.1/esp-idf`
and `IDF_TOOLS_PATH=C:/Espressif`; Python remained the accepted v6.1.1 venv,
IDF reported v6.1.1, and P4 target enumeration passed. Flash and monitor processes
inherited this corrected environment. All three artifact sizes/SHA256 and flash
parameters remained unchanged. G7 flashed only the accepted offsets on COM6;
esptool verified all three images. IDF ran size checks, with no firmware rebuild.

G8 captured `BRVD P2.2-B RC1 BOOT_MEMORY_DIAGNOSTIC`, firmware 0.1.0, IDF v6.1.1,
P4 revision v3.2 (MAC `80:F1:B2:D8:14:28` confirmed before flash), CPU 400000000 Hz,
flash 16777216 bytes, and initialized PSRAM 33554432 bytes (32 MiB), matching the
BSP expectation. PSRAM boot memory test and two-pattern 65536-byte allocation
read/write test passed. Free heap: internal 600248 bytes; external 33551868 bytes.

G9 continuous observation covered 415 seconds: 84 sequential heartbeats at exactly
5000 ms intervals, all `bounded_checks=OK`, unchanged free heaps, no panic,
watchdog reset, unexpected reboot or memory failure. Three cold boots were
performed by the owner, confirming complete power removal for 10 seconds each;
USB disconnect/reconnect and fresh diagnostic starts were observed. Console start
timestamps: 13:23:36, 13:24:42 and 13:25:29. Each reported initialized 32 MiB PSRAM,
passing 64 KiB integrity checks and resumed heartbeats. Early boot output could be
missed during USB re-enumeration; these results use captured application output,
not software resets. Expected monitor disconnect errors coincided with power removal.

Raw evidence remains ignored in `build-p22b-rc1-verified/p22c-stability.log` and
`build-p22b-rc1-verified/p22c-cold-boots.log`. Nonblocking finding: IDF detected
Boya flash using its generic driver; no configuration change was made. Monitor
closed after the third boot with the diagnostic left running. No recovery,
full erase, eFuse/C6 operation, source change, repeated native tests or Git
publication occurred. Branch/HEAD remain `feature/p2-hardware-bringup` /
`2bd3b6d066fc7964fe9c8d0057cbc53c0a81a1ca`; accepted diagnostic changes remain
uncommitted, with this README acceptance append only. P2.3 awaits owner acceptance.

## P2.3 RC1 LCD and touch acceptance — 2026-12-14

**PASS — P2.3 LCD & TOUCH BRING-UP COMPLETE.** G0-G7 and DT01-DT12 passed.
Owner confirmed correct colors, geometry and landscape orientation, all five
touch targets and Counter, and successful operation again after one actual
power-off/power-on cycle. No physical acceptance is inferred from build evidence.

P2.2 checkpoint: `ab125ea7b370bceedbb80bbc37d7990e20eaf564`,
`feat(brvd): complete P2.2 hardware bring-up and physical acceptance`.
P2.3 uses the same branch and version 0.1.0. Build/flash/monitor inherited the
accepted process-local IDF v6.1.1 environment with `IDF_TOOLS_PATH=C:/Espressif`.
Dedicated build: `build-p23-rc1`, option `BRVD_DISPLAY_TOUCH_DIAGNOSTIC=ON`.
Native regression ran once: 26/26 PASS (25 existing checks plus mapping/bounds).
Final configuration, dependency isolation, image headers and diff checks passed.

Pinned drivers: ST7701 2.0.3, GT911 1.2.2, touch base 1.2.1; transitive
cmake_utilities 0.5.3 is locked in `dependencies.lock`. LVGL remains the accepted
9.4.0 source used by desktop. No esp_lvgl_port or optional graphics acceleration.
Vendor panel commands match the accepted reference table exactly.

Display: native 480x800, logical 800x480 RGB565; two 500 Mbps DSI lanes, VC0;
LDO3 at 2500 mV, reset GPIO5, backlight GPIO23 at 5 kHz/10-bit/50% after panel
readiness. Requested pixel clock 34 MHz; IDF reported 34.29 MHz with compensated
horizontal front porch 47 and total 581 (back/pulse 42/12). Vertical back/pulse/front
remain 8/2/166. CPU software rotation uses two driver-owned PSRAM framebuffers
and one full LVGL draw buffer; reuse waits for framebuffer completion.
GT911 responded at 0x5D on I2C1, SDA7/SCL8, 100 kHz, product ID `39 31 31`.
GPIO21/22 remain undriven. Touch maps `x=raw_y`, `y=479-raw_x`, rejects out-of-bounds
input and reports press/release; all five inset targets acknowledge on click/release.

| Accepted image | Offset | Bytes |
|---|---|---:|
| Bootloader | `0x2000` | 23,232 |
| Partition table | `0x8000` | 3,072 |
| Application | `0x10000` | 587,376 |

All three images were flashed on owner authorization and hash-verified by esptool;
erase ranges were only `0x2000-0x7FFF`, `0x8000-0x8FFF`, `0x10000-0x9FFFF`.
Bootloader headroom 1,344 bytes; app headroom 461,200 bytes in its 1 MiB partition.
Silicon limits remain 301-399, flash DIO/80 MHz/16 MiB, PSRAM HEX/200 MHz/32 MiB,
USB Serial/JTAG console; no instruction/rodata XIP. No rebuild during physical tests.
Application SHA256: `85238EF2F15324F52659EB34E5B2D854F88C6DAEA03B4CCA8DD2294F1E07A141`.

Runtime observation: 354.18 seconds, 353 heartbeats, maximum heartbeat gap 1060 ms;
198 matched presses/releases, target mask 0x1F, Counter 20. Free heap stayed exactly
448524 bytes internal and 31247176 bytes external. No panic, watchdog, unexpected
reboot, allocation failure or progressive heap loss; input counts remained unchanged
during the final hands-off interval. Owner confirmed no persistent visual corruption.
Cold boot: USB removal/reconnection observed, new diagnostic identity at console
14:06:41, all five colors and LVGL readiness captured; all targets and Counter passed
again, with 12 matched presses/releases and Counter 1. Heartbeats continued through
90 seconds uptime with the same free heaps and no failure markers. The initial
controlled software reset was for log capture and is not counted as the cold boot.

Raw evidence: `build-p23-rc1/p23-runtime-stability.log` and `p23-cold-boot.log`
(both ignored). Nonblocking limitations: Boya generic flash driver warning persists;
LCD ID readback `FF FF FF` does not independently identify the controller, although
the source-derived ST7701 configuration passed owner visual acceptance. IDF pixel
clock compensation above was accepted through the functional display checks.

Changes: root/main CMake selection; `main/display_main.cpp`; `config/sdkconfig.p23.defaults`;
`diagnostics/brvd_display/` board adapter, panel data, mapping, LVGL diagnostic and
component manifest; dependency lock; host mapping test/CMake; this README record.
Normal application, emulator, simulator, Drive Focus and P2.2 diagnostic sources
remain unchanged. P2.2 recovery images retain accepted hashes; factory backup is
preserved. No recovery, C6/network/OBD operation, full erase or security change occurred.
Monitor closed with the P2.3 diagnostic left running. P2.3 changes remain uncommitted;
main/remote refs unchanged. No merge, push, tag or publication. Await owner acceptance
before any P2.3 final checkpoint or P2.4 work.

## P2.4 RC1 acceptance and closeout — 2026-12-14

**P2.4 RC1 — ACCEPTED & CLOSED.** G0-G7 and FW01-FW15 PASS. G6/G7 closeout
uses the captured execution evidence and the owner's explicit confirmation that
all six physical acceptance checks passed. The owner accepted physical display,
readability, visual stability, Normal/TIMEOUT/STALE simulation, the actual cold
boot/power cycle and post-boot touch. Physical visual and post-boot touch acceptance
are owner-confirmed; no physical display photo was supplied, and no independently
measured numerical physical fidelity score is claimed.

P2.3 checkpoint: `f71fd96640f794cf00ff91bc860e358b02d2dd4a`. P2.4 retains version
0.1.0, C++17, IDF v6.1.1, LVGL 9.4.0, the accepted hardware settings and driver
pins. Build/flash/monitor inherited the corrected process-local environment with
`IDF_TOOLS_PATH=C:/Espressif`. The shared Drive Focus view/presenter and existing
typed simulator pipeline are used by desktop and hardware. One bounded scenario
recorder is shared; text storage was widened to satisfy the IDF formatter check
without changing displayed formats. P2.2/P2.3 profiles and recovery artifacts remain
preserved. No accepted source was edited during closeout.

| Check | Result and evidence |
|---|---|
| FW01 | PASS — accepted P2.3 checkpoint above |
| FW02 | PASS — actual installed UI/UX Pro Max CLI execution below |
| FW03 | PASS — accepted Drive Focus implementation and design preserved |
| FW04 | PASS — existing 800x480 layout reused; owner confirms physical landscape |
| FW05 | PASS — firmware build, image headers and partition checks |
| FW06 | PASS — captured physical startup; owner confirms display |
| FW07 | PASS — all ten original scenario signatures verified on P4 |
| FW08 | PASS — captured Normal/TIMEOUT/STALE and other data states; owner confirms presentation |
| FW09 | PASS — 16 captured press/release pairs; owner confirms post-boot touch; canvas remains display-only |
| FW10 | PASS — exact emulator preservation and explicit owner physical visual acceptance |
| FW11 | PASS — measured memory/timing below and owner-confirmed practical operation |
| FW12 | PASS — continuous runtime capture and owner-confirmed visual stability |
| FW13 | PASS — actual power cycle, captured restart/simulation and owner-confirmed post-boot operation |
| FW14 | PASS — 42 unique native tests passed; six affected UI cases rechecked after formatter fix |
| FW15 | PASS — approved offline integration scope; no connectivity or vehicle additions |

Skill: `.agents/skills/ui-ux-pro-max/SKILL.md` (no version declared), executed with
the accepted IDF Python, `-B scripts/search.py`, domain `ux`, `--full`, max results
2 or 3. Queries: `color contrast status text`, `empty status feedback`,
`frequent update performance`, then the permitted narrower retry `layout thrashing`.
Contrast and explicit state text guidance were retained. Off-topic form/web/lazy-load
advice was rejected; no verified LVGL-specific performance match or substitute stack
was claimed. The accepted design takes precedence over generic recommendations.

Authoritative reference: owner-accepted P1.7 RC1 800x480 LVGL implementation and
`docs/contracts/DRIVE_FOCUS_P4_RC1_DESIGN_CONTRACT.md`, reconciled with
`docs/reports/P1_7G_RC1_ACCEPTANCE_REPORT.md`. Three final Windows captures
(normal S03/18, timeout S05/9, stale S05/10) exactly match the frozen RGB565 frames
and source metadata. The documented region-weighted preservation rubric scores
100/100 with zero differing pixels; this is emulator preservation evidence only.
Side-by-side PNGs and method: `build-p24-evidence/*-comparison.png` and
`visual-comparison.json`. No nonuniform scaling or new dashboard controls.

Accepted firmware: `build-p24-rc1`, option `BRVD_DRIVE_FOCUS_FIRMWARE=ON`.

| Image | Offset | Bytes | SHA256 |
|---|---|---:|---|
| Bootloader | `0x2000` | 23232 | `296277AA50B5CFCE64DE95D29E4D86DA1E4E9B00C58A60CE5EE34B68278E4562` |
| Partition table | `0x8000` | 3072 | `7F00B6C042A89B15B0CAC534F82ED988CAF29278FF5700B0C511EB1B5BB7C820` |
| Application | `0x10000` | 881072 | `ACE2BC42C7C96221043BF3F53304C27C7CB7269BEE571162E8508194C4EF57BA` |

Owner-authorized flash verified all three images without rebuilding. Erase ranges:
`0x2000-0x7FFF`, `0x8000-0x8FFF`, `0x10000-0xE7FFF`. Partitions unchanged;
bootloader/app headroom 1344/167504 bytes. Revision limits remain 301-399;
flash DIO/80 MHz/16 MiB, PSRAM HEX/200 MHz/32 MiB, XIP disabled, USB Serial/JTAG.

Independently captured runtime: 380.84 seconds, 77 heartbeats, all ten scenarios,
554 presentations and 766 snapshot updates (212 unchanged updates skipped).
Free heaps stayed at internal 431612 and external 31247176 bytes; minima were
431080/31247176. LVGL free memory varied within 112172-112204 bytes; objects stayed
at 46. No failure markers, panic, watchdog or unexpected reboot were observed.
Maximum measured presentation was 55.018 ms; selected-snapshot-to-presentation
completion was 82.313 ms. These are software measurements, not photon/ECU latency.
The captured cold restart resumed Drive Focus, normal, timeout and stale states;
the parsed cold-boot evidence extended through 80 seconds with the same free heaps
and 46 objects. Post-boot touch is accepted from owner confirmation, not inferred
from that parsed capture, which contained no post-boot touch events.

Evidence remains ignored under `build-p24-evidence/`: build/test/skill logs,
`physical-runtime.log`, `physical-runtime-metrics.json`, `physical-cold-boot.log`
and the preserved final `physical-owner-closeout.log`. Accepted firmware and
P2.3/P2.2 recovery sets, flash metadata and factory backup remain intact. No recovery
was needed. Existing nonblocking limitations remain: Boya generic driver warning,
LCD ID `FF FF FF`, and accepted 34.29 MHz pixel-clock compensation.

Only missing documentation was completed at closeout; accepted implementation was
staged unchanged. No new build, flash, power cycle or regression run. The existing
monitor was closed without resetting the device, left running Drive Focus offline
simulation. Publication is authorized for `feature/p2-hardware-bringup` and checkpoint
`p2.4-rc1-accepted`; main remains unchanged. P2.5.1/P3 are not started. No outstanding
acceptance blockers; no GitHub Release is part of publication.

## P2.5.3 RC2 Bluetooth Device Manager verification — 2026-12-16

**P2.5.3 RC2 — VERIFIED ON ESP32-P4 (LIVE BLE DISCOVERY + SIMULATED CONNECTION UI).**
Drive Focus mounts a `Bluetooth` header button opening the 800x480 Bluetooth Device
Manager (`main/bluetooth_view.*`, `firmware/brvd_ble/device_manager.*`,
`firmware/brvd_ble/ble_manager.*`). Live 15-second BLE discovery runs on the
ESP32-C6 co-processor via ESP-Hosted SDIO (`third_party/esp_hosted`, 4-bit 40 MHz,
VHCI) and NimBLE, with `scan_start_pending` protecting reset/resync transitions.
All connection/pairing/timeout/retry actions remain bound to `SimulatedTransport`;
no real GATT connection, Vgate protocol, or OBD/ECU communication is implemented.

Pre-flash checks (2026-12-16): host `G6_ble_registry` (`G6-R01..G6-R09`,
`G6-R10.1..G6-R10.8`) **1/1 PASS**; desktop `P253_device_manager` (`BM01-BM10`,
800x480 RGB565) **1/1 PASS**. Hardware safety settings in `build-p253-rc2/sdkconfig`
preserve `esp32p4`, revision `301-399`, flash DIO/80 MHz/16 MB, PSRAM HEX/200 MHz,
no XIP, USB Serial/JTAG, and custom 2 MiB factory partition (`config/partitions.p252.csv`).
Factory backup `ESP32-P4_Factory_16MB_20261214-113513.bin` was re-verified intact
(16,777,216 bytes, accepted SHA256).

Flashed firmware (`build-p253-rc2`, `BRVD_DRIVE_FOCUS_FIRMWARE=ON`) on owner-authorized
`COM6` (ESP32-P4 rev `v3.2`, MAC `80:f1:b2:d8:14:28`), hash-verified by `esptool v5.7.0`:

| Image | Offset | Bytes | SHA256 |
|---|---|---:|---|
| Bootloader | `0x2000` | 23,232 | `18B50D896AE560DC80D6F135EC22A0A86ED42567942401EDC23F77215E70085E` |
| Partition table | `0x8000` | 3,072 | `5E71C3C890E04714DAA03B21A0D23953A2DADF9FDF15EEC02B886F7B6E9F8C81` |
| Application | `0x10000` | 1,330,128 | `E05E13873EE7F2846F86623F5FECB47707B4A8CFF7964D4BF3601F3884F19688` |

Application headroom: 767,024 bytes (~36.6%) in the 2 MiB `factory` partition; erase
ranges `0x2000-0x7FFF`, `0x8000-0x8FFF`, `0x10000-0x154FFF`.

Observed physical runtime (`build-p253-rc2/p253-rc2-ble-scan.log`,
`p253-rc2-physical-scan.log`, `p253-rc2-boot-and-ble-scan.log`, ignored):
- Clean boot: 400 MHz CPU, 32 MiB HEX PSRAM (`SPI SRAM memory test OK`), ST7701 +
  GT911 `0x5d`, `esp32c6` SDIO/VHCI transport, `NVS_INIT PASS`, `NIMBLE_INIT PASS`,
  `NIMBLE_SYNC PASS`, `SCAN_START PASS duration_ms=15000`, `SCAN_COMPLETE reason=0
  devices=6 reports=9 overflow=0` (`BLE_DISCOVERY PASS`, `BLE_SCAN_IDLE`).
- Continuous observation through 170 s uptime (`touches=17/17`), steady free heap
  (`heap_I=332512`, `min_I=325552`, `heap_E=31245976`, `lvgl_free=105144-105544`,
  `objects=47`), `max_present` ~55.2 ms, `max_latency` ~78.1 ms; no panic, watchdog,
  or unexpected reset.
- Owner confirmed on physical screen: Bluetooth Device Manager displays and works
  with Scan/Rescan, pagination (`Previous`/`Next`), and `Use simulator` mode.

Limitations and unverified items: no Vgate adapter was powered in range during this
capture (all 6 observed BLE devices were unnamed random-address peers); Vgate
discovery/UUID profile, real GATT connections, P2.5.3 cold-boot cycle, and vehicle
OBD/ECU communication remain unverified. Log startup banners in `drive_focus_main.cpp`
and `ble_manager.cpp` still print `P2.5.3 RC1` (cosmetic only). Existing nonblocking
hardware notices (Boya generic flash driver, LCD ID `FF FF FF`, 34.29 MHz pixel-clock
compensation) remain unchanged.

## P2.6 BLE GATT, ELM327 `ATH1`, PID `0167` & Live Drive Focus acceptance — 2026-12-16

**P2.6 — ACCEPTED ON ESP32-P4 + HONDA BR-V (STATIONARY LIVE MODE `01`).**
Branch `feature/p2-6-gatt-elm327` (`06174c8`..`d9cb902`) implements read-only BLE
GATT client support for the Vgate iCar Pro v2.3 (`IOS-Vlink`, service `0x18F0`,
RX Notify `0x2AF0` + CCCD `0x2902`, TX Write `0x2AF1`), fixed internal ELM327
`ATH1` initialization (`ATZ`..`0100`..`ATDPN`), multi-ECU CAN header filtering
(`HeaderMode::CanHeaders`, 29-bit `18DAF1xx` and 11-bit `7E8`–`7EF`), SAE J1979
PID `0167` coolant decoding (`ECT1 = B - 40`, requiring `(A & 0x01) != 0`),
`Source::Live` telemetry, `BleObdTransport` + `LivePoller`, and live Drive Focus
rendering (`ui/drive_focus/view.cpp`, `main/drive_focus_main.cpp`). Contracts
updated: `docs/contracts/P2_6_GATT_ELM327_CONTRACT.md`, `ELM327_PARSER_CONTRACT.md`,
`OBD_REQUEST_ALLOWLIST.md`, `PID_DECODER_CONTRACT.md`, `TELEMETRY_CONTRACT.md`,
and `VEHICLE_SAFETY_CONTRACT.md`.

Safety and isolation preserved:
- Strictly read-only: fixed internal ELM327 init sequence plus 7 allowlisted Mode
  `01` PIDs (`0100`, `0105`, `010C`, `010D`, `0111`, `0142`, `0167`) enforced at
  both `Application::request()` and `BleObdTransport::submit()`. No DTC clear
  (`04`), ECU writes, or arbitrary AT console.
- Hardware profile preserved in `build-p26a/sdkconfig`: `esp32p4`, revision
  `301-399`, flash DIO/80 MHz/16 MB, PSRAM HEX/200 MHz, XIP disabled, custom
  2 MiB `factory` partition (`config/partitions.p252.csv`).
- Drive Focus preserves the 46-object LVGL layout (`SIMULATED` on boot and in
  `Use simulator` mode; updates existing badges in place to `LIVE OBD` / `OBD LIVE`
  / `LIVE CONNECTED` / `AUXILIARY LIVE OBD / TRIP NOT IMPLEMENTED`).

Observed verification evidence:
- **Host C++17 tests (2026-12-16, commit `d9cb902`):** **29/29 PASS** (`0.17s`,
  zero compiler warnings), including `G6_ble_registry`, `G7_ble_gatt`
  (`G7-R01`..`G7-R12`: Honda BR-V 29-bit CAN 3-ECU `0100`, `0167` auto-selection,
  10s `ATSP0` `0100` search timeout, read-only allowlist rejection, `NO DATA`
  2000 ms IG-OFF backoff, ECU recovery, BLE disconnect to `Unavailable`, and
  `Use simulator` isolation), `can_headers`, `decoder` (`0167` vectors),
  `validity` (`Source::Live` + `0167`), and all historical `S01`–`S10` +
  `determinism` signatures unchanged. `ui/drive_focus/presenter.cpp` compiled
  cleanly under `-std=c++17 -Wall -Wextra -Werror`.
- **ESP32-P4 build & bench capture (`build-p26a`, ESP-IDF 6.1.1, `COM6`):**
  Clean RISC-V build (`brvd.bin` ~36% free in 2 MiB `factory` partition); 361 s
  bench run (`touches=28/28`) verified `BLE_DISCOVERY PASS`, 3 consecutive live
  GATT connect + MTU 256 exchange + `0x18F0` lookup + clean terminate cycles
  (`reason=534`) with steady heap (`heap_I=332092`, `heap_E=31245976`,
  `lvgl_free=105132`, `objects=47`) and zero panics or resets.
- **Physical Honda BR-V stationary live test (2026-12-16, commit `d9cb902`,
  owner-captured screen photo):** Connected to Vgate iCar Pro v2.3 (`IOS-Vlink`,
  `D2:E0:2F:8D:56:06`, `BLE_ADDR_RANDOM`). Extending `0100\r` timeout from
  `3500 ms` to `10000 ms` (`c26f8f8`) resolved first-pass `ATSP0` search timeout
  (`ERR: Timeout ELM step 7`). Drive Focus displayed `LIVE OBD`, `OBD LIVE`,
  `LIVE CONNECTED`, `AUXILIARY LIVE OBD / TRIP NOT IMPLEMENTED`, and all 5/5
  gauges `VALID` simultaneously: `ENGINE = 749 RPM`, `SPEED = 0 km/h`,
  `COOLANT = 86 °C` (auto-selected PID `0167` from ECM `18DAF110`),
  `THROTTLE = 15 %`, `ECU VOLTAGE = 14.4 V`; `TRIP = -- / NOT IMPLEMENTED`.

Limitations and remaining unverified items:
- Physical IG-OFF / Vgate unplug live disconnect transition (`--` /
  `LIVE DISCONNECTED` within `<= 3s`) is verified in host test `G7-R12` but not
  yet captured on the vehicle.
- Windows SDL2 desktop regression (`P253_device_manager`, `ui_tests`) was not
  re-run after P2.6B (46-object layout and `SIMULATED` markers are preserved by
  construction and host checks).
- Long-duration road endurance, NVS auto-reconnect, and Trip distance remain
  out of scope for P2.6 (deferred to P2.7+ with owner authorization). BRVD
  remains strictly supplementary to the vehicle's original instrument cluster.
