# P1.7C / U2 emulator shell report

U2 PASS. Standalone desktop/CMakeLists.txt builds genuine pinned LVGL 9.4.0
and SDL2 2.32.10 static software backend with explicit UCRT64 C99/C++17 compilers.
Archive SHA-256 guards run at configure; dependency lock/licenses are local.
No IDF component/build discovery or foundation source changed at this milestone.

Actual configure resumed after user interruption (initial partial log preserved):
`cmake -S desktop -B build-desktop-p17 -G Ninja
-DCMAKE_C_COMPILER=D:/msys64/ucrt64/bin/gcc.exe
-DCMAKE_CXX_COMPILER=D:/msys64/ucrt64/bin/g++.exe -DCMAKE_BUILD_TYPE=Release`, exit 0.
Build `cmake --build build-desktop-p17 --target brvd_desktop --parallel 4`, exit 0.
CTest with U2-shell.xml: 3/3 PASS, 0 failures, 0.62 seconds. Separate unchanged
foundation suite: 25/25 PASS, 1.83 seconds, U2-foundation.xml. These counts are
separate from U0's three smoke tests and future UI tests.

`desktop/Run.ps1 -EmulatorArgs @('--capture',
'D:/BRV-Dashboard/Repository/build-desktop-p17/shell-windows',
'--require-driver','windows')` executed actual visible 800×480 Windows window.
Owner confirmed “đã thấy rõ và đóng được bằng nút escape”. Native log:
LVGL=9.4.0 SDL=2.32.10 DRIVER=windows WINDOW=800x480 SHOWN=4;
RGB565_CAPTURE_PASS stride=1600 bytes=768000 completed_frames=1;
ORDERLY_SHUTDOWN_PASS reason=escape; DESKTOP_EXIT=0.
Desktop observation helper remains unavailable; owner assistance is explicitly
scoped to this shell, not final RC1 visual acceptance. No fake OS screenshot.

Capture through official SDL driver's completed LVGL flush event; active buffer
size/format/stride validated, binary raw/PPM written, standard-library PNG export.
Actual PNG inspected at 1×; glyph sample includes dash/minus/decimal/percent/°C.
Headless A/B and Windows logical RGB565 compare: zero differing pixels.
Raw SHA-256 C935682BB58CD3C5510A750594433CC60B1B01252221C543A24ED088E14B4EEE;
PNG 732803FF5700E6C54CA30D1FAAD71944CB02066F9ED5EBCDB4C56F5D9E675F48.
Shell executable SHA-256 6FBD928828D95C531DBE5A6B28206BD22AE6E7C6A6687289FD1BFC69FB10F143.
Artifacts/manifest in build-desktop-p17; raw logs in build-desktop-p17-evidence
(U2-configure*, U2-build, U2-shell, U2-window, U2-captures).

One LVGL owner thread, no resizing, orderly Escape/X, process-only runtime PATH.
Launch/runtime/offline rebuild instructions: desktop/README.md. No new dependency
or system installation. Original six accepted reports hash-match; foundation
inputs unchanged. This shell is minimal readiness UI, not a claimed RC1 dashboard.
Proceed U3. No benchmark/hardware runtime/final visual acceptance claimed here.

The hashes above describe the U2 milestone build. The final integrated entry
point remains brvd_desktop.exe; the retained shell is now brvd_shell.exe. Final
integrated executable/clean-rebuild hashes and launch checks are in U5/U6 evidence.
