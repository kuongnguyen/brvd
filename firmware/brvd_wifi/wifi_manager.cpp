#include "wifi_manager.hpp"
#include "ble_manager.hpp"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "esp_err.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "nvs.h"
#include "nvs_flash.h"

extern "C" esp_err_t brvd_wifi_init_default(void);

namespace {

constexpr char kTag[] = "BRVD_WIFI";
constexpr char kNvsNamespace[] = "brvd_wifi";
constexpr char kNvsCredsKey[] = "creds";
constexpr char kNvsEnabledKey[] = "enabled";
constexpr std::uint8_t kCredsVersion = 1;
constexpr unsigned kMaxNetworks = 32;
constexpr std::int64_t kMinValidEpochSec = 1735689600LL; // 2025-01-01 00:00:00 UTC

using namespace brvd::wifi;

struct StoredCredentials {
    std::uint8_t version{kCredsVersion};
    std::uint8_t security{};
    char ssid[kMaxSsidLen + 1]{};
    char password[kMaxPassLen + 1]{};
};

portMUX_TYPE g_lock = portMUX_INITIALIZER_UNLOCKED;
TaskHandle_t g_worker_task = nullptr;

Radio g_radio = Radio::Starting;
bool g_driver_ready = false;
bool g_sta_started = false;
bool g_sta_associated = false;
bool g_reconnecting = false;
bool g_desired_enabled = true;

Network g_networks[kMaxNetworks]{};
unsigned g_network_count = 0;

Link g_link = Link::Disconnected;
bool g_active_attempt = false;
char g_active_ssid[kMaxSsidLen + 1]{};
char g_ip[16]{};
int g_rssi = 0;
char g_detail[64]{};
bool g_time_synced = false;

bool g_cmd_enable_dirty = false;
bool g_cmd_scan = false;
bool g_cmd_connect = false;
bool g_cmd_disconnect = false;
bool g_evt_scan_done = false;
bool g_evt_start_sntp = false;
Credentials g_pending_creds{};

void copy_text(char* dst, std::size_t cap, const char* src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    std::snprintf(dst, cap, "%s", src);
}

void wake_worker() {
    if (g_worker_task) xTaskNotifyGive(g_worker_task);
}

Security map_auth_mode(wifi_auth_mode_t mode) {
    switch (mode) {
    case WIFI_AUTH_OPEN:
    case WIFI_AUTH_OWE:
        return Security::Open;
    case WIFI_AUTH_ENTERPRISE:
    case WIFI_AUTH_WPA3_ENT_192:
    case WIFI_AUTH_WPA3_ENTERPRISE:
    case WIFI_AUTH_WPA2_WPA3_ENTERPRISE:
    case WIFI_AUTH_WPA_ENTERPRISE:
        return Security::Enterprise;
    default:
        return Security::Secured;
    }
}

bool is_auth_failure_reason(std::uint8_t reason) {
    switch (reason) {
    case WIFI_REASON_MIC_FAILURE:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_802_1X_AUTH_FAILED:
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
        return true;
    default:
        return false;
    }
}

void on_time_sync(struct timeval* tv) {
    const std::int64_t sec = tv ? static_cast<std::int64_t>(tv->tv_sec) : static_cast<std::int64_t>(std::time(nullptr));
    if (sec >= kMinValidEpochSec) {
        portENTER_CRITICAL(&g_lock);
        g_time_synced = true;
        portEXIT_CRITICAL(&g_lock);
        char formatted[24]{};
        brvd_wifi_format_ict_time(sec, formatted, sizeof(formatted));
        ESP_LOGI(kTag, "SNTP_SYNC PASS ict=%s", formatted);
    }
}

void on_wifi_event(void*, esp_event_base_t base, std::int32_t id, void* data) {
    if (base == WIFI_EVENT) {
        switch (id) {
        case WIFI_EVENT_STA_START:
            portENTER_CRITICAL(&g_lock);
            g_sta_started = true;
            if (g_desired_enabled && g_radio != Radio::Scanning) g_radio = Radio::Ready;
            portEXIT_CRITICAL(&g_lock);
            break;
        case WIFI_EVENT_STA_STOP:
            // Note: esp-hosted-mcu v2.3.2 (rpc_wrap.c:156) posts a synthetic WIFI_EVENT_STA_STOP
            // immediately before WIFI_EVENT_STA_START + WIFI_EVENT_STA_CONNECTED on association.
            // Only clear active connection state when Wi-Fi was actually disabled by the host.
            portENTER_CRITICAL(&g_lock);
            if (!g_desired_enabled) {
                g_sta_started = false;
                g_sta_associated = false;
                g_radio = Radio::Disabled;
                g_link = Link::Disconnected;
                g_active_attempt = false;
                g_ip[0] = '\0';
            }
            portEXIT_CRITICAL(&g_lock);
            break;
        case WIFI_EVENT_SCAN_DONE:
            portENTER_CRITICAL(&g_lock);
            g_evt_scan_done = true;
            portEXIT_CRITICAL(&g_lock);
            wake_worker();
            break;
        case WIFI_EVENT_STA_CONNECTED: {
            const auto* ev = static_cast<const wifi_event_sta_connected_t*>(data);
            portENTER_CRITICAL(&g_lock);
            g_sta_associated = true;
            if (ev && ev->ssid_len > 0) {
                const std::size_t n = std::min<std::size_t>(ev->ssid_len, kMaxSsidLen);
                std::memcpy(g_active_ssid, ev->ssid, n);
                g_active_ssid[n] = '\0';
            }
            if (g_link != Link::Connected) {
                g_link = Link::Connecting;
                copy_text(g_detail, sizeof(g_detail), "Waiting for DHCP IP...");
            }
            portEXIT_CRITICAL(&g_lock);
            ESP_LOGI(kTag, "WIFI_STA_ASSOC ssid=%s ch=%u", g_active_ssid, ev ? static_cast<unsigned>(ev->channel) : 0u);
            break;
        }
        case WIFI_EVENT_STA_DISCONNECTED: {
            const auto* ev = static_cast<const wifi_event_sta_disconnected_t*>(data);
            const std::uint8_t reason = ev ? ev->reason : 0;
            bool was_active = false;
            portENTER_CRITICAL(&g_lock);
            g_sta_associated = false;
            if (g_reconnecting) {
                g_reconnecting = false;
                portEXIT_CRITICAL(&g_lock);
                break;
            }
            was_active = g_active_attempt;
            g_active_attempt = false;
            g_ip[0] = '\0';
            g_rssi = 0;
            if (!was_active || !g_desired_enabled) {
                g_link = Link::Disconnected;
                g_detail[0] = '\0';
            } else if (reason == WIFI_REASON_NO_AP_FOUND || reason == WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD) {
                g_link = Link::NotFound;
                copy_text(g_detail, sizeof(g_detail), "Network not in range");
            } else if (is_auth_failure_reason(reason)) {
                g_link = Link::AuthFailed;
                std::snprintf(g_detail, sizeof(g_detail), "Auth failed (reason %u)", static_cast<unsigned>(reason));
            } else {
                g_link = Link::Failed;
                std::snprintf(g_detail, sizeof(g_detail), "Disconnected (reason %u)", static_cast<unsigned>(reason));
            }
            portEXIT_CRITICAL(&g_lock);
            if (was_active) {
                ESP_LOGW(kTag, "WIFI_STA_DISCONNECT reason=%u", static_cast<unsigned>(reason));
            }
            break;
        }
        default:
            break;
        }
    } else if (base == IP_EVENT) {
        if (id == IP_EVENT_STA_GOT_IP) {
            const auto* ev = static_cast<const ip_event_got_ip_t*>(data);
            char ip_buf[16]{};
            if (ev) {
                std::snprintf(ip_buf, sizeof(ip_buf), IPSTR, IP2STR(&ev->ip_info.ip));
            }
            portENTER_CRITICAL(&g_lock);
            copy_text(g_ip, sizeof(g_ip), ip_buf);
            g_link = Link::Connected;
            copy_text(g_detail, sizeof(g_detail), g_time_synced ? "Online" : "Syncing NTP...");
            g_evt_start_sntp = true;
            portEXIT_CRITICAL(&g_lock);
            ESP_LOGI(kTag, "WIFI_STA_GOT_IP ip=%s ssid=%s", ip_buf, g_active_ssid);
            wake_worker();
        } else if (id == IP_EVENT_STA_LOST_IP) {
            portENTER_CRITICAL(&g_lock);
            g_ip[0] = '\0';
            if (g_link == Link::Connected && g_active_attempt) {
                g_link = Link::Connecting;
                copy_text(g_detail, sizeof(g_detail), "Renewing DHCP IP...");
            }
            portEXIT_CRITICAL(&g_lock);
        }
    }
}

void harvest_scan_results() {
    std::uint16_t ap_num = 0;
    if (esp_wifi_scan_get_ap_num(&ap_num) != ESP_OK || ap_num == 0) {
        // Consume any zero/empty scan cleanly.
        std::uint16_t zero = 0;
        (void)esp_wifi_scan_get_ap_records(&zero, nullptr);
        portENTER_CRITICAL(&g_lock);
        g_network_count = 0;
        if (g_desired_enabled) g_radio = Radio::Ready;
        portEXIT_CRITICAL(&g_lock);
        ESP_LOGI(kTag, "WIFI_SCAN_DONE count=0");
        return;
    }

    std::uint16_t fetch = std::min<std::uint16_t>(ap_num, static_cast<std::uint16_t>(kMaxNetworks * 2));
    auto* records = static_cast<wifi_ap_record_t*>(
        heap_caps_calloc(fetch, sizeof(wifi_ap_record_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!records) {
        records = static_cast<wifi_ap_record_t*>(
            heap_caps_calloc(fetch, sizeof(wifi_ap_record_t), MALLOC_CAP_8BIT));
    }
    if (!records) {
        std::uint16_t zero = 0;
        (void)esp_wifi_scan_get_ap_records(&zero, nullptr);
        portENTER_CRITICAL(&g_lock);
        g_radio = Radio::ScanFailed;
        portEXIT_CRITICAL(&g_lock);
        return;
    }

    const esp_err_t err = esp_wifi_scan_get_ap_records(&fetch, records);
    if (err != ESP_OK) {
        heap_caps_free(records);
        portENTER_CRITICAL(&g_lock);
        g_radio = Radio::ScanFailed;
        portEXIT_CRITICAL(&g_lock);
        return;
    }

    // Sort strongest RSSI first, drop hidden SSIDs, and deduplicate multi-BSSID networks.
    std::sort(records, records + fetch, [](const wifi_ap_record_t& a, const wifi_ap_record_t& b) {
        return a.rssi > b.rssi;
    });

    Network unique[kMaxNetworks]{};
    unsigned count = 0;
    for (std::uint16_t i = 0; i < fetch && count < kMaxNetworks; ++i) {
        char ssid[kMaxSsidLen + 1]{};
        std::memcpy(ssid, records[i].ssid, kMaxSsidLen);
        ssid[kMaxSsidLen] = '\0';
        if (ssid[0] == '\0') continue;

        bool duplicate = false;
        for (unsigned j = 0; j < count; ++j) {
            if (std::strcmp(unique[j].ssid, ssid) == 0) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;

        copy_text(unique[count].ssid, sizeof(unique[count].ssid), ssid);
        unique[count].rssi = records[i].rssi;
        unique[count].security = map_auth_mode(records[i].authmode);
        ++count;
    }
    heap_caps_free(records);

    portENTER_CRITICAL(&g_lock);
    g_network_count = count;
    for (unsigned i = 0; i < count; ++i) g_networks[i] = unique[i];
    if (g_desired_enabled) g_radio = Radio::Ready;
    portEXIT_CRITICAL(&g_lock);
    ESP_LOGI(kTag, "WIFI_SCAN_DONE unique=%u raw=%u", count, static_cast<unsigned>(fetch));
}

Page read_page(unsigned first) {
    Page out{};
    portENTER_CRITICAL(&g_lock);
    out.radio = g_radio;
    out.count = g_network_count;
    for (unsigned i = 0; i < kPageSize && first + i < g_network_count; ++i) {
        out.rows[i] = g_networks[first + i];
    }
    portEXIT_CRITICAL(&g_lock);
    return out;
}

void request_scan() {
    portENTER_CRITICAL(&g_lock);
    if (g_driver_ready && g_desired_enabled && (g_radio == Radio::Ready || g_radio == Radio::ScanFailed)) {
        g_radio = Radio::Scanning;
        g_cmd_scan = true;
    }
    portEXIT_CRITICAL(&g_lock);
    wake_worker();
}

void request_set_enabled(bool enabled) {
    portENTER_CRITICAL(&g_lock);
    g_desired_enabled = enabled;
    g_cmd_enable_dirty = true;
    if (!enabled) {
        g_cmd_scan = false;
        g_cmd_connect = false;
        g_active_attempt = false;
        g_link = Link::Disconnected;
        g_ip[0] = '\0';
        g_detail[0] = '\0';
        if (g_driver_ready) g_radio = Radio::Disabled;
    } else if (g_driver_ready && g_radio == Radio::Disabled) {
        g_radio = g_sta_started ? Radio::Ready : Radio::Starting;
    }
    portEXIT_CRITICAL(&g_lock);
    wake_worker();
}

class EspStationTransport final : public StationTransport {
public:
    void start(const Credentials& credentials, std::uint32_t) override {
        portENTER_CRITICAL(&g_lock);
        g_pending_creds = credentials;
        g_cmd_connect = true;
        g_cmd_disconnect = false;
        g_active_attempt = true;
        copy_text(g_active_ssid, sizeof(g_active_ssid), credentials.ssid);
        g_link = Link::Connecting;
        g_ip[0] = '\0';
        copy_text(g_detail, sizeof(g_detail), "Associating...");
        portEXIT_CRITICAL(&g_lock);
        wake_worker();
    }

    Status poll(std::uint32_t) override {
        const std::int64_t now_sec = static_cast<std::int64_t>(std::time(nullptr));
        const bool clock_valid = now_sec >= kMinValidEpochSec;
        Status out{};
        portENTER_CRITICAL(&g_lock);
        if (clock_valid) g_time_synced = true;
        out.link = g_link;
        copy_text(out.ssid, sizeof(out.ssid), g_active_ssid);
        copy_text(out.ip, sizeof(out.ip), g_ip);
        out.rssi = g_rssi;
        out.time_synced = g_time_synced;
        copy_text(out.detail, sizeof(out.detail), g_detail);
        portEXIT_CRITICAL(&g_lock);
        if (out.time_synced && clock_valid) {
            brvd_wifi_format_ict_time(now_sec, out.time_text, sizeof(out.time_text));
            if (out.link == Link::Connected && std::strcmp(out.detail, "Syncing NTP...") == 0) {
                copy_text(out.detail, sizeof(out.detail), "NTP time verified");
            }
        }
        return out;
    }

    void disconnect() override {
        portENTER_CRITICAL(&g_lock);
        g_cmd_connect = false;
        g_cmd_disconnect = true;
        g_active_attempt = false;
        g_link = Link::Disconnected;
        g_ip[0] = '\0';
        g_rssi = 0;
        g_detail[0] = '\0';
        portEXIT_CRITICAL(&g_lock);
        wake_worker();
    }
};

class NvsCredentialStore final : public CredentialStore {
public:
    bool load(Credentials& out, bool& enabled_out) const override {
        out = {};
        enabled_out = true;
        nvs_handle_t handle{};
        if (nvs_open(kNvsNamespace, NVS_READONLY, &handle) != ESP_OK) return false;

        std::uint8_t en = 1;
        if (nvs_get_u8(handle, kNvsEnabledKey, &en) == ESP_OK) {
            enabled_out = (en != 0);
        }

        StoredCredentials blob{};
        std::size_t len = sizeof(blob);
        const esp_err_t err = nvs_get_blob(handle, kNvsCredsKey, &blob, &len);
        nvs_close(handle);
        if (err != ESP_OK || len != sizeof(blob) || blob.version != kCredsVersion) {
            std::memset(blob.password, 0, sizeof(blob.password));
            blob = StoredCredentials{};
            return false;
        }
        blob.ssid[kMaxSsidLen] = '\0';
        blob.password[kMaxPassLen] = '\0';
        if (blob.ssid[0] == '\0' || blob.security > static_cast<std::uint8_t>(Security::Secured)) {
            std::memset(blob.password, 0, sizeof(blob.password));
            blob = StoredCredentials{};
            return false;
        }
        copy_text(out.ssid, sizeof(out.ssid), blob.ssid);
        copy_text(out.password, sizeof(out.password), blob.password);
        out.security = static_cast<Security>(blob.security);
        std::memset(blob.password, 0, sizeof(blob.password));
        blob = StoredCredentials{};
        return valid_password(out.security, out.password);
    }

    bool save(const Credentials& credentials) override {
        if (!credentials.ssid[0] || !valid_password(credentials.security, credentials.password)) return false;
        StoredCredentials blob{};
        blob.version = kCredsVersion;
        blob.security = static_cast<std::uint8_t>(credentials.security);
        copy_text(blob.ssid, sizeof(blob.ssid), credentials.ssid);
        if (credentials.security == Security::Secured) {
            copy_text(blob.password, sizeof(blob.password), credentials.password);
        }

        nvs_handle_t handle{};
        esp_err_t err = nvs_open(kNvsNamespace, NVS_READWRITE, &handle);
        if (err == ESP_OK) {
            err = nvs_set_blob(handle, kNvsCredsKey, &blob, sizeof(blob));
            if (err == ESP_OK) err = nvs_commit(handle);
            nvs_close(handle);
        }
        std::memset(blob.password, 0, sizeof(blob.password));
        blob = StoredCredentials{};
        if (err == ESP_OK) {
            // Privacy rule: never log Wi-Fi passwords to serial or flash logs.
            ESP_LOGI(kTag, "Saved Wi-Fi network ssid=%s security=%s",
                     credentials.ssid, credentials.security == Security::Open ? "OPEN" : "WPA_PSK");
            return true;
        }
        ESP_LOGW(kTag, "Save Wi-Fi network failed: %s", esp_err_to_name(err));
        return false;
    }

    void clear() override {
        nvs_handle_t handle{};
        if (nvs_open(kNvsNamespace, NVS_READWRITE, &handle) != ESP_OK) return;
        const esp_err_t err = nvs_erase_key(handle, kNvsCredsKey);
        if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) (void)nvs_commit(handle);
        nvs_close(handle);
        ESP_LOGI(kTag, "Cleared saved Wi-Fi network from NVS");
    }

    bool save_enabled(bool enabled) override {
        nvs_handle_t handle{};
        esp_err_t err = nvs_open(kNvsNamespace, NVS_READWRITE, &handle);
        if (err == ESP_OK) {
            err = nvs_set_u8(handle, kNvsEnabledKey, enabled ? 1u : 0u);
            if (err == ESP_OK) err = nvs_commit(handle);
            nvs_close(handle);
        }
        return err == ESP_OK;
    }
};

EspStationTransport g_transport;
NvsCredentialStore g_store;

bool initialize_wifi_driver() {
    // Let BLE initialization finish first so NimBLE and Wi-Fi never contend during ESP-Hosted bring-up.
    for (unsigned wait = 0; wait < 160; ++wait) {
        if (brvd_ble_discovery().read(0).radio != brvd::bluetooth::Radio::Starting) break;
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    if (!brvd_ble_init_nvs()) {
        portENTER_CRITICAL(&g_lock);
        g_radio = Radio::Unavailable;
        portEXIT_CRITICAL(&g_lock);
        return false;
    }

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(kTag, "NETIF_INIT FAIL: %s", esp_err_to_name(err));
        portENTER_CRITICAL(&g_lock);
        g_radio = Radio::Unavailable;
        portEXIT_CRITICAL(&g_lock);
        return false;
    }

    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(kTag, "EVENT_LOOP FAIL: %s", esp_err_to_name(err));
        portENTER_CRITICAL(&g_lock);
        g_radio = Radio::Unavailable;
        portEXIT_CRITICAL(&g_lock);
        return false;
    }

    if (!esp_netif_create_default_wifi_sta()) {
        ESP_LOGE(kTag, "NETIF_WIFI_STA FAIL");
        portENTER_CRITICAL(&g_lock);
        g_radio = Radio::Unavailable;
        portEXIT_CRITICAL(&g_lock);
        return false;
    }

    (void)esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &on_wifi_event, nullptr);
    (void)esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &on_wifi_event, nullptr);
    (void)esp_event_handler_register(IP_EVENT, IP_EVENT_STA_LOST_IP, &on_wifi_event, nullptr);

