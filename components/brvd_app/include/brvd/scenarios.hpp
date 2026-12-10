#pragma once
#include "brvd/platform.hpp"
#include <array>
namespace brvd {
inline constexpr std::array<std::string_view, 10> kScenarioIds{
    "S01", "S02", "S03", "S04", "S05", "S06", "S07", "S08", "S09", "S10"};
struct ScenarioResult { bool passed{false}; unsigned checks{0}; std::uint64_t signature{14695981039346656037ULL}; };
ScenarioResult run_scenario(std::string_view id, ILogger* trace = nullptr) noexcept;
}
