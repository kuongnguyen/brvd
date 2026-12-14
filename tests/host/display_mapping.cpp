#include "../../diagnostics/brvd_display/display_coordinates.hpp"
#include <cstdio>
#include <initializer_list>

int main() {
    struct Example { unsigned raw_x, raw_y, x, y; };
    constexpr Example examples[] = {
        {479, 0, 0, 0}, {479, 799, 799, 0}, {0, 0, 0, 479},
        {0, 799, 799, 479}, {239, 400, 400, 240},
        {409, 60, 60, 70}, {409, 740, 740, 70},
        {69, 60, 60, 410}, {69, 740, 740, 410},
    };
    for (const auto& example : examples) {
        std::uint16_t x = 0, y = 0;
        if (!brvd::display::landscape_touch(example.raw_x, example.raw_y, x, y) ||
            x != example.x || y != example.y || x >= 800 || y >= 480) return 1;
    }
    std::uint16_t x = 123, y = 234;
    for (const auto& invalid : {Example{480, 0, 0, 0}, Example{0, 800, 0, 0}, Example{65535, 65535, 0, 0}}) {
        if (brvd::display::landscape_touch(invalid.raw_x, invalid.raw_y, x, y) || x != 123 || y != 234) return 1;
    }
    std::puts("Landscape corners, center, five-target mapping and invalid bounds PASS");
    return 0;
}
