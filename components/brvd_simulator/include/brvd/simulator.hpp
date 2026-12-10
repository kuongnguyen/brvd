#pragma once
#include "brvd/obd.hpp"
#include "brvd/platform.hpp"
namespace brvd {
class SimulatedObdTransport final : public IObdTransport {
public:
    explicit SimulatedObdTransport(const IClock& clock) noexcept : clock_(clock) {}
    Status connect() noexcept override;
    void disconnect() noexcept override;
    bool connected() const noexcept override { return connected_; }
    Status submit(std::string_view request, std::uint64_t& transaction) noexcept override;
    Status receive(ResponseChunk& chunk) noexcept override;
    void cancel() noexcept override;
private:
    const IClock& clock_;
    bool connected_{false}, pending_{false};
    std::uint64_t sequence_{0};
    Millis due_{0};
    Request request_{0};
};
}
