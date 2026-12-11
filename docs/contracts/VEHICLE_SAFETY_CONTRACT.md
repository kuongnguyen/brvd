# Vehicle safety contract

BRVD is supplementary to the original instrument cluster. All P1.3-P1.6 data
is synthetic and explicitly SIMULATED. There is no real vehicle or adapter
connection, physical BLE/UART/CAN transport, real ECU polling, DTC clearing,
actuator control, coding, reprogramming, security access, arbitrary diagnostic
console or vehicle configuration change. Physical flashing is excluded.

The simulated boundary permits only current-data requests `0100`, `0105`,
`010C`, `010D`, `0111`, `0142`. Every other request is rejected. Extensions
require separate review. No source value is claimed to be actual vehicle data;
speed is not certified to replace the original instrument cluster.

No remote publication, merge, tag or release is authorized. P1.7 is excluded.

## P1.7 scope addendum

The P1.7 exclusion above applies to the original P1.3–P1.6 scope. P1.7 Drive
Focus RC1 acceptance covers the Windows LVGL desktop emulator and offline
simulator. Telemetry remains synthetic and explicitly SIMULATED. All existing
safety restrictions and the simulated request allowlist continue to apply.
Physical hardware and vehicle interoperability remain unverified. BRVD remains
supplementary to the original instrument cluster.
