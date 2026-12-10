# Component architecture

`brvd_core` provides shared enums, monotonic milliseconds, lifecycle transitions
and version access. It depends only on C++17. `brvd_board` depends on core and
returns immutable expected metadata; it initializes no hardware. `brvd_platform`
provides portable clock/log interfaces and FakeClock; its separate esp_clock.cpp
adapts ESP-IDF esp_timer. `brvd_obd` depends on core and defines the bounded
transport boundary and exact request selector. `brvd_telemetry` depends on core
and OBD's decoded-data contract and owns typed snapshots, initially unavailable.
`brvd_simulator` depends on OBD
and clock interfaces and implements only synthetic responses. `brvd_app` depends
on these boundaries and owns orchestration. There is no reverse dependency.

main calls run_firmware; firmware.cpp is the SDK composition layer (ESP logging,
FreeRTOS yielding, object construction), isolated from portable application.cpp.
No SDK headers enter portable code. Native tests compile the same core, board,
request, telemetry, simulator and application source files, excluding only SDK
adapters. Components are static libraries; no cyclic component dependencies.

`config/cpp17.cmake` sets each application-owned library to required C++17,
without extensions. core.hpp asserts __cplusplus == 201703L. SDK libraries keep
their own standard. The host uses -fno-exceptions/-fno-rtti; application APIs
return Status and are noexcept. SDK exception/RTTI settings stay disabled.
VERSION configures the same generated version header and firmware metadata.
An explicit final private -std=c++17 also overrides IDF's later default option
on BRVD targets only; CXX_STANDARD alone was insufficient in this SDK version.
Portable targets use -pedantic. SDK-facing app/platform adapters use -Wall and
-Wextra without -pedantic because SDK RISC-V headers intentionally use GNU
statement expressions; SDK -Werror is retained. The portable application.cpp
is independently compiled with -pedantic in the native production library.

There is one application instance with stack-owned clock, simulator and logger
outliving it. Application holds borrowed references; it owns lifecycle/telemetry.
Transport has one transaction and bounded ResponseChunk (256 bytes), no queue.
No dynamic production allocation, hidden mutable globals or second task is used.
The board descriptor is immutable. All operations are synchronous on one caller
thread; there is no concurrent access contract. Shutdown cancels pending work and
marks signals unavailable. P1.5 completes parser/decoder, independent freshness
and portable scenario orchestration in brvd_app/scenarios.cpp; simulator does
not depend back on app, so the dependency graph remains acyclic.
