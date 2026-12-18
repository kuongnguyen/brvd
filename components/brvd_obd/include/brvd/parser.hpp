#pragma once
#include "brvd/obd.hpp"
namespace brvd {
enum class HeaderMode { Headerless, CanHeaders };
constexpr std::size_t kMaxPayload = 32;   // Mode 09 VIN is 18 bytes; Mode 03 carries up to kMaxDtc codes (2 bytes each).
constexpr std::size_t kMaxDtc = 16;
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
// Mode 03 (stored DTCs, read only). The ECU announces N codes, then 2*N bytes follow. Frame.pid carries N and
// Frame.payload the code bytes. decode_dtcs() renders them as SAE strings such as "P0133" (padding 0000 is skipped).
struct DtcReport {
    std::uint8_t reported{0};    // N announced by the ECU (<= kMaxDtc)
    std::uint8_t count{0};       // codes decoded
    std::array<std::array<char, 6>, kMaxDtc> codes{};
};
bool decode_dtcs(const Frame& frame, DtcReport& out) noexcept;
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
