#include "brvd/core.hpp"
#include "brvd/version_generated.hpp"
namespace brvd {
std::string_view version() noexcept { return BRVD_VERSION; }
const char* name(Validity value) noexcept {
    switch (value) {
    case Validity::Valid: return "Valid";
    case Validity::Stale: return "Stale";
    case Validity::Invalid: return "Invalid";
    case Validity::Unavailable: return "Unavailable";
    }
    return "Unavailable";
}
bool Lifecycle::transition(LifecycleState next) noexcept {
    bool allowed = false;
    switch (state_) {
    case LifecycleState::Uninitialized: allowed = next == LifecycleState::Initializing || next == LifecycleState::Stopped; break;
    case LifecycleState::Initializing: allowed = next == LifecycleState::Ready || next == LifecycleState::Failed || next == LifecycleState::Stopped; break;
    case LifecycleState::Ready: allowed = next == LifecycleState::Running || next == LifecycleState::Stopped; break;
    case LifecycleState::Running: allowed = next == LifecycleState::Degraded || next == LifecycleState::Stopped; break;
    case LifecycleState::Degraded: allowed = next == LifecycleState::Ready || next == LifecycleState::Stopped; break;
    case LifecycleState::Failed: allowed = next == LifecycleState::Stopped; break;
    case LifecycleState::Stopped: break;
    }
    if (allowed) state_ = next;
    return allowed;
}
}
