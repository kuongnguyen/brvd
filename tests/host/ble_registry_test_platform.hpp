#pragma once

#include <cstddef>
#include <cstring>
#include <stdint.h>

using portMUX_TYPE = bool;
constexpr portMUX_TYPE portMUX_INITIALIZER_UNLOCKED = false;
void portENTER_CRITICAL(portMUX_TYPE* lock);
void portEXIT_CRITICAL(portMUX_TYPE* lock);

using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;
constexpr esp_err_t ESP_ERR_NVS_NO_FREE_PAGES = 0x110D;
constexpr esp_err_t ESP_ERR_NVS_NEW_VERSION_FOUND = 0x1110;
constexpr esp_err_t ESP_ERR_NVS_NOT_FOUND = 0x1102;
constexpr esp_err_t ESP_ERR_NVS_INVALID_LENGTH = 0x1104;
constexpr int pdPASS = 1;
inline const char* esp_err_to_name(esp_err_t) { return "test error"; }
inline esp_err_t nvs_flash_init() { return ESP_OK; }
inline esp_err_t nvs_flash_erase() { return ESP_OK; }

using nvs_handle_t = uint32_t;
enum nvs_open_mode_t { NVS_READONLY = 0, NVS_READWRITE = 1 };

inline unsigned char test_nvs_blob[128]{};
inline std::size_t test_nvs_len = 0;
inline bool test_nvs_present = false;
inline void test_nvs_reset() {
    std::memset(test_nvs_blob, 0, sizeof(test_nvs_blob));
    test_nvs_len = 0;
    test_nvs_present = false;
}
inline esp_err_t nvs_open(const char*, nvs_open_mode_t, nvs_handle_t* out_handle) {
    if (out_handle) *out_handle = 1;
    return ESP_OK;
}
inline esp_err_t nvs_get_blob(nvs_handle_t, const char*, void* out_value, std::size_t* length) {
    if (!test_nvs_present) return ESP_ERR_NVS_NOT_FOUND;
    if (!length) return ESP_ERR_NVS_INVALID_LENGTH;
    if (!out_value) {
        *length = test_nvs_len;
        return ESP_OK;
    }
    if (*length < test_nvs_len) return ESP_ERR_NVS_INVALID_LENGTH;
    std::memcpy(out_value, test_nvs_blob, test_nvs_len);
    *length = test_nvs_len;
    return ESP_OK;
}
inline esp_err_t nvs_set_blob(nvs_handle_t, const char*, const void* value, std::size_t length) {
    if (!value || length > sizeof(test_nvs_blob)) return ESP_ERR_NVS_INVALID_LENGTH;
    std::memcpy(test_nvs_blob, value, length);
    test_nvs_len = length;
    test_nvs_present = true;
    return ESP_OK;
}
inline esp_err_t nvs_erase_key(nvs_handle_t, const char*) {
    if (!test_nvs_present) return ESP_ERR_NVS_NOT_FOUND;
    test_nvs_reset();
    return ESP_OK;
}
inline esp_err_t nvs_commit(nvs_handle_t) { return ESP_OK; }
inline void nvs_close(nvs_handle_t) {}

inline int xTaskCreate(void (*task)(void*), const char*, unsigned, void* arg, int, void*) {
    task(arg);
    return pdPASS;
}
inline void vTaskDelete(void*) {}

void test_ble_log(const char* tag, const char* format, ...);
#define ESP_LOGI test_ble_log
#define ESP_LOGW test_ble_log
#define ESP_LOGE test_ble_log

struct ble_npl_event {
    void (*run)(ble_npl_event*);
};
struct ble_npl_eventq {
    ble_npl_event* pending;
};
inline void ble_npl_event_init(ble_npl_event* event, void (*run)(ble_npl_event*), void*) {
    event->run = run;
}
void ble_npl_eventq_put(ble_npl_eventq* queue, ble_npl_event* event);
ble_npl_eventq* nimble_port_get_dflt_eventq();
inline esp_err_t nimble_port_init() { return ESP_OK; }
inline void nimble_port_freertos_init(void (*)(void*)) {}
inline void nimble_port_run() {}
inline void nimble_port_freertos_deinit() {}
extern int test_scan_start_result;

struct BleHostConfig {
    void (*reset_cb)(int);
    void (*sync_cb)();
};
inline BleHostConfig ble_hs_cfg{};

struct ble_addr_t {
    uint8_t type;
    uint8_t val[6];
};
constexpr uint16_t BLE_HS_CONN_HANDLE_NONE = 0xFFFF;
constexpr int BLE_HS_EDONE = 14;
constexpr uint8_t BLE_ERR_REM_USER_CONN_TERM = 0x13;