    err = ESP_FAIL;
    // ESP-Hosted SDIO slave transport becomes active asynchronously after C6 reset; retry calmly.
    for (unsigned attempt = 0; attempt < 24; ++attempt) {
        err = brvd_wifi_init_default();
        if (err == ESP_OK) break;
        vTaskDelay(pdMS_TO_TICKS(250));
    }
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "WIFI_INIT FAIL: %s", esp_err_to_name(err));
        portENTER_CRITICAL(&g_lock);
        g_radio = Radio::Unavailable;
        portEXIT_CRITICAL(&g_lock);
        return false;
    }

    (void)esp_wifi_set_storage(WIFI_STORAGE_RAM);
    err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "WIFI_SET_MODE FAIL: %s", esp_err_to_name(err));
        portENTER_CRITICAL(&g_lock);
        g_radio = Radio::Unavailable;
        portEXIT_CRITICAL(&g_lock);
        return false;
    }

    esp_sntp_config_t sntp_cfg{};
    sntp_cfg.wait_for_sync = false;
    sntp_cfg.start = false;
    sntp_cfg.sync_cb = &on_time_sync;
    sntp_cfg.ip_event_to_renew = IP_EVENT_STA_GOT_IP;
    sntp_cfg.num_of_servers = 1;
    sntp_cfg.servers[0] = "pool.ntp.org";
    (void)esp_netif_sntp_init(&sntp_cfg);

    bool enable_now = true;
    portENTER_CRITICAL(&g_lock);
    g_driver_ready = true;
    enable_now = g_desired_enabled;
    g_cmd_enable_dirty = false;
    portEXIT_CRITICAL(&g_lock);

    if (enable_now) {
        err = esp_wifi_start();
        if (err != ESP_OK) {
            ESP_LOGE(kTag, "WIFI_START FAIL: %s", esp_err_to_name(err));
            portENTER_CRITICAL(&g_lock);
            g_radio = Radio::Unavailable;
            portEXIT_CRITICAL(&g_lock);
            return false;
        }
        // Keep modem power-save active so ESP32-C6 2.4 GHz radio time-slices cleanly with BLE OBD polling.
        (void)esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
        portENTER_CRITICAL(&g_lock);
        g_sta_started = true;
        if (g_radio == Radio::Starting) g_radio = Radio::Ready;
        portEXIT_CRITICAL(&g_lock);
    } else {
        portENTER_CRITICAL(&g_lock);
        g_radio = Radio::Disabled;
        portEXIT_CRITICAL(&g_lock);
    }

    ESP_LOGI(kTag, "WIFI_STA READY enabled=%d coex_ps=MIN_MODEM", enable_now ? 1 : 0);
    return true;
}

