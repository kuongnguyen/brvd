#pragma once

#include <stdint.h>

using portMUX_TYPE = bool;
constexpr portMUX_TYPE portMUX_INITIALIZER_UNLOCKED = false;
void portENTER_CRITICAL(portMUX_TYPE* lock);
void portEXIT_CRITICAL(portMUX_TYPE* lock);

using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;
constexpr int pdPASS = 1;
inline const char* esp_err_to_name(esp_err_t) { return "test error"; }
inline esp_err_t nvs_flash_init() { return ESP_OK; }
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
constexpr int BLE_GAP_EVENT_DISC = 1;
constexpr int BLE_GAP_EVENT_DISC_COMPLETE = 2;
struct ble_gap_event {
    int type;
    struct {
        ble_addr_t addr;
        int8_t rssi;
        const uint8_t* data;
        uint8_t length_data;
    } disc;
    struct {
        int reason;
    } disc_complete;
};
struct ble_gap_disc_params {
    unsigned itvl, window, filter_policy, limited, passive, filter_duplicates;
};
inline int ble_hs_id_infer_auto(int, uint8_t* type) {
    *type = 0;
    return 0;
}
int ble_gap_disc(uint8_t, int, const ble_gap_disc_params*,
    int (*callback)(ble_gap_event*, void*), void* arg);
