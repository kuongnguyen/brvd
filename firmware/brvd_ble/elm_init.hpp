#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace brvd::bluetooth {

enum class ElmInitState {
    Idle,
    Waiting,
    NextCommand,
    Ready,
    AdapterReadyNoEcu,
    Failed
};

struct ElmInitInfo {
    char banner[32]{};
    char protocol[8]{};
    bool ecu_online{};
    std::uint32_t ecu_header{};
    std::uint32_t supported_pids{};
};

// Fixed read-only ELM327 initialization sequencer using ATH1 (CAN headers enabled)
// so both 29-bit multi-ECU (Honda BR-V) and 11-bit CAN vehicles work cleanly.
class ElmInit {
public:
    void begin() noexcept;
    void reset() noexcept;

    std::string_view current_command() const noexcept;
    std::uint32_t current_timeout_ms() const noexcept;
    unsigned step_index() const noexcept { return step_; }
    std::size_t buffered_bytes() const noexcept { return size_; }
    void copy_last_line(char* out, std::size_t out_size) const noexcept;
    ElmInitState state() const noexcept { return state_; }
    const ElmInitInfo& info() const noexcept { return info_; }

    // Call after transmitting current_command() over BLE GATT TX.
    void mark_sent() noexcept;

    // Feed incoming BLE GATT RX notification bytes.
    ElmInitState feed(std::string_view chunk) noexcept;

private:
    ElmInitState evaluate() noexcept;

    std::array<char, 256> buffer_{};
    std::size_t size_{0};
    unsigned step_{0};
    bool overflow_{false};
    bool prompt_{false};
    ElmInitState state_{ElmInitState::Idle};
    ElmInitInfo info_{};
};

} // namespace brvd::bluetooth
