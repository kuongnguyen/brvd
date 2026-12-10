# Offline request allowlist

Only `0100`, `0105`, `010C`, `010D`, `0111`, `0142` are accepted at the
SimulatedObdTransport::submit boundary. Application also validates before
submission. Mode 01 only. No real ECU, adapter or arbitrary command console.

Input is at most 16 bytes including formatting. ASCII whitespace may surround
the request; spaces/tabs may separate complete bytes. Hex letters may use either
case. Intra-byte whitespace, internal CR/LF, extra bytes, non-hex, NULs, prompts,
concatenation, other services/PIDs and AT commands are rejected. Invalid requests
do not consume an ID or alter pending work. Busy does not replace a transaction.
Sequence IDs increase across reconnects and stop rather than wrap at uint64 max.

PID 00 describes only 01-20. PID 20/40 discovery remains excluded. Synthetic
PID 42 fixtures are allowed directly, not inferred from the 00 bitmap.
Request acceptance is not a claim of Honda BR-V ECU support.
