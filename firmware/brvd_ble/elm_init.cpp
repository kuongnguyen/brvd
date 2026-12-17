#include "elm_init.hpp"
#include "brvd/parser.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace brvd::bluetooth {
namespace {

struct StepSpec {
    const char* command;
    std::uint32_t timeout_ms;
};

// Fixed read-only ELM327 init sequence (P2.6A contract, Direction 2: ATH1).
constexpr StepSpec kSteps[] = {
    {"ATZ\r",    2500},
    {"ATE0\r",   1000},
    {"ATL0\r",   1000},
    {"ATS0\r",   1000},
    {"ATH1\r",   1000},
    {"ATSP0\r",  1000},
    {"ATST32\r", 1000},
    {"0100\r",   10000},
    {"ATDPN\r",  1000},
};
constexpr unsigned kStepCount = sizeof(kSteps) / sizeof(kSteps[0]);
constexpr unsigned kStepAtz = 0;
constexpr unsigned kStepProbe0100 = 7;
constexpr unsigned kStepAtdpn = 8;

bool is_ws(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

std::string_view trim(std::string_view text) noexcept {
    while (!text.empty() && is_ws(text.front())) text.remove_prefix(1);
    while (!text.empty() && is_ws(text.back())) text.remove_suffix(1);
    return text;
}

bool contains_ci(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty() || needle.size() > haystack.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            const auto a = static_cast<unsigned char>(haystack[i + j]);
            const auto b = static_cast<unsigned char>(needle[j]);
            if (std::tolower(a) != std::tolower(b)) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

void copy_sanitized(char* dst, std::size_t dst_size, std::string_view src) noexcept {
    if (dst_size == 0) return;
    const std::size_t limit = std::min(dst_size - 1, src.size());
    std::size_t out = 0;
    for (std::size_t i = 0; i < limit; ++i) {
        const unsigned char c = static_cast<unsigned char>(src[i]);
        if (c >= 32 && c <= 126) dst[out++] = static_cast<char>(c);
    }
    dst[out] = '\0';
}

bool has_ok_line(std::string_view data) noexcept {
    std::size_t pos = 0;
    while (pos < data.size()) {
        std::size_t end = pos;
        while (end < data.size() && data[end] != '\r' && data[end] != '\n' && data[end] != '>') ++end;
        const auto line = trim(data.substr(pos, end - pos));
        pos = end + 1;
        if (line == "OK") return true;
    }
    return false;
}

std::string_view last_nonempty_line(std::string_view data) noexcept {
    std::string_view result{};
    std::size_t pos = 0;
    while (pos < data.size()) {
        std::size_t end = pos;
        while (end < data.size() && data[end] != '\r' && data[end] != '\n' && data[end] != '>') ++end;
        const auto line = trim(data.substr(pos, end - pos));
        pos = end + 1;
        if (!line.empty()) result = line;
    }
    return result;
}

} // namespace

void ElmInit::reset() noexcept {
    size_ = 0;
    step_ = 0;
    overflow_ = false;
    prompt_ = false;
    state_ = ElmInitState::Idle;
    info_ = {};
}

void ElmInit::begin() noexcept {
    reset();
    state_ = ElmInitState::NextCommand;
}

std::string_view ElmInit::current_command() const noexcept {
    if (step_ >= kStepCount) return {};
    return kSteps[step_].command;
}

std::uint32_t ElmInit::current_timeout_ms() const noexcept {
    if (step_ >= kStepCount) return 1000;
    return kSteps[step_].timeout_ms;
}

void ElmInit::copy_last_line(char* out, std::size_t out_size) const noexcept {
    if (!out || out_size == 0) return;
    const auto line = last_nonempty_line(std::string_view(buffer_.data(), size_));
    copy_sanitized(out, out_size, line);
}

void ElmInit::mark_sent() noexcept {
    if (state_ != ElmInitState::NextCommand) return;
    size_ = 0;
    overflow_ = false;
    prompt_ = false;
    state_ = ElmInitState::Waiting;
}

ElmInitState ElmInit::feed(std::string_view chunk) noexcept {
    if (state_ != ElmInitState::Waiting) return state_;
    for (char c : chunk) {
        if (size_ == buffer_.size()) {
            overflow_ = true;
        } else {
            buffer_[size_++] = c;
        }
        if (c == '>') {
            prompt_ = true;
            break;
        }
    }
    if (!prompt_) {
        if (overflow_) {
            state_ = ElmInitState::Failed;
        }
        return state_;
    }
    if (overflow_) {
        state_ = ElmInitState::Failed;
        return state_;
    }
    return evaluate();
}

ElmInitState ElmInit::evaluate() noexcept {
    const std::string_view response(buffer_.data(), size_);

    if (step_ == kStepAtz) {
        if (!contains_ci(response, "ELM327")) {
            state_ = ElmInitState::Failed;
            return state_;
        }
        copy_sanitized(info_.banner, sizeof(info_.banner), last_nonempty_line(response));
        ++step_;
        state_ = ElmInitState::NextCommand;
        return state_;
    }

    if (step_ < kStepProbe0100) {
        if (!has_ok_line(response)) {
            state_ = ElmInitState::Failed;
            return state_;
        }
        ++step_;
        state_ = ElmInitState::NextCommand;
        return state_;
    }

    if (step_ == kStepProbe0100) {
        brvd::Elm327Parser parser;
        if (parser.begin(brvd::Request{0x00}, 1, brvd::HeaderMode::CanHeaders) != brvd::Status::Ok) {
            state_ = ElmInitState::Failed;
            return state_;
        }
        const auto status = parser.feed(1, response);
        if (status == brvd::Status::Ok) {
            const auto decoded = brvd::decode(parser.frame());
            if (!decoded) {
                state_ = ElmInitState::Failed;
                return state_;
            }
            info_.ecu_online = true;
            info_.ecu_header = parser.frame().ecu;
            info_.supported_pids = decoded->bitmap;
            ++step_;
            state_ = ElmInitState::NextCommand;
            return state_;
        }
        if (status == brvd::Status::UnableToConnect || status == brvd::Status::NoData) {
            info_.ecu_online = false;
            info_.ecu_header = 0;
            info_.supported_pids = 0;
            state_ = ElmInitState::AdapterReadyNoEcu;
            return state_;
        }
        state_ = ElmInitState::Failed;
        return state_;
    }

    if (step_ == kStepAtdpn) {
        const auto line = last_nonempty_line(response);
        if (line.empty() || line == "?") {
            state_ = ElmInitState::Failed;
            return state_;
        }
        copy_sanitized(info_.protocol, sizeof(info_.protocol), line);
        ++step_;
        state_ = ElmInitState::Ready;
        return state_;
    }

    state_ = ElmInitState::Failed;
    return state_;
}

} // namespace brvd::bluetooth
