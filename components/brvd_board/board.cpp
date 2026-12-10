#include "brvd/board.hpp"
namespace brvd {
const BoardCapabilities& board() noexcept {
    static constexpr BoardCapabilities descriptor{"GUITION JC4880P443C_I_W (SKU/revision unverified)",
        "ESP32-P4", "ESP32-C6", 16, 32, 480, 800, 800, 480,
        "ST7701S (expected)", "GT911 (expected)", "MIPI-DSI (expected)", false};
    return descriptor;
}
}
