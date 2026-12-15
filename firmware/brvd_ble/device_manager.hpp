#pragma once
#include <cstdint>

namespace brvd::bluetooth {
enum class Radio { Starting, Unavailable, Ready, Scanning, ScanFailed };
enum class Link { Disconnected, Connecting, Pairing, Connected, TimedOut, Failed };
enum class Behavior { Normal, Pair, Silent, RejectOnce };
struct Device {
    char name[32]{};
    char address[18]{};
    int rssi{};
    unsigned address_type{};
    Behavior behavior{};
};
constexpr unsigned page_size = 4;
struct Page {
    Radio radio{};
    unsigned count{};
    Device rows[page_size]{};
};

// Discovery snapshots copy a bounded page across the host/UI task boundary.
struct Discovery {
    Page (*read)(unsigned first);
    void (*scan)();
};

// Only the simulator is wired in this phase. A future GATT transport can
// implement this contract without exposing NimBLE events to LVGL.
struct ConnectionTransport {
    virtual void start(const Device&, bool retry, std::uint32_t now) = 0;
    virtual Link poll(std::uint32_t now) = 0;
    virtual void pair() = 0;
    virtual void disconnect() = 0;
protected:
    ~ConnectionTransport() = default;
};

class SimulatedTransport final : public ConnectionTransport {
public:
    void start(const Device&, bool retry, std::uint32_t now) override;
    Link poll(std::uint32_t now) override;
    void pair() override;
    void disconnect() override { result = Link::Disconnected; }
private:
    Behavior behavior{};
    Link result{Link::Disconnected};
    std::uint32_t started{};
    bool retrying{};
};

class Manager {
public:
    Manager(Discovery discovery, ConnectionTransport& connection) : live(discovery), transport(connection) {}
    Page page(unsigned first) const;
    void scan(std::uint32_t now);
    void switch_source();
    void select(const Device& device);
    void connect(std::uint32_t now);
    void disconnect();
    void pair();
    void tick(std::uint32_t now);
    bool busy() const;
    bool simulated() const { return demo; }
    Link state() const { return link; }
    const Device& peer() const { return selected; }
private:
    Discovery live;
    ConnectionTransport& transport;
    bool demo{}, rejected{}, demo_scanned{}, demo_scanning{};
    std::uint32_t scan_start{}, started{};
    Device selected{};
    Link link{Link::Disconnected};
};
} // namespace brvd::bluetooth
