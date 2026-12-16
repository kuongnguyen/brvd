#include "brvd/parser.hpp"
namespace brvd {
std::size_t payload_length(std::uint8_t pid) noexcept {
    switch (pid) {
    case 0x00: return 4;
    case 0x67: return 3;
    case 0x0c: case 0x42: return 2;
    case 0x05: case 0x0d: case 0x11: return 1;
    default: return 0;
    }
}
std::optional<Decoded> decode(const Frame& frame) noexcept {
    const auto length = payload_length(frame.pid);
    if (frame.mode != 0x41 || length == 0 || frame.size != length) return std::nullopt;
    const unsigned a = frame.payload[0], b = frame.payload[1];
    Decoded decoded{frame.pid, 0, 0};
    switch (frame.pid) {
    case 0x00:
        for (auto byte : frame.payload) decoded.bitmap = (decoded.bitmap << 8) | byte;
        break;
    case 0x05: decoded.value = static_cast<int>(a) - 40; break;
    case 0x0c: decoded.value = (256 * a + b) / 4.0; break;
    case 0x0d: decoded.value = a; break;
    case 0x11: decoded.value = 100.0 * a / 255.0; break;
    case 0x42: decoded.value = (256 * a + b) / 1000.0; break;
    case 0x67:
        if ((a & 0x01u) == 0) return std::nullopt;
        decoded.value = static_cast<int>(b) - 40;
        break;
    default: return std::nullopt;
    }
    return decoded;
}
}
