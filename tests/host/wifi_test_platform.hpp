#pragma once
// Host test doubles for ESP-IDF v6.1.1 Wi-Fi STA, ESP-NETIF, SNTP, NVS and FreeRTOS APIs.
// Allows compiling production firmware/brvd_wifi/wifi_manager.cpp directly in host CTest.
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/time.h>

using portMUX_TYPE = bool;
constexpr portMUX_TYPE portMUX_INITIALIZER_UNLOCKED = false;
inline void portENTER_CRITICAL(portMUX_TYPE*) {}
inline void portEXIT_CRITICAL(portMUX_TYPE*) {}

using TaskHandle_t = void*;
using TickType_t = std::uint32_t;
constexpr int pdPASS = 1;
constexpr int pdTRUE = 1;
inline TickType_t pdMS_TO_TICKS(std::uint32_t ms) { return ms; }
inline void vTaskDelay(TickType_t) {}
inline void vTaskDelete(TaskHandle_t) {}
inline void xTaskNotifyGive(TaskHandle_t) {}
std::uint32_t ulTaskNotifyTake(int, TickType_t);
int xTaskCreate(void (*task)(void*), const char*, unsigned, void* arg, int, TaskHandle_t* handle);

constexpr std::uint32_t MALLOC_CAP_SPIRAM = 1u << 0;
constexpr std::uint32_t MALLOC_CAP_8BIT = 1u << 1;
inline void* heap_caps_calloc(std::size_t n, std::size_t size, std::uint32_t) { return std::calloc(n, size); }
inline void heap_caps_free(void* ptr) { std::free(ptr); }

using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;
constexpr esp_err_t ESP_FAIL = -1;
constexpr esp_err_t ESP_ERR_INVALID_STATE = 0x103;
constexpr esp_err_t ESP_ERR_NVS_NOT_FOUND = 0x1102;
constexpr esp_err_t ESP_ERR_NVS_INVALID_LENGTH = 0x1104;
inline const char* esp_err_to_name(esp_err_t) { return "test_err"; }

void test_wifi_log(const char* tag, const char* fmt, ...);
#define ESP_LOGI test_wifi_log
#define ESP_LOGW test_wifi_log
#define ESP_LOGE test_wifi_log

using nvs_handle_t = std::uint32_t;
enum nvs_open_mode_t { NVS_READONLY = 0, NVS_READWRITE = 1 };
esp_err_t nvs_open(const char*, nvs_open_mode_t, nvs_handle_t* out);
esp_err_t nvs_get_blob(nvs_handle_t, const char*, void* out, std::size_t* len);
esp_err_t nvs_set_blob(nvs_handle_t, const char*, const void* val, std::size_t len);
esp_err_t nvs_get_u8(nvs_handle_t, const char*, std::uint8_t* out);
esp_err_t nvs_set_u8(nvs_handle_t, const char*, std::uint8_t val);
esp_err_t nvs_erase_key(nvs_handle_t, const char*);
inline esp_err_t nvs_commit(nvs_handle_t) { return ESP_OK; }
inline void nvs_close(nvs_handle_t) {}

using esp_event_base_t = const char*;
using esp_event_handler_t = void (*)(void*, esp_event_base_t, std::int32_t, void*);
constexpr std::int32_t ESP_EVENT_ANY_ID = -1;
extern const char* const WIFI_EVENT;
extern const char* const IP_EVENT;

enum {
    WIFI_EVENT_SCAN_DONE = 1,
    WIFI_EVENT_STA_START = 2,
    WIFI_EVENT_STA_STOP = 3,
    WIFI_EVENT_STA_CONNECTED = 4,
    WIFI_EVENT_STA_DISCONNECTED = 5
};

using ip_event_t = int;
enum {
    IP_EVENT_STA_GOT_IP = 1,
    IP_EVENT_STA_LOST_IP = 2
};

struct esp_ip4_addr_t { std::uint32_t addr; };
struct esp_netif_ip_info_t {
    esp_ip4_addr_t ip;
    esp_ip4_addr_t netmask;
    esp_ip4_addr_t gw;
};
struct ip_event_got_ip_t {
    esp_netif_ip_info_t ip_info;
};
#define IPSTR "%d.%d.%d.%d"
#define IP2STR(ipaddr) \
    static_cast<int>((ipaddr)->addr & 0xFFu), \
    static_cast<int>(((ipaddr)->addr >> 8) & 0xFFu), \
    static_cast<int>(((ipaddr)->addr >> 16) & 0xFFu), \
    static_cast<int>(((ipaddr)->addr >> 24) & 0xFFu)

inline esp_err_t esp_netif_init() { return ESP_OK; }
inline esp_err_t esp_event_loop_create_default() { return ESP_OK; }
struct esp_netif_t {};
esp_netif_t* esp_netif_create_default_wifi_sta();
esp_err_t esp_event_handler_register(esp_event_base_t base, std::int32_t id, esp_event_handler_t handler, void* arg);

