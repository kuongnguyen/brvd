#pragma once
#include <cstdint>
#include <string_view>

static_assert(__cplusplus == 201703L, "Application-owned targets require C++17");
namespace brvd {
using Millis = std::uint64_t;
enum class Status { Ok, InvalidRequest, Disconnected, Busy, NoResponse, Timeout,
                    InvalidResponse, Overflow, Unsupported, WrongTransaction,
                    WrongState, Exhausted, NoData, Stopped, UnableToConnect };
enum class LifecycleState { Uninitialized, Initializing, Ready, Running, Degraded, Stopped, Failed };
enum class Validity { Unavailable, Valid, Stale, Invalid };
enum class Connection { Disconnected, Connected };
enum class Source { Simulated, Live };
std::string_view version() noexcept;
const char* name(Validity value) noexcept;
class Lifecycle {
public:
    LifecycleState state() const noexcept { return state_; }
    bool transition(LifecycleState next) noexcept;
private:
    LifecycleState state_{LifecycleState::Uninitialized};
};
}
