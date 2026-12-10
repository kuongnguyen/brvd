# Board capability contract

board() returns immutable metadata for expected GUITION JC4880P443C_I_W P4/C6.
Every field is an expectation; physically_verified=false applies to all of it.
Exact SKU, revision, controllers, native/landscape orientation, 16 MB flash and
32 MB PSRAM are not detected. No GPIO, timing, silicon revision, driver,
coprocessor handshake, display rendering or BLE compatibility is inferred.
See HARDWARE_BASELINE_RC2.md. ESP32-S3 is superseded. Host descriptor tests check
the contract, not real hardware.
