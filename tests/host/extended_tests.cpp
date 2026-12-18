// UX5 data-layer host tests: catalog, allowlist, decoders, ISO-TP, readiness, telemetry, fuel/trip.
// All vectors are literal and sanitized: the VIN below is a synthetic SAMPLE, never a real vehicle's.
#include "brvd/application.hpp"
#include "brvd/derived.hpp"
#include "brvd/simulator.hpp"
#include <cmath>
#include <iostream>
#include <string>

#define CHECK(expression) do { if (!(expression)) { std::cerr << __LINE__ << ": " #expression " FAIL\n"; return 1; } } while (false)
using namespace brvd;
namespace {
constexpr HeaderMode kCan = HeaderMode::CanHeaders;
bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) < eps; }
// Feeds a raw adapter response through the CAN-header parser and decodes it.
std::optional<Decoded> run(std::uint8_t pid, std::string_view text, Status* status = nullptr) {
    Elm327Parser parser;
    if (parser.begin(Request{pid}, 1, kCan) != Status::Ok) return std::nullopt;
    const auto result = parser.feed(1, text);
    if (status) *status = result;
    if (result != Status::Ok) return std::nullopt;
    return decode(parser.frame());
}
Status feed(Request request, std::string_view text, Elm327Parser& parser) {
    if (parser.begin(request, 1, kCan) != Status::Ok) return Status::InvalidRequest;
    return parser.feed(1, text);
}
constexpr const char* kVinFrames = "18DAF11010144902015A5341\r18DAF110214D504C45303030\r18DAF1102230303030303031\r>";
constexpr std::string_view kSampleVin = "ZSAMPLE0000000001";
Telemetry connected() { Telemetry t; t.connection(Connection::Connected, 0); return t; }
Decoded make(std::uint8_t pid, double a, double b = 0, std::uint8_t mask = 1) {
    Decoded d; d.pid = pid; d.value = a; d.values = {a, b}; d.value_mask = mask; return d;
}
}
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string_view test = argv[1];
    if (test == "catalog") {
        // Scan evidence: ECM bitmaps 0100/0120/0140/0160/0180.
        const std::array<std::uint32_t, 5> maps{0xB63CA813u, 0x901DA001u, 0x72C08C01u, 0x07100001u, 0x00000002u};
        for (auto pid : {0x01, 0x03, 0x04, 0x06, 0x07, 0x0b, 0x0c, 0x0d, 0x0e, 0x11, 0x15, 0x1c, 0x1f, 0x21, 0x24,
                         0x2c, 0x2d, 0x2e, 0x30, 0x31, 0x33, 0x42, 0x43, 0x44, 0x47, 0x49, 0x4a, 0x51, 0x55, 0x56,
                         0x66, 0x67, 0x68, 0x6c, 0x9f})
            CHECK(bitmap_supports(maps, static_cast<std::uint8_t>(pid)) && find_pid(static_cast<std::uint8_t>(pid)));
        for (auto pid : {0x05, 0x0f, 0x10, 0x2f, 0x5e}) CHECK(!bitmap_supports(maps, static_cast<std::uint8_t>(pid)));
        CHECK(find_pid(0x0d) && find_pid(0x9f) && !find_pid(0x02) && !find_pid(0xff));
        CHECK(is_discovery_pid(0x00) && is_discovery_pid(0x80) && !is_discovery_pid(0x0d));
        CHECK(discovery_index(0x40) == 2 && discovery_index(0x0d) == 5);
        std::size_t first = 0, count = 0;
        channel_range(0x67, first, count); CHECK(first == static_cast<std::size_t>(Ch::Coolant1) && count == 2);
        channel_range(0x20, first, count); CHECK(count == 0);
        for (std::size_t i = 0; i < kChannelCount; ++i) {
            const auto& info = channel_info(static_cast<Ch>(i));
            CHECK(info.name && info.name[0]);
            std::size_t f = 0, c = 0; channel_range(info.pid, f, c); CHECK(i >= f && i < f + c);
        }
        CHECK(stale_after(Tier::Core) == 2000 && stale_after(Tier::Slow) > stale_after(Tier::Fast));
        CHECK(valid_vin("ZSAMPLE0000000001") && !valid_vin("ZSAMPLE000000000") && !valid_vin("ZSAMPLE000000000I") &&
              !valid_vin("ZSAMPLE000000000O") && !valid_vin("ZSAMPLE000000000Q") && !valid_vin("ZSAMPLE0000000a01"));
        CHECK(parse_adapter_voltage("13.3V") && near(*parse_adapter_voltage("13.3V"), 13.3));
        CHECK(near(*parse_adapter_voltage(">13.3V\r"), 13.3));
        for (auto bad : {"", "V", "13.3", "NO DATA", "-1V", "99.9V", "1.2.3V", "?"}) CHECK(!parse_adapter_voltage(bad));
    } else if (test == "allowlist") {
        for (auto text : {"0100", "0101", "0120", "0140", "0160", "0180", "010D", "0167", "0168", "019F", "0902", "01 0c"})
            CHECK(parse_request(text));
        CHECK(parse_request("0902")->mode == 0x09 && parse_request("0902")->pid == 0x02);
        CHECK(request_text(*parse_request("0902")) == "0902");
        CHECK(parse_request("03") && parse_request("03")->mode == 0x03 && request_text(*parse_request(" 03\r")) == "03");
        for (auto text : {"", "09", "0901", "0903", "0904", "090A", "0300", "03 00", "0301", "3", "04", "07", "0A", "0105 0C", "0102", "01FF",
                          "010F", "0110", "015E", "ATRV", "ATZ", "AT", "0902\r0902", "090 2", "0902;", "22F500", "2101"})
            CHECK(!parse_request(text));
        FakeClock clock; SimulatedObdTransport transport(clock); transport.connect();
        std::uint64_t id = 999;
        for (auto text : {"0120", "0140", "0101", "0902", "03"}) CHECK(transport.submit(text, id) == Status::InvalidRequest && id == 999);
        for (auto pid : kAllowedPids) { CHECK(transport.submit(request_text(Request{pid}), id) == Status::Ok); transport.cancel(); }
    } else if (test == "dtc") {
        const Request request{0x00, 0x03};
        Elm327Parser parser; DtcReport report;
        // Two codes in one CAN frame: P0133, P0301.
        CHECK(feed(request, "18DAF11006430201330301\r>", parser) == Status::Ok);
        CHECK(decode_dtcs(parser.frame(), report) && report.reported == 2 && report.count == 2);
        CHECK(std::string(report.codes[0].data()) == "P0133" && std::string(report.codes[1].data()) == "P0301");
        // No stored codes: 43 00.
        CHECK(feed(request, "18DAF110024300\r>", parser) == Status::Ok);
        CHECK(decode_dtcs(parser.frame(), report) && report.reported == 0 && report.count == 0);
        // Five codes through ISO-TP first + consecutive frame, all four SAE letters.
        CHECK(feed(request, "18DAF110100C430501330301\r18DAF110210420C100B234\r>", parser) == Status::Ok);
        CHECK(decode_dtcs(parser.frame(), report) && report.reported == 5 && report.count == 5);
        CHECK(std::string(report.codes[2].data()) == "P0420" && std::string(report.codes[3].data()) == "U0100" &&
              std::string(report.codes[4].data()) == "B3234");
        // Padding 0000 is announced but not a code.
        CHECK(feed(request, "18DAF11006430201330000\r>", parser) == Status::Ok);
        CHECK(decode_dtcs(parser.frame(), report) && report.reported == 2 && report.count == 1);
        // Echo, SEARCHING and a second ECU: the preferred ECM (18DAF110) wins.
        CHECK(parser.begin(request, 1, kCan, 0x18DAF110u) == Status::Ok);
        CHECK(parser.feed(1, "03\rSEARCHING...\r18DAF11E024300\r18DAF11006430201330301\r>") == Status::Ok);
        CHECK(decode_dtcs(parser.frame(), report) && report.count == 2 && parser.frame().ecu == 0x18DAF110u);
        // Malformed: count disagrees with the length, wrong service, too many codes, truncated multi-frame.
        CHECK(feed(request, "18DAF1100443020133\r>", parser) == Status::InvalidResponse);
        CHECK(feed(request, "18DAF110034101FF\r>", parser) != Status::Ok);
        CHECK(feed(request, "18DAF1100443110133\r>", parser) == Status::InvalidResponse);
        CHECK(feed(request, "18DAF110100C430501330301\r>", parser) != Status::Ok);
        CHECK(feed(request, "NO DATA\r>", parser) == Status::NoData);
        // Other modes never decode as DTCs.
        Frame wrong; wrong.mode = 0x41; wrong.pid = 0; CHECK(!decode_dtcs(wrong, report));
        // Telemetry: valid list, NO DATA clears it, disconnect clears it, ageing marks it stale.
        Telemetry t = connected();
        CHECK(feed(request, "18DAF11006430201330301\r>", parser) == Status::Ok);
        CHECK(t.apply_dtcs(parser.frame(), 1000) == Status::Ok);
        auto s = t.snapshot(2000);
        CHECK(s.dtc.validity == Validity::Valid && s.dtc.report.count == 2);
        CHECK(t.snapshot(1000 + kDtcStaleMs).dtc.validity == Validity::Stale);
        t.note(0x00, Status::Timeout, 0x03);
        CHECK(t.snapshot(2000).dtc.validity == Validity::Valid);                  // timeout keeps the last list (ages out)
        t.note(0x00, Status::NoData, 0x03);
        s = t.snapshot(3000);
        CHECK(s.dtc.validity == Validity::Unavailable && s.dtc.status == Status::NoData && s.dtc.report.count == 0);
        CHECK(t.apply_dtcs(parser.frame(), 4000) == Status::Ok);
        t.connection(Connection::Disconnected, 5000);
        s = t.snapshot(5000);
        CHECK(s.dtc.validity == Validity::Unavailable && s.dtc.report.count == 0);
        Telemetry off; CHECK(off.apply_dtcs(parser.frame(), 1) == Status::Disconnected);
    } else if (test == "decode") {
        // Idle-scan style literal responses (ECM 18DAF110).
        struct V { std::uint8_t pid; const char* text; double a; double b; std::uint8_t mask; };
        const V vectors[] = {
            {0x0c, "18DAF11004410C0B0C\r>", 707, 0, 1},
            {0x67, "18DAF110054167037D6E\r>", 85, 70, 3},
            {0x66, "18DAF1100741660100320000\r>", 1.5625, 0, 1},
            {0x6c, "18DAF11007416C030B0A0000\r>", 4.3137254902, 3.9215686275, 3},
            {0x06, "18DAF1100341067D\r>", -2.34375, 0, 1},
            {0x0b, "18DAF11003410B1E\r>", 30, 0, 1},
            {0x33, "18DAF11003413364\r>", 100, 0, 1},
            {0x51, "18DAF11003415101\r>", 1, 0, 1},
            {0x31, "18DAF110044131024F\r>", 591, 0, 1},
        };
        for (const auto& v : vectors) {
            Status status = Status::NoResponse;
            const auto d = run(v.pid, v.text, &status);
            CHECK(d && d->pid == v.pid);
            CHECK(near(d->values[0], v.a, 1e-6) && d->value_mask == v.mask);
            if (v.mask & 2) CHECK(near(d->values[1], v.b, 1e-6));
        }
        // PID 67 must reject missing sensor-1 bit; unknown PIDs and wrong payload lengths are rejected.
        CHECK(!run(0x67, "18DAF110054167027D6E\r>"));
        CHECK(!run(0x0c, "18DAF11003410C0B\r>"));
        CHECK(!run(0x0c, "18DAF11005410C0B0C00\r>"));
        // 0168 / 019F multi-frame (ISO-TP) from the scan.
        const auto iat = run(0x68, "18DAF1101009416803686A00\r18DAF1102100000055555555\r>");
        CHECK(iat && iat->value_mask == 3 && near(iat->values[0], 64) && near(iat->values[1], 66));
        const auto fuel = run(0x9f, "18DAF110100B419F01FF0000\r18DAF1102100000000005555\r>");
        CHECK(fuel && fuel->pid == 0x9f);
    } else if (test == "readiness") {
        const auto d = run(0x01, "18DAF1100641010007E181\r>");
        CHECK(d && d->bitmap == 0x0007E181u && d->value_mask == 3 && d->values[0] == 0 && d->values[1] == 0);
        const auto r = decode_readiness(d->bitmap);
        CHECK(r.valid && !r.mil && r.dtc_count == 0);
        auto m = [&](Monitor x) { return r.monitors[static_cast<std::size_t>(x)]; };
        for (auto x : {Monitor::Misfire, Monitor::FuelSystem, Monitor::Components, Monitor::Oxygen, Monitor::OxygenHeater})
            CHECK(m(x).available && m(x).complete);
        for (auto x : {Monitor::Catalyst, Monitor::Egr}) CHECK(m(x).available && !m(x).complete);
        for (auto x : {Monitor::HeatedCatalyst, Monitor::Evaporative, Monitor::SecondaryAir, Monitor::AcRefrigerant})
            CHECK(!m(x).available);
        const auto cycle = run(0x41, "18DAF11006414100040000\r>");
        CHECK(cycle && cycle->bitmap == 0x00040000u);
        const auto mil = decode_readiness(0x82000000u);          // MIL on, 2 DTCs
        CHECK(mil.valid && mil.mil && mil.dtc_count == 2);
        CHECK(!decode_readiness(0x00080000u).valid);             // compression-ignition mapping is not decoded
        CHECK(std::string(monitor_name(Monitor::Catalyst)) != "");
    } else if (test == "isotp") {
        Elm327Parser parser;
        CHECK(feed(Request{0x02, 0x09}, kVinFrames, parser) == Status::Ok);
        std::array<char, 18> vin{};
        CHECK(decode_vin(parser.frame(), vin) && std::string_view(vin.data()) == kSampleVin);
        CHECK(parser.frame().ecu == 0x18DAF110u);
        // Non-ECM answers must not win over the ECM, in any order.
        const std::string other = "18DAF11E04410C0000\r";
        Elm327Parser mixed;
        CHECK(feed(Request{0x0c}, other + "18DAF11004410C0B0C\r>", mixed) == Status::Ok);
        CHECK(mixed.frame().ecu == 0x18DAF110u && decode(mixed.frame())->values[0] == 707);
        Elm327Parser mixed2;
        CHECK(feed(Request{0x0c}, "18DAF11004410C0B0C\r" + other + ">", mixed2) == Status::Ok);
        CHECK(mixed2.frame().ecu == 0x18DAF110u);
        // Malformed sequences must be rejected, never decoded.
        const char* bad[] = {
            "18DAF110214D504C45303030\r>",                                           // consecutive frame without FF
            "18DAF11010144902015A5341\r18DAF1102230303030303031\r>",                  // wrong sequence number
            "18DAF11010144902015A5341\r18DAF11010144902015A5341\r>",                   // duplicate first frame
            "18DAF11010144902015A5341\r>",                                            // truncated
            "18DAF110300000\r>",                                                     // flow-control frame
        };
        for (const char* text : bad) {
            Elm327Parser p;
            const auto s = feed(Request{0x02, 0x09}, text, p);
            std::array<char, 18> out{};
            CHECK(s != Status::Ok || !decode_vin(p.frame(), out));
        }
        // Valid framing but invalid VIN characters are rejected by decode_vin.
        Elm327Parser invalid;
        const auto s = feed(Request{0x02, 0x09}, "18DAF11010144902015A4F41\r18DAF110214D504C45303030\r18DAF1102230303030303031\r>", invalid);
        std::array<char, 18> out{};
        CHECK(s != Status::Ok || !decode_vin(invalid.frame(), out));
        // A Mode 01 request must never accept a Mode 09 answer and vice versa.
        Elm327Parser mode_mix;
        CHECK(feed(Request{0x0c}, kVinFrames, mode_mix) != Status::Ok);
    } else if (test == "telemetry") {
        auto t = connected();
        // Core PIDs keep the legacy signal mapping.
        CHECK(t.apply(make(0x0c, 800), 100) == Status::Ok);
        CHECK(t.apply(Decoded{0x0d, 42, 0}, 100) == Status::Ok);       // legacy single-value Decoded
        auto s = t.snapshot(200);
        CHECK(s.signals[1].validity == Validity::Valid && s.signals[1].value == 800);
        CHECK(s.signals[0].value == 42 && s.channels[static_cast<std::size_t>(Ch::Speed)].value == 42);
        // 0167 → coolant signal + two channels; second sensor missing → unavailable.
        CHECK(t.apply(make(0x67, 85, 70, 3), 300) == Status::Ok);
        s = t.snapshot(310);
        CHECK(s.signals[2].value == 85 && s.channels[static_cast<std::size_t>(Ch::Coolant2)].value == 70);
        CHECK(t.apply(make(0x67, 85, 0, 1), 400) == Status::Ok);
        s = t.snapshot(410);
        CHECK(s.channels[static_cast<std::size_t>(Ch::Coolant2)].validity == Validity::Unavailable);
        // Per-tier freshness: core goes stale at 2 s; slow channels survive until 30 s.
        CHECK(t.apply(make(0x68, 64, 66, 3), 1000) == Status::Ok);
        s = t.snapshot(1000 + 29999);
        CHECK(s.channels[static_cast<std::size_t>(Ch::Iat1)].validity == Validity::Valid);
        CHECK(s.signals[1].validity == Validity::Stale);
        s = t.snapshot(1000 + 30000);
        CHECK(s.channels[static_cast<std::size_t>(Ch::Iat1)].validity == Validity::Stale);
        // Discovery bitmaps + 0100 legacy mirror.
        Decoded bitmap; bitmap.pid = 0x20; bitmap.bitmap = 0x901DA001u;
        CHECK(t.apply(bitmap, 1100) == Status::Ok);
        bitmap.pid = 0x00; bitmap.bitmap = 0xB63CA813u;
        CHECK(t.apply(bitmap, 1100) == Status::Ok);
        s = t.snapshot(1200);
        CHECK(s.support[1] == 0x901DA001u && s.support[0] == 0xB63CA813u && s.supported_pids == 0xB63CA813u);
        CHECK(s.support_validity[2] == Validity::Unavailable && s.supported_validity == Validity::Valid);
        // Readiness raw (since clear / this cycle).
        Decoded ready; ready.pid = 0x01; ready.bitmap = 0x0007E181u; ready.value_mask = 3;
        CHECK(t.apply(ready, 1300) == Status::Ok);
        ready.pid = 0x41; ready.bitmap = 0x00040000u; ready.value_mask = 0;
        CHECK(t.apply(ready, 1300) == Status::Ok);
        s = t.snapshot(1400);
        CHECK(s.readiness_since_clear.validity == Validity::Valid && s.readiness_since_clear.raw == 0x0007E181u);
        CHECK(s.readiness_this_cycle.raw == 0x00040000u);
        // Unknown PID is not accepted into telemetry.
        CHECK(t.apply(make(0x02, 1), 1500) == Status::Unsupported);
        // note(): NO DATA marks channels unavailable/unsupported; timeout keeps last validity.
        t.note(0x66, Status::NoData);
        s = t.snapshot(1600);
        CHECK(s.channels[static_cast<std::size_t>(Ch::MafA)].validity == Validity::Unavailable &&
              s.channels[static_cast<std::size_t>(Ch::MafA)].unsupported);
        t.note(0x68, Status::Timeout);
        CHECK(t.snapshot(1600).channels[static_cast<std::size_t>(Ch::Iat1)].validity == Validity::Valid);
        // VIN: parsed once, kept in RAM only, wiped on disconnect, failure is explicit.
        Elm327Parser parser;
        CHECK(feed(Request{0x02, 0x09}, kVinFrames, parser) == Status::Ok);
        CHECK(t.apply_vin(parser.frame(), 1700) == Status::Ok);
        s = t.snapshot(1800);
        CHECK(s.vin.validity == Validity::Valid && std::string_view(s.vin.text.data()) == kSampleVin);
        t.connection(Connection::Disconnected, 1900);
        s = t.snapshot(2000);
        CHECK(s.vin.validity == Validity::Unavailable && s.vin.text[0] == '\0');
        CHECK(s.channels[static_cast<std::size_t>(Ch::Iat1)].validity == Validity::Unavailable);
        CHECK(s.readiness_since_clear.validity == Validity::Unavailable && s.support_validity[0] == Validity::Unavailable);
        CHECK(t.apply_vin(parser.frame(), 2100) == Status::Disconnected);
        t.connection(Connection::Connected, 2200);
        t.note(0x02, Status::NoData, 0x09);
        s = t.snapshot(2300);
        CHECK(s.vin.validity == Validity::Unavailable && s.vin.status == Status::NoData && s.vin.text[0] == '\0');
        // Application path: Mode 09 request goes through apply_vin, never through decode().
    } else if (test == "derived") {
        CHECK(near(*fuel_rate_lph(2.0, 1.0), 2.0 * 3600.0 / (14.7 * 745.0)));
        CHECK(near(*fuel_rate_lph(2.0, 1.0), 0.65744, 1e-4) && near(*fuel_rate_lph(12.0, 1.0), 3.9446, 1e-3));
        CHECK(near(*fuel_rate_lph(6.0, 1.0, FuelConfig{14.7, 745.0, 1.1}), *fuel_rate_lph(6.0, 1.0) * 1.1));
        CHECK(!fuel_rate_lph(-1, 1) && !fuel_rate_lph(2, 0) && !fuel_rate_lph(2, -1) && !fuel_rate_lph(2, 1, FuelConfig{0, 745, 1}));
        auto t = connected();
        TripAccumulator trip;
        auto cycle = [&](Millis now, double speed, double rpm, double maf, double lambda, bool fuel_type, bool with_maf = true) {
            CHECK(t.apply(make(0x0d, speed), now) == Status::Ok);
            CHECK(t.apply(make(0x0c, rpm), now) == Status::Ok);
            if (fuel_type) CHECK(t.apply(make(0x51, 1), now) == Status::Ok);
            if (with_maf) CHECK(t.apply(make(0x66, maf), now) == Status::Ok);
            if (lambda > 0) CHECK(t.apply(make(0x44, lambda), now) == Status::Ok);
            trip.update(t.snapshot(now));
            return 0;
        };
        // 60 s at 60 km/h, MAF 6 g/s, lambda 1: 1.0 km and rate-based fuel.
        for (Millis now = 0; now <= 60000; now += 1000)
            if (cycle(now, 60, 2000, 6, 1.0, true)) return 1;
        const auto& s = trip.summary();
        const double rate = 6.0 * 3600.0 / (14.7 * 745.0);
        CHECK(near(s.elapsed_s, 60) && near(s.engine_s, 60) && near(s.moving_s, 60));
        CHECK(near(s.distance_km, 1.0, 1e-6) && s.fuel_available && !s.reduced_accuracy);
        CHECK(near(s.fuel_l, rate / 60.0, 1e-6));
        CHECK(s.avg_valid && near(s.avg_l100, 100.0 * rate / 60.0, 1e-6));
        CHECK(s.inst_valid && near(s.inst_l100, 100.0 * rate / 60.0, 1e-6) && near(*s.rate_lph, rate, 1e-9));
        // Standstill: no instantaneous L/100 km (never infinite), average is kept.
        for (Millis now = 61000; now <= 65000; now += 1000)
            if (cycle(now, 0, 800, 1.6, 1.0, true)) return 1;
        CHECK(!trip.summary().inst_valid && trip.summary().avg_valid && std::isfinite(trip.summary().avg_l100));
        CHECK(trip.summary().rate_lph && trip.summary().engine_s > 60);
        // Lambda unavailable: lambda=1 assumed and flagged as reduced accuracy.
        auto t2 = connected(); TripAccumulator trip2;
        for (Millis now = 0; now <= 10000; now += 1000) {
            CHECK(t2.apply(make(0x0d, 50), now) == Status::Ok); CHECK(t2.apply(make(0x0c, 2000), now) == Status::Ok);
            CHECK(t2.apply(make(0x51, 1), now) == Status::Ok); CHECK(t2.apply(make(0x66, 5), now) == Status::Ok);
            trip2.update(t2.snapshot(now));
        }
        CHECK(trip2.summary().fuel_available && trip2.summary().reduced_accuracy);
        // Fuel type missing or not gasoline: distance counts, no fuel estimate.
        auto t3 = connected(); TripAccumulator trip3;
        for (Millis now = 0; now <= 10000; now += 1000) {
            CHECK(t3.apply(make(0x0d, 50), now) == Status::Ok); CHECK(t3.apply(make(0x66, 5), now) == Status::Ok);
            trip3.update(t3.snapshot(now));
        }
        CHECK(trip3.summary().distance_km > 0.1 && !trip3.summary().fuel_available && !trip3.summary().rate_lph);
        CHECK(t3.apply(make(0x51, 4), 10000) == Status::Ok);
        trip3.update(t3.snapshot(10000)); CHECK(!trip3.summary().rate_lph);
        // Gap > 2 s is capped; a backwards clock never adds time.
        auto t4 = connected(); TripAccumulator trip4;
        CHECK(t4.apply(make(0x0d, 36), 0) == Status::Ok); trip4.update(t4.snapshot(0));
        CHECK(t4.apply(make(0x0d, 36), 20000) == Status::Ok); trip4.update(t4.snapshot(20000));
        CHECK(near(trip4.summary().elapsed_s, 2.0));
        trip4.update(t4.snapshot(10000)); CHECK(near(trip4.summary().elapsed_s, 2.0));
        trip4.reset(); CHECK(trip4.summary().elapsed_s == 0 && !trip4.summary().fuel_available);
    } else {
        return 2;
    }
    return 0;
}
