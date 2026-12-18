#include "wifi_test_platform.hpp"
#include "ble_manager.hpp"
#include "network_manager.hpp"
#include "wifi_manager.hpp"

#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

const char* const WIFI_EVENT = "WIFI_EVENT";
const char* const IP_EVENT = "IP_EVENT";

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// Simulated BLE state for wifi_manager startup coordination.
brvd::bluetooth::Radio g_fake_ble_radio = brvd::bluetooth::Radio::Ready;
brvd::bluetooth::Page fake_ble_read(unsigned) {
    brvd::bluetooth::Page p{};
    p.radio = g_fake_ble_radio;
    return p;
}
void fake_ble_scan() {}

// Captured logs to assert privacy (passwords never logged).
std::vector<std::string> g_logs;

// Simulated NVS storage.
unsigned char g_nvs_blob[256]{};
std::size_t g_nvs_blob_len = 0;
bool g_nvs_has_blob = false;
std::uint8_t g_nvs_enabled = 1;
bool g_nvs_has_enabled = false;

// Simulated ESP-IDF Wi-Fi & SNTP driver state.
esp_netif_t g_sta_netif{};
esp_event_handler_t g_wifi_handler = nullptr;
esp_event_handler_t g_ip_got_handler = nullptr;
esp_event_handler_t g_ip_lost_handler = nullptr;
esp_sntp_time_cb_t g_sntp_cb = nullptr;
unsigned g_sntp_starts = 0;
int g_wifi_init_fail_remaining = 0;
wifi_ps_type_t g_last_ps = WIFI_PS_NONE;
bool g_wifi_started = false;
bool g_connect_called = false;
bool g_disconnect_called = false;
wifi_sta_config_t g_last_sta_cfg{};
std::vector<wifi_ap_record_t> g_scan_records;
int g_connected_rssi = -51;

void (*g_captured_worker)(void*) = nullptr;

struct StopWorker {};
int g_worker_steps_left = 0;
void (*g_before_step)() = nullptr;

} // namespace

std::uint32_t ulTaskNotifyTake(int, TickType_t) {
    if (g_worker_steps_left <= 0) throw StopWorker{};
    --g_worker_steps_left;
    if (g_before_step) {
        auto fn = g_before_step;
        g_before_step = nullptr;
        fn();
    }
    return 1;
}

// ble_manager stubs required by wifi_manager.cpp
brvd::bluetooth::Discovery brvd_ble_discovery() { return {&fake_ble_read, &fake_ble_scan}; }
bool brvd_ble_init_nvs() { return true; }

void test_wifi_log(const char* tag, const char* fmt, ...) {
    char buf[256]{};
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    g_logs.emplace_back(std::string(tag ? tag : "") + ": " + buf);
}

int xTaskCreate(void (*task)(void*), const char*, unsigned, void*, int, TaskHandle_t* handle) {
    g_captured_worker = task;
    static int dummy_task = 1;
    if (handle) *handle = &dummy_task;
    return pdPASS;
}

esp_err_t nvs_open(const char*, nvs_open_mode_t, nvs_handle_t* out) {
    if (out) *out = 1;
    return ESP_OK;
}
esp_err_t nvs_get_blob(nvs_handle_t, const char*, void* out, std::size_t* len) {
    if (!g_nvs_has_blob) return ESP_ERR_NVS_NOT_FOUND;
    if (!out || !len || *len < g_nvs_blob_len) return ESP_ERR_NVS_INVALID_LENGTH;
    std::memcpy(out, g_nvs_blob, g_nvs_blob_len);
    *len = g_nvs_blob_len;
    return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t, const char*, const void* val, std::size_t len) {
    if (!val || len > sizeof(g_nvs_blob)) return ESP_ERR_NVS_INVALID_LENGTH;
    std::memcpy(g_nvs_blob, val, len);
    g_nvs_blob_len = len;
    g_nvs_has_blob = true;
    return ESP_OK;
}
esp_err_t nvs_get_u8(nvs_handle_t, const char*, std::uint8_t* out) {
    if (!g_nvs_has_enabled || !out) return ESP_ERR_NVS_NOT_FOUND;
    *out = g_nvs_enabled;
    return ESP_OK;
}
esp_err_t nvs_set_u8(nvs_handle_t, const char*, std::uint8_t val) {
    g_nvs_enabled = val;
    g_nvs_has_enabled = true;
    return ESP_OK;
}
esp_err_t nvs_erase_key(nvs_handle_t, const char*) {
    g_nvs_has_blob = false;
    g_nvs_blob_len = 0;
    std::memset(g_nvs_blob, 0, sizeof(g_nvs_blob));
    return ESP_OK;
}

