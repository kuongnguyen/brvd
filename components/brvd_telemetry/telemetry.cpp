#include "brvd/telemetry.hpp"
namespace brvd {
std::optional<SignalId> signal_id(std::uint8_t pid) noexcept {
    switch (pid) {
    case 0x0d: return SignalId::Speed; case 0x0c: return SignalId::Rpm;
    case 0x05: case 0x67: return SignalId::Coolant; case 0x11: return SignalId::Throttle;
    case 0x42: return SignalId::ModuleVoltage; default: return std::nullopt;
    }
}
void Telemetry::connection(Connection state, Millis now) noexcept {
    snapshot_.connection = state;
    snapshot_.timestamp = now;
    snapshot_.last_status = state == Connection::Connected ? Status::NoResponse : Status::Disconnected;
    if (state == Connection::Disconnected) {
        for (auto& signal : snapshot_.signals) { signal.validity = Validity::Unavailable; signal.status = Status::Disconnected; }
        snapshot_.supported_validity = Validity::Unavailable;
    }
}
Status Telemetry::apply(const Decoded& decoded, Millis now) noexcept {
    if (snapshot_.connection != Connection::Connected) return Status::Disconnected;
    if (now < snapshot_.timestamp) return Status::InvalidResponse;
    if (decoded.pid == 0x00) {
        snapshot_.supported_pids = decoded.bitmap;
        snapshot_.supported_validity = Validity::Valid;
        snapshot_.supported_timestamp = now;
    } else {
        const auto id = signal_id(decoded.pid);
        if (!id) return Status::Unsupported;
        auto& signal = snapshot_.signals[static_cast<std::size_t>(*id)];
        signal = Signal{decoded.value, now, Validity::Valid, true, Status::Ok, false};
    }
    snapshot_.timestamp = now;
    snapshot_.last_status = Status::Ok;
    return Status::Ok;
}
void Telemetry::note(std::uint8_t pid, Status status) noexcept {
    snapshot_.last_status = status;
    const bool unavailable = status == Status::NoData || status == Status::Unsupported ||
        status == Status::Stopped || status == Status::UnableToConnect;
    if (pid == 0x00) {
        if (status != Status::Timeout) snapshot_.supported_validity = unavailable ? Validity::Unavailable : Validity::Invalid;
        return;
    }
    const auto id = signal_id(pid);
    if (!id) return;
    auto& signal = snapshot_.signals[static_cast<std::size_t>(*id)];
    signal.status = status;
    signal.unsupported = status == Status::NoData || status == Status::Unsupported;
    if (status != Status::Timeout) signal.validity = unavailable ? Validity::Unavailable : Validity::Invalid;
}
Snapshot Telemetry::snapshot(Millis now) const noexcept {
    auto copy = snapshot_;
    copy.timestamp = now;
    for (auto& signal : copy.signals) {
        if (signal.validity == Validity::Valid) {
            if (now < signal.timestamp) signal.validity = Validity::Invalid;
            else if (now - signal.timestamp >= stale_after_) signal.validity = Validity::Stale;
        }
    }
    if (copy.supported_validity == Validity::Valid &&
        (now < copy.supported_timestamp || now - copy.supported_timestamp >= stale_after_))
        copy.supported_validity = now < copy.supported_timestamp ? Validity::Invalid : Validity::Stale;
    return copy;
}
}
