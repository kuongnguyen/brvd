#include "live_poller.hpp"

namespace brvd::bluetooth {
namespace {
constexpr brvd::Millis kLiveRequestTimeoutMs = 1000;
constexpr brvd::Millis kInterFrameGapMs = 20;
constexpr brvd::Millis kErrorRetryGapMs = 50;
constexpr brvd::Millis kEcuOfflineBackoffMs = 2000;
constexpr std::uint32_t kPid05SupportMask = 0x08000000u; // Bit 5 of PID 0100 bitmap (MSB=PID 01).
} // namespace

LivePoller::LivePoller(const brvd::IClock& clock, brvd::IObdTransport& transport) noexcept
    : clock_(clock), transport_(transport), app_(clock, transport) {
    app_.configure(brvd::Source::Live, brvd::HeaderMode::CanHeaders, 0, kLiveRequestTimeoutMs);
}

std::uint8_t LivePoller::choose_coolant_pid(bool ecu_online, std::uint32_t pids00) noexcept {
    if (ecu_online && (pids00 & kPid05SupportMask) != 0) {
        return 0x05;
    }
    return 0x67;
}

bool LivePoller::step(bool link_ready, const ElmInitInfo& info) noexcept {
    const brvd::Millis now = clock_.now();
    bool updated = false;

    if (!link_ready) {
        if (active_) {
            active_ = false;
            ecu_online_ = false;
            app_.shutdown();
            updated = true;
        }
        return updated;
    }

    if (!active_) {
        active_ = true;
        ecu_online_ = info.ecu_online;
        coolant_pid_ = choose_coolant_pid(info.ecu_online, info.supported_pids);
        slot_ = 0;
        consecutive_errors_ = 0;
        app_.configure(brvd::Source::Live, brvd::HeaderMode::CanHeaders,
                       info.ecu_header, kLiveRequestTimeoutMs);
        app_.reset();
        if (app_.initialize() == brvd::Status::Ok && app_.start() == brvd::Status::Ok) {
            next_poll_at_ = ecu_online_ ? now : (now + kEcuOfflineBackoffMs);
        } else {
            active_ = false;
        }
        return true;
    }

    const bool was_pending = app_.pending();
    const auto tick_status = app_.tick();
    if (tick_status == brvd::Status::Disconnected) {
        active_ = false;
        ecu_online_ = false;
        return true;
    }

    if (was_pending && !app_.pending()) {
        updated = true;
        const auto result = app_.last_result();
        if (result == brvd::Status::Ok) {
            ++completed_polls_;
            consecutive_errors_ = 0;
            if (last_pid_ == 0x00) {
                ecu_online_ = true;
                const auto snap = app_.snapshot();
                coolant_pid_ = choose_coolant_pid(true, snap.supported_pids);
                slot_ = 0;
            }
            next_poll_at_ = now + kInterFrameGapMs;
        } else if (result == brvd::Status::UnableToConnect ||
                   result == brvd::Status::NoData ||
                   result == brvd::Status::Stopped) {
            ++error_polls_;
            ++consecutive_errors_;
            if (last_pid_ == 0x00 || consecutive_errors_ >= 3) {
                ecu_online_ = false;
                next_poll_at_ = now + kEcuOfflineBackoffMs;
            } else {
                next_poll_at_ = now + kErrorRetryGapMs;
            }
        } else {
            ++error_polls_;
            ++consecutive_errors_;
            if (consecutive_errors_ >= 5) {
                ecu_online_ = false;
                next_poll_at_ = now + kEcuOfflineBackoffMs;
            } else {
                next_poll_at_ = now + kErrorRetryGapMs;
            }
        }
    }

    if (!app_.pending() && now >= next_poll_at_) {
        std::uint8_t next_pid = 0x00;
        if (!ecu_online_) {
            next_pid = 0x00;
        } else {
            const std::uint8_t schedule[5] = {0x0d, 0x0c, 0x11, coolant_pid_, 0x42};
            next_pid = schedule[slot_];
            slot_ = (slot_ + 1) % 5;
        }
        const auto text = brvd::request_text(brvd::Request{next_pid});
        if (!text.empty() && app_.request(text) == brvd::Status::Ok) {
            last_pid_ = next_pid;
        } else {
            next_poll_at_ = now + kErrorRetryGapMs;
        }
    }

    return updated;
}

} // namespace brvd::bluetooth