esp_netif_t* esp_netif_create_default_wifi_sta() { return &g_sta_netif; }
esp_err_t esp_event_handler_register(esp_event_base_t base, std::int32_t id, esp_event_handler_t handler, void*) {
    if (base == WIFI_EVENT) g_wifi_handler = handler;
    else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) g_ip_got_handler = handler;
    else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) g_ip_lost_handler = handler;
    return ESP_OK;
}
esp_err_t esp_netif_sntp_init(const esp_sntp_config_t* config) {
    if (config) g_sntp_cb = config->sync_cb;
    return ESP_OK;
}
esp_err_t esp_netif_sntp_start() {
    ++g_sntp_starts;
    return ESP_OK;
}

esp_err_t esp_wifi_init(const wifi_init_config_t*) {
    if (g_wifi_init_fail_remaining > 0) {
        --g_wifi_init_fail_remaining;
        return ESP_FAIL;
    }
    return ESP_OK;
}
extern "C" esp_err_t brvd_wifi_init_default(void) {
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    return esp_wifi_init(&cfg);
}
esp_err_t esp_wifi_set_storage(wifi_storage_t) { return ESP_OK; }
esp_err_t esp_wifi_set_mode(wifi_mode_t) { return ESP_OK; }
esp_err_t esp_wifi_start() {
    g_wifi_started = true;
    if (g_wifi_handler) g_wifi_handler(nullptr, WIFI_EVENT, WIFI_EVENT_STA_START, nullptr);
    return ESP_OK;
}
esp_err_t esp_wifi_stop() {
    g_wifi_started = false;
    if (g_wifi_handler) g_wifi_handler(nullptr, WIFI_EVENT, WIFI_EVENT_STA_STOP, nullptr);
    return ESP_OK;
}
esp_err_t esp_wifi_set_ps(wifi_ps_type_t type) {
    g_last_ps = type;
    return ESP_OK;
}
esp_err_t esp_wifi_set_config(wifi_interface_t, wifi_config_t* cfg) {
    if (cfg) g_last_sta_cfg = cfg->sta;
    return ESP_OK;
}
esp_err_t esp_wifi_connect() {
    g_connect_called = true;
    return ESP_OK;
}
esp_err_t esp_wifi_disconnect() {
    g_disconnect_called = true;
    return ESP_OK;
}
esp_err_t esp_wifi_scan_start(const wifi_scan_config_t*, bool) {
    if (g_wifi_handler) g_wifi_handler(nullptr, WIFI_EVENT, WIFI_EVENT_SCAN_DONE, nullptr);
    return ESP_OK;
}
esp_err_t esp_wifi_scan_stop() { return ESP_OK; }
esp_err_t esp_wifi_scan_get_ap_num(std::uint16_t* number) {
    if (number) *number = static_cast<std::uint16_t>(g_scan_records.size());
    return ESP_OK;
}
esp_err_t esp_wifi_scan_get_ap_records(std::uint16_t* number, wifi_ap_record_t* ap_records) {
    if (!number) return ESP_FAIL;
    const std::uint16_t n = std::min<std::uint16_t>(*number, static_cast<std::uint16_t>(g_scan_records.size()));
    if (ap_records && n > 0) std::memcpy(ap_records, g_scan_records.data(), n * sizeof(wifi_ap_record_t));
    *number = n;
    return ESP_OK;
}
esp_err_t esp_wifi_sta_get_rssi(int* rssi) {
    if (rssi) *rssi = g_connected_rssi;
    return ESP_OK;
}

