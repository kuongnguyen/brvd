#pragma once
#include "brvd/core.hpp"
#include <array>
namespace brvd {
enum class SignalId : std::size_t { Speed, Rpm, Coolant, Throttle, ModuleVoltage, Count };
struct Signal {
    double value{0};
    Millis timestamp{0};
    Validity validity{Validity::Unavailable};
    bool has_history{false};
};
struct Snapshot {
    Source source{Source::Simulated};
    Connection connection{Connection::Disconnected};
    Millis timestamp{0};
    std::array<Signal, static_cast<std::size_t>(SignalId::Count)> signals{};
    std::uint32_t supported_pids{0};
    Validity supported_validity{Validity::Unavailable};
    Millis supported_timestamp{0};
};
class Telemetry {
public:
    void connection(Connection connection, Millis now) noexcept;
    Snapshot snapshot(Millis now) const noexcept;
private:
    Snapshot snapshot_{};
};
}
