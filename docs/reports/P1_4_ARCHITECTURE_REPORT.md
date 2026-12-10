# P1.4 Modular C++17 Architecture

**G2 PASS** after the documented fixes, final cross-build and smoke rerun. Foundation checkpoint:
`21acdd5e0d25a0a4b4c61cd78100adfbe7fe1ab1`. Feature branch unchanged.

Seven components now have concrete responsibilities, with the acyclic graph
and ownership documented in COMPONENT_ARCHITECTURE.md. app_main is a thin
entry point. No physical communications, rendering or ESP32-S3 application code.
The board descriptor explicitly marks all expected attributes unverified.

Native configure command:
`cmake -S tests/host -B build-host -G Ninja -DCMAKE_CXX_COMPILER=D:/msys64/ucrt64/bin/g++.exe -DCMAKE_EXPORT_COMPILE_COMMANDS=ON`.
CXX-only project: no C compiler is selected or required. Process PATH prepends
UCRT64. Configure exit 0; compiler GNU 16.2.0. `cmake --build build-host` exit 0;
`ctest --test-dir build-host --output-on-failure` exit 0: 4 executed, 4 passed,
0 failed, 0 skipped. Cases: version_board, lifecycle, clock, transport. Tests
compile actual portable sources with required C++17, not duplicated algorithms.
The lifecycle case was extended afterward to check application initialization
failure through a rejecting test transport; final rerun is required.

SDK composition owns its objects on one task, yields every 100 ms, and shuts
down on error. No app-managed task or dynamic production queue is introduced.
No global exception/RTTI enablement or SDK standard downgrade. P1.5 will complete
parsing, decoding, telemetry freshness and deterministic scenarios; no decoded
data or scenario pass is claimed at P1.4.

First cross-build `idf.py -B build-p4 build` exited 2: IDF rejected
build-p4/esp-idf/brvd_core/generated as an include directory before it existed
(component.cmake:321, brvd_core/CMakeLists.txt:1). Fixed component registration to
register existing source includes, generate the version header, then add its
generated include path to the target. This is a project CMake defect fix; SDK
was not modified. Acceptance requires a successful cross-build retry.

The next cross-build exited 2 during SDK-facing compilation: ESP-IDF RISC-V
CSR macros in riscv/csr.h use GNU statement expressions, diagnosed as
`ISO C++ forbids braced-groups within expressions [-Werror=pedantic]` when our
extra -pedantic met SDK -Werror. Build helper now applies -pedantic to portable
targets (including all portable production sources on host), not SDK-facing
app/platform adapter targets. All application targets still require -std=c++17;
SDK -Werror remains enabled, no SDK files are changed, and no mandatory probe
or acceptance test is removed. This corrects diagnostic scope at the SDK
boundary; another successful build is required.

The subsequent build exited 2 on the required __cplusplus assertion. Actual
commands contained CMake's -std=c++17 before IDF's later -std=gnu++26, giving
__cplusplus=202400. This caught an effective-standard mismatch that target
CXX_STANDARD alone did not prevent. Added a final private -std=c++17 option to
each application-owned target, including main, while retaining the assertion.
SDK components keep their own newer dialect. This is not counted as PASS until
the actual cross-build and effective command audit succeed.

Final cross-build exited 0 (ARCHITECTURE_CXX17_BUILD_EXIT=0): all seven BRVD
components plus main compiled; required __cplusplus==201703L assertions passed.
brvd.bin is 169728 bytes (0x29700), partition 1048576 bytes with 878848 remaining.
Bootloader remains 23104 bytes, 1472 bytes (6%) spare. SDK notices remain as in
P1.3; no hardware operation is implied. Final native rebuild/test exited 0:
4 executed, 4 passed, 0 failed, 0 skipped, including initialization failure.
Native compile-command audit found seven entries with effective final
-std=c++17; CTest reports 4.0.3. Required source-owned target flags and the
unchanged SDK dialect are checked before the stage checkpoint commit.

The three failed cross-build invocations above are retained as resolved project
build defects, not hidden or counted as successful runs. No acceptance criterion
was removed. Parser/decoder/scenarios and full regression remain NOT RUN.