namespace {

struct FakeTransport final : brvd::wifi::StationTransport {
    brvd::wifi::Credentials last_creds{};
    brvd::wifi::Status current{};
    unsigned starts{};
    unsigned disconnects{};

    void start(const brvd::wifi::Credentials& credentials, std::uint32_t) override {
        last_creds = credentials;
        ++starts;
        current.link = brvd::wifi::Link::Connecting;
        std::snprintf(current.ssid, sizeof(current.ssid), "%s", credentials.ssid);
    }
    brvd::wifi::Status poll(std::uint32_t) override { return current; }
    void disconnect() override {
        ++disconnects;
        current.link = brvd::wifi::Link::Disconnected;
        current.ip[0] = '\0';
    }
};

struct FakeStore final : brvd::wifi::CredentialStore {
    brvd::wifi::Credentials stored{};
    bool has_stored{};
    bool enabled{true};
    unsigned saves{};

    bool load(brvd::wifi::Credentials& out, bool& enabled_out) const override {
        enabled_out = enabled;
        if (!has_stored) return false;
        out = stored;
        return true;
    }
    bool save(const brvd::wifi::Credentials& credentials) override {
        stored = credentials;
        has_stored = true;
        ++saves;
        return true;
    }
    void clear() override {
        stored = {};
        has_stored = false;
    }
    bool save_enabled(bool en) override {
        enabled = en;
        return true;
    }
};

brvd::wifi::Radio g_fake_wifi_radio = brvd::wifi::Radio::Ready;
std::vector<brvd::wifi::Network> g_fake_networks;
unsigned g_fake_scans = 0;

brvd::wifi::Page fake_wifi_read(unsigned first) {
    brvd::wifi::Page p{};
    p.radio = g_fake_wifi_radio;
    p.count = static_cast<unsigned>(g_fake_networks.size());
    for (unsigned i = 0; i < brvd::wifi::kPageSize && first + i < p.count; ++i) {
        p.rows[i] = g_fake_networks[first + i];
    }
    return p;
}
void fake_wifi_scan() { ++g_fake_scans; g_fake_wifi_radio = brvd::wifi::Radio::Scanning; }
void fake_wifi_enable(bool en) { g_fake_wifi_radio = en ? brvd::wifi::Radio::Ready : brvd::wifi::Radio::Disabled; }

void test_password_and_ict_time() {
    using namespace brvd::wifi;
    require(valid_password(Security::Open, ""), "open empty pass");
    require(!valid_password(Security::Enterprise, "ValidPass123!"), "enterprise rejected");
    require(!valid_password(Security::Secured, "short77"), "7 chars rejected");
    require(valid_password(Security::Secured, "12345678"), "8 chars accepted");
    std::string max_ok(63, 'A');
    std::string too_long(64, 'A');
    require(valid_password(Security::Secured, max_ok.c_str()), "63 chars accepted");
    require(!valid_password(Security::Secured, too_long.c_str()), "64 chars rejected");
    require(!valid_password(Security::Secured, "bad\x7Fpass1"), "DEL control char rejected");

    char out[24]{};
    // 2026-12-17 08:30:00 UTC -> 2026-12-17 15:30 ICT (UTC+7)
    brvd_wifi_format_ict_time(1797496200LL, out, sizeof(out));
    require(std::strcmp(out, "2026-12-17 15:30") == 0, "2026-12-17 ICT");
    // 2024-02-28 20:15:00 UTC -> 2024-02-29 03:15 ICT (leap year rollover)
    brvd_wifi_format_ict_time(1709151300LL, out, sizeof(out));
    require(std::strcmp(out, "2024-02-29 03:15") == 0, "leap day rollover ICT");
}

void test_manager_lifecycle_and_backoff() {
    using namespace brvd::wifi;
    FakeTransport transport;
    FakeStore store;
    std::snprintf(store.stored.ssid, sizeof(store.stored.ssid), "%s", "KuongPhoneHotspot");
    std::snprintf(store.stored.password, sizeof(store.stored.password), "%s", "BrvdHotspot#2026");
    store.stored.security = Security::Secured;
    store.has_stored = true;
    g_fake_wifi_radio = Radio::Starting;

    Manager mgr({&fake_wifi_read, &fake_wifi_scan, &fake_wifi_enable}, transport, &store);
    g_fake_wifi_radio = Radio::Starting;
    require(mgr.has_saved(), "loaded saved network");

    char wifi_lbl[32]{}, time_lbl[32]{};
    mgr.settings_wifi_label(wifi_lbl, sizeof(wifi_lbl));
    mgr.settings_time_label(time_lbl, sizeof(time_lbl));
    require(std::strcmp(wifi_lbl, "Starting...") == 0, "starting label");
    require(std::strcmp(time_lbl, "Unverified") == 0, "initial time unverified");

    // Auto-reconnect waits until Radio::Ready.
    mgr.tick(100);
    require(transport.starts == 0, "no connect while starting");
    g_fake_wifi_radio = Radio::Ready;
    mgr.tick(200);
    require(transport.starts == 1 && mgr.state() == Link::Connecting, "auto-connect on ready");

    // Hotspot out of range -> schedules 5 s first retry, then 15 s steady retry.
    transport.current.link = Link::NotFound;
    mgr.tick(500);
    require(mgr.state() == Link::NotFound, "not found state");
    mgr.tick(5400);
    require(transport.starts == 1, "not due before 5s");
    mgr.tick(5500);
    require(transport.starts == 2 && mgr.state() == Link::Connecting, "first retry at +5s");
    transport.current.link = Link::NotFound;
    mgr.tick(5600);
    mgr.tick(20500);
    require(transport.starts == 2, "not due before +15s");
    mgr.tick(20600);
    require(transport.starts == 3 && mgr.state() == Link::Connecting, "second retry at +15s");

    // Connection succeeds -> Settings truncates long SSIDs and moves Time to Syncing NTP -> verified time.
    transport.current.link = Link::Connected;
    std::snprintf(transport.current.ip, sizeof(transport.current.ip), "%s", "172.20.10.4");
    mgr.tick(21000);
    require(mgr.state() == Link::Connected && store.saves == 0, "existing creds not rewritten redundantly");
    mgr.settings_wifi_label(wifi_lbl, sizeof(wifi_lbl));
    mgr.settings_time_label(time_lbl, sizeof(time_lbl));
    require(std::strcmp(wifi_lbl, "KuongPhoneHo..") == 0, "long SSID truncated for Settings");
    require(std::strcmp(time_lbl, "Syncing NTP...") == 0, "syncing NTP label");

    transport.current.time_synced = true;
    std::snprintf(transport.current.time_text, sizeof(transport.current.time_text), "%s", "2026-12-17 15:45");
    mgr.tick(21500);
    mgr.settings_time_label(time_lbl, sizeof(time_lbl));
    require(std::strcmp(time_lbl, "2026-12-17 15:45") == 0, "verified SNTP time label");

    // Even after turning Wi-Fi OFF, verified boot clock stays available while Wi-Fi shows OFF.
    mgr.set_enabled(false, 22000);
    mgr.tick(22100);
    mgr.settings_wifi_label(wifi_lbl, sizeof(wifi_lbl));
    mgr.settings_time_label(time_lbl, sizeof(time_lbl));
    require(std::strcmp(wifi_lbl, "OFF") == 0 && !store.enabled, "radio OFF persisted");
    require(std::strcmp(time_lbl, "2026-12-17 15:45") == 0, "verified clock retained during boot");

    // Mistyped password on a new network must NOT overwrite good saved credentials.
    mgr.set_enabled(true, 23000);
    mgr.disconnect();
    Network other{};
    std::snprintf(other.ssid, sizeof(other.ssid), "%s", "CafeWiFi");
    other.security = Security::Secured;
    other.rssi = -60;
    mgr.select(other);
    require(mgr.connect_with_password("WrongPass99", 23500), "start new network attempt");
    transport.current.link = Link::AuthFailed;
    mgr.tick(24000);
    require(mgr.state() == Link::AuthFailed, "auth failed reported");
    require(std::strcmp(store.stored.ssid, "KuongPhoneHotspot") == 0, "saved network preserved on auth failure");

    // Connecting to new network succeeds -> updates NVS store.
    require(mgr.connect_with_password("CorrectPass!99", 25000), "retry with right password");
    transport.current.link = Link::Connected;
    mgr.tick(25500);
    require(std::strcmp(store.stored.ssid, "CafeWiFi") == 0 && store.saves == 1, "new network saved on connect");

    mgr.forget_saved();
    require(!mgr.has_saved() && !store.has_stored, "forget clears NVS");
}

void test_esp_driver_and_privacy() {
    using namespace brvd::wifi;
    g_logs.clear();
    g_wifi_init_fail_remaining = 2; // simulate C6 ESP-Hosted SDIO settling for 2 attempts

    wifi_ap_record_t hidden{};
    hidden.rssi = -30;
    hidden.authmode = WIFI_AUTH_WPA2_PSK;

    wifi_ap_record_t weak_dup{};
    std::snprintf(reinterpret_cast<char*>(weak_dup.ssid), sizeof(weak_dup.ssid), "%s", "HomeMesh");
    weak_dup.rssi = -78;
    weak_dup.authmode = WIFI_AUTH_WPA2_PSK;

    wifi_ap_record_t strong_dup{};
    std::snprintf(reinterpret_cast<char*>(strong_dup.ssid), sizeof(strong_dup.ssid), "%s", "HomeMesh");
    strong_dup.rssi = -46;
    strong_dup.authmode = WIFI_AUTH_WPA2_WPA3_PSK;

    wifi_ap_record_t open_ap{};
    std::snprintf(reinterpret_cast<char*>(open_ap.ssid), sizeof(open_ap.ssid), "%s", "GuestOpen");
    open_ap.rssi = -62;
    open_ap.authmode = WIFI_AUTH_OPEN;

    wifi_ap_record_t ent_ap{};
    std::snprintf(reinterpret_cast<char*>(ent_ap.ssid), sizeof(ent_ap.ssid), "%s", "Corp8021X");
    ent_ap.rssi = -55;
    ent_ap.authmode = WIFI_AUTH_WPA2_ENTERPRISE;

    g_scan_records = {hidden, weak_dup, open_ap, ent_ap, strong_dup};

    require(brvd_wifi_start() && g_captured_worker != nullptr, "worker created");

    // Step 1: initialize driver (retries esp_wifi_init twice, enables WIFI_PS_MIN_MODEM for BLE coexistence).
    g_worker_steps_left = 0;
    try { g_captured_worker(nullptr); } catch (const StopWorker&) {}
    require(g_wifi_started && g_last_ps == WIFI_PS_MIN_MODEM, "MIN_MODEM power save for BLE coexistence");
    require(brvd_wifi_discovery().read(0).radio == Radio::Ready, "driver ready");

    // Step 2: request scan; mock esp_wifi_scan_start fires WIFI_EVENT_SCAN_DONE, next worker tick harvests APs.
    g_worker_steps_left = 2;
    g_before_step = []() { brvd_wifi_discovery().scan(); };
    try {
        // Re-entering worker is only for testing; instead drive scan + connect inside a single 3-step run!
    } catch (...) {}

    // Reset and run a single clean 3-step worker session covering init -> scan -> harvest -> connect -> GOT_IP -> SNTP.
    constexpr char kSecret[] = "SuperSecret#PSK2026";
    static int phase = 0;
    phase = 0;
    auto step_hook = []() {
        if (phase == 0) {
            phase = 1;
            brvd_wifi_discovery().scan();
        }
    };
    g_before_step = step_hook;
    g_worker_steps_left = 2; // tick 1 runs scan_start (which fires SCAN_DONE), tick 2 harvests AP records
    // Since initialize_wifi_driver() is idempotent in our mock, run worker once across 2 ticks:
    try { g_captured_worker(nullptr); } catch (const StopWorker&) {}

    const Page page = brvd_wifi_discovery().read(0);
    require(page.radio == Radio::Ready && page.count == 3, "hidden & duplicate APs filtered");
    require(std::strcmp(page.rows[0].ssid, "HomeMesh") == 0 && page.rows[0].rssi == -46 &&
            page.rows[0].security == Security::Secured, "strongest BSSID kept first");
    require(std::strcmp(page.rows[1].ssid, "Corp8021X") == 0 &&
            page.rows[1].security == Security::Enterprise, "802.1X enterprise mapped");
    require(std::strcmp(page.rows[2].ssid, "GuestOpen") == 0 &&
            page.rows[2].security == Security::Open, "open AP mapped");

    // Save & reload credentials through production NvsCredentialStore.
    Credentials creds{};
    std::snprintf(creds.ssid, sizeof(creds.ssid), "%s", "HomeMesh");
    std::snprintf(creds.password, sizeof(creds.password), "%s", kSecret);
    creds.security = Security::Secured;
    require(brvd_wifi_credential_store().save(creds), "NVS save");
    Credentials loaded{};
    bool en = false;
    require(brvd_wifi_credential_store().load(loaded, en), "NVS load");
    require(en && std::strcmp(loaded.ssid, "HomeMesh") == 0 && std::strcmp(loaded.password, kSecret) == 0,
            "NVS round-trip");

    // Queue connect, process worker tick, simulate esp-hosted rpc_wrap.c:156 synthetic STA_STOP -> STA_START ->
    // STA_CONNECTED bounce, verify link stays Connecting (never drops to Disconnected), then deliver GOT_IP + SNTP.
    brvd_wifi_station_transport().start(creds, 1000);
    g_worker_steps_left = 1;
    try { g_captured_worker(nullptr); } catch (const StopWorker&) {}
    require(g_connect_called && std::strcmp(reinterpret_cast<const char*>(g_last_sta_cfg.ssid), "HomeMesh") == 0,
            "esp_wifi_connect called with SSID");

    require(g_wifi_handler != nullptr, "Wi-Fi handler registered");
    g_wifi_handler(nullptr, WIFI_EVENT, WIFI_EVENT_STA_STOP, nullptr);
    require(brvd_wifi_station_transport().poll(1100).link == Link::Connecting,
            "synthetic STA_STOP must not cancel active Connecting state");
    g_wifi_handler(nullptr, WIFI_EVENT, WIFI_EVENT_STA_START, nullptr);
    wifi_event_sta_connected_t assoc{};
    std::memcpy(assoc.ssid, "HomeMesh", 8);
    assoc.ssid_len = 8;
    assoc.channel = 8;
    g_wifi_handler(nullptr, WIFI_EVENT, WIFI_EVENT_STA_CONNECTED, &assoc);
    require(brvd_wifi_station_transport().poll(1200).link == Link::Connecting,
            "remains Connecting while waiting for DHCP IP");

    ip_event_got_ip_t got_ip{};
    got_ip.ip_info.ip.addr = (192u) | (168u << 8) | (43u << 16) | (88u << 24);
    require(g_ip_got_handler != nullptr, "IP handler registered");
    g_ip_got_handler(nullptr, IP_EVENT, IP_EVENT_STA_GOT_IP, &got_ip);

    g_worker_steps_left = 1;
    try { g_captured_worker(nullptr); } catch (const StopWorker&) {}
    require(g_sntp_starts >= 1 && g_sntp_cb != nullptr, "SNTP started on GOT_IP");

    struct timeval tv{};
    tv.tv_sec = 1797496200; // 2026-12-17 15:30 ICT
    g_sntp_cb(&tv);

    const Status st = brvd_wifi_station_transport().poll(2000);
    require(st.link == Link::Connected && std::strcmp(st.ip, "192.168.43.88") == 0, "IP formatted");
    require(st.time_synced, "SNTP time marked synced");

    // Verify no log message ever contains the Wi-Fi password.
    for (const auto& line : g_logs) {
        require(line.find(kSecret) == std::string::npos, "Wi-Fi password leaked to log");
    }
}

} // namespace

int main() try {
    test_password_and_ict_time();
    test_manager_lifecycle_and_backoff();
    test_esp_driver_and_privacy();
    std::cout << "ux5_wifi_manager PASS\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << "WIFI_TEST_FAIL: " << e.what() << '\n';
    return 1;
}
