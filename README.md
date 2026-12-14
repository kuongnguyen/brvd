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

Physical hardware remains unverified, including ESP32-P4 runtime, display and
touch, adapter and vehicle interoperability, and on-device performance and
stability. Physical communication, flashing, display and touch drivers,
hosted BLE integration, and remote publication remain outside the accepted scope.

See `docs/reports/P1_PREFLIGHT_REPORT.md` for preserved G0 recovery evidence.

With the accepted ESP-IDF environment activated, run each command separately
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
