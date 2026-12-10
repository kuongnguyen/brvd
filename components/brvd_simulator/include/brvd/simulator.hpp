#pragma once
#include "brvd/obd.hpp"
#include "brvd/platform.hpp"
namespace brvd {
struct SyntheticValues {
    std::uint8_t speed{0}, coolant{125}, throttle{0};
    std::uint16_t rpm_raw{3200}, voltage_raw{14000};
    std::uint32_t bitmap{0x08188000};
};
struct ResponsePlan {
    std::string_view response{};
    bool override_response{false}, drop{false};
    Millis delay{0}, fragment_gap{0};
    std::size_t fragment_size{kResponseLimit};
};
class SimulatedObdTransport final : public IObdTransport {
public:
    explicit SimulatedObdTransport(const IClock& clock) noexcept : clock_(clock) {}
    Status connect() noexcept override;
    void disconnect() noexcept override;
    bool connected() const noexcept override { return connected_; }
    Status submit(std::string_view request, std::uint64_t& transaction) noexcept override;
    Status receive(ResponseChunk& chunk) noexcept override;
    void cancel() noexcept override;
    Status set_values(SyntheticValues values) noexcept;
    Status set_plan(ResponsePlan plan) noexcept;
private:
    void generate() noexcept;
    const IClock& clock_;
    bool connected_{false}, pending_{false};
    std::uint64_t sequence_{0};
    Millis started_{0}, last_emission_{0};
    Request request_{0};
    SyntheticValues values_{};
    ResponsePlan plan_{};
    // One extra byte is intentional: synthetic overflow fault injection.
    std::array<char, kResponseLimit + 1> response_{}, override_{};
    std::size_t response_size_{0}, position_{0}, override_size_{0};
};
}
