# ELM327 parser contract

Only single-ECU, headerless Mode 01 responses are supported. Begin with an
allowlisted Request and nonzero transaction ID. Feed fragments tagged with that
ID. A different ID returns WrongTransaction without modifying the active parse.
One optional matching request echo, empty CR/LF-delimited lines, either hex case,
contiguous bytes or whitespace between complete bytes, and a final `>` prompt
are supported. Whitespace inside a byte is invalid.

The transaction is at most **256 bytes total**, including echo, informational
lines, whitespace and prompt. Exactly 256 is accepted when otherwise valid;
257 is rejected. Storage and processing are bounded. No output is decoded
before the prompt. frame() is usable only after feed returns Ok. Non-whitespace
after prompt, duplicate frames/echoes, malformed hex, wrong PID, invalid
service/length, CAN headers, multiple ECUs and ISO-TP are rejected or classified
Unsupported. Ambiguous concatenation is never split into guessed responses.
Payload length must exactly match the requested PID.

SEARCHING... is informational before a frame; alone it cannot validate data.
NO DATA, STOPPED, UNABLE TO CONNECT and ? are distinct terminal results
(NoData, Stopped, UnableToConnect, Unsupported). Terminal error plus data is
invalid. NoData/Unsupported are synthetic outcomes, not verified ECU capability.
Physical transport connection and terminal diagnostic status are separate.

Application timeout is age >=500 ms (499 still pending). It cancels the
simulated stream and parser. Overflow/malformed completion likewise ends the
transaction; reset plus a new increasing transaction ID is the recovery
boundary. Direct parser users reset/begin a new ID after overflow; until then
it retains rejection and may drain to the prompt. Simulator cancel removes all
pending bytes. Old-ID chunks cannot validate a new request, including the same
PID. This tagged simulator contract does not claim that untagged physical
ELM327 bytes can be synchronized this way.

## P2.6 CAN header addendum

The default `Elm327Parser` mode remains `HeaderMode::Headerless`, preserving
every requirement above verbatim for offline simulation and existing tests.

An opt-in `HeaderMode::CanHeaders` mode supports `ATH1` single-frame Mode 01
responses with standard ISO 15765-4 CAN headers: 29-bit (`18DAF1xx`) and
11-bit (`7E8`–`7EF`) followed by a single-frame ISO-TP PCI length byte
(`0x01`–`0x07`, exact match to `2 + payload_length(pid)`). Multi-frame ISO-TP
PCI nibbles (`1x`/`2x`) remain `Unsupported`. When multiple ECUs answer one
request (e.g., Honda BR-V `18DAF110`, `18DAF11E`, `18DAF1EF`), selection is
deterministic: configured `preferred_ecu`, else `0x18DAF110`, else `0x7E8`,
else the first valid ECU. Duplicate frames from the same ECU are rejected as
`InvalidResponse`.

