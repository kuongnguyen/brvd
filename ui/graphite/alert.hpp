#pragma once
// UX5 speed/RPM colour alert policy: pure functions, no LVGL, no allocation (contract §10).
// Advisory only: the original instrument cluster stays authoritative. Unknown/stale data never maps to a level.
#include <algorithm>
#include <cstdint>
namespace brvd::gfx {
enum class Level : std::uint8_t { Normal, Caution, Alarm };

struct AlertConfig {
    std::uint8_t version{1};
    bool enabled{true};
    bool cold_rule{true};
    std::uint16_t speed_limit_kmh{80};
    std::uint16_t rpm_caution{3500};
    std::uint16_t rpm_alarm{5000};
    bool operator==(const AlertConfig& o) const noexcept {
        return version == o.version && enabled == o.enabled && cold_rule == o.cold_rule &&
               speed_limit_kmh == o.speed_limit_kmh && rpm_caution == o.rpm_caution && rpm_alarm == o.rpm_alarm;
    }
};

constexpr int kSpeedMargin = 5, kSpeedHysteresis = 2, kRpmHysteresis = 100;
constexpr int kSpeedLimitMin = 30, kSpeedLimitMax = 200, kSpeedLimitStep = 5;
constexpr int kRpmMin = 1000, kRpmScale = 8000, kRpmStep = 100;
constexpr int kColdCoolantC = 60, kColdRpmCaution = 2500, kColdRpmAlarm = 3500;
constexpr int kSpeedPresets[5] = {50, 60, 80, 90, 100};

struct Thresholds { double caution, alarm; };

constexpr Thresholds speed_thresholds(const AlertConfig& config) noexcept {
    return {static_cast<double>(config.speed_limit_kmh - kSpeedMargin), static_cast<double>(config.speed_limit_kmh)};
}
// Cold engine (known coolant below 60 C) lowers the RPM thresholds; unknown coolant uses the warm thresholds.
constexpr Thresholds rpm_thresholds(const AlertConfig& config, bool coolant_current, double coolant_c) noexcept {
    double caution = config.rpm_caution, alarm = config.rpm_alarm;
    if (config.cold_rule && coolant_current && coolant_c < kColdCoolantC) {
        caution = std::min<double>(caution, kColdRpmCaution);
        alarm = std::min<double>(alarm, kColdRpmAlarm);
        if (alarm <= caution) alarm = caution + kRpmStep;
    }
    return {caution, alarm};
}
// Raises immediately at the threshold; lowers only after falling `hysteresis` below it.
constexpr Level classify(Level previous, double value, Thresholds t, double hysteresis) noexcept {
    const Level target = value >= t.alarm ? Level::Alarm : value >= t.caution ? Level::Caution : Level::Normal;
    if (target >= previous) return target;
    const Level held = value >= t.alarm - hysteresis ? Level::Alarm : value >= t.caution - hysteresis ? Level::Caution : Level::Normal;
    return held < previous ? held : previous;
}
// Stored settings are untrusted: unknown version -> defaults, otherwise clamp every field into its valid range.
inline AlertConfig sanitize(AlertConfig config) noexcept {
    if (config.version != 1) return AlertConfig{};
    config.speed_limit_kmh = static_cast<std::uint16_t>(std::clamp<int>(config.speed_limit_kmh, kSpeedLimitMin, kSpeedLimitMax));
    int caution = std::clamp<int>(config.rpm_caution, kRpmMin, kRpmScale - kRpmStep);
    int alarm = std::clamp<int>(config.rpm_alarm, caution + kRpmStep, kRpmScale);
    config.rpm_caution = static_cast<std::uint16_t>(caution);
    config.rpm_alarm = static_cast<std::uint16_t>(alarm);
    return config;
}
}
