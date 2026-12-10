# P1.7F / U5 visual and runtime regression

U5 PASS, 2026-12-10. Final tested source checkpoint:
`c7077fe50f6e476b6cb01e21fbef5c67d1e84a5d` on
`feature/p1-7-drive-focus-p4-emulator`, version 0.1.0.
Owner visual acceptance remains pending; no fidelity score is assigned.
All evidence paths below are relative to the repository root. Generated evidence
is preserved in ignored `build-desktop-p17-evidence/`, separate from accepted U0
and P1.6 builds. No AI imagery or replacement rasterizer is used.

## Actual execution and counts

Commands below ran with process-local UCRT64 PATH and, for headless tests,
`SDL_VIDEODRIVER=dummy`. Windows tests explicitly required the windows driver.
Python commands used the accepted existing interpreter
`C:/Espressif/tools/python/v6.1.1/venv/Scripts/python.exe -B`.
Native CMake used explicit `D:/msys64/ucrt64/bin/gcc.exe` and `g++.exe`,
Release, Ninja, application C++17; LVGL uses its upstream C standard.

| Execution | Actual result | Evidence |
|---|---|---|
| `cmake --build build-desktop-p17 --parallel 4` | exit 0 | U5-build.log |
| `ctest --test-dir build-desktop-p17 --output-on-failure --output-junit ../build-desktop-p17-evidence/U5-tests.xml` | exit 0, 41/41, 12.13 s | U5-tests.log/xml |
| `tools/p17-clean-checks.ps1 -Action Desktop` | fresh configure/build/test exit 0; 41/41, 14.21 s | U5-clean-Desktop.log, U5-clean-desktop.xml |
| same helper `-Action Native` | fresh foundation configure/build/test exit 0; 25/25, 0.75 s; runner 10/10 | U5-clean-Native.log; build-host-p17-final/regression.xml |
| same helper `-Action P4Target`, then P4Clean, P4Build, P4Size | each exit 0 | U5-clean-P4*.log |
| `tools/audit-p17-foundation.ps1 -FirmwareBuild build-p4-p17-final -NativeBuild build-host-p17-final` | exit 0, Audit PASS on final source checkpoint | U6-source-foundation-audit.log |
| `tools/p17-verify-deps.py` | exit 0, all regular files match pinned archives | U5-dependency-integrity.log, dependency-source-integrity.json |
| `tools/p17-verify-evidence.py` | exit 0, capture/state/hash/count checks PASS | U5-evidence-verification.json |
| primary executable `--captures build-desktop-p17-evidence/rc1-captures` | exit 0, 105 actual LVGL frames | U6-frozen-captures.log |
| `tools/p17-captures.py build-desktop-p17-evidence/rc1-captures` | exit 0, 105 PNGs and manifest | rc1-captures/capture-manifest.json |
| final artifact verification | exit 0; 105 hashes/sizes/PNGs match, zero pixel changes from prior pipeline set | U6-frozen-evidence-verification.json; u6-final-evidence.py |

The 41 registered desktop-build cases comprise the original 25 unchanged cases
plus 16 additions: 3 U2 shell, 4 U3 shared-view, 4 U4 integration, 5 U5 regression.
The separate clean foundation run repeats those same 25; it is not 25 new cases.
The standalone ten-scenario runner repeats scenario coverage and is not ten
additional registered tests. No failures or skipped cases in either fresh suite.
Original `tests/host` files and assertions are unchanged.

## UI01–UI14 coverage

These are contract checks, not a claim of fourteen separately registered tests.

