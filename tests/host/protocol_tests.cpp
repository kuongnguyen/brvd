#include "brvd/application.hpp"
#include "brvd/simulator.hpp"
#include <cmath>
#include <iostream>
#include <string>

#define CHECK(expression) do { if (!(expression)) { std::cerr << __LINE__ << ": " #expression " FAIL\n"; return 1; } } while (false)
using namespace brvd;
Status parse(std::string_view text, std::uint8_t pid = 0x0d) {
    Elm327Parser parser;
    if (parser.begin(Request{pid}, 1) != Status::Ok) return Status::InvalidRequest;
    return parser.feed(1, text);
}
class LateTransport final : public IObdTransport {
public:
    explicit LateTransport(const IClock& clock) : inner(clock) {}
    SimulatedObdTransport inner;
    bool inject{false};
    Status connect() noexcept override { return inner.connect(); }
    void disconnect() noexcept override { inner.disconnect(); }
    bool connected() const noexcept override { return inner.connected(); }
    Status submit(std::string_view text, std::uint64_t& id) noexcept override { return inner.submit(text, id); }
    void cancel() noexcept override { inner.cancel(); }
    Status receive(ResponseChunk& chunk) noexcept override {
        if (!inject) return inner.receive(chunk);
        inject = false;
        chunk = {}; chunk.transaction = 1;
        constexpr std::string_view old = "41 0D FF\r>";
        chunk.size = old.size();
        for (std::size_t i = 0; i < old.size(); ++i) chunk.bytes[i] = old[i];
        return Status::Ok;
    }
};
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string_view test = argv[1];
    if (test == "allowlist") {
        FakeClock clock; SimulatedObdTransport transport(clock); transport.connect();
        for (auto pid : kAllowedPids) {
            std::uint64_t id = 0;
            CHECK(parse_request(request_text(Request{pid}))->pid == pid);
            CHECK(transport.submit(request_text(Request{pid}), id) == Status::Ok && id > 0);
            transport.cancel();
        }
        CHECK(parse_request("\r 01\t0c \n")->pid == 0x0c);
        for (auto input : {"", "04", "0101", "0120", "0140", "0902", "ATZ", "0 10D", "010 D", "01\n0D", "010D010C", "010D;04", "010G", "010D>", "  010D           "}) {
            std::uint64_t id = 999;
            CHECK(!parse_request(input)); CHECK(transport.submit(input, id) == Status::InvalidRequest && id == 999);
        }
        const char null_request[] = {'0','1','0','D',0};
        CHECK(!parse_request({null_request, sizeof(null_request)}));
    } else if (test == "framing") {
        for (auto text : {"410d2a>", "\r\n\t41 0d 2a\r\n>", "010d\r41 0D 2A\r>", "01 0D\r\nSEARCHING...\r41\t0d\t2a\r>"}) CHECK(parse(text) == Status::Ok);
        Elm327Parser parser; CHECK(parser.begin(Request{0x0c}, 1) == Status::Ok);
        CHECK(parser.feed(1, "41 0c 1a f8\r>") == Status::Ok);
        const auto value = decode(parser.frame()); CHECK(value && value->value == 1726);
    } else if (test == "fragmentation") {
        const std::string response = "010D\rSEARCHING...\r41 0D 2A\r>";
        for (std::size_t split = 1; split < response.size(); ++split) {
            Elm327Parser parser; CHECK(parser.begin(Request{0x0d}, 9) == Status::Ok);
            CHECK(parser.feed(9, std::string_view(response).substr(0, split)) == Status::NoResponse);
            CHECK(parser.feed(9, std::string_view(response).substr(split)) == Status::Ok);
            CHECK(decode(parser.frame())->value == 42);
        }
        FakeClock clock; SimulatedObdTransport transport(clock); Application app(clock, transport);
        CHECK(app.initialize() == Status::Ok && app.start() == Status::Ok);
        ResponsePlan plan; plan.delay = 10; plan.fragment_gap = 2; plan.fragment_size = 1;
        CHECK(transport.set_plan(plan) == Status::Ok && app.request("010D") == Status::Ok);
        CHECK(app.tick() == Status::Ok && app.pending()); CHECK(clock.advance(9));
        CHECK(app.tick() == Status::Ok && app.pending()); CHECK(clock.advance(1));
        CHECK(app.tick() == Status::Ok && app.pending());
        for (unsigned i = 0; i < 9; ++i) { CHECK(clock.advance(2)); CHECK(app.tick() == Status::Ok); }
        CHECK(!app.pending() && app.snapshot().signals[0].validity == Validity::Valid);
    } else if (test == "tokens") {
        CHECK(parse("NO DATA\r>") == Status::NoData);
        CHECK(parse("STOPPED\r>") == Status::Stopped);
        CHECK(parse("UNABLE TO CONNECT\r>") == Status::UnableToConnect);
        CHECK(parse("?\r>") == Status::Unsupported);
        CHECK(parse("SEARCHING...\r>") == Status::InvalidResponse);
        CHECK(parse("NO DATA\r41 0D 00\r>") == Status::InvalidResponse);
    } else if (test == "malformed") {
        for (auto text : {"41 0D GG>", "41 0D>", "41 0D 1>", "41 0D 00 01>", "41 05 7D>", "7E8 03 41 0D 00>", "18DAF110 41 0D 00>", "10 06 41 0D 00>", "49 0D 00>", "41 0D 00\r41 0D 01>", "410D00410D01>", "41 0D 00>junk", "010D\r010D\r41 0D 00>"}) CHECK(parse(text) != Status::Ok);
        const char nul[] = {'4','1','0','D',0,'0','0','>'}; CHECK(parse({nul,sizeof(nul)}) == Status::InvalidResponse);
        CHECK(parse("41 0D 00") == Status::NoResponse);
    } else if (test == "overflow") {
        std::string exact(kResponseLimit - 10, ' '); exact += "41 0D 2A\r>";
        CHECK(exact.size() == kResponseLimit && parse(exact) == Status::Ok);
        CHECK(parse(" " + exact) == Status::Overflow);
        Elm327Parser parser; CHECK(parser.begin(Request{0x0d}, 1) == Status::Ok);
        CHECK(parser.feed(1, std::string(kResponseLimit + 1, ' ')) == Status::Overflow);
        CHECK(parser.feed(1, ">") == Status::Overflow);
        CHECK(parser.begin(Request{0x0d}, 2) == Status::Ok);
        CHECK(parser.feed(1, "41 0D FF>") == Status::WrongTransaction);
        CHECK(parser.feed(2, "41 0D 00>") == Status::Ok);
    } else if (test == "correspondence") {
        FakeClock clock; LateTransport transport(clock); Application app(clock, transport);
        CHECK(app.initialize() == Status::Ok && app.start() == Status::Ok);
        ResponsePlan drop; drop.drop = true; CHECK(transport.inner.set_plan(drop) == Status::Ok);
        CHECK(app.request("010D") == Status::Ok); CHECK(clock.advance(499));
        CHECK(app.tick() == Status::Ok && app.pending()); CHECK(clock.advance(1));
        CHECK(app.tick() == Status::Timeout && !app.pending());
        CHECK(transport.inner.set_plan({}) == Status::Ok); CHECK(app.request("010D") == Status::Ok);
        transport.inject = true;
        CHECK(app.tick() == Status::WrongTransaction && app.pending());
        CHECK(app.snapshot().signals[0].validity == Validity::Unavailable);
        CHECK(app.tick() == Status::Ok && !app.pending());
        CHECK(app.snapshot().signals[0].value == 0 && app.snapshot().signals[0].validity == Validity::Valid);
    } else if (test == "decoder") {
        struct Vector { std::uint8_t pid; std::array<std::uint8_t,4> bytes; std::size_t length; double expected; };
        const Vector vectors[] = {
            {0x05,{0,0,0,0},1,-40}, {0x05,{255,0,0,0},1,215}, {0x05,{125,0,0,0},1,85},
            {0x0c,{0,0,0,0},2,0}, {0x0c,{255,255,0,0},2,16383.75}, {0x0c,{0x1a,0xf8,0,0},2,1726},
            {0x0d,{0,0,0,0},1,0}, {0x0d,{255,0,0,0},1,255}, {0x0d,{42,0,0,0},1,42},
            {0x11,{0,0,0,0},1,0}, {0x11,{255,0,0,0},1,100}, {0x11,{128,0,0,0},1,50.19607843137255},
            {0x42,{0,0,0,0},2,0}, {0x42,{255,255,0,0},2,65.535}, {0x42,{0x36,0xb0,0,0},2,14}};
        for (const auto& vector : vectors) {
            Frame frame{0x41,vector.pid,vector.bytes,vector.length};
            const auto decoded = decode(frame); CHECK(decoded && std::abs(decoded->value-vector.expected) < 1e-9);
            frame.size = vector.length - 1; CHECK(!decode(frame));
            frame.size = vector.length + 1; CHECK(!decode(frame));
            frame.size = vector.length; frame.mode = 0x42; CHECK(!decode(frame));
        }
        for (auto bitmap : {0U,0xffffffffU,0x08188000U,0x80000001U}) {
            Frame frame{0x41,0x00,{static_cast<std::uint8_t>(bitmap>>24),static_cast<std::uint8_t>(bitmap>>16),static_cast<std::uint8_t>(bitmap>>8),static_cast<std::uint8_t>(bitmap)},4};
            CHECK(decode(frame)->bitmap == bitmap); frame.size = 3; CHECK(!decode(frame)); frame.size = 5; CHECK(!decode(frame));
        }
        CHECK(!decode(Frame{0x41,0x20,{},4}));
    } else if (test == "freshness") {
        Telemetry telemetry; telemetry.connection(Connection::Connected,0);
        CHECK(telemetry.apply(Decoded{0x0d,42,0},0) == Status::Ok);
        CHECK(telemetry.apply(Decoded{0x0c,800,0},1000) == Status::Ok);
        CHECK(telemetry.snapshot(1999).signals[0].validity == Validity::Valid);
        CHECK(telemetry.snapshot(2000).signals[0].validity == Validity::Stale);
        CHECK(telemetry.snapshot(2000).signals[1].validity == Validity::Valid);
        CHECK(telemetry.snapshot(2999).signals[1].validity == Validity::Valid);
        CHECK(telemetry.snapshot(3000).signals[1].validity == Validity::Stale);
        Telemetry short_window(50); short_window.connection(Connection::Connected,0); short_window.apply(Decoded{0x0d,0,0},0);
        CHECK(short_window.snapshot(49).signals[0].validity == Validity::Valid);
        CHECK(short_window.snapshot(50).signals[0].validity == Validity::Stale);
    } else if (test == "validity") {
        Telemetry telemetry;
        CHECK(telemetry.snapshot(0).signals[0].validity == Validity::Unavailable && !telemetry.snapshot(0).signals[0].has_history);
        CHECK(telemetry.apply(Decoded{0x0d,0,0},0) == Status::Disconnected);
        telemetry.connection(Connection::Connected,0); CHECK(telemetry.apply(Decoded{0x0d,0,0},0) == Status::Ok);
        telemetry.note(0x0d,Status::Timeout); CHECK(telemetry.snapshot(1999).signals[0].validity == Validity::Valid);
        telemetry.note(0x0d,Status::InvalidResponse);
        CHECK(telemetry.snapshot(0).signals[0].has_history && telemetry.snapshot(0).signals[0].value == 0 && telemetry.snapshot(0).signals[0].validity == Validity::Invalid);
        telemetry.note(0x0d,Status::NoData); CHECK(telemetry.snapshot(0).signals[0].unsupported && telemetry.snapshot(0).signals[0].validity == Validity::Unavailable);
        CHECK(telemetry.apply(Decoded{0x0d,42,0},10) == Status::Ok);
        CHECK(!telemetry.snapshot(10).signals[0].unsupported);
        telemetry.connection(Connection::Disconnected,20); telemetry.connection(Connection::Connected,30);
        CHECK(telemetry.snapshot(30).signals[0].value == 42 && telemetry.snapshot(30).signals[0].validity == Validity::Unavailable);
        CHECK(telemetry.apply(Decoded{0x05,-40,0},30) == Status::Ok && telemetry.snapshot(30).signals[2].validity == Validity::Valid);
        CHECK(telemetry.snapshot(30).signals[0].validity == Validity::Unavailable);
    } else return 2;
    std::cout << test << " PASS; source=SIMULATED\n";
    return 0;
}
