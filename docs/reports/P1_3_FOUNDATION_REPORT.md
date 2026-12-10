# P1.3 Repository Foundation

BRVD 0.1.0, RC2 ESP32-P4/C6, 2026-12-10. G0 PASS is recorded in the appended
R4 preflight evidence. **G1 PASS**: the minimal firmware build and repository
checks completed; the stage checkpoint commit is created after these checks.

Initial main commit: `0bc571440bb37d8c16f4c10645b6eb4319215c55`
(`chore: initialize BRVD project baseline`). Development branch:
`feature/p1-development-foundation`. No remote configured or publication made.

`VERSION` supplies ESP-IDF PROJECT_VER and runtime app-description version.
The IDF set-target command exited 0, selected esp32p4 and configured app version
0.1.0. Generated configuration/build outputs are ignored. Application component
selection starts at main and follows its actual SDK dependencies. Meaningful
portable components and host tests are introduced at their authorized stages.

Configuration uses SDK-supported vendor-expected 16 MB flash, physically
unverified. No PSRAM dependency, pins, display/touch drivers or communications.
Hardware and safety contracts are in `docs/contracts`; project layout is in
`docs/architecture/PROJECT_STRUCTURE.md`.

Commands use the installed interpreter
`C:/Espressif/tools/python/v6.1.1/venv/Scripts/python.exe` and installed
`D:/Espressif/.espressif/v6.1.1/esp-idf/tools/idf.py`, with process-only
PYTHONUTF8=1. `-B build-p4 set-target esp32p4` exited 0. No old sandboxes changed.
Kconfig notices persist (KI-002): unprefixed hex literals and warnings with no
effect on choice symbols in SDK components. SDK was not modified.

Execution issue PF-003: after successful sandbox Git initialization, default
exec commands fail before launch with
`helper_unknown_error: setup refresh had errors`. Approved execution is usable.
The approved Git staging attempt initially exited 128 because .git is owned by
PHUC-PC/CodexSandboxOffline while approved commands run as PHUC-PC/Admin.
The narrowly scoped, explicitly approved per-invocation
`git -c safe.directory=D:/BRV-Dashboard/Repository` successfully staged only
baseline files, committed locally and created the feature branch. No global Git
trust, identity, ownership, ACL or Windows security setting was changed. Future
execution remains subject to explicit scoped approvals; this issue is not
represented as a repaired sandbox.

Git line-ending warnings were retained: LF may become CRLF for text files.
`.gitattributes` explicitly marks the preflight report -text so its preserved
byte prefix is not converted by future Git checkout. No report history rewritten.

Production native tests, R01-R20 and S01-S10 are NOT RUN at this stage.
Hardware execution, detected flash/PSRAM, bootloader runtime and physical
interoperability are NOT VERIFIED. No flashing, merge, push, tag or P1.7 work.

`idf.py -B build-p4 build` exited 0 (FOUNDATION_BUILD_EXIT=0), compiling and
linking the project and bootloader. `brvd.bin` is 167024 bytes (0x28c70), fits
the 1048576-byte factory app partition, 881552 bytes remaining. Bootloader is
23104 bytes (0x5a40), with 1472 bytes (0x5c0, 6%) spare before partition table.
KI-006 therefore remains a real tight-headroom limitation for later changes;
it does not prevent this compile-only gate. No flash command was executed;
SDK-generated flashing instructions in build output are informational only.

Actual verification returned the expected feature branch and no remotes.
`git check-ignore -v` matched build-p4/brvd.bin and build-host/probe.exe to
`/build*/`, sdkconfig and sdkconfig.old to explicit rules, and .env and
secrets-test.json to secret rules. Generated project_description.json reports
project brvd, version 0.1.0, target esp32p4; sdkconfig confirms target and 16MB.
Preflight report SHA-256 remains
`F4A4FF6E2D0210E60007866BFE21A7D125F24EC0D0EA5BB4EA3814391DF7C0BB`.
No component-level host build or C++17 architecture acceptance is claimed here.

The initial broad SDK configuration was narrowed to COMPONENTS main and its
dependencies before the successful build. Reconfiguration retained generated
SDK defaults for GDMA_CTRL_FUNC_IN_IRAM, PM_SLEEP_FUNC_IN_IRAM and
MBEDTLS_HARDWARE_RSA_DS_PERIPHERAL (y despite new Kconfig default n); these
notifications are preserved. P1.6 must rebuild from tracked defaults and report
the resulting configuration, rather than relying on this intermediate sdkconfig.
