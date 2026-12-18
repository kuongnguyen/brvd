#pragma once
// Portable Wi-Fi Station manager state machine (no ESP-IDF headers; host-testable).
// Mirrors brvd::bluetooth::Manager: paged scan snapshots, NVS credential persistence,
// password validation, and calm auto-reconnect backoff friendly to 2.4 GHz BLE coexistence.
#include <cstddef>
#include <cstdint>

namespace brvd::wifi {

constexpr std::size_t kMaxSsidLen = 32;
constexpr std::size_t kMaxPassLen = 63;
constexpr unsigned kPageSize = 4;

enum class Radio : std::uint8_t {
    Starting,
    Unavailable,
    Disabled,
    Ready,
    Scanning,
    ScanFailed
};

enum class Link : std::uint8_t {
    Disconnected,
    Connecting,
    Connected,
    AuthFailed,
    NotFound,
    TimedOut,
    Failed
};

enum class Security : std::uint8_t {
    Open,
    Secured,
    Enterprise
};

struct Network {
    char ssid[kMaxSsidLen + 1]{};
    int rssi{};
    Security security{Security::Secured};
};

struct Credentials {
    char ssid[kMaxSsidLen + 1]{};
    char password[kMaxPassLen + 1]{};
    Security security{Security::Secured};
};

struct Page {
    Radio radio{Radio::Starting};
    unsigned count{};
    Network rows[kPageSize]{};
};

struct Status {
    Link link{Link::Disconnected};
    char ssid[kMaxSsidLen + 1]{};
    char ip[16]{};
    int rssi{};
    bool time_synced{};
    char time_text[24]{};
    char detail[64]{};
};

struct Discovery {
    Page (*read)(unsigned first);
    void (*scan)();
    void (*set_enabled)(bool enabled);
};

struct StationTransport {
    virtual void start(const Credentials& credentials, std::uint32_t now) = 0;
    virtual Status poll(std::uint32_t now) = 0;
    virtual void disconnect() = 0;
protected:
    ~StationTransport() = default;
};

struct CredentialStore {
    virtual bool load(Credentials& out, bool& enabled_out) const = 0;
    virtual bool save(const Credentials& credentials) = 0;
    virtual void clear() = 0;
    virtual bool save_enabled(bool enabled) = 0;
protected:
    ~CredentialStore() = default;
};

bool valid_password(Security security, const char* password) noexcept;

class Manager {
public:
    Manager(Discovery discovery, StationTransport& transport, CredentialStore* store = nullptr);

    Page page(unsigned first) const;
    bool enabled() const noexcept { return enabled_; }
    void set_enabled(bool enable, std::uint32_t now);
    void scan(std::uint32_t now);
    void select(const Network& network);
    bool connect_saved(std::uint32_t now);
    bool connect_with_password(const char* password, std::uint32_t now);
    void disconnect();
    void forget_saved();
    void tick(std::uint32_t now);

    bool busy() const noexcept { return link_ == Link::Connecting || link_ == Link::Connected; }
    Link state() const noexcept { return link_; }
    const Network& selected() const noexcept { return selected_; }
    bool has_saved() const noexcept { return has_saved_; }
    const Credentials& saved() const noexcept { return saved_; }
    bool selected_is_saved() const noexcept;
    bool auto_reconnect_active() const noexcept { return enabled_ && has_saved_ && !auto_paused_; }
    const Status& status() const noexcept { return status_; }

    // Compact summary labels for the main Graphite Settings rows.
    void settings_wifi_label(char* out, std::size_t size) const;
    void settings_time_label(char* out, std::size_t size) const;

private:
    void load_store();
    void start_attempt(const Credentials& credentials, std::uint32_t now);
    void schedule_reconnect(std::uint32_t now);

    Discovery discovery_;
    StationTransport& transport_;
    CredentialStore* store_{};
    bool enabled_{true};
    bool has_saved_{false};
    bool auto_paused_{false};
    bool retry_scheduled_{false};
    unsigned reconnect_attempts_{};
    std::uint32_t started_{};
    std::uint32_t next_auto_at_{};
    Network selected_{};
    Credentials saved_{};
    Credentials active_creds_{};
    Link link_{Link::Disconnected};
    Status status_{};
};

} // namespace brvd::wifi