void process_worker_step(unsigned& rssi_ticks) {
    bool do_enable_change = false;
    bool target_enabled = true;
    bool do_scan_done = false;
    bool do_disconnect = false;
    bool do_connect = false;
    bool do_scan = false;
    bool do_sntp = false;
    Credentials creds{};

    portENTER_CRITICAL(&g_lock);
    target_enabled = g_desired_enabled;
    if (g_cmd_enable_dirty) {
        do_enable_change = true;
        g_cmd_enable_dirty = false;
    }
    if (g_evt_scan_done) {
        do_scan_done = true;
        g_evt_scan_done = false;
    }
    if (g_cmd_disconnect) {
        do_disconnect = true;
        g_cmd_disconnect = false;
    }
    if (g_cmd_connect) {
        do_connect = true;
        creds = g_pending_creds;
        g_pending_creds = Credentials{};
        g_cmd_connect = false;
    }
    if (g_cmd_scan) {
        do_scan = true;
        g_cmd_scan = false;
    }
    if (g_evt_start_sntp) {
        do_sntp = true;
        g_evt_start_sntp = false;
    }
    portEXIT_CRITICAL(&g_lock);

    if (do_scan_done) {
        harvest_scan_results();
    }

    if (do_enable_change) {
        if (target_enabled) {
            if (!g_sta_started) {
                if (esp_wifi_start() == ESP_OK) {
                    (void)esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
                    portENTER_CRITICAL(&g_lock);
                    g_sta_started = true;
                    if (g_desired_enabled && g_radio != Radio::Scanning) g_radio = Radio::Ready;
                    portEXIT_CRITICAL(&g_lock);
                } else {
                    portENTER_CRITICAL(&g_lock);
                    g_radio = Radio::Unavailable;
                    portEXIT_CRITICAL(&g_lock);
                }
            } else {
                portENTER_CRITICAL(&g_lock);
                if (g_desired_enabled && g_radio == Radio::Disabled) g_radio = Radio::Ready;
                portEXIT_CRITICAL(&g_lock);
            }
        } else {
            if (g_sta_started) {
                (void)esp_wifi_disconnect();
                (void)esp_wifi_stop();
            }
            portENTER_CRITICAL(&g_lock);
            g_sta_started = false;
            g_radio = Radio::Disabled;
            portEXIT_CRITICAL(&g_lock);
        }
    }

    if (do_disconnect && g_sta_started) {
        (void)esp_wifi_disconnect();
    }

    if (do_connect && g_sta_started && target_enabled) {
        (void)esp_wifi_scan_stop();
        bool already_assoc = false;
        portENTER_CRITICAL(&g_lock);
        already_assoc = g_sta_associated;
        if (already_assoc) g_reconnecting = true;
        portEXIT_CRITICAL(&g_lock);
        if (already_assoc) {
            (void)esp_wifi_disconnect();
            vTaskDelay(pdMS_TO_TICKS(50));
            portENTER_CRITICAL(&g_lock);
            g_reconnecting = false;
            g_sta_associated = false;
            portEXIT_CRITICAL(&g_lock);
        }
        wifi_config_t wifi_cfg{};
        std::memcpy(wifi_cfg.sta.ssid, creds.ssid, std::min(std::strlen(creds.ssid), kMaxSsidLen));
        if (creds.security == Security::Secured) {
            std::memcpy(wifi_cfg.sta.password, creds.password, std::min(std::strlen(creds.password), kMaxPassLen));
            wifi_cfg.sta.threshold.authmode = WIFI_AUTH_WPA_PSK;
        } else {
            wifi_cfg.sta.threshold.authmode = WIFI_AUTH_OPEN;
        }
        wifi_cfg.sta.pmf_cfg.capable = true;
        wifi_cfg.sta.pmf_cfg.required = false;

        esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg);
        std::memset(&wifi_cfg, 0, sizeof(wifi_cfg));
        creds = Credentials{};
        if (err == ESP_OK) {
            err = esp_wifi_connect();
        }
        if (err != ESP_OK) {
            portENTER_CRITICAL(&g_lock);
            g_active_attempt = false;
            g_link = Link::Failed;
            std::snprintf(g_detail, sizeof(g_detail), "Connect RPC err 0x%x", static_cast<unsigned>(err));
            portEXIT_CRITICAL(&g_lock);
        }
    } else {
        creds = Credentials{};
    }

    if (do_scan) {
        if (!g_sta_started) {
            portENTER_CRITICAL(&g_lock);
            g_radio = g_desired_enabled ? Radio::ScanFailed : Radio::Disabled;
            portEXIT_CRITICAL(&g_lock);
        } else {
            wifi_scan_config_t scan_cfg{};
            scan_cfg.show_hidden = false;
            scan_cfg.scan_type = WIFI_SCAN_TYPE_ACTIVE;
            const esp_err_t err = esp_wifi_scan_start(&scan_cfg, false);
            if (err != ESP_OK) {
                ESP_LOGW(kTag, "WIFI_SCAN_START FAIL: %s", esp_err_to_name(err));
                portENTER_CRITICAL(&g_lock);
                g_radio = Radio::ScanFailed;
                portEXIT_CRITICAL(&g_lock);
            }
        }
    }

    if (do_sntp) {
        (void)esp_netif_sntp_start();
    }

    ++rssi_ticks;
    if (rssi_ticks >= 5) {
        rssi_ticks = 0;
        bool connected = false;
        portENTER_CRITICAL(&g_lock);
        connected = (g_link == Link::Connected && g_sta_started);
        portEXIT_CRITICAL(&g_lock);
        if (connected) {
            int rssi = 0;
            if (esp_wifi_sta_get_rssi(&rssi) == ESP_OK) {
                portENTER_CRITICAL(&g_lock);
                g_rssi = rssi;
                portEXIT_CRITICAL(&g_lock);
            }
        }
    }
}