| Check | Executed evidence and result |
|---|---|
| UI01 | U2_SHELL_RGB565_A/B, final capture validator and runtime flush checks: 800 x 480, stride 1600, 768000 bytes, RGB565 LE. PNG IHDR 800 x 480. PASS. |
| UI02 | U3_format/bounds plus actual text metrics and pairwise label rectangles; all 105 scenario frames checked. Native 1x PNG inspection includes 0/255, RPM 16384, coolant -40/215, throttle 100, voltage 65.5 and unavailable states. PASS. |
| UI03 | U5_normal and U4_pipeline compare S01–S04 decoded typed snapshots with display strings/units; valid zero differs from missing. PASS. |
| UI04 | U4_timeout and U5_faults: speed valid at 1999 ms, stale/-- at 2000; fresh RPM 800 remains visible. PASS. |
| UI05 | U4_recovery and U5_faults: disconnect/reconnect suppress retained numbers, partial speed then RPM recovery stays independent. PASS. |
| UI06 | U5_faults plus original malformed/allowlist/decoder tests: S08 invalid retained 42 hidden; fresh 43 restores; S09 unsupported hidden. Original parser unchanged. PASS. |
| UI07 | U3_format/bounds and actual S10 min/max captures: unclamped truthful numbers, only sweep saturates. No warning bands/thresholds. PASS. |
| UI08 | U4_controls: select/pause/resume/restart/step freeze/reset fake time and prevent cross-scenario values. Owner-assisted Windows keyboard verification recorded below. PASS. |
| UI09 | U5_source checks every one of 105 snapshots; SIMULATED / BLE OFF / OBD MOCK, Trip -- km. No fabricated identity/clock/trip/live transport. PASS. |
| UI10 | U5_determinism and U2_SHELL_DETERMINISTIC: repeated RGB565 bytes equal. Final Windows/headless S03 step18: zero differing pixels. 105 frozen exports also equal prior pipeline exports. PASS; equality is reproducibility, not independent design approval. |
| UI11 | U3_reuse: 1000 updates, 46 objects and LVGL free heap unchanged. U5_lifecycle: 20 fresh Host/View lifecycles across all 105 snapshots, heap integrity PASS, 494008 bytes free after creation each cycle. Orderly Windows shutdown demonstrated. PASS within measured scope. |
| UI12 | Dynamic Windows 10-second benchmark 2401 samples; verified 600002 ms Windows runtime with exit 0, stable observed LVGL heap and bounded sampled process memory. Details below. PASS. |
| UI13 | Independent clean native desktop configure/build/41 tests, clean binary actual Windows launch/shutdown exit 0; documented Run.ps1 tested exit 0. U5-clean-windows.log and U5-launch-script.log. PASS. |
| UI14 | Fresh 25/25 foundation tests, 10/10 scenarios/signatures, clean ESP32-P4 build/size/readelf and applicable R01–R20 audit PASS. Baseline branches/reports retained; firmware inputs exclude LVGL/SDL/UI/physical transport. PASS. |

## Frozen screenshots and state provenance

The final review set is `build-desktop-p17-evidence/rc1-captures/`:
105 raw RGB565, 105 PNGs, 105 typed snapshot JSON sidecars and one manifest.
`capture-manifest.json` includes scenario, recorded step/event, original fake time,
source value/timestamp/validity/history/status, formatted strings, 800 x 480,
stride/byte count, raw/PNG SHA-256, LVGL version/upstream commit, source commit
and capture-executable SHA-256. Its SHA-256 is
`9d1ef7c7c0f5d2454a4aa8b5affd60ebbf050ccd05249a92565d07717d4e08dc`.
The PNG exporter expands the actual little-endian RGB565 channels, with no UI
redrawing. This is independent of Windows window scaling.

Minimum review images below are `.png` basenames in that directory. Display
columns are speed km/h, RPM, coolant degrees C, throttle %, ECU voltage V.
Values come from real pipeline snapshots; `--` is deliberately unavailable.

| Image | Fake ms | Display values | State |
|---|---:|---|---|
| S01_09_0111 | 200 | 10 / 1500 / -- / 4 / -- | Urban; unrequested signals unavailable |
| S02_06_0142 | 0 | 0 / 800 / 85 / 0 / 14.0 | Idle |
| S03_18_0142 | 600 | 100 / 2500 / 85 / 50 / 14.0 | Highway |
| S04_06_0142 | 0 | 0 / 0 / 0 / 0 / 0.0 | Valid zero |
| S05_09_freshness_1999 | 1999 | 0 / 800 / 85 / 0 / 14.0 | Speed still valid, TIMEOUT status |
| S05_10_freshness_2000 | 2000 | -- / 800 / -- / -- / -- | Independent stale signals; RPM current |
| S06_07_disconnect | 0 | -- / -- / -- / -- / -- | Disconnected |
| S07_08_reconnect | 0 | -- / -- / -- / -- / -- | Reconnected without current readings |
| S07_09_010D | 0 | 0 / -- / -- / -- / -- | Partial speed recovery |
| S07_10_010C | 0 | 0 / 800 / -- / -- / -- | Speed/RPM restored |
| S08_02_010D | 0 | -- / -- / -- / -- / -- | Malformed |
| S08_07_010D | 501 | 43 / -- / -- / -- / -- | Recovered valid speed |
| S09_04_010D | 0 | -- / -- / -- / -- / -- | Unsupported |
| S10_06_0142 | 0 | 0 / 0 / -40 / 0 / 0.0 | Mathematical minimum |
| S10_12_0142 | 0 | 255 / 16384 / 215 / 100 / 65.5 | Mathematical maximum |

