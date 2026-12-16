#include "brvd/obd.hpp"
namespace brvd {
namespace {
bool space(char c) noexcept { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
int hex(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
}
std::optional<Request> parse_request(std::string_view text) noexcept {
    if (text.size() > 16) return std::nullopt;
    while (!text.empty() && space(text.front())) text.remove_prefix(1);
    while (!text.empty() && space(text.back())) text.remove_suffix(1);
    if (text.size() < 4 || text[0] != '0' || text[1] != '1') return std::nullopt;
    std::size_t pos = 2;
    while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t')) ++pos;
    if (pos + 2 != text.size()) return std::nullopt;
    const int high = hex(text[pos]), low = hex(text[pos + 1]);
    if (high < 0 || low < 0) return std::nullopt;
    const auto pid = static_cast<std::uint8_t>(high * 16 + low);
    for (auto allowed : kAllowedPids) if (pid == allowed) return Request{pid};
    return std::nullopt;
}
std::string_view request_text(Request request) noexcept {
    switch (request.pid) {
    case 0x00: return "0100"; case 0x05: return "0105"; case 0x0c: return "010C";
    case 0x0d: return "010D"; case 0x11: return "0111"; case 0x42: return "0142";
    case 0x67: return "0167";
    default: return {};
    }
}
}
