#pragma once
#include "brvd/scenarios.hpp"
#include <array>
#include <cstdio>

namespace brvd::ui {
// The existing desktop recorder, shared with the exception-free hardware runtime.
struct Frame { Snapshot snapshot; std::array<char, 32> event{}; };
struct Frames final : IScenarioObserver {
    std::array<Frame, 64> values{};
    std::size_t count = 0;
    bool overflow = false;
    void on_snapshot(const Snapshot& snapshot, std::string_view event) noexcept override {
        if (count == values.size()) { overflow = true; return; }
        auto& frame = values[count++];
        frame.snapshot = snapshot;
        std::snprintf(frame.event.data(), frame.event.size(), "%.*s", static_cast<int>(event.size()), event.data());
    }
};
inline constexpr std::array<std::uint64_t, 10> signatures{
    17344600963470586716ULL, 14097564768369074817ULL, 1257865556311635594ULL, 10144411106487428688ULL,
    10258362682708122073ULL, 16937088383538151745ULL, 3053586687712342466ULL, 6805524987781063921ULL,
    1016782294871450702ULL, 919073128169202170ULL};

inline bool collect_scenario(std::size_t selected, Frames& frames, ScenarioResult& result) noexcept {
    if (selected >= kScenarioIds.size()) return false;
    frames.count = 0;
    frames.overflow = false;
    result = run_scenario_observed(kScenarioIds[selected], frames);
    return result.passed && result.signature == signatures[selected] && !frames.overflow && frames.count != 0;
}
}
