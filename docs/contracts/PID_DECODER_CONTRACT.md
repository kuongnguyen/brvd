# PID decoder contract

decode validates mode 41, allowlisted PID and exact payload length before any
conversion. Invalid input returns no Decoded value. Parser also validates request
correspondence. Independent literal vectors test formulas and lengths.

| PID | Bytes | Conversion | Unit | Mathematical limits |
|---|---:|---|---|---|
| 00 | 4 | unsigned big-endian bitmap for 01-20 | bitmap | 0-0xffffffff |
| 05 | 1 | A-40 | deg C | -40 to 215 |
| 0C | 2 | (256A+B)/4 | rpm | 0 to 16383.75 |
| 0D | 1 | A | km/h | 0 to 255 |
| 11 | 1 | 100A/255 | % throttle | 0 to 100 |
| 42 | 2 | (256A+B)/1000 | V control module | 0 to 65.535 |
| 67 | 3 | B-40 (requires `(A & 0x01) != 0`, Sensor 1 / ECT1) | deg C | -40 to 215 |

Double precision preserves fractions; display rounding is not decoder scope.
Zero and negative coolant within formula range are valid. PID 11 is not
accelerator pedal position. PID 42 is not verified battery-terminal voltage.
PID 67 returns `std::nullopt` if bit 0 of byte `A` is `0` (Sensor 1 absent).
PID 00 cannot imply PID 42 or PID 67 support. Synthetic extremes are mathematical
limits, never expected/safe vehicle readings. No invented thresholds.
