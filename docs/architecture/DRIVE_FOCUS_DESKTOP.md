# Drive Focus native boundary

Dependency direction: existing brvd telemetry Snapshot → pure presenter Model →
shared LVGL View. The view depends only on portable domain headers/LVGL;
desktop Host contains SDL/window/tick/flush/capture/shutdown. A later embedded
driver can own a different LVGL display; P4 runtime compatibility is not claimed.
IDF CMake remains unchanged and never discovers desktop/ui as firmware inputs.

The SDL software driver is official pinned LVGL source. One owner thread makes
LVGL calls. FLUSH_FINISH after its synchronous flush copies the active direct
RGB565 buffer only after checking dimensions/stride/format. PNG conversion is
deterministic and independent of OS window scaling. No duplicate rasterizer.

Screen owns all LVGL children; View keeps non-owning pointers while Host is
alive. No widgets are created during update. Labels use bounded formatted
buffers; validity drives both text and neutral arcs/bars immediately.
Simulation integration must use a documented typed observer on the actual
scenario pipeline rather than parse trace text or recreate fixture data.
