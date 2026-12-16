#pragma once

#include "elm_init.hpp"
#include "brvd/application.hpp"
#include <cstdint>

namespace brvd::bluetooth {

// Sequential read-only live OBD poller driving brvd::Application over BleObdTransport.
// Uses HeaderMode::CanHeaders (ATH1), selects 0105 vs 0167 from the 0100 capability
// bitmap, polls all 5 Drive Focus signals within the 2000 ms freshness window, and
// backs off to 2000 ms 0100 probes when ignition is off or the ECU stops responding.
class LivePoller {
public:
    LivePoller(const brvd::IClock& clock, brvd::IObdTransport& transport) noexcept;

    // Synchronize with current BLE GATT link readiness and step one tick.
    // Returns true if a new OBD transaction completed or connection state changed.
    bool step(bool link_ready, const ElmInitInfo& info) noexcept;

    bool active() const noexcept { return active_; }
    bool ecu_online() const noexcept { return ecu_online_; }
    std::uint8_t coolant_pid() const noexcept { return coolant_pid_; }
    std::uint32_t completed_polls() const noexcept { return completed_polls_; }
    std::uint32_t error_polls() const noexcept { return error_polls_; }
    brvd::Snapshot snapshot() const noexcept { return app_.snapshot(); }

private:
    static std::uint8_t choose_coolant_pid(bool ecu_online, std::uint32_t pids00) noexcept;

    const brvd::IClock& clock_;
    brvd::IObdTransport& transport_;
    brvd::Application app_;
    bool active_{false};
    bool ecu_online_{false};
    std::uint8_t coolant_pid_{0x67};
    std::uint8_t last_pid_{0x00};
    unsigned slot_{0};
    unsigned consecutive_errors_{0};
    brvd::Millis next_poll_at_{0};
    std::uint32_t completed_polls_{0};
    std::uint32_t error_polls_{0};
};

} // namespace brvd::bluetooth
