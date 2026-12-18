#include "device_manager.hpp"
#include <cstring>

namespace brvd::bluetooth {
namespace {
constexpr Device fixtures[] = {
    {"Demo sensor", "02:00:00:00:00:01", -42, 0, Behavior::Normal},
    {"Pairing demo", "02:00:00:00:00:02", -56, 0, Behavior::Pair},
    {"Timeout demo", "02:00:00:00:00:03", -68, 0, Behavior::Silent},
    {"Retry demo", "02:00:00:00:00:04", -74, 0, Behavior::RejectOnce}
};
constexpr std::uint32_t kReconnectFirstDelayMs = 5000u;
constexpr std::uint32_t kReconnectSteadyDelayMs = 10000u;
}
void Manager::load_saved_peer() {
    if (!peer_store) return;
    Device loaded{};
    if (peer_store->load(loaded) && loaded.address[0]) {
        saved_peer = loaded;
        selected = loaded;
        has_saved = true;
        auto_paused = false;
        retry_scheduled = false;
        reconnect_attempts = 0;
    }
}
void Manager::schedule_reconnect(std::uint32_t now) {
    const std::uint32_t delay = reconnect_attempts == 0 ? kReconnectFirstDelayMs : kReconnectSteadyDelayMs;
    ++reconnect_attempts;
    retry_scheduled = true;
    next_auto_at = now + delay;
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
    if (!demo) {
        auto_paused = true;
        retry_scheduled = false;
    }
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
    if (!demo && has_saved) {
        selected = saved_peer;
        auto_paused = true;
        retry_scheduled = false;
    }
}
void Manager::select(const Device& device) {
    if (busy()) return;
    if (!demo) {
        auto_paused = true;
        retry_scheduled = false;
    }
    selected = device;
    rejected = false;
    disconnect();
}
void Manager::connect(std::uint32_t now) {
    if (busy() || !selected.address[0] || page(0).radio != Radio::Ready) return;
    if (!demo) {
        auto_paused = false;
        retry_scheduled = false;
        reconnect_attempts = 0;
    }
    started = now;
    active_transport().start(selected, rejected, now);
    link = Link::Connecting;
}
void Manager::disconnect() {
    if (!demo) {
        auto_paused = true;
        retry_scheduled = false;
    }
    active_transport().disconnect();
    link = Link::Disconnected;
}
void Manager::resume_saved_reconnect(std::uint32_t now) {
    if (demo || !has_saved) return;
    selected = saved_peer;
    rejected = false;
    auto_paused = false;
    retry_scheduled = false;
    reconnect_attempts = 0;
    next_auto_at = now;
}
void Manager::forget_saved() {
    if (!demo && busy()) {
        disconnect();
    }
    if (peer_store) {
        peer_store->clear();
    }
    saved_peer = {};
    has_saved = false;
    auto_paused = true;
    retry_scheduled = false;
    reconnect_attempts = 0;
    if (!demo) {
        selected = {};
    }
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
    const auto current_radio = page(0).radio;
    if (!demo && selected.address[0] &&
        (current_radio == Radio::Unavailable || current_radio == Radio::ScanFailed)) {
        selected = {};
        active_transport().disconnect();
        link = Link::Failed;
        retry_scheduled = false;
        return;
    }
    if (link == Link::Connected) {
        const Link next_link = active_transport().poll(now);
        if (next_link != Link::Connected) {
            link = next_link;
            if (!demo && has_saved && !auto_paused) {
                reconnect_attempts = 0;
                schedule_reconnect(now);
            }
        }
        return;
    }
    if (link == Link::Connecting || link == Link::Pairing) {
        const std::uint32_t timeout_ms = active_link_simulated() ? 8000u : 20000u;
        if (now - started >= timeout_ms) {
            active_transport().disconnect();
            link = Link::TimedOut;
            if (!demo && has_saved && !auto_paused) {
                schedule_reconnect(now);
            }
            return;
        }
        link = active_transport().poll(now);
        if (link == Link::Connected) {
            reconnect_attempts = 0;
            retry_scheduled = false;
            if (!demo && !active_link_simulated() && peer_store && selected.address[0]) {
                const bool changed = !has_saved ||
                    std::strcmp(saved_peer.address, selected.address) != 0 ||
                    saved_peer.address_type != selected.address_type ||
                    std::strcmp(saved_peer.name, selected.name) != 0;
                if (changed && peer_store->save(selected)) {
                    saved_peer = selected;
                    has_saved = true;
                }
            }
        } else if (link == Link::Failed || link == Link::TimedOut) {
            if (link == Link::Failed) rejected = true;
            if (!demo && has_saved && !auto_paused) {
                schedule_reconnect(now);
            }
        }
        return;
    }
    if (!demo && has_saved && !auto_paused &&
        (current_radio == Radio::Ready || current_radio == Radio::Scanning)) {
        const bool due = !retry_scheduled || static_cast<std::int32_t>(now - next_auto_at) >= 0;
        if (due) {
            selected = saved_peer;
            rejected = false;
            retry_scheduled = false;
            started = now;
            active_transport().start(selected, false, now);
            link = Link::Connecting;
        }
    }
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
