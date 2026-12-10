#pragma once
#include "brvd/core.hpp"
namespace brvd {
struct BoardCapabilities {
    std::string_view family;
    std::string_view processor;
    std::string_view coprocessor;
    unsigned expected_flash_mb;
    unsigned expected_psram_mb;
    unsigned native_width, native_height, target_width, target_height;
    std::string_view expected_lcd, expected_touch, display_bus;
    bool physically_verified;
};
const BoardCapabilities& board() noexcept;
}
