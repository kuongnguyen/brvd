#pragma once
#include "brvd/catalog.hpp"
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
// Raw A..D of Mode 01 PID 01 (since clear) or PID 41 (this drive cycle); decode with decode_readiness().
struct ReadinessRaw {
    std::uint32_t raw{0};
    Validity validity{Validity::Unavailable};
    Millis timestamp{0};
};
// VIN (Mode 09 PID 02). RAM only: never logged, persisted or compiled in.
struct VinInfo {
    std::array<char, 18> text{};
    Validity validity{Validity::Unavailable};
    Status status{Status::NoResponse};
};
// Stored DTC list (Mode 03, read only). Never persisted. Anything but a fresh Valid read is not shown as a list.
struct DtcInfo {
    DtcReport report{};
    Validity validity{Validity::Unavailable};
    Status status{Status::NoResponse};
    Millis timestamp{0};
};
constexpr Millis kDtcStaleMs = 120000;   // list is re-read about every 60 s
struct Snapshot {
    Source source{Source::Simulated};
    Connection connection{Connection::Disconnected};
    Millis timestamp{0};
    std::array<Signal, static_cast<std::size_t>(SignalId::Count)> signals{};
    std::uint32_t supported_pids{0};
    Validity supported_validity{Validity::Unavailable};
    Millis supported_timestamp{0};
    Status last_status{Status::NoResponse};
    // UX5 extension. channels[] is indexed by Ch (core channels included).
    std::array<Signal, kChannelCount> channels{};
    std::array<std::uint32_t, 5> support{};          // 00 20 40 60 80 bitmaps
    std::array<Validity, 5> support_validity{};
    ReadinessRaw readiness_since_clear{}, readiness_this_cycle{};
    VinInfo vin{};
    DtcInfo dtc{};
};
class Telemetry {
public:
    explicit Telemetry(Millis stale_after = 2000, Source source = Source::Simulated) noexcept
        : stale_after_(stale_after) { snapshot_.source = source; }
    void set_source(Source source) noexcept { snapshot_.source = source; }
    void connection(Connection connection, Millis now) noexcept;
    Status apply(const Decoded& decoded, Millis now) noexcept;
    Status apply_vin(const Frame& frame, Millis now) noexcept;
    Status apply_dtcs(const Frame& frame, Millis now) noexcept;
    void note(std::uint8_t pid, Status status, std::uint8_t mode = 0x01) noexcept;
    Snapshot snapshot(Millis now) const noexcept;
private:
    Snapshot snapshot_{};
    Millis stale_after_;
};
std::optional<SignalId> signal_id(std::uint8_t pid) noexcept;
}
