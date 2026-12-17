#pragma once
// Graphite Automotive tokens (docs/contracts/GRAPHITE_AUTOMOTIVE_UX5_CONTRACT.md §2).
// bg/panel/text/muted/accent/line come from the approved demo; warn/danger/photo_back are
// additions needed for stale/invalid states, MIL and the light-theme photo backing.
#include "model.hpp"
namespace brvd::gfx {
struct Palette {
    unsigned bg, panel, text, muted, accent, line, warn, danger, photo_back;
};
constexpr int kCardRadius = 12;   // owner-confirmed: round(10 x 1.2)
constexpr Palette kDark{0x07111a, 0x0d1d29, 0xebf3f7, 0x9cb3c0, 0x19cbe7, 0x29404e, 0xf0b429, 0xff6b6b, 0x0d1d29};
constexpr Palette kLight{0xe8eef2, 0xffffff, 0x152b38, 0x506775, 0x007c95, 0xc5d4dd, 0x9a5b00, 0xc62828, 0x9fb2be};
constexpr const Palette& palette(Theme theme) noexcept { return theme == Theme::Dark ? kDark : kLight; }
}
