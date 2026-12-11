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
