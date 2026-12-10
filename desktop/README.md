# BRVD native LVGL desktop

Windows x64, accepted UCRT64 GCC/G++ 16.2.0, CMake/CTest 4.0.3, Ninja 1.12.1.
Version 0.1.0. Genuine LVGL 9.4.0 + SDL2 2.32.10 software rendering.
Dependency pins/licenses are in dependencies.lock.json and licenses/. Sources
remain isolated in ignored ../build-p17-deps/src; archives and SHA-256 retained.
No system installation, MSVC binary mixing, network fetch or IDF component use.

From repository root in PowerShell:

```powershell
$env:PATH='D:/msys64/ucrt64/bin;'+$env:PATH
cmake -S desktop -B build-desktop-p17 -G Ninja -DCMAKE_C_COMPILER=D:/msys64/ucrt64/bin/gcc.exe -DCMAKE_CXX_COMPILER=D:/msys64/ucrt64/bin/g++.exe -DCMAKE_BUILD_TYPE=Release
cmake --build build-desktop-p17 --parallel 4
ctest --test-dir build-desktop-p17 --output-on-failure
& ./desktop/Run.ps1
```

Run.ps1 supplies runtime PATH process-locally and clears the dummy-driver override.
Required existing non-system runtime DLLs: libgcc_s_seh-1.dll, libstdc++-6.dll,
transitive libwinpthread-1.dll in D:/msys64/ucrt64/bin. SDL2 is static; other
imports are Windows/UCRT system DLLs. U0 report contains exact hashes/versions.
Offline rebuild consumes approved cached sources, no automatic download path.

U2 shell: Escape or X closes orderly; fixed logical 800×480 RGB565. CLI
--capture <prefix> writes actual completed framebuffer to .rgb565 and binary
lossless .ppm. --auto-exit-ms <n> supports bounded tests; --require-driver
windows or dummy asserts the backend. Headless uses process-only
SDL_VIDEODRIVER=dummy with the same LVGL view and official SDL driver.
The retained brvd_shell executable is the U2 shell; brvd_initial_view is the U3
empty-state probe. brvd_desktop is the shared dashboard connected to actual
P1.5 typed scenario snapshots. No flashing or physical vehicle transport.

## Simulator controls and captures

1–9 select S01–S09; 0 selects S10. Space toggles play/pause, R restarts the
current scenario, N pauses and advances one recorded pipeline snapshot, C saves
current RGB565 plus full snapshot JSON; Escape/X closes. Scenario/step/play
state and shortcuts appear in the Windows title, outside the 800×480 canvas.
Source labels inside the canvas always remain SIMULATED / BLE OFF / OBD MOCK.

Each select/restart invokes the original scenario pipeline through an optional
typed observer, bounded to 64 snapshots (actual maximum measured 19). The
desktop replays those parser/decoder/telemetry results at 500ms per recorded
step. This is presentation time, not ECU polling. Fake time is each original
snapshot's monotonic timestamp; pause freezes the selected simulation instant,
with no wall-clock aging or interpolation. Switching/restarting resets to the
new actual initial snapshot. Original assertions/check counts/signatures stay
unchanged. No trace-text parsing or independent simulator is used.

```powershell
& ./desktop/Run.ps1 -EmulatorArgs @('--scenario','S03','--step','18')
# Offline all-frame capture using the same LVGL view:
$env:SDL_VIDEODRIVER='dummy'
./build-desktop-p17/brvd_desktop.exe --captures build-desktop-p17-evidence/pipeline-captures
& 'C:/Espressif/tools/python/v6.1.1/venv/Scripts/python.exe' -B tools/p17-captures.py build-desktop-p17-evidence/pipeline-captures
```

`capture-manifest.json` records per-frame scenario/step/fake time/events, exact
source values/validity/status/history, presentation strings, dimensions, RGB565
stride, file hashes and renderer pin. U3 fixture captures are separate from
actual pipeline captures. S01 intentionally leaves unrequested coolant/voltage
unavailable; S07 restores only speed/RPM. They must not be filled with RC0 values.
Trip remains -- km. ECU VOLTAGE is control-module voltage, not terminal voltage.

## Reproduce technical checks

```powershell
& ./tools/p17-clean-checks.ps1 -Action Native
& ./tools/p17-clean-checks.ps1 -Action Desktop
& ./tools/p17-clean-checks.ps1 -Action P4Target
& ./tools/p17-clean-checks.ps1 -Action P4Clean
& ./tools/p17-clean-checks.ps1 -Action P4Build
& ./tools/p17-clean-checks.ps1 -Action P4Size
# These commands preserve existing evidence and stop if their output paths exist.
# For a later run use separately reviewed/new build/log paths, never clean accepted builds.
& ./tools/audit-p17-foundation.ps1 -FirmwareBuild build-p4-p17-final -NativeBuild build-host-p17-final
& 'C:/Espressif/tools/python/v6.1.1/venv/Scripts/python.exe' -B tools/p17-verify-deps.py
& 'C:/Espressif/tools/python/v6.1.1/venv/Scripts/python.exe' -B tools/p17-verify-evidence.py
& ./tools/p17-runtime-smoke.ps1 -RunLabel new-review
```

The runtime check cycles all actual scenarios for 600 seconds and auto-closes.
Do not close it early; memory CSV and explicit native exit code are recorded.
Dynamic benchmark (actual Windows driver; no headless override):

```powershell
Remove-Item Env:SDL_VIDEODRIVER -ErrorAction SilentlyContinue
./build-desktop-p17/brvd_desktop.exe --scenario S03 --step 18 --capture build-desktop-p17/review-start --benchmark-seconds 10 --metrics build-desktop-p17/review-benchmark.json --require-driver windows
```

Benchmark forces full redraw while advancing actual pipeline snapshots and includes
framebuffer-copy/bounds-check overhead. FPS is render/present-call throughput,
not physical monitor refresh or P4 FPS. No VSync/monitor scanout measurement.
The primary accepted executable is build-desktop-p17/brvd_desktop.exe; independent
clean rebuild is build-desktop-p17-clean/brvd_desktop.exe. Runtime dependencies
remain the existing UCRT64 DLLs listed above. Final source/artifact hashes,
UI01–UI14 evidence, limitations and owner review checklist are in P1_7F/G reports.