All fifteen required native-resolution states were inspected. Final highway,
stale and maximum images were inspected again after freezing; all 105 raw frames
match the prior inspected pipeline set with zero differing pixels. The separate
U3 synthetic presenter boundary fixtures remain identified as unit fixtures,
not simulator evidence. The final Windows/headless highway framebuffer hash is
`839e6c0cdac48283134ae2d81e84afd4145c5e67efb91223471e4179113df241`.
RC0 is a different-resolution design reference; no pixel-equality or owner
fidelity score is inferred from these reproducibility checks.

## Windows interaction and continuous runtime

Desktop automation observation was unavailable: the computer-use trusted Node
helper exited unexpectedly, including after reset. The authorized owner-assisted
procedure was used. Owner previously confirmed clear display and Escape closure.
For the integrated application the owner explicitly reported:
“Các thao tác hoạt động, hiển thị rõ”. This verifies observed GUI usability and
interaction; final visual scoring remains reserved for separate owner review.

`U5-runtime-stdout.log` records actual keyboard events for S02 selection, Space
pause, N step, R restart, 0/S10 selection, C capture, and Space pause/resume.
These agree with the control tests. The window title carries desktop controls
outside the logical instrument canvas. SIMULATED and BLE OFF stay inside it.

The first 600007 ms run completed with constant LVGL heap, but the PowerShell
harness read a null ExitCode after process exit. It is retained as evidence,
not used to establish native exit success. The corrected harness caches the
process handle before polling and rejects null exit codes. Success and deliberate
invalid-argument probes verified native exit 0 and exit 2 respectively.

`tools/p17-runtime-smoke.ps1 -RunLabel verified` then ran a second complete
Windows scenario-cycling smoke test, with no early closure:

| Metric | Actual result |
|---|---:|
| Native duration | 600002 ms |
| Harness wall duration | 601.13558 s |
| Native exit code | 0 |
| stderr bytes | 0 |
| Loop ticks / completed dirty flush frames | 1186 / 862 |
| LVGL free heap initial / final | 494008 / 494008 bytes |
| Fixed objects | 46 |
| Process memory observations | 21 |
| Warm (>=60 s) working set min / max | 23687168 / 23859200 bytes |
| Warm private bytes min / max | 9076736 / 9261056 bytes |
| Last working set / private bytes / handles | 23822336 / 9076736 / 212 |

Evidence: `U5-runtime-verified-stdout.log`, `-stderr.log`, `-memory.csv`,
`-result.json`. Result records exact executable hash and native exit code.
No crash/runtime error or obvious unbounded growth was observed during this
interval. This is limited allocator/process sampling, not a claim of leak-free
operation. Scenario playback is one recorded step per 500 ms; LVGL draws dirty
changes only. The runtime flush count is not the dynamic benchmark FPS.

## Measured desktop performance

Machine: Intel Core i5-1345U (13th generation, 10 cores/12 logical processors),
Windows 11 Pro 10.0.26300, visible RAM 16454352 KiB. Release UCRT64 GCC 16.2.0,
LVGL 9.4.0 official SDL2 software/windows driver, one owner thread, 800 x 480
RGB565. Command, with SDL_VIDEODRIVER cleared process-locally:

```powershell
./build-desktop-p17/brvd_desktop.exe --scenario S03 --step 18 --capture build-desktop-p17-evidence/benchmark-initial --benchmark-seconds 10 --metrics build-desktop-p17-evidence/benchmark-windows.json --require-driver windows
```

