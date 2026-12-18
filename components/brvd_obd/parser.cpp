#include "brvd/parser.hpp"
#include "brvd/catalog.hpp"
namespace brvd {
namespace {
bool whitespace(char c) noexcept { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
std::string_view trim(std::string_view text) noexcept {
    while (!text.empty() && whitespace(text.front())) text.remove_prefix(1);
    while (!text.empty() && whitespace(text.back())) text.remove_suffix(1);
    return text;
}
int hex_digit(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
int ecu_rank(std::uint32_t ecu, std::uint32_t preferred) noexcept {
    if (preferred != 0 && ecu == preferred) return 3;
    if (ecu == 0x18DAF110u) return 2;
    if (ecu == 0x7E8u) return 1;
    return 0;
}
struct CanLine {
    std::uint32_t ecu{0};
    std::array<std::uint8_t, 8> bytes{};
    std::size_t count{0};
};
// Splits one ELM327 ATH1 line into the CAN identifier and up to eight data bytes.
Status split_can_line(std::string_view line, CanLine& out) noexcept {
    // Strip spaces/tabs into contiguous hex digits while checking byte boundaries.
    std::array<char, 24> hex{};
    std::size_t hex_count = 0;
    std::size_t first_token_len = 0;
    bool in_first_token = true;
    std::size_t token_len = 0;
    for (char c : line) {
        if (c == ' ' || c == '\t') {
            if (token_len > 0) {
                if (in_first_token) {
                    first_token_len = token_len;
                    in_first_token = false;
                } else if (token_len % 2 != 0) {
                    return Status::InvalidResponse;
                }
                token_len = 0;
            }
            continue;
        }
        if (hex_digit(c) < 0) return Status::InvalidResponse;
        if (hex_count == hex.size()) return Status::Unsupported;
        hex[hex_count++] = c;
        ++token_len;
    }
    if (in_first_token) first_token_len = token_len;
    else if (token_len % 2 != 0) return Status::InvalidResponse;

    std::size_t header_nibbles = 0;
    std::uint32_t ecu = 0;
    if (hex_count >= 9 && ((hex_count % 2 == 1) || first_token_len == 3)) {
        if (first_token_len != 3 && first_token_len != hex_count) return Status::Unsupported;
        header_nibbles = 3;
        for (std::size_t i = 0; i < 3; ++i) ecu = (ecu << 4) | static_cast<std::uint32_t>(hex_digit(hex[i]));
        if (ecu < 0x7E8u || ecu > 0x7EFu) return Status::Unsupported;
    } else if (hex_count >= 14 && (hex_count % 2 == 0)) {
        if (first_token_len % 2 != 0) return Status::InvalidResponse;
        header_nibbles = 8;
        for (std::size_t i = 0; i < 8; ++i) ecu = (ecu << 4) | static_cast<std::uint32_t>(hex_digit(hex[i]));
        if ((ecu & 0xFFFFFF00u) != 0x18DAF100u) return Status::Unsupported;
    } else {
        return Status::Unsupported;
    }
    const std::size_t data_nibbles = hex_count - header_nibbles;
    if (data_nibbles % 2 != 0) return Status::InvalidResponse;
    const std::size_t data_bytes = data_nibbles / 2;
    if (data_bytes < 2 || data_bytes > 8) return Status::Unsupported;
    out = CanLine{};
    out.ecu = ecu;
    out.count = data_bytes;
    for (std::size_t i = 0; i < data_bytes; ++i) {
        const std::size_t base = header_nibbles + i * 2;
        out.bytes[i] = static_cast<std::uint8_t>(hex_digit(hex[base]) * 16 + hex_digit(hex[base + 1]));
    }
    return Status::Ok;
}
// Validates a complete application message (mode, pid, payload) against the request.
Status build_frame(const Request& request, std::uint32_t ecu, const std::uint8_t* message,
                   std::size_t length, Frame& out) noexcept {
    if (request.mode == 0x03) {
        // 43 N d1 d2 ...: N codes of two bytes each (CAN). Zero codes is the two-byte message 43 00.
        if (length < 2) return Status::InvalidResponse;
        if (message[0] != 0x43) return Status::Unsupported;
        const std::size_t codes = message[1];
        if (codes > kMaxDtc || length != 2 + 2 * codes) return Status::InvalidResponse;
        out = Frame{};
        out.mode = 0x43; out.pid = message[1]; out.size = 2 * codes; out.ecu = ecu;
        for (std::size_t i = 0; i < out.size; ++i) out.payload[i] = message[i + 2];
        return Status::Ok;
    }
    if (length < 3) return Status::InvalidResponse;
    if (message[0] != static_cast<std::uint8_t>(0x40u + request.mode)) return Status::Unsupported;
    std::size_t low = 0, high = 0;
    payload_range(request.mode, request.pid, low, high);
    const std::size_t payload = length - 2;
    if (message[1] != request.pid || high == 0 || payload < low || payload > high) return Status::InvalidResponse;
    out = Frame{};
    out.mode = message[0];
    out.pid = message[1];
    out.size = payload;
    out.ecu = ecu;
    for (std::size_t i = 0; i < payload; ++i) out.payload[i] = message[i + 2];
    return Status::Ok;
}
}
void Elm327Parser::reset() noexcept {
    size_ = 0; transaction_ = 0; header_mode_ = HeaderMode::Headerless; preferred_ecu_ = 0;
    active_ = prompt_ = overflow_ = invalid_ = false; frame_ = {};
}
Status Elm327Parser::begin(Request request, std::uint64_t transaction,
                           HeaderMode header_mode, std::uint32_t preferred_ecu) noexcept {
    reset();
    if (transaction == 0 || request_text(request).empty()) return Status::InvalidRequest;
    request_ = request; transaction_ = transaction;
    header_mode_ = header_mode; preferred_ecu_ = preferred_ecu;
    active_ = true;
    return Status::Ok;
}
Status Elm327Parser::feed(std::uint64_t transaction, std::string_view chunk) noexcept {
    if (!active_) return Status::WrongState;
    if (transaction != transaction_) return Status::WrongTransaction;
    for (char c : chunk) {
        if (size_ == buffer_.size()) overflow_ = true;
        else buffer_[size_++] = c;
        if (prompt_) { if (!whitespace(c)) invalid_ = true; }
        else if (c == '>') prompt_ = true;
        else if (!(whitespace(c) || (c >= 32 && c <= 126))) invalid_ = true;
    }
    if (!prompt_) return overflow_ ? Status::Overflow : Status::NoResponse;
    active_ = false;
    if (overflow_) return Status::Overflow;
    if (invalid_) return Status::InvalidResponse;
    return parse();
}
Status Elm327Parser::parse() noexcept {
    const auto data = std::string_view(buffer_.data(), size_);
    bool echo = false, have_frame = false, terminal = false;
    Status terminal_status = Status::NoResponse;
    std::array<std::uint32_t, 8> seen_ecus{};
    std::size_t seen_count = 0;
    int best_rank = -1;
    // ISO-TP reassembly (CAN header mode). One sender at a time; a better-ranked ECU restarts it.
    std::array<std::uint8_t, 2 + kMaxPayload> message{};
    std::size_t total = 0, have = 0;
    std::uint32_t multi_ecu = 0;
    unsigned next_sequence = 1;
    bool multi_active = false, multi_done = false;
    std::size_t pos = 0;
    while (pos < data.size()) {
        auto end = pos;
        while (end < data.size() && data[end] != '\r' && data[end] != '\n' && data[end] != '>') ++end;
        const auto line = trim(data.substr(pos, end - pos));
        pos = end + 1;
        if (line.empty()) continue;
        const auto echoed_request = parse_request(line);
        if (echoed_request) {
            if (echo || have_frame || terminal || echoed_request->pid != request_.pid ||
                echoed_request->mode != request_.mode) return Status::InvalidResponse;
            echo = true;
            continue;
        }
        if (line == "SEARCHING...") {
            if (have_frame || terminal) return Status::InvalidResponse;
            continue;
        }
        Status token = Status::Ok;
        if (line == "NO DATA") token = Status::NoData;
        else if (line == "STOPPED") token = Status::Stopped;
        else if (line == "UNABLE TO CONNECT") token = Status::UnableToConnect;
        else if (line == "?") token = Status::Unsupported;
        if (token != Status::Ok) {
            if (terminal || have_frame) return Status::InvalidResponse;
            terminal = true; terminal_status = token;
            continue;
        }
        if (terminal) return Status::InvalidResponse;
        if (header_mode_ == HeaderMode::CanHeaders) {
            CanLine can{};
            const Status split = split_can_line(line, can);
            if (split != Status::Ok) return split;
            const unsigned type = can.bytes[0] >> 4;
            Frame candidate{};
            if (type == 0) {
                const std::size_t length = can.bytes[0];
                if (length < 2 || length > 7 || can.count - 1 < length) return Status::InvalidResponse;
                const Status built = build_frame(request_, can.ecu, &can.bytes[1], length, candidate);
                if (built != Status::Ok) return built;
            } else if (type == 1) {
                if (can.count < 3) return Status::InvalidResponse;
                if ((multi_active || multi_done) && can.ecu != multi_ecu) {
                    if (ecu_rank(can.ecu, preferred_ecu_) <= ecu_rank(multi_ecu, preferred_ecu_)) continue;
                } else if (multi_active || multi_done) {
                    return Status::InvalidResponse;   // duplicate first frame from the same ECU
                }
                total = (static_cast<std::size_t>(can.bytes[0] & 0x0Fu) << 8) | can.bytes[1];
                if (total < 8) return Status::InvalidResponse;
                if (total > message.size()) return Status::Unsupported;
                multi_ecu = can.ecu; multi_active = true; multi_done = false; next_sequence = 1;
                have = can.count - 2 < total ? can.count - 2 : total;
                for (std::size_t i = 0; i < have; ++i) message[i] = can.bytes[i + 2];
                continue;
            } else if (type == 2) {
                if (multi_ecu == 0) return Status::InvalidResponse;   // consecutive frame without a first frame
                if (can.ecu != multi_ecu) continue;
                if (!multi_active) return Status::InvalidResponse;
                if ((can.bytes[0] & 0x0Fu) != (next_sequence & 0x0Fu)) return Status::InvalidResponse;
                ++next_sequence;
                const std::size_t room = total - have, available = can.count - 1;
                const std::size_t take = available < room ? available : room;
                for (std::size_t i = 0; i < take; ++i) message[have + i] = can.bytes[i + 1];
                have += take;
                if (have < total) continue;
                multi_active = false; multi_done = true;
                const Status built = build_frame(request_, multi_ecu, message.data(), total, candidate);
                if (built != Status::Ok) return built;
            } else {
                return Status::Unsupported;   // flow control and reserved PCI types are never expected
            }
            for (std::size_t i = 0; i < seen_count; ++i) {
                if (seen_ecus[i] == candidate.ecu) return Status::InvalidResponse;
            }
            if (seen_count < seen_ecus.size()) seen_ecus[seen_count++] = candidate.ecu;
            const int rank = ecu_rank(candidate.ecu, preferred_ecu_);
            if (!have_frame || rank > best_rank) {
                frame_ = candidate;
                best_rank = rank;
                have_frame = true;
            }
            continue;
        }
        if (have_frame) return Status::InvalidResponse;
        std::array<std::uint8_t, 2 + kMaxPayload> bytes{};
        std::size_t count = 0, index = 0;
        while (index < line.size()) {
            if (line[index] == ' ' || line[index] == '\t') { ++index; continue; }
            if (index + 1 >= line.size()) return Status::InvalidResponse;
            const int high = hex_digit(line[index]), low = hex_digit(line[index + 1]);
            if (high < 0 || low < 0) return Status::InvalidResponse;
            if (count == bytes.size()) return Status::Unsupported;
            bytes[count++] = static_cast<std::uint8_t>(high * 16 + low);
            index += 2;
        }
        if (count < 2) return Status::InvalidResponse;
        Frame candidate{};
        const Status built = build_frame(request_, 0, bytes.data(), count, candidate);
        if (built != Status::Ok) return built;
        frame_ = candidate;
        have_frame = true;
    }
    if (multi_active && ecu_rank(multi_ecu, preferred_ecu_) >= best_rank) return Status::InvalidResponse;
    if (terminal) return terminal_status;
    return have_frame ? Status::Ok : Status::InvalidResponse;
}
}
