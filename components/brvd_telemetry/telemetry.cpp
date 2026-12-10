#include "brvd/telemetry.hpp"
namespace brvd {
void Telemetry::connection(Connection state, Millis now) noexcept {
    snapshot_.connection = state;
    snapshot_.timestamp = now;
    if (state == Connection::Disconnected) {
        for (auto& signal : snapshot_.signals) signal.validity = Validity::Unavailable;
        snapshot_.supported_validity = Validity::Unavailable;
    }
}
Snapshot Telemetry::snapshot(Millis now) const noexcept {
    auto copy = snapshot_;
    copy.timestamp = now;
    return copy;
}
}
