# Hardware baseline RC2

Expected board family: GUITION JC4880P443C_I_W, exact SKU/revision unverified.
ESP32-P4 application processor; ESP32-C6 wireless coprocessor. Expected 16 MB
flash, 32 MB PSRAM, 4.3-inch 480x800 IPS, 800x480 landscape target, MIPI-DSI,
ST7701S display and GT911 touch. Every capacity/controller/orientation requires
physical verification. No pins, panel timings or silicon revision are assumed.

The compile-only development configuration selects SDK-supported 16 MB flash.
This is a configured vendor expectation, never detected hardware. PSRAM is not
required or enabled by application logic. No production partition/security/OTA
layout is introduced. No LCD/touch, BLE, ESP-Hosted, C6 communication or MicroSD
implementation is included. NimBLE/ESP-Hosted and Vgate iCar Pro BLE 4.0/Honda
BR-V interoperability remain unverified. No Wi-Fi adapter substitution.

Future intended power is regulated 5 V switched by ACC; no internal lithium
battery is authorized. Runtime electrical behavior is unverified.
