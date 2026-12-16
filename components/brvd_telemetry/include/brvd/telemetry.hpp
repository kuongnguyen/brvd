#pragma once
#include "brvd/core.hpp"
#include "brvd/parser.hpp"
#include <array>
namespace brvd {
enum class SignalId : std::size_t { Speed, Rpm, Coolant, Throttle, ModuleVoltage, Count };
struct Signal {
    double value{0};
    Millis timestamp{0};
    Validity validity{Validity::Unavailable};
    bool has_history{false};
    Status status{Status::NoResponse};
    bool unsupported{false};
};
struct Snapshot {
    Source source{Source::Simulated};
    Connection connection{Connection::Disconnected};
    Millis timestamp{0};
    std::array<Signal, static_cast<std::size_t>(SignalId::Count)> signals{};
    std::uint32_t supported_pids{0};
    Validity supported_validity{Validity::Unavailable};
    Millis supported_timestamp{0};
    Status last_status{Status::NoResponse};
};
class Telemetry {
public:
    explicit Telemetry(Millis stale_after = 2000, Source source = Source::Simulated) noexcept
        : stale_after_(stale_after) { snapshot_.source = source; }
    void set_source(Source source) noexcept { snapshot_.source = source; }
    void connection(Connection connection, Millis now) noexcept;
    Status apply(const Decoded& decoded, Millis now) noexcept;
    void note(std::uint8_t pid, Status status) noexcept;
    Snapshot snapshot(Millis now) const noexcept;
private:
    Snapshot snapshot_{};
    Millis stale_after_;
};
std::optional<SignalId> signal_id(std::uint8_t pid) noexcept;
}
