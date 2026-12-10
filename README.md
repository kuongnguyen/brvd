# BR-V Smart Dashboard (BRVD)

ESP32-P4/C6 RC2 foundation for an independent auxiliary Honda BR-V display.
The original ESP32-S3 baseline is superseded. This repository implements only
offline synthetic diagnostics; it never replaces the original instrument cluster.

`VERSION` is the sole application version authority. Development uses ESP-IDF
6.1.1, RISC-V GCC 15.2.0 and Windows MSYS2 UCRT64 GCC 16.2.0.

Work is authorized through P1.6 only. No physical communication, flashing,
remote publication, LVGL, display/touch drivers or hosted BLE integration.
Hardware capacities, controllers and interoperability remain unverified.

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
