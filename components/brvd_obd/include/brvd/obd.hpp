#pragma once
#include "brvd/core.hpp"
#include <array>
#include <cstddef>
#include <optional>
namespace brvd {
constexpr std::size_t kResponseLimit = 256;
// Core Mode 01 set understood by the offline simulator (kept for scenario stability).
// The live allowlist is the PID catalog (brvd/catalog.hpp) plus Mode 09 PID 02.
constexpr std::array<std::uint8_t, 7> kAllowedPids{0x00, 0x05, 0x0c, 0x0d, 0x11, 0x42, 0x67};
struct Request { std::uint8_t pid; std::uint8_t mode{0x01}; };
std::optional<Request> parse_request(std::string_view text) noexcept;
std::string_view request_text(Request request) noexcept;
struct ResponseChunk {
    std::uint64_t transaction{0};
    std::array<char, kResponseLimit> bytes{};
    std::size_t size{0};
};
class IObdTransport {
public:
    virtual ~IObdTransport() = default;
    virtual Status connect() noexcept = 0;
    virtual void disconnect() noexcept = 0;
    virtual bool connected() const noexcept = 0;
    virtual Status submit(std::string_view request, std::uint64_t& transaction) noexcept = 0;
    virtual Status receive(ResponseChunk& chunk) noexcept = 0;
    virtual void cancel() noexcept = 0;
};
}
