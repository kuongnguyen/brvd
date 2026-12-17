#include "brvd/catalog.hpp"
namespace brvd {
namespace {
constexpr PidInfo kPids[] = {
    {0x00, 4, 4, "0100"}, {0x20, 4, 4, "0120"}, {0x40, 4, 4, "0140"}, {0x60, 4, 4, "0160"}, {0x80, 4, 4, "0180"},
    {0x01, 4, 4, "0101"}, {0x03, 2, 2, "0103"}, {0x04, 1, 1, "0104"}, {0x05, 1, 1, "0105"},
    {0x06, 1, 1, "0106"}, {0x07, 1, 1, "0107"}, {0x0b, 1, 1, "010B"}, {0x0c, 2, 2, "010C"},
    {0x0d, 1, 1, "010D"}, {0x0e, 1, 1, "010E"}, {0x11, 1, 1, "0111"}, {0x15, 2, 2, "0115"},
    {0x1c, 1, 1, "011C"}, {0x1f, 2, 2, "011F"}, {0x21, 2, 2, "0121"}, {0x24, 4, 4, "0124"},
    {0x2c, 1, 1, "012C"}, {0x2d, 1, 1, "012D"}, {0x2e, 1, 1, "012E"}, {0x30, 1, 1, "0130"},
    {0x31, 2, 2, "0131"}, {0x33, 1, 1, "0133"}, {0x41, 4, 4, "0141"}, {0x42, 2, 2, "0142"},
    {0x43, 2, 2, "0143"}, {0x44, 2, 2, "0144"}, {0x47, 1, 1, "0147"}, {0x49, 1, 1, "0149"},
    {0x4a, 1, 1, "014A"}, {0x51, 1, 1, "0151"}, {0x55, 1, 2, "0155"}, {0x56, 1, 2, "0156"},
    {0x66, 5, 5, "0166"}, {0x67, 3, 3, "0167"}, {0x68, 7, 7, "0168"}, {0x6c, 5, 5, "016C"},
    {0x9f, 9, 9, "019F"},
};
constexpr std::size_t kPidCount = sizeof(kPids) / sizeof(kPids[0]);
}
const std::array<ChannelInfo, kChannelCount> kChannels{{
    {"Vehicle speed", Unit::Kmh, 0x0d, Tier::Core},
    {"Engine RPM", Unit::Rpm, 0x0c, Tier::Core},
    {"Coolant (05)", Unit::Celsius, 0x05, Tier::Core},
    {"Throttle position", Unit::Percent, 0x11, Tier::Core},
    {"Control module voltage", Unit::Volt, 0x42, Tier::Core},
    {"Coolant sensor 1", Unit::Celsius, 0x67, Tier::Core},
    {"Coolant sensor 2", Unit::Celsius, 0x67, Tier::Core},
    {"Calculated engine load", Unit::Percent, 0x04, Tier::Fast},
    {"MAF sensor A", Unit::GramsPerSecond, 0x66, Tier::Fast},
    {"MAF sensor B", Unit::GramsPerSecond, 0x66, Tier::Fast},
    {"Commanded equivalence ratio", Unit::Ratio, 0x44, Tier::Fast},
    {"MIL", Unit::None, 0x01, Tier::Slow},
    {"DTC count", Unit::None, 0x01, Tier::Slow},
    {"Fuel system 1 status", Unit::None, 0x03, Tier::Slow},
    {"Fuel system 2 status", Unit::None, 0x03, Tier::Slow},
    {"Short term fuel trim B1", Unit::Percent, 0x06, Tier::Slow},
    {"Long term fuel trim B1", Unit::Percent, 0x07, Tier::Slow},
    {"Intake manifold pressure", Unit::KiloPascal, 0x0b, Tier::Slow},
    {"Timing advance", Unit::Degrees, 0x0e, Tier::Slow},
    {"O2 sensor B1S2 voltage", Unit::Volt, 0x15, Tier::Slow},
    {"O2 sensor B1S2 trim", Unit::Percent, 0x15, Tier::Slow},
    {"OBD standard", Unit::None, 0x1c, Tier::Slow},
    {"Run time since start", Unit::Seconds, 0x1f, Tier::Slow},
    {"Distance with MIL on", Unit::Kilometers, 0x21, Tier::Slow},
    {"O2 sensor 1 equivalence ratio", Unit::Ratio, 0x24, Tier::Slow},
    {"O2 sensor 1 voltage", Unit::Volt, 0x24, Tier::Slow},
    {"Commanded EGR", Unit::Percent, 0x2c, Tier::Slow},
    {"EGR error", Unit::Percent, 0x2d, Tier::Slow},
    {"Commanded evap purge", Unit::Percent, 0x2e, Tier::Slow},
    {"Warm-ups since codes cleared", Unit::None, 0x30, Tier::Slow},
    {"Distance since codes cleared", Unit::Kilometers, 0x31, Tier::Slow},
    {"Barometric pressure", Unit::KiloPascal, 0x33, Tier::Slow},
    {"Absolute load", Unit::Percent, 0x43, Tier::Slow},
    {"Absolute throttle B", Unit::Percent, 0x47, Tier::Slow},
    {"Accelerator pedal D", Unit::Percent, 0x49, Tier::Slow},
    {"Accelerator pedal E", Unit::Percent, 0x4a, Tier::Slow},
    {"Fuel type", Unit::None, 0x51, Tier::Slow},
    {"Secondary O2 short trim B1", Unit::Percent, 0x55, Tier::Slow},
    {"Secondary O2 short trim B3", Unit::Percent, 0x55, Tier::Slow},
    {"Secondary O2 long trim B1", Unit::Percent, 0x56, Tier::Slow},
    {"Secondary O2 long trim B3", Unit::Percent, 0x56, Tier::Slow},
    {"Intake air temperature 1", Unit::Celsius, 0x68, Tier::Slow},
    {"Intake air temperature 2", Unit::Celsius, 0x68, Tier::Slow},
    {"Commanded throttle actuator", Unit::Percent, 0x6c, Tier::Slow},
    {"Relative throttle position", Unit::Percent, 0x6c, Tier::Slow},
    {"Fuel system A use", Unit::Percent, 0x9f, Tier::Slow},
}};
const char* unit_text(Unit unit) noexcept {
    switch (unit) {
    case Unit::Percent: return "%"; case Unit::Celsius: return "\xc2\xb0" "C"; case Unit::Rpm: return "rpm";
    case Unit::Kmh: return "km/h"; case Unit::KiloPascal: return "kPa"; case Unit::GramsPerSecond: return "g/s";
    case Unit::Volt: return "V"; case Unit::Degrees: return "\xc2\xb0"; case Unit::Seconds: return "s";
    case Unit::Kilometers: return "km"; case Unit::Ratio: return ""; default: return "";
    }
}
const ChannelInfo& channel_info(Ch channel) noexcept { return kChannels[static_cast<std::size_t>(channel)]; }
void channel_range(std::uint8_t pid, std::size_t& first, std::size_t& count) noexcept {
    first = 0; count = 0;
    for (std::size_t i = 0; i < kChannelCount; ++i) {
        if (kChannels[i].pid != pid) continue;
        if (count == 0) first = i;
        ++count;
    }
}
const PidInfo* find_pid(std::uint8_t pid) noexcept {
    for (const auto& info : kPids) if (info.pid == pid) return &info;
    return nullptr;
}
bool is_discovery_pid(std::uint8_t pid) noexcept { return discovery_index(pid) < 5; }
std::size_t discovery_index(std::uint8_t pid) noexcept {
    return (pid % 0x20 == 0 && pid <= 0x80) ? pid / 0x20 : 5;
}
std::size_t catalog_pid_count() noexcept { return kPidCount; }
const PidInfo& catalog_pid_at(std::size_t index) noexcept { return kPids[index < kPidCount ? index : 0]; }
void payload_range(std::uint8_t mode, std::uint8_t pid, std::size_t& low, std::size_t& high) noexcept {
    low = high = 0;
    if (mode == 0x01) {
        if (const auto* info = find_pid(pid)) { low = info->min_payload; high = info->max_payload; }
    } else if (mode == 0x09 && pid == 0x02) {
        low = high = 18;   // message count (01) + 17 ASCII characters
    }
}
bool bitmap_supports(const std::array<std::uint32_t, 5>& bitmaps, std::uint8_t pid) noexcept {
    if (pid == 0 || pid > 0xa0) return false;
    const std::size_t range = static_cast<std::size_t>(pid - 1) / 0x20, bit = static_cast<std::size_t>(pid - 1) % 0x20;
    return range < bitmaps.size() && ((bitmaps[range] >> (31 - bit)) & 1u) != 0;
}
Readiness decode_readiness(std::uint32_t raw) noexcept {
    const auto a = static_cast<std::uint8_t>(raw >> 24), b = static_cast<std::uint8_t>(raw >> 16),
               c = static_cast<std::uint8_t>(raw >> 8), d = static_cast<std::uint8_t>(raw);
    Readiness readiness;
    readiness.mil = (a & 0x80u) != 0;
    readiness.dtc_count = static_cast<std::uint8_t>(a & 0x7fu);
    if ((b & 0x08u) != 0) return readiness;   // compression ignition: different mapping, not decoded
    readiness.valid = true;
    for (unsigned i = 0; i < 3; ++i) readiness.monitors[i] = {(b >> i & 1u) != 0, (b >> (4 + i) & 1u) == 0};
    for (unsigned i = 0; i < 8; ++i) readiness.monitors[3 + i] = {(c >> i & 1u) != 0, (d >> i & 1u) == 0};
    return readiness;
}
const char* monitor_name(Monitor monitor) noexcept {
    static const char* const names[] = {"Misfire", "Fuel system", "Components", "Catalyst", "Heated catalyst",
        "Evaporative system", "Secondary air", "A/C refrigerant", "Oxygen sensor", "Oxygen sensor heater", "EGR system"};
    const auto index = static_cast<std::size_t>(monitor);
    return index < sizeof(names) / sizeof(names[0]) ? names[index] : "";
}
bool valid_vin(std::string_view text) noexcept {
    if (text.size() != 17) return false;
    for (char c : text) {
        const bool digit = c >= '0' && c <= '9', letter = c >= 'A' && c <= 'Z';
        if (!(digit || letter) || c == 'I' || c == 'O' || c == 'Q') return false;
    }
    return true;
}
std::optional<double> parse_adapter_voltage(std::string_view text) noexcept {
    const auto space = [](char c) { return c == ' ' || c == '\r' || c == '\n' || c == '\t' || c == '>'; };
    while (!text.empty() && space(text.front())) text.remove_prefix(1);
    while (!text.empty() && space(text.back())) text.remove_suffix(1);
    if (text.size() < 2 || (text.back() != 'V' && text.back() != 'v')) return std::nullopt;
    text.remove_suffix(1);
    double whole = 0, fraction = 0, scale = 0.1;
    std::size_t digits = 0, index = 0;
    for (; index < text.size() && text[index] >= '0' && text[index] <= '9'; ++index, ++digits) whole = whole * 10 + (text[index] - '0');
    if (digits == 0 || digits > 2) return std::nullopt;
    if (index < text.size()) {
        if (text[index++] != '.' || index == text.size()) return std::nullopt;
        for (std::size_t fractional = 0; index < text.size(); ++index, ++fractional, scale /= 10) {
            if (text[index] < '0' || text[index] > '9' || fractional >= 2) return std::nullopt;
            fraction += (text[index] - '0') * scale;
        }
    }
    const double value = whole + fraction;
    return value <= 30.0 ? std::optional<double>(value) : std::nullopt;
}
}
