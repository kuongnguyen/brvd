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
The U2 shell is not the RC1 dashboard. No flashing or physical vehicle transport.
