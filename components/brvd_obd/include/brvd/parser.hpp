#pragma once
#include "brvd/obd.hpp"
namespace brvd {
enum class HeaderMode { Headerless, CanHeaders };
struct Frame {
    std::uint8_t mode{0}, pid{0};
    std::array<std::uint8_t, 4> payload{};
    std::size_t size{0};
    std::uint32_t ecu{0};
};
struct Decoded {
    std::uint8_t pid{0};
    double value{0};
    std::uint32_t bitmap{0};
};
std::size_t payload_length(std::uint8_t pid) noexcept;
std::optional<Decoded> decode(const Frame& frame) noexcept;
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
