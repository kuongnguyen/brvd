#pragma once
#include "brvd/obd.hpp"
namespace brvd {
enum class HeaderMode { Headerless, CanHeaders };
constexpr std::size_t kMaxPayload = 20;   // Mode 09 VIN is 18 bytes; Mode 01 PIDs need at most 9.
struct Frame {
    std::uint8_t mode{0}, pid{0};
    std::array<std::uint8_t, kMaxPayload> payload{};
    std::size_t size{0};
    std::uint32_t ecu{0};
};
struct Decoded {
    std::uint8_t pid{0};
    double value{0};                 // first channel of the PID (legacy single-value consumers)
    std::uint32_t bitmap{0};         // discovery bitmaps; raw A..D for PID 01 and 41
    std::array<double, 2> values{};  // per-channel values in catalog order for this PID
    std::uint8_t value_mask{0};      // bit i set when values[i] is present
};
// Maximum Mode 01 payload length for a PID (0 if unknown); see payload_range() for bounds.
std::size_t payload_length(std::uint8_t pid) noexcept;
std::optional<Decoded> decode(const Frame& frame) noexcept;
// Mode 09 PID 02: copies exactly 17 validated characters and a terminating NUL; false otherwise.
bool decode_vin(const Frame& frame, std::array<char, 18>& out) noexcept;
class Elm327Parser {
public:
    Status begin(Request request, std::uint64_t transaction,
                 HeaderMode header_mode = HeaderMode::Headerless,
                 std::uint32_t preferred_ecu = 0) noexcept;
    void reset() noexcept;
    Status feed(std::uint64_t transaction, std::string_view chunk) noexcept;
    const Frame& frame() const noexcept { return frame_; }
private:
    Status parse() noexcept;
    std::array<char, kResponseLimit> buffer_{};
    std::size_t size_{0};
    std::uint64_t transaction_{0};
    Request request_{0};
    HeaderMode header_mode_{HeaderMode::Headerless};
    std::uint32_t preferred_ecu_{0};
    bool active_{false}, prompt_{false}, overflow_{false}, invalid_{false};
    Frame frame_{};
};
}
