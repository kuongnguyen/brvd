# P1.7E / U4 actual simulator integration

U4 PASS. Only foundation changes: optional typed observer in scenarios.hpp/.cpp.
Original `run_scenario(id, ILogger*)` symbol/behavior remains; its implementation
delegates to the same orchestration with observer=null. New observed entry point
receives snapshots from the original Application/FakeClock/SimulatedObdTransport
and parser/decoder/Telemetry, before existing trace records. Initial, reconnect
and 1999ms samples are observer-only, without adding assertions or hash inputs.
All original statements/assertions and signature hash operations remain intact.
No parser/decoder/allowlist/freshness/transport/clock semantics were changed.

Desktop Frames collector is bounded to 64 typed snapshots; overflow fails.
Playback regenerates the real scenario at select/restart and presents its
captured typed snapshots at 500ms per recorded step. This replay preserves
original simulation timestamps rather than aging values with wall time. Pause
freezes selected fake time; scenario switching begins with no valid readings.
No fabricated UI reading, trace-to-telemetry parser or duplicate simulator.
Keyboard selection/play/pause/restart/step/capture is outside the canvas.

Actual U4 build and CTest exits 0: 36/36 in 5.00s, comprising 25 unchanged
foundation cases, 3 shell, 4 U3, 4 U4 (pipeline/signature, timeout, recovery,
controls). Original and observed runs compare equal check counts/signatures.

| ID | checks | signature | observed frames |
|---|---:|---|---:|
| S01 | 44 | 17344600963470586716 | 10 |
| S02 | 22 | 14097564768369074817 | 7 |
| S03 | 69 | 1257865556311635594 | 19 |
| S04 | 31 | 10144411106487428688 | 7 |
| S05 | 534 | 10258362682708122073 | 11 |
| S06 | 27 | 16937088383538151745 | 8 |
| S07 | 43 | 3053586687712342466 | 11 |
| S08 | 537 | 6805524987781063921 | 8 |
| S09 | 56 | 1016782294871450702 | 11 |
| S10 | 52 | 919073128169202170 | 13 |

Actual batch command `brvd_desktop.exe --captures
build-desktop-p17-evidence/pipeline-captures` with process SDL_VIDEODRIVER=dummy
exited 0, all 105 frames rendered through the same real LVGL view with bounds
checks. Raw RGB565 and sidecar JSON contain scenario/step/fake time/exact values,
validity/status/history, displayed text and SIMULATED/BLE OFF source markers.
PNG export/manifest uses tools/p17-captures.py; no AI imagery or replacement raster.
Logs/JUnit: build-desktop-p17-evidence/U4-build, U4-tests, U4-captures, U4-png.

S05 explicitly samples 1999ms Valid speed and 2000ms Stale speed while RPM stays
Valid. S07 reconnect snapshot has no current values; next speed update is partial
recovery, then RPM restores independently. Coolant/throttle/voltage remain
unavailable. S08 recovery is fresh speed 43 after malformed retained 42.
S10 shows unclamped numerical extrema with sweep saturation only. S01's coolant
and voltage are unrequested and remain --, not populated from the RC0 image.
Final visual/runtime regression and actual interactive GUI verification follow
at U5. No physical transport, new dependencies or IDF UI compilation introduced.
