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
