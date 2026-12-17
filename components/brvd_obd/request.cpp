#include "brvd/obd.hpp"
#include "brvd/catalog.hpp"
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
    if (text == "03") return Request{0x00, 0x03};   // stored DTCs, read only; no parameters, never Mode 04
    if (text.size() < 4 || text[0] != '0' || (text[1] != '1' && text[1] != '9')) return std::nullopt;
    const std::uint8_t mode = text[1] == '1' ? 0x01 : 0x09;
    std::size_t pos = 2;
    while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t')) ++pos;
    if (pos + 2 != text.size()) return std::nullopt;
    const int high = hex(text[pos]), low = hex(text[pos + 1]);
    if (high < 0 || low < 0) return std::nullopt;
    const auto pid = static_cast<std::uint8_t>(high * 16 + low);
    if (mode == 0x09) return pid == 0x02 ? std::optional<Request>(Request{0x02, 0x09}) : std::nullopt;
    if (find_pid(pid)) return Request{pid};
    return std::nullopt;
}
std::string_view request_text(Request request) noexcept {
    if (request.mode == 0x03) return request.pid == 0x00 ? std::string_view("03") : std::string_view();
    if (request.mode == 0x09) return request.pid == 0x02 ? std::string_view("0902") : std::string_view();
    if (request.mode != 0x01) return {};
    const auto* info = find_pid(request.pid);
    return info ? std::string_view(info->request) : std::string_view();
}
}
