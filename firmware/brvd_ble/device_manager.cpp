#include "device_manager.hpp"

namespace brvd::bluetooth {
namespace {
constexpr Device fixtures[] = {
    {"Demo sensor", "02:00:00:00:00:01", -42, 0, Behavior::Normal},
    {"Pairing demo", "02:00:00:00:00:02", -56, 0, Behavior::Pair},
    {"Timeout demo", "02:00:00:00:00:03", -68, 0, Behavior::Silent},
    {"Retry demo", "02:00:00:00:00:04", -74, 0, Behavior::RejectOnce}
};
}
Page Manager::page(unsigned first) const {
    if (!demo) return live.read(first);
    Page result{};
    result.radio = demo_scanning ? Radio::Scanning : Radio::Ready;
    if (demo_scanned) {
        result.count = sizeof(fixtures) / sizeof(fixtures[0]);
        for (unsigned i = 0; i < page_size && first + i < result.count; ++i)
            result.rows[i] = fixtures[first + i];
    }
    return result;
}
bool Manager::busy() const {
    return link == Link::Connecting || link == Link::Pairing || link == Link::Connected;
}
void Manager::scan(std::uint32_t now) {
    if (busy()) return;
    const auto radio = page(0).radio;
    if (radio != Radio::Ready && radio != Radio::ScanFailed) return;
    selected = {};
    disconnect();
    if (demo) {
        demo_scanned = false;
        demo_scanning = true;
        scan_start = now;
    } else live.scan();
}
void Manager::switch_source() {
    if (busy()) return;
    selected = {};
    disconnect();
    demo = !demo;
}
void Manager::select(const Device& device) {
    if (busy()) return;
    selected = device;
    rejected = false;
    disconnect();
}
void Manager::connect(std::uint32_t now) {
    if (busy() || !selected.address[0] || page(0).radio != Radio::Ready) return;
    started = now;
    active_transport().start(selected, rejected, now);
    link = Link::Connecting;
}
void Manager::disconnect() {
    active_transport().disconnect();
    link = Link::Disconnected;
}
void Manager::pair() {
    if (link == Link::Pairing) active_transport().pair();
}
void Manager::link_detail(char* out, std::size_t size) const {
    if (!out || size == 0) return;
    if (demo) {
        out[0] = '\0';
        return;
    }
    active_transport().copy_detail(out, size);
}
void Manager::tick(std::uint32_t now) {
    if (demo_scanning && now - scan_start >= 600) {
        demo_scanned = true;
        demo_scanning = false;
    }
    if (!demo && selected.address[0] && page(0).radio != Radio::Ready) {
        selected = {};
        active_transport().disconnect();
        link = Link::Failed;
        return;
    }
    if (link == Link::Connected) {
        link = active_transport().poll(now);
        return;
    }
    if (link != Link::Connecting && link != Link::Pairing) return;
    const std::uint32_t timeout_ms = active_link_simulated() ? 8000u : 15000u;
    if (now - started >= timeout_ms) {
        active_transport().disconnect();
        link = Link::TimedOut;
        return;
    }
    link = active_transport().poll(now);
    if (link == Link::Failed) rejected = true;
}

void SimulatedTransport::start(const Device& peer, bool retry, std::uint32_t now) {
    behavior = peer.behavior;
    retrying = retry;
    started = now;
    result = Link::Connecting;
}
Link SimulatedTransport::poll(std::uint32_t now) {
    if (result != Link::Connecting || now - started < 600) return result;
    switch (behavior) {
    case Behavior::Silent: break;
    case Behavior::Pair: result = Link::Pairing; break;
    case Behavior::RejectOnce: result = retrying ? Link::Connected : Link::Failed; break;
    case Behavior::Normal: result = Link::Connected; break;
    }
    return result;
}
void SimulatedTransport::pair() {
    if (result == Link::Pairing) result = Link::Connected;
}
} // namespace brvd::bluetooth
