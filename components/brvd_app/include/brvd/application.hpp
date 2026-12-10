#pragma once
#include "brvd/obd.hpp"
#include "brvd/platform.hpp"
#include "brvd/telemetry.hpp"
namespace brvd {
class Application {
public:
    Application(const IClock& clock, IObdTransport& transport, ILogger* logger = nullptr) noexcept
        : clock_(clock), transport_(transport), logger_(logger) {}
    Status initialize() noexcept;
    Status start() noexcept;
    Status tick() noexcept;
    Status recover() noexcept;
    void shutdown() noexcept;
    LifecycleState state() const noexcept { return lifecycle_.state(); }
    Snapshot snapshot() const noexcept { return telemetry_.snapshot(clock_.now()); }
private:
    const IClock& clock_;
    IObdTransport& transport_;
    ILogger* logger_;
    Lifecycle lifecycle_{};
    Telemetry telemetry_{};
};
void run_firmware() noexcept;
}