constexpr uint8_t BLE_UUID_TYPE_16 = 16;
struct ble_uuid_t {
    uint8_t type;
};
struct ble_uuid16_t {
    ble_uuid_t u;
    uint16_t value;
};
union ble_uuid_any_t {
    ble_uuid_t u;
    ble_uuid16_t u16;
};
inline uint16_t ble_uuid_u16(const ble_uuid_t* uuid) {
    if (!uuid || uuid->type != BLE_UUID_TYPE_16) return 0;
    return reinterpret_cast<const ble_uuid16_t*>(uuid)->value;
}

constexpr uint8_t BLE_GATT_CHR_PROP_WRITE_NO_RSP = 0x04;
constexpr uint8_t BLE_GATT_CHR_PROP_WRITE = 0x08;
constexpr uint8_t BLE_GATT_CHR_PROP_NOTIFY = 0x10;
constexpr uint8_t BLE_GATT_CHR_PROP_INDICATE = 0x20;
constexpr uint16_t BLE_GATT_DSC_CLT_CFG_UUID16 = 0x2902;

struct os_mbuf {
    const uint8_t* data;
    uint16_t len;
};
inline uint16_t OS_MBUF_PKTLEN(const os_mbuf* om) { return om ? om->len : 0; }
int os_mbuf_copydata(const os_mbuf* om, int off, int len, void* dst);

struct ble_gatt_error {
    uint16_t status;
    uint16_t att_handle;
};
struct ble_gatt_svc {
    uint16_t start_handle;
    uint16_t end_handle;
    ble_uuid_any_t uuid;
};
struct ble_gatt_chr {
    uint16_t def_handle;
    uint16_t val_handle;
    uint8_t properties;
    ble_uuid_any_t uuid;
};
struct ble_gatt_dsc {
    uint16_t handle;
    ble_uuid_any_t uuid;
};
struct ble_gatt_attr {
    uint16_t handle;
};

constexpr int BLE_GAP_EVENT_CONNECT = 0;
constexpr int BLE_GAP_EVENT_DISCONNECT = 1;
constexpr int BLE_GAP_EVENT_DISC = 3;
constexpr int BLE_GAP_EVENT_DISC_COMPLETE = 4;
constexpr int BLE_GAP_EVENT_MTU = 15;
constexpr int BLE_GAP_EVENT_NOTIFY_RX = 18;
struct ble_gap_conn_desc {
    uint16_t conn_handle;
};
struct ble_gap_event {
    int type;
    struct {
        int status;
        uint16_t conn_handle;
    } connect;
    struct {
        int reason;
        ble_gap_conn_desc conn;
    } disconnect;
    struct {
        ble_addr_t addr;
        int8_t rssi;
        const uint8_t* data;
        uint8_t length_data;
    } disc;
    struct {
        int reason;
    } disc_complete;
    struct {
        uint16_t conn_handle;
        uint16_t value;
    } mtu;
    struct {
        uint16_t conn_handle;
        uint16_t attr_handle;
        os_mbuf* om;
        uint8_t indication;
    } notify_rx;
};
struct ble_gap_disc_params {
    unsigned itvl, window, filter_policy, limited, passive, filter_duplicates;
};
struct ble_gap_conn_params {
    uint16_t itvl_min;
};
inline int ble_hs_id_infer_auto(int, uint8_t* type) {
    *type = 0;
    return 0;
}
int ble_gap_disc(uint8_t, int, const ble_gap_disc_params*,
    int (*callback)(ble_gap_event*, void*), void* arg);
int ble_gap_disc_active();
int ble_gap_disc_cancel();
int ble_gap_connect(uint8_t, const ble_addr_t*, int32_t, const ble_gap_conn_params*,
    int (*callback)(ble_gap_event*, void*), void* arg);
int ble_gap_conn_cancel();
int ble_gap_terminate(uint16_t conn_handle, uint8_t hci_reason);
int ble_gattc_exchange_mtu(uint16_t conn_handle,
    int (*cb)(uint16_t, const ble_gatt_error*, uint16_t, void*), void* arg);
int ble_gattc_disc_svc_by_uuid(uint16_t conn_handle, const ble_uuid_t* uuid,
    int (*cb)(uint16_t, const ble_gatt_error*, const ble_gatt_svc*, void*), void* arg);
int ble_gattc_disc_all_chrs(uint16_t conn_handle, uint16_t start_handle, uint16_t end_handle,
    int (*cb)(uint16_t, const ble_gatt_error*, const ble_gatt_chr*, void*), void* arg);
int ble_gattc_disc_all_dscs(uint16_t conn_handle, uint16_t start_val_handle, uint16_t end_handle,
    int (*cb)(uint16_t, const ble_gatt_error*, uint16_t, const ble_gatt_dsc*, void*), void* arg);
int ble_gattc_write_flat(uint16_t conn_handle, uint16_t attr_handle,
    const void* data, uint16_t data_len,
    int (*cb)(uint16_t, const ble_gatt_error*, ble_gatt_attr*, void*), void* arg);
int ble_gattc_write_no_rsp_flat(uint16_t conn_handle, uint16_t attr_handle,
    const void* data, uint16_t data_len);
