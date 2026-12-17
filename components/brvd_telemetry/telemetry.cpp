#include "brvd/telemetry.hpp"
namespace brvd {
namespace {
constexpr std::size_t kNone = 5;
bool unavailable_status(Status status) noexcept {
    return status == Status::NoData || status == Status::Unsupported ||
           status == Status::Stopped || status == Status::UnableToConnect;
}
void age(Signal& signal, Millis now, Millis limit) noexcept {
    if (signal.validity != Validity::Valid) return;
    if (now < signal.timestamp) signal.validity = Validity::Invalid;
    else if (now - signal.timestamp >= limit) signal.validity = Validity::Stale;
}
void age(ReadinessRaw& readiness, Millis now, Millis limit) noexcept {
    if (readiness.validity != Validity::Valid) return;
    if (now < readiness.timestamp) readiness.validity = Validity::Invalid;
    else if (now - readiness.timestamp >= limit) readiness.validity = Validity::Stale;
}
}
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
        for (auto& signal : snapshot_.channels) { signal.validity = Validity::Unavailable; signal.status = Status::Disconnected; }
        snapshot_.supported_validity = Validity::Unavailable;
        snapshot_.support_validity.fill(Validity::Unavailable);
        snapshot_.readiness_since_clear.validity = Validity::Unavailable;
        snapshot_.readiness_this_cycle.validity = Validity::Unavailable;
        snapshot_.vin = VinInfo{};   // wipe the VIN from RAM on disconnect
        snapshot_.vin.status = Status::Disconnected;
        snapshot_.dtc = DtcInfo{};   // never show a code list from a previous link
        snapshot_.dtc.status = Status::Disconnected;
    }
}
Status Telemetry::apply(const Decoded& decoded, Millis now) noexcept {
    if (snapshot_.connection != Connection::Connected) return Status::Disconnected;
    if (now < snapshot_.timestamp) return Status::InvalidResponse;
    const auto pid = decoded.pid;
    std::size_t first = 0, count = 0;
    channel_range(pid, first, count);
    if (is_discovery_pid(pid)) {
        const auto index = discovery_index(pid);
        snapshot_.support[index] = decoded.bitmap;
        snapshot_.support_validity[index] = Validity::Valid;
        if (pid == 0x00) {
            snapshot_.supported_pids = decoded.bitmap;
            snapshot_.supported_validity = Validity::Valid;
            snapshot_.supported_timestamp = now;
        }
    } else if (pid == 0x41) {
        snapshot_.readiness_this_cycle = ReadinessRaw{decoded.bitmap, Validity::Valid, now};
    } else if (count == 0) {
        return Status::Unsupported;
    } else {
        auto mask = decoded.value_mask;
        auto values = decoded.values;
        if (mask == 0) { mask = 1; values[0] = decoded.value; }     // legacy single-value Decoded
        if (pid == 0x01) snapshot_.readiness_since_clear = ReadinessRaw{decoded.bitmap, Validity::Valid, now};
        for (std::size_t i = 0; i < count && i < values.size(); ++i) {
            auto& channel = snapshot_.channels[first + i];
            if (mask & (1u << i)) channel = Signal{values[i], now, Validity::Valid, true, Status::Ok, false};
            else channel = Signal{0, now, Validity::Unavailable, channel.has_history, Status::Unsupported, true};
        }
        if (const auto id = signal_id(pid); id && (mask & 1u))
            snapshot_.signals[static_cast<std::size_t>(*id)] = Signal{values[0], now, Validity::Valid, true, Status::Ok, false};
    }
    snapshot_.timestamp = now;
    snapshot_.last_status = Status::Ok;
    return Status::Ok;
}
Status Telemetry::apply_vin(const Frame& frame, Millis now) noexcept {
    if (snapshot_.connection != Connection::Connected) return Status::Disconnected;
    if (now < snapshot_.timestamp) return Status::InvalidResponse;
    VinInfo vin;
    if (!decode_vin(frame, vin.text)) return Status::InvalidResponse;
    vin.validity = Validity::Valid; vin.status = Status::Ok;
    snapshot_.vin = vin;
    snapshot_.timestamp = now;
    snapshot_.last_status = Status::Ok;
    return Status::Ok;
}
Status Telemetry::apply_dtcs(const Frame& frame, Millis now) noexcept {
    if (snapshot_.connection != Connection::Connected) return Status::Disconnected;
    if (now < snapshot_.timestamp) return Status::InvalidResponse;
    DtcInfo info;
    if (!decode_dtcs(frame, info.report)) return Status::InvalidResponse;
    info.validity = Validity::Valid; info.status = Status::Ok; info.timestamp = now;
    snapshot_.dtc = info;
    snapshot_.timestamp = now;
    snapshot_.last_status = Status::Ok;
    return Status::Ok;
}
void Telemetry::note(std::uint8_t pid, Status status, std::uint8_t mode) noexcept {
    snapshot_.last_status = status;
    const bool unavailable = unavailable_status(status);
    if (mode == 0x03) {
        if (status != Status::Timeout) {
            snapshot_.dtc = DtcInfo{};
            snapshot_.dtc.status = status;
            snapshot_.dtc.validity = unavailable ? Validity::Unavailable : Validity::Invalid;
        }
        return;
    }
    if (mode == 0x09) {
        if (pid == 0x02 && status != Status::Timeout) {
            snapshot_.vin = VinInfo{};
            snapshot_.vin.status = status;
            snapshot_.vin.validity = unavailable ? Validity::Unavailable : Validity::Invalid;
        }
        return;
    }
    if (pid == 0x00) {
        if (status != Status::Timeout) snapshot_.supported_validity = unavailable ? Validity::Unavailable : Validity::Invalid;
    }
    if (is_discovery_pid(pid)) {
        if (status != Status::Timeout)
            snapshot_.support_validity[discovery_index(pid)] = unavailable ? Validity::Unavailable : Validity::Invalid;
        return;
    }
    auto mark = [&](Signal& signal) {
        signal.status = status;
        signal.unsupported = status == Status::NoData || status == Status::Unsupported;
        if (status != Status::Timeout) signal.validity = unavailable ? Validity::Unavailable : Validity::Invalid;
    };
    if (pid == 0x41 || pid == 0x01) {
        auto& readiness = pid == 0x41 ? snapshot_.readiness_this_cycle : snapshot_.readiness_since_clear;
        if (status != Status::Timeout) readiness.validity = unavailable ? Validity::Unavailable : Validity::Invalid;
    }
    std::size_t first = 0, count = 0;
    channel_range(pid, first, count);
    for (std::size_t i = 0; i < count; ++i) mark(snapshot_.channels[first + i]);
    if (const auto id = signal_id(pid)) mark(snapshot_.signals[static_cast<std::size_t>(*id)]);
}
Snapshot Telemetry::snapshot(Millis now) const noexcept {
    auto copy = snapshot_;
    copy.timestamp = now;
    for (auto& signal : copy.signals) age(signal, now, stale_after_);
    for (std::size_t i = 0; i < copy.channels.size(); ++i) {
        const auto tier = channel_info(static_cast<Ch>(i)).tier;
        age(copy.channels[i], now, tier == Tier::Core ? stale_after_ : stale_after(tier));
    }
    if (copy.supported_validity == Validity::Valid &&
        (now < copy.supported_timestamp || now - copy.supported_timestamp >= stale_after_))
        copy.supported_validity = now < copy.supported_timestamp ? Validity::Invalid : Validity::Stale;
    age(copy.readiness_since_clear, now, stale_after(Tier::Slow));
    age(copy.readiness_this_cycle, now, stale_after(Tier::Slow));
    if (copy.dtc.validity == Validity::Valid) {
        if (now < copy.dtc.timestamp) copy.dtc.validity = Validity::Invalid;
        else if (now - copy.dtc.timestamp >= kDtcStaleMs) copy.dtc.validity = Validity::Stale;
    }
    return copy;
}
}
