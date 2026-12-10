# Project structure

`main` is the ESP-IDF entry point. Root CMake reads `VERSION` into the supported
ESP-IDF `PROJECT_VER` metadata. `sdkconfig.defaults` is the tracked compile-only
profile. Generated configuration and `build-p4` are ignored.

P1.4 introduces meaningful components under `components`: core domain, platform
clock, board metadata, OBD boundary, telemetry, simulator and application.
P1.5 completes the parser and deterministic scenarios. Host tests use actual
portable sources through a separate CMake project at `tests/host` and `build-host`.
Contracts and stage reports live in `docs`. No empty component implementations
are introduced merely to satisfy a directory listing.

ESP32-S3 is superseded by ESP32-P4/C6 RC2. Existing external sandboxes and vendor
SDK are separate from this repository and are never cleaned by project builds.
