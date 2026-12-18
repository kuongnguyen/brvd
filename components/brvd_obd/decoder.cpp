#include "brvd/parser.hpp"
#include "brvd/catalog.hpp"
namespace brvd {
std::size_t payload_length(std::uint8_t pid) noexcept {
    std::size_t low = 0, high = 0;
    payload_range(0x01, pid, low, high);
    return high;
}
namespace {
double percent(unsigned a) noexcept { return 100.0 * a / 255.0; }
double trim(unsigned a) noexcept { return (static_cast<int>(a) - 128) * 100.0 / 128.0; }
}
std::optional<Decoded> decode(const Frame& frame) noexcept {
    std::size_t low = 0, high = 0;
    payload_range(0x01, frame.pid, low, high);
    if (frame.mode != 0x41 || high == 0 || frame.size < low || frame.size > high) return std::nullopt;
    const unsigned a = frame.payload[0], b = frame.payload[1], c = frame.payload[2], d = frame.payload[3],
                   e = frame.payload[4];
    Decoded decoded{frame.pid, 0, 0, {}, 0};
    const auto set = [&decoded](unsigned index, double value) {
        decoded.values[index] = value;
        decoded.value_mask = static_cast<std::uint8_t>(decoded.value_mask | (1u << index));
    };
    const unsigned word = 256 * a + b;
    switch (frame.pid) {
    case 0x00: case 0x20: case 0x40: case 0x60: case 0x80:
        for (std::size_t i = 0; i < 4; ++i) decoded.bitmap = (decoded.bitmap << 8) | frame.payload[i];
        return decoded;
    case 0x01: case 0x41:
        for (std::size_t i = 0; i < 4; ++i) decoded.bitmap = (decoded.bitmap << 8) | frame.payload[i];
        if (frame.pid == 0x01) { set(0, (a & 0x80u) ? 1 : 0); set(1, a & 0x7fu); decoded.value = decoded.values[0]; }
        return decoded;
    case 0x03: set(0, a); set(1, b); break;
    case 0x04: case 0x11: case 0x2c: case 0x2e: case 0x47: case 0x49: case 0x4a: set(0, percent(a)); break;
    case 0x05: set(0, static_cast<int>(a) - 40); break;
    case 0x06: case 0x07: case 0x2d: set(0, trim(a)); break;
    case 0x0b: case 0x0d: case 0x1c: case 0x30: case 0x33: case 0x51: set(0, a); break;
    case 0x0c: set(0, word / 4.0); break;
    case 0x0e: set(0, a / 2.0 - 64.0); break;
    case 0x15: set(0, a / 200.0); if (b != 0xff) set(1, trim(b)); break;
    case 0x1f: case 0x21: case 0x31: set(0, word); break;
    case 0x24: set(0, word * 2.0 / 65536.0); set(1, (256 * c + d) * 8.0 / 65536.0); break;
    case 0x42: set(0, word / 1000.0); break;
    case 0x43: set(0, 100.0 * word / 255.0); break;
    case 0x44: set(0, word * 2.0 / 65536.0); break;
    case 0x55: case 0x56: set(0, trim(a)); if (frame.size >= 2) set(1, trim(b)); break;
    case 0x66:
        if (a & 0x01u) set(0, (256 * b + c) / 32.0);
        if (a & 0x02u) set(1, (256 * d + e) / 32.0);
        break;
    case 0x67:
        if ((a & 0x01u) == 0) return std::nullopt;
        set(0, static_cast<int>(b) - 40);
        if (a & 0x02u) set(1, static_cast<int>(c) - 40);
        break;
    case 0x68:
        if (a & 0x01u) set(0, static_cast<int>(b) - 40);
        if (a & 0x02u) set(1, static_cast<int>(c) - 40);
        break;
    case 0x6c:
        if (a & 0x01u) set(0, percent(b));
        if (a & 0x02u) set(1, percent(c));
        break;
    case 0x9f:
        if (a & 0x01u) set(0, percent(b));
        break;
    default: return std::nullopt;
    }
    if (decoded.value_mask == 0) return std::nullopt;
    decoded.value = decoded.values[(decoded.value_mask & 1u) ? 0 : 1];
    return decoded;
}
bool decode_dtcs(const Frame& frame, DtcReport& out) noexcept {
    if (frame.mode != 0x43 || frame.pid > kMaxDtc || frame.size != 2u * frame.pid) return false;
    out = DtcReport{};
    out.reported = frame.pid;
    static constexpr char kHex[] = "0123456789ABCDEF";
    for (std::size_t i = 0; i < frame.size; i += 2) {
        const unsigned a = frame.payload[i], b = frame.payload[i + 1];
        if (a == 0 && b == 0) continue;                       // padding, not a code
        auto& code = out.codes[out.count++];
        code[0] = "PCBU"[a >> 6];
        code[1] = static_cast<char>('0' + ((a >> 4) & 3u));
        code[2] = kHex[a & 0xFu];
        code[3] = kHex[b >> 4];
        code[4] = kHex[b & 0xFu];
        code[5] = '\0';
    }
    return true;
}
bool decode_vin(const Frame& frame, std::array<char, 18>& out) noexcept {
    if (frame.mode != 0x49 || frame.pid != 0x02 || frame.size != 18 || frame.payload[0] != 0x01) return false;
    std::array<char, 17> text{};
    for (std::size_t i = 0; i < 17; ++i) text[i] = static_cast<char>(frame.payload[i + 1]);
    if (!valid_vin(std::string_view(text.data(), text.size()))) return false;
    for (std::size_t i = 0; i < 17; ++i) out[i] = text[i];
    out[17] = '\0';
    return true;
}
}