Actual exit 0; 10000 ms, 2401 samples, **240.1 render/present-call frames/s**.
Representative actual pipeline snapshots advance while full redraw is forced;
this is not an idle loop. Capture copy and layout validation remain enabled.

| Duration | Median us | p95 us |
|---|---:|---:|
| Update + render + flush | 3397.0 | 5707.9 |
| Flush/present call | 2972.7 | 5043.3 |
| RGB565 capture copy | 51.3 | 107.6 |

The >=20 desktop FPS target passes. Timing includes software rendering,
synchronous SDL flush, framebuffer copy and validation; occasional scenario
regeneration is part of the workload. Nested timing categories are not additive.
Monitor scanout/VSync was not measured. This throughput is not physical monitor
refresh, end-to-end ECU latency or ESP32-P4 FPS. Evidence: U5-benchmark.log and
benchmark-windows.json.

## Resource and firmware regression

Desktop configured budget: one 768000-byte direct display buffer, one separate
768000-byte host capture array (1500 KiB combined), 512 KiB LVGL heap, fixed 46
objects. Host capture is desktop-only overhead. BRVD Numeric 120 generated from
pinned licensed Montserrat48 uses a 27643-byte 4bpp bitmap, line height 130 and
maximum three-digit advance 240.94 px. Bundled secondary Montserrat fonts remain
licensed locally; no downloaded font. Other SDL/OS/C++ allocations are represented
by measured process samples, not inferred from LVGL free heap alone. P4 memory
placement, DMA and display buffers remain unverified.

Clean P4 set-target/fullclean/build/size all exited 0 in a distinct
`build-p4-p17-final`. ELF/readelf: 32-bit little-endian RISC-V, entry 0x4ff20aa0.
Audit verifies 39 tracked build inputs, seven-component acyclic graph, nine shared
portable sources, 12 host and 12 firmware compilation units using C++17,
unchanged original test inventory, all ten scenario signatures and applicable
R01–R20 foundation checks. The complete standalone trace equals accepted P1.6
after CRLF normalization. No UI/SDL/LVGL or physical transport enters firmware.

| Artifact/resource | Actual size/result |
|---|---:|
| Application .bin | 179376 bytes |
| ELF / map | 4880984 / 3427670 bytes |
| Bootloader / partition table | 23104 / 3072 bytes |
| Factory partition / remaining | 1048576 / 869200 bytes |
| Bootloader capacity / remaining | 24576 / 1472 bytes (5.99%) |
| Reported flash sections / DIRAM | 120194 / 64750 bytes |
| Reported HP core RAM / LP RAM | 618 / 24 bytes |
| Reported unpadded image | 179030 bytes |

Sizes remain consistent with P1.6; artifact hashes differ across builds because
of build metadata/configuration context. No binary equality claim. Exact hashes
and sdkconfig are recorded in U6-source-foundation-audit.log (sdkconfig hash
F2FA5DBAE59FBBF95689598AADF0DD0022E70FA7F25C69E24F525CB9DD8BB691).
KI-005 remains: `WARNING: cannot assign memory region sram_seg to chip memory type`;
static category totals are qualified and do not establish runtime/PSRAM use.
KI-006 remains: limited bootloader headroom. Both accepted qualifications are
retained; neither is concealed as a new full hardware acceptance.

## Dependency/scope verification and disposition

LVGL 9.4.0 and SDL2 2.32.10 remain pinned in desktop/dependencies.lock.json.
Final integrity check matches 4626 LVGL and 1757 SDL regular source files to
archives; two explicitly recorded Android symlink aliases are omitted, with no
other source changes/reparse points. Original archives, U0 SHA manifests and
license notices are preserved. No additional dependency/toolchain installation.
Local skill evidence and all prior accepted reports remain preserved.

Only two foundation files differ, adding the nullable typed scenario observer;
original checks/hash statements and domain semantics remain. Remote acceptance
is preserved exactly under the recovery addendum, with no remote contact or
publication. Main/foundation refs and original report hashes are unchanged.

U5 passes all mandatory technical checks. Generated speed digits have visible
resampling softness from the documented bitmap derivative; acceptability is an
owner typography decision, not scored here. Full owner visual review and all
physical hardware validation remain pending at U6.
