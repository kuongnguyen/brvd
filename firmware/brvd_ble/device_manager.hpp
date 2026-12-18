#pragma once
#include <cstddef>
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

// Only the simulator is wired in desktop tests. On firmware, live discovery
// binds to the NimBLE GATT transport while simulator mode stays isolated.
struct ConnectionTransport {
    virtual void start(const Device&, bool retry, std::uint32_t now) = 0;
    virtual Link poll(std::uint32_t now) = 0;
    virtual void pair() = 0;
    virtual void disconnect() = 0;
    virtual bool simulated() const { return false; }
    virtual void copy_detail(char* out, std::size_t size) const {
        if (out && size) out[0] = '\0';
    }
protected:
    ~ConnectionTransport() = default;
};

class SimulatedTransport final : public ConnectionTransport {
public:
    void start(const Device&, bool retry, std::uint32_t now) override;
    Link poll(std::uint32_t now) override;
    void pair() override;
    void disconnect() override { result = Link::Disconnected; }
    bool simulated() const override { return true; }
private:
    Behavior behavior{};
    Link result{Link::Disconnected};
    std::uint32_t started{};
    bool retrying{};
};

// Optional persistent storage for the last successfully connected live BLE adapter.
// Left null in desktop/simulator tests so BM01-BM10 and stateless tests stay isolated.
struct PeerStore {
    virtual bool load(Device& out) const = 0;
    virtual bool save(const Device& peer) = 0;
    virtual void clear() = 0;
protected:
    ~PeerStore() = default;
};

enum class PhoneSync {
    Idle,
    WaitingBoot,
    Pairing,
    ReadingTime,
    Synced,
    TimedOut,
    Failed
};

struct PhoneTimeStatus {
    PhoneSync state{PhoneSync::Idle};
    bool active{false};
    bool bonded{false};
    bool time_synced{false};
    unsigned remaining_sec{0};
    char time_text[24]{};
    char detail[64]{};
};

struct PhoneTimeControl {
    PhoneTimeStatus (*read)(){};
    bool (*start)(bool manual_pairing){};
    void (*stop)(){};
    void (*forget)(){};
    void (*tick)(std::uint32_t now_ms){};
};

class Manager {
public:
    Manager(Discovery discovery, ConnectionTransport& connection, PeerStore* store = nullptr)
        : live(discovery), live_transport(connection), sim_transport(connection), peer_store(store) {
        load_saved_peer();
    }
    Manager(Discovery discovery, ConnectionTransport& live_connection,
            ConnectionTransport& simulated_connection, PeerStore* store = nullptr)
        : live(discovery), live_transport(live_connection), sim_transport(simulated_connection), peer_store(store) {
        load_saved_peer();
    }
    Page page(unsigned first) const;
    void scan(std::uint32_t now);
    void switch_source();
    void select(const Device& device);
    void connect(std::uint32_t now);
    void disconnect();
    void resume_saved_reconnect(std::uint32_t now);
    void forget_saved();
    void pair();
    void tick(std::uint32_t now);
    bool busy() const;
    bool simulated() const { return demo; }
    bool active_link_simulated() const { return demo || active_transport().simulated(); }
    bool has_saved_peer() const { return has_saved; }
    const Device& saved() const { return saved_peer; }
    bool auto_reconnect_active() const { return !demo && has_saved && !auto_paused; }
    void link_detail(char* out, std::size_t size) const;
    Link state() const { return link; }
    const Device& peer() const { return selected; }
private:
    ConnectionTransport& active_transport() const { return demo ? sim_transport : live_transport; }
    void load_saved_peer();
    void schedule_reconnect(std::uint32_t now);
    Discovery live;
    ConnectionTransport& live_transport;
    ConnectionTransport& sim_transport;
    PeerStore* peer_store{};
    bool demo{}, rejected{}, demo_scanned{}, demo_scanning{};
    bool has_saved{}, auto_paused{}, retry_scheduled{};
    unsigned reconnect_attempts{};
    std::uint32_t scan_start{}, started{}, next_auto_at{};
    Device selected{};
    Device saved_peer{};
    Link link{Link::Disconnected};
};
} // namespace brvd::bluetooth