using esp_sntp_time_cb_t = void (*)(struct timeval*);
struct esp_sntp_config_t {
    bool smooth_sync;
    bool server_from_dhcp;
    bool wait_for_sync;
    bool start;
    esp_sntp_time_cb_t sync_cb;
    bool renew_servers_after_new_IP;
    ip_event_t ip_event_to_renew;
    std::size_t index_of_first_server;
    std::size_t num_of_servers;
    const char* servers[2];
};
esp_err_t esp_netif_sntp_init(const esp_sntp_config_t* config);
esp_err_t esp_netif_sntp_start();

enum wifi_mode_t { WIFI_MODE_NULL = 0, WIFI_MODE_STA = 1 };
enum wifi_interface_t { WIFI_IF_STA = 0 };
enum wifi_storage_t { WIFI_STORAGE_FLASH = 0, WIFI_STORAGE_RAM = 1 };
enum wifi_ps_type_t { WIFI_PS_NONE = 0, WIFI_PS_MIN_MODEM = 1, WIFI_PS_MAX_MODEM = 2 };
enum wifi_scan_type_t { WIFI_SCAN_TYPE_ACTIVE = 0, WIFI_SCAN_TYPE_PASSIVE = 1 };

enum wifi_auth_mode_t {
    WIFI_AUTH_OPEN = 0,
    WIFI_AUTH_WEP,
    WIFI_AUTH_WPA_PSK,
    WIFI_AUTH_WPA2_PSK,
    WIFI_AUTH_WPA_WPA2_PSK,
    WIFI_AUTH_ENTERPRISE,
    WIFI_AUTH_WPA2_ENTERPRISE = WIFI_AUTH_ENTERPRISE,
    WIFI_AUTH_WPA3_PSK,
    WIFI_AUTH_WPA2_WPA3_PSK,
    WIFI_AUTH_WAPI_PSK,
    WIFI_AUTH_OWE,
    WIFI_AUTH_WPA3_ENT_192,
    WIFI_AUTH_WPA3_ENTERPRISE,
    WIFI_AUTH_WPA2_WPA3_ENTERPRISE,
    WIFI_AUTH_WPA_ENTERPRISE
};

enum wifi_err_reason_t {
    WIFI_REASON_UNSPECIFIED = 1,
    WIFI_REASON_ASSOC_LEAVE = 8,
    WIFI_REASON_MIC_FAILURE = 14,
    WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT = 15,
    WIFI_REASON_802_1X_AUTH_FAILED = 23,
    WIFI_REASON_NO_AP_FOUND = 201,
    WIFI_REASON_AUTH_FAIL = 202,
    WIFI_REASON_HANDSHAKE_TIMEOUT = 204,
    WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY = 210,
    WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD = 211,
    WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD = 212
};

struct wifi_init_config_t { int magic; };
#define WIFI_INIT_CONFIG_DEFAULT() wifi_init_config_t{0x1F2F3F4F}

struct wifi_pmf_config_t { bool capable; bool required; };
struct wifi_scan_threshold_t { std::int8_t rssi; wifi_auth_mode_t authmode; };
struct wifi_sta_config_t {
    std::uint8_t ssid[32];
    std::uint8_t password[64];
    wifi_scan_threshold_t threshold;
    wifi_pmf_config_t pmf_cfg;
};
union wifi_config_t {
    wifi_sta_config_t sta;
};
struct wifi_scan_config_t {
    std::uint8_t* ssid;
    std::uint8_t* bssid;
    std::uint8_t channel;
    bool show_hidden;
    wifi_scan_type_t scan_type;
};
struct wifi_ap_record_t {
    std::uint8_t bssid[6];
    std::uint8_t ssid[33];
    std::uint8_t primary;
    std::int8_t rssi;
    wifi_auth_mode_t authmode;
};
struct wifi_event_sta_connected_t {
    std::uint8_t ssid[32];
    std::uint8_t ssid_len;
    std::uint8_t bssid[6];
    std::uint8_t channel;
    wifi_auth_mode_t authmode;
};
struct wifi_event_sta_disconnected_t {
    std::uint8_t ssid[32];
    std::uint8_t ssid_len;
    std::uint8_t bssid[6];
    std::uint8_t reason;
    std::int8_t rssi;
};

esp_err_t esp_wifi_init(const wifi_init_config_t* cfg);
esp_err_t esp_wifi_set_storage(wifi_storage_t storage);
esp_err_t esp_wifi_set_mode(wifi_mode_t mode);
esp_err_t esp_wifi_start();
esp_err_t esp_wifi_stop();
esp_err_t esp_wifi_set_ps(wifi_ps_type_t type);
esp_err_t esp_wifi_set_config(wifi_interface_t iface, wifi_config_t* cfg);
esp_err_t esp_wifi_connect();
esp_err_t esp_wifi_disconnect();
esp_err_t esp_wifi_scan_start(const wifi_scan_config_t* cfg, bool block);
esp_err_t esp_wifi_scan_stop();
esp_err_t esp_wifi_scan_get_ap_num(std::uint16_t* number);
esp_err_t esp_wifi_scan_get_ap_records(std::uint16_t* number, wifi_ap_record_t* ap_records);
esp_err_t esp_wifi_sta_get_rssi(int* rssi);
