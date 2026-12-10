# P1.7D / U3 shared view

U3 PASS. `ui/drive_focus/presenter.*` maps actual public Snapshot types to bounded
16-byte formatted readings and explicit validity text without changing source
precision. `view.*` owns fixed labels/arcs/bar through its borrowed LVGL screen;
the host owns/destroys that screen. No Windows/SDL/IDF/BLE headers occur in view
or presenter. Host driver/event/capture code stays in desktop/runtime.*.
Objects are created once; update compares values/status/validity/sweep before
changing text/styles/arcs/bar. No smoothing or animation. Invalid/disconnected
values cannot show retained history, and independent valid signals remain visible.

Actual Release build PASS after correcting the compiler-reported getter enum
argument 0 → LV_PART_MAIN; original failure preserved in U3-build.log. Initial
layout tests failed because the probed 12px status font has 15px line height,
exceeding a 14px box. Diagnostic retained; final throttle status uses larger 14px
font in a 156×17 box at y417 and bar y434, as updated in the design contract.
No bounds/overlap condition was weakened. Final build/test exits 0.

U3-final.xml/log: 4/4 U3 cases format, validity, bounds, reuse PASS; retained shell
regression 3/3 PASS; total 7/7 in 3.98 s. Bounds checks use actual LVGL text
metrics, fixed canvas limits and pairwise text rectangles. Test values include
0, 255, 16383.75→16384, -40/0/215, 100%, 65.535→65.5 V and disconnected --.
1,000 updates preserve 46 LVGL objects; LVGL free heap 494008 before/after,
heap integrity check PASS. This measures LVGL allocator retention, not every
C++/SDL/OS allocation and does not claim leak-free hardware operation.

Actual raw/PNG U3-extreme-bounds and U3-unavailable captures under
build-desktop-p17 were inspected at 800×480. The extreme data is a presenter
unit fixture, explicitly not P1.5 integration evidence; production initial
view contains no numeric data. Final U4/U5 captures must originate in pipeline.
Typeface: bundled licensed Montserrat plus generated BRVD Numeric 120,
27643-byte 4bpp numeric bitmap; 130px line height; max three-digit advance
240.94px. Required °/minus/dash/decimal/% glyphs visibly rendered.

Configured budgets: one 750KiB SDL/direct framebuffer, separate 750KiB host
capture array, 512KiB LVGL heap, fixed 46 objects, label metadata vector reserved
once for 40 entries; additional SDL/OS/C++ allocation not measured here.
No IDF firmware UI integration, new dependency or hardware FPS claim.