void wifi_worker_task(void*) {
    if (!initialize_wifi_driver()) {
        g_worker_task = nullptr;
        vTaskDelete(nullptr);
        return;
    }
    unsigned rssi_ticks = 0;
    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
        process_worker_step(rssi_ticks);
    }
}

} // namespace

void brvd_wifi_format_ict_time(std::int64_t utc_epoch_seconds, char* out, std::size_t size) {
    if (!out || size == 0) return;
    const std::int64_t local = utc_epoch_seconds + 7 * 3600;
    std::int64_t days = local / 86400;
    std::int64_t rem = local % 86400;
    if (rem < 0) {
        rem += 86400;
        --days;
    }
    const int hour = static_cast<int>(rem / 3600);
    const int minute = static_cast<int>((rem % 3600) / 60);

    // Howard Hinnant's civil_from_days: days since 1970-01-01 -> Gregorian Y-M-D.
    const std::int64_t z = days + 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    std::int64_t y = static_cast<std::int64_t>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp < 10 ? mp + 3 : mp - 9;
    y += (m <= 2);

    std::snprintf(out, size, "%04d-%02u-%02u %02d:%02d",
                  static_cast<int>(y), m, d, hour, minute);
}

Discovery brvd_wifi_discovery() {
    return {&read_page, &request_scan, &request_set_enabled};
}

StationTransport& brvd_wifi_station_transport() { return g_transport; }

CredentialStore& brvd_wifi_credential_store() { return g_store; }

bool brvd_wifi_start() {
    const bool started = xTaskCreate(
        wifi_worker_task,
        "brvd_wifi",
        4608,
        nullptr,
        4,
        &g_worker_task
    ) == pdPASS;
    if (!started) {
        portENTER_CRITICAL(&g_lock);
        g_radio = Radio::Unavailable;
        portEXIT_CRITICAL(&g_lock);
    }
    return started;
}
