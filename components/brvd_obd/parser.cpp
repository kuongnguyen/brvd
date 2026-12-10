#include "brvd/parser.hpp"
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
}
void Elm327Parser::reset() noexcept {
    size_ = 0; transaction_ = 0; active_ = prompt_ = overflow_ = invalid_ = false; frame_ = {};
}
Status Elm327Parser::begin(Request request, std::uint64_t transaction) noexcept {
    reset();
    if (transaction == 0 || request_text(request).empty()) return Status::InvalidRequest;
    request_ = request; transaction_ = transaction; active_ = true;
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
    std::size_t pos = 0;
    while (pos < data.size()) {
        auto end = pos;
        while (end < data.size() && data[end] != '\r' && data[end] != '\n' && data[end] != '>') ++end;
        const auto line = trim(data.substr(pos, end - pos));
        pos = end + 1;
        if (line.empty()) continue;
        const auto echoed_request = parse_request(line);
        if (echoed_request) {
            if (echo || have_frame || terminal || echoed_request->pid != request_.pid) return Status::InvalidResponse;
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
        if (have_frame || terminal) return Status::InvalidResponse;
        std::array<std::uint8_t, 6> bytes{};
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
        if (bytes[0] != 0x41) return Status::Unsupported;
        if (bytes[1] != request_.pid || count != payload_length(bytes[1]) + 2) return Status::InvalidResponse;
        frame_.mode = bytes[0]; frame_.pid = bytes[1]; frame_.size = count - 2;
        for (std::size_t i = 0; i < frame_.size; ++i) frame_.payload[i] = bytes[i + 2];
        have_frame = true;
    }
    if (terminal) return terminal_status;
    return have_frame ? Status::Ok : Status::InvalidResponse;
}
}
