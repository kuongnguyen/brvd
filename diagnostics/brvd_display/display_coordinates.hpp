#pragma once
#include <cstdint>

namespace brvd::display {
// Inverse of the clockwise landscape-to-native framebuffer rotation.
inline bool landscape_touch(std::uint16_t raw_x, std::uint16_t raw_y,
                            std::uint16_t& x, std::uint16_t& y) noexcept {
    if (raw_x >= 480 || raw_y >= 800) return false;
    x = raw_y;
    y = static_cast<std::uint16_t>(479 - raw_x);
    return true;
}
}
