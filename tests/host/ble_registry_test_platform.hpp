#pragma once

#define BRVD_BLE_HOST_TEST 1

#include <cstddef>
#include <cstdint>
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

inline std::int64_t test_ble_now_us = 0;
inline std::int64_t esp_timer_get_time() { return test_ble_now_us; }

inline std::int64_t test_ble_system_epoch_sec = 0;
inline std::int64_t test_ble_get_system_time_utc() { return test_ble_system_epoch_sec; }
inline void test_ble_set_system_time_utc(std::int64_t sec) { test_ble_system_epoch_sec = sec; }

using nvs_handle_t = uint32_t;
enum nvs_open_mode_t { NVS_READONLY = 0, NVS_READWRITE = 1 };

inline unsigned char test_nvs_blob[128]{};
inline std::size_t test_nvs_len = 0;
inline bool test_nvs_present = false;
inline uint8_t test_nvs_phone_bond_val = 0;
inline bool test_nvs_phone_bond_present = false;
inline void test_nvs_reset() {
    std::memset(test_nvs_blob, 0, sizeof(test_nvs_blob));
    test_nvs_len = 0;
    test_nvs_present = false;
    test_nvs_phone_bond_val = 0;
    test_nvs_phone_bond_present = false;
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
inline esp_err_t nvs_get_u8(nvs_handle_t, const char* key, uint8_t* out_value) {
    if (!key || std::strcmp(key, "phone_bond") != 0 || !test_nvs_phone_bond_present) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    if (out_value) *out_value = test_nvs_phone_bond_val;
    return ESP_OK;
}
inline esp_err_t nvs_set_u8(nvs_handle_t, const char* key, uint8_t value) {
    if (key && std::strcmp(key, "phone_bond") == 0) {
        test_nvs_phone_bond_val = value;
        test_nvs_phone_bond_present = true;
    }
    return ESP_OK;
}
inline esp_err_t nvs_erase_key(nvs_handle_t, const char* key) {
    if (key && std::strcmp(key, "phone_bond") == 0) {
        if (!test_nvs_phone_bond_present) return ESP_ERR_NVS_NOT_FOUND;
        test_nvs_phone_bond_val = 0;
        test_nvs_phone_bond_present = false;
        return ESP_OK;
    }
    if (!test_nvs_present) return ESP_ERR_NVS_NOT_FOUND;
    std::memset(test_nvs_blob, 0, sizeof(test_nvs_blob));
    test_nvs_len = 0;
    test_nvs_present = false;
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

struct ble_store_status_event;
inline int ble_store_util_status_rr(ble_store_status_event*, void*) { return 0; }

constexpr uint8_t BLE_HS_IO_NO_INPUT_OUTPUT = 0x03;
constexpr uint8_t BLE_SM_PAIR_KEY_DIST_ENC = 0x01;
constexpr uint8_t BLE_SM_PAIR_KEY_DIST_ID = 0x02;

struct BleHostConfig {
    void (*reset_cb)(int);
    void (*sync_cb)();
    int (*store_status_cb)(ble_store_status_event*, void*);
    uint8_t sm_io_cap;
    unsigned sm_bonding;
    unsigned sm_mitm;
    unsigned sm_sc;
    uint8_t sm_our_key_dist;
    uint8_t sm_their_key_dist;
};
inline BleHostConfig ble_hs_cfg{};

struct ble_addr_t {
    uint8_t type;
    uint8_t val[6];
};
constexpr uint16_t BLE_HS_CONN_HANDLE_NONE = 0xFFFF;
constexpr int BLE_HS_EALREADY = 2;
constexpr int BLE_HS_EDONE = 14;
constexpr uint8_t BLE_ERR_REM_USER_CONN_TERM = 0x13;

constexpr uint8_t BLE_UUID_TYPE_16 = 16;
constexpr uint8_t BLE_UUID_TYPE_128 = 128;
struct ble_uuid_t {
    uint8_t type;
};
struct ble_uuid16_t {
    ble_uuid_t u;
    uint16_t value;
};
struct ble_uuid128_t {
    ble_uuid_t u;
    uint8_t value[16];
};
union ble_uuid_any_t {
    ble_uuid_t u;
    ble_uuid16_t u16;
    ble_uuid128_t u128;
};
inline uint16_t ble_uuid_u16(const ble_uuid_t* uuid) {
    if (!uuid || uuid->type != BLE_UUID_TYPE_16) return 0;
    return reinterpret_cast<const ble_uuid16_t*>(uuid)->value;
}

constexpr uint8_t BLE_GATT_CHR_PROP_READ = 0x02;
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
    uint16_t handle{};
    uint16_t offset{};
    os_mbuf* om{};
};

constexpr int BLE_GAP_EVENT_CONNECT = 0;
constexpr int BLE_GAP_EVENT_DISCONNECT = 1;
constexpr int BLE_GAP_EVENT_DISC = 3;
constexpr int BLE_GAP_EVENT_DISC_COMPLETE = 4;
constexpr int BLE_GAP_EVENT_ADV_COMPLETE = 9;
constexpr int BLE_GAP_EVENT_ENC_CHANGE = 10;
constexpr int BLE_GAP_EVENT_MTU = 15;
constexpr int BLE_GAP_EVENT_REPEAT_PAIRING = 17;
constexpr int BLE_GAP_EVENT_NOTIFY_RX = 18;
constexpr int BLE_GAP_REPEAT_PAIRING_RETRY = 1;

constexpr uint8_t BLE_HS_ADV_F_DISC_GEN = 0x02;
constexpr uint8_t BLE_HS_ADV_F_BREDR_UNSUP = 0x04;
constexpr int8_t BLE_HS_ADV_TX_PWR_LVL_AUTO = -128;
constexpr uint8_t BLE_GAP_CONN_MODE_UND = 2;
constexpr uint8_t BLE_GAP_DISC_MODE_GEN = 2;

struct ble_hs_adv_fields {
    uint8_t flags;
    const ble_uuid16_t* uuids16;
    uint8_t num_uuids16;
    unsigned uuids16_is_complete:1;
    const ble_uuid16_t* sol_uuids16;
    uint8_t sol_num_uuids16;
    const ble_uuid128_t* sol_uuids128;
    uint8_t sol_num_uuids128;
    const uint8_t* name;
    uint8_t name_len;
    unsigned name_is_complete:1;
    uint16_t appearance;
    unsigned appearance_is_present:1;
    int8_t tx_pwr_lvl;
    unsigned tx_pwr_lvl_is_present:1;
};

struct ble_gap_adv_params {
    uint8_t conn_mode;
    uint8_t disc_mode;
    uint16_t itvl_min;
    uint16_t itvl_max;
};

struct ble_gap_sec_state {
    unsigned encrypted:1;
    unsigned authenticated:1;
    unsigned bonded:1;
};

struct ble_gap_conn_desc {
    uint16_t conn_handle;
    ble_addr_t peer_id_addr;
    ble_gap_sec_state sec_state;
};

struct ble_gap_repeat_pairing {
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
        int reason;
    } adv_complete;
    struct {
        int status;
        uint16_t conn_handle;
    } enc_change;
    ble_gap_repeat_pairing repeat_pairing;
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
inline int ble_hs_util_ensure_addr(int) { return 0; }
inline int ble_hs_id_infer_auto(int, uint8_t* type) {
    *type = 0;
    return 0;
}
inline void ble_svc_gap_init() {}
inline void ble_svc_gatt_init() {}
inline int ble_svc_gap_device_name_set(const char*) { return 0; }
extern "C" inline void ble_store_config_init(void) {}

inline ble_addr_t test_bonded_peers[8]{};
inline int test_bonded_peer_count = 0;
inline int ble_store_util_bonded_peers(ble_addr_t* out_peers, int* out_num, int max_peers) {
    const int n = test_bonded_peer_count < max_peers ? test_bonded_peer_count : max_peers;
    for (int i = 0; i < n; ++i) out_peers[i] = test_bonded_peers[i];
    if (out_num) *out_num = n;
    return 0;
}
inline int ble_store_util_delete_peer(const ble_addr_t*) {
    if (test_bonded_peer_count > 0) --test_bonded_peer_count;
    return 0;
}

inline bool test_adv_active = false;
inline int32_t test_last_adv_duration_ms = 0;
inline uint16_t test_last_adv_uuid16 = 0;
inline uint16_t test_last_sol_uuid16 = 0;
inline uint8_t test_last_sol_num_128 = 0;
inline char test_last_rsp_name[16]{};
inline int (*test_phone_gap_cb)(ble_gap_event*, void*) = nullptr;
inline void* test_phone_gap_arg = nullptr;
inline int (*test_gattc_read_hook)(uint16_t, uint16_t,
    int (*)(uint16_t, const ble_gatt_error*, ble_gatt_attr*, void*), void*) = nullptr;
inline int (*test_security_initiate_hook)(uint16_t) = nullptr;
inline int (*test_conn_find_hook)(uint16_t, ble_gap_conn_desc*) = nullptr;

inline int ble_gap_adv_set_fields(const ble_hs_adv_fields* fields) {
    if (!fields) return -1;
    test_last_adv_uuid16 = (fields->uuids16 && fields->num_uuids16) ? fields->uuids16[0].value : 0;
    test_last_sol_uuid16 = (fields->sol_uuids16 && fields->sol_num_uuids16) ? fields->sol_uuids16[0].value : 0;
    test_last_sol_num_128 = fields->sol_num_uuids128;
    return 0;
}
inline int ble_gap_adv_rsp_set_fields(const ble_hs_adv_fields* fields) {
    if (!fields) return -1;
    std::memset(test_last_rsp_name, 0, sizeof(test_last_rsp_name));
    if (fields->name && fields->name_len < sizeof(test_last_rsp_name)) {
        std::memcpy(test_last_rsp_name, fields->name, fields->name_len);
    }
    return 0;
}
inline int ble_gap_adv_start(uint8_t, const ble_addr_t*, int32_t duration_ms,
                             const ble_gap_adv_params*,
                             int (*cb)(ble_gap_event*, void*), void* arg) {
    test_adv_active = true;
    test_last_adv_duration_ms = duration_ms;
    test_phone_gap_cb = cb;
    test_phone_gap_arg = arg;
    return 0;
}
inline int ble_gap_adv_stop() {
    test_adv_active = false;
    return 0;
}
inline int ble_gap_adv_active() { return test_adv_active ? 1 : 0; }
inline int ble_gap_security_initiate(uint16_t conn_handle) {
    if (test_security_initiate_hook) return test_security_initiate_hook(conn_handle);
    return 0;
}
inline int ble_gap_conn_find(uint16_t conn_handle, ble_gap_conn_desc* out_desc) {
    if (out_desc) {
        *out_desc = ble_gap_conn_desc{};
        out_desc->conn_handle = conn_handle;
    }
    if (test_conn_find_hook) return test_conn_find_hook(conn_handle, out_desc);
    return 0;
}
inline int ble_gattc_read(uint16_t conn_handle, uint16_t attr_handle,
                          int (*cb)(uint16_t, const ble_gatt_error*, ble_gatt_attr*, void*), void* arg) {
    if (test_gattc_read_hook) return test_gattc_read_hook(conn_handle, attr_handle, cb, arg);
    return -1;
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
