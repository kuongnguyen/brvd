# Drive Focus P4 RC1 candidate design contract

U1, BRVD 0.1.0. Owner visual acceptance remains pending at U6. Canvas exactly
800×480 landscape, RGB565 LE, packed stride 1600 and frame 768000 bytes (750 KiB).
Two full frames would require 1536000 bytes before alignment/overheads.

Provenance: accepted RC0 archive SHA-256
`b24bc4c2416219adca81c9332430f30ddbb0e7e66128d9aa29a6750cd10dcb9e`,
normal PNG `357d54defe44ad34d71717b52f28e50d51fd3a48fd92f486e7e10db0f3b19fcb`.
README, C++ renderer and all three PNGs were inspected in U0; normal inspected
again in U1. RC0 establishes design language, not the RC1 renderer or pixel golden.
Recompose for the wider canvas; preserve central speed, flanking gauges, lower
panels and simulated status. No AI imagery or stretched reference pixels.

## Fixed geometry (x, y, width, height in logical pixels)

| Region | Bounds | Content |
|---|---|---|
| Status strip | 0,0,800,48 | BRVD; SIMULATED; BLE OFF; OBD MOCK |
| RPM region | 16,60,232,266 | arc 32,84,200,200; ENGINE; value; RPM; scale endpoints 0/8K; state |
| Speed region | 248,60,304,266 | digits 248,102,304,130; km/h 248,240,304,30; state 248,274,304,22; mock connection 248,302,304,22 |
| Coolant region | 552,60,232,266 | arc 568,84,200,200; COOLANT; value; °C; scale endpoints 40/140; state |
| Throttle tile | 16,340,248,100 | title at +14,+12; value at +14,+37; %; state y417; bar +14,+94,220,4 |
| Voltage tile | 276,340,248,100 | ECU VOLTAGE; value V; control module voltage (not battery terminals) |
| Trip tile | 536,340,248,100 | TRIP; -- km; NOT IMPLEMENTED |
| Footer | 16,448,768,32 | OFFLINE SIMULATION / TRIP NOT IMPLEMENTED |

Gauge title boxes: x=region.x+16,y=136,w=200,h=24; numeral y=166,h=48;
units y=220,h=26; endpoint labels y=276,h=20; state y=302,h=20.
Static arcs are 270° sweeps from 135° to 405°, thickness 10. RPM scale 0–8000,
coolant 40–140 °C are illustrative display scales, never safe/unsafe thresholds.
Only sweep saturates; displayed truth is never clamped to the visual scale.
All label text must be measured with actual LVGL font metrics and checked within
these boxes; record any evidence-backed geometry correction in this contract.

## Tokens and typography

Flat solid background #07111A, panel #0D1D29, cyan #19CBE7, primary #EBF3F7,
secondary #9CB3C0, data-status amber #F7B954; edge #284151, neutral track #1E3543.
All are quantized by RGB565 conversion before contrast verification. No warning
red/green semantics, blur, glow, gradient, alpha layer, perspective or animation.
Normal text contrast target ≥4.5:1; arcs/graphic accent ≥3:1. Track is decorative;
explicit text carries validity. Glyphs --, ASCII minus, decimal point, %, °C
must render; no Unicode minus dependency.

Use pinned LVGL bundled Montserrat: status/labels 18/20, units 22/24,
gauge numerals 40, lower values 36. Central speed uses BRVD Numeric 120,
a deterministic bilinear 5/2 resampling of the pinned Montserrat 48 4bpp digit
and dash subset. Source SHA-256 E68FA0E706D2A18D66DFBE536D9FAB83068145159B40091FD261E8BE21ACE985;
`tools/p17-font.py` uses existing Python standard library only. Modified font is
named BRVD Numeric, retains Montserrat authors/SIL OFL 1.1 notice; no new font or
converter package. Derived line height 130. Native metrics and extreme-value
captures must verify 255, --, 16384, -40, 215, 100%, 65.5 V without clipping.
No change to original source precision; RPM 16383.75 displays 16384.
Lower status captions use Montserrat 14. U3 measured a 15px line for the initially
probed 12px font in a 14px box; the final throttle status uses 14px font in a
156×17 box at y417, and bar y434, avoiding clipping and improving legibility.

## State/format contract

Numeric presentation requires Connected, Valid, has_history and finite value.
Otherwise `--`, neutral gauge/bar and explicit UNAVAILABLE/STALE/INVALID or
DISCONNECTED. Valid values remain independent of other signals. A PID timeout
may still have Valid history at age 1999ms: show truthful value with TIMEOUT text;
at 2000ms show --/STALE. Reconnection alone cannot resurrect numbers.

Speed/coolant integer; RPM/throttle nearest integer; voltage one decimal.
Use deterministic round-half-away-from-zero for displayed precision. Source
snapshot values/timestamps/status remain untouched. Zero is never absence.
Trip always -- km / NOT IMPLEMENTED. No trip calculation, vehicle identity,
clock, fuel estimate, signal strength, fabricated warning thresholds or live data.
SIMULATED, BLE OFF and OBD MOCK persist in every dashboard frame, including errors.
Connection text refers only to the simulated OBD pipeline, never physical BLE.

Host scenario controls stay outside the canvas (keyboard): 1–9 / 0 select S01–S10,
Space play/pause, R restart, N single-step, C capture, Escape close. Help is in
launch instructions. Simulation time freezes when paused. No arbitrary command UI.

## Actual U1 skill evidence and applicability

Python interpreter `C:/Espressif/tools/python/v6.1.1/venv/Scripts/python.exe`, -B,
process-only PYTHONUTF8/PYTHONDONTWRITEBYTECODE. All four searches exited 0:
`monitoring dashboard minimal dark mode --design-system -p "BRVD P1.7 RC1" -f markdown`;
`minimalism flat --domain style --max-results 2 --full`;
`color contrast dark --domain ux --max-results 3 --full`;
`empty status feedback --domain ux --max-results 1 --full`.
Raw outputs preserved in build-desktop-p17-evidence/U1-skill-0..3.log.
Generator's glassmorphism/CTA/green palette/external font suggestions are rejected
by the master/RC0 constraints. Verified focused result minimalism-and-swiss-style
supports geometric grid, clear hierarchy, no gradients/shadows and low cost.
Verified accessibility/empty-state results require contrast, status text alongside
color, and explicit missing-data feedback. LVGL is absent from the skill's stack
catalog, so no unrelated stack guidance is substituted. Dataset output grants no
permission to add dependencies. U1 checklist: exact geometry/tokens/formats/source
states/provenance/skill evidence defined; actual widget bounds/glyph/capture checks
follow in U2/U3/U5. Final visual rubric remains NOT SCORED until owner review.
