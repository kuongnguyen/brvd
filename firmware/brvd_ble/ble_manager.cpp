#include "ble_manager.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <cstring>
#include <cstdio>
#include "nimble/nimble_npl.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "host/ble_hs_id.h"

static const char* TAG = "BRVD_BLE";

static constexpr int SCAN_MS = 15000;
static constexpr unsigned MAX_DEVICES = 128;

using namespace brvd::bluetooth;
struct Entry {
    ble_addr_t addr;
    Device value;
};

static Entry devices[MAX_DEVICES]{};
static unsigned device_count = 0;
// The NimBLE host task serializes discovery callbacks and scan starts
// (host sync or its default event queue). The UI never reads these counters.
static unsigned report_count = 0;
static unsigned overflow_count = 0;
static portMUX_TYPE registry_lock = portMUX_INITIALIZER_UNLOCKED;
static Radio radio = Radio::Starting;
static ble_npl_event scan_event;
static bool scan_start_pending = false;

static void set_radio(Radio value) {
    portENTER_CRITICAL(&registry_lock);
    radio = value;
    portEXIT_CRITICAL(&registry_lock);
}

static Page read_page(unsigned first) {
    Page page{};
    portENTER_CRITICAL(&registry_lock);
    page.radio = radio;
    page.count = device_count;
    for (unsigned i = 0; i < page_size && first + i < device_count; ++i)
        page.rows[i] = devices[first + i].value;
    portEXIT_CRITICAL(&registry_lock);
    return page;
}

static void read_name(
    const uint8_t* data,
    unsigned length,
    char (&name)[32])
{
    name[0] = '\0';

    for (unsigned i = 0; i < length;) {
        unsigned size = data[i];

        if (size == 0 || size > length - i - 1) {
            break;
        }

        uint8_t type = data[i + 1];

        if ((type == 0x08 || type == 0x09) && size > 1) {
            unsigned n = size - 1;
            if (n > 31) n = 31;

            for (unsigned j = 0; j < n; ++j) {
                uint8_t c = data[i + 2 + j];
                name[j] = (c >= 32 && c <= 126) ? c : '?';
            }

            name[n] = '\0';

            if (type == 0x09) return;
        }

        i += size + 1;
    }
}

static int gap_event(struct ble_gap_event* event, void*)
{
    switch (event->type) {

    case BLE_GAP_EVENT_DISC: {
        const auto& d = event->disc;
        ++report_count;

        Device value{};
        if (d.data && d.length_data) {
            read_name(d.data, d.length_data, value.name);
        }
        const bool has_name = value.name[0] != '\0';
        value.rssi = d.rssi;
        value.address_type = d.addr.type;
        std::snprintf(value.address, sizeof(value.address),
            "%02X:%02X:%02X:%02X:%02X:%02X",
            d.addr.val[5], d.addr.val[4],
            d.addr.val[3], d.addr.val[2],
            d.addr.val[1], d.addr.val[0]);

        unsigned index = 0;

        portENTER_CRITICAL(&registry_lock);

        for (; index < device_count; ++index) {
            if (devices[index].addr.type == d.addr.type &&
                std::memcmp(devices[index].addr.val,
                            d.addr.val, 6) == 0) {
                break;
            }
        }

        if (index >= MAX_DEVICES) {
            portEXIT_CRITICAL(&registry_lock);
            ++overflow_count;
            break;
        }

        const bool fresh = index == device_count;
        auto& entry = devices[index];
        const bool log_device = fresh || (!entry.value.name[0] && has_name);

        if (fresh) {
            entry = {d.addr, value};
            ++device_count;
        } else {
            if (has_name) {
                std::memcpy(entry.value.name, value.name, sizeof(value.name));
            }
            entry.value.rssi = value.rssi;
        }

        portEXIT_CRITICAL(&registry_lock);

        if (!log_device) break;

        ESP_LOGI(TAG,
            "DEVICE #%u ADDR=%s TYPE=%u RSSI=%d NAME=%s",
            index + 1,
            value.address,
            value.address_type,
            value.rssi,
            has_name ? value.name : "(unknown)");

        break;
    }

    case BLE_GAP_EVENT_DISC_COMPLETE: {
        unsigned discovered_count = 0;
        portENTER_CRITICAL(&registry_lock);
        discovered_count = device_count;
        portEXIT_CRITICAL(&registry_lock);

        ESP_LOGI(TAG,
            "SCAN_COMPLETE reason=%d devices=%u reports=%u overflow=%u",
            event->disc_complete.reason,
            discovered_count,
            report_count,
            overflow_count);

        if (event->disc_complete.reason == 0 &&
            discovered_count > 0) {
            ESP_LOGI(TAG, "BLE_DISCOVERY PASS");
        } else {
            ESP_LOGW(TAG, "BLE_DISCOVERY NOT_ACCEPTED");
        }

        set_radio(event->disc_complete.reason == 0 ? Radio::Ready : Radio::ScanFailed);
        ESP_LOGI(TAG, "BLE_SCAN_IDLE");
        break;

    }
    default:
        break;
    }

    return 0;
}

static void start_scan(ble_npl_event*) {
    portENTER_CRITICAL(&registry_lock);
    if (radio != Radio::Scanning || !scan_start_pending) {
        portEXIT_CRITICAL(&registry_lock);
        return;
    }
    scan_start_pending = false;
    device_count = 0;
    portEXIT_CRITICAL(&registry_lock);
    report_count = overflow_count = 0;
    uint8_t own_addr_type = 0;

    int rc = ble_hs_id_infer_auto(0, &own_addr_type);

    if (rc != 0) {
        set_radio(Radio::ScanFailed);
        ESP_LOGE(TAG, "ADDRESS_INIT FAIL rc=%d", rc);
        return;
    }

    struct ble_gap_disc_params params{};

    params.itvl = 160;
    params.window = 80;
    params.filter_policy = 0;
    params.limited = 0;
    params.passive = 0;
    params.filter_duplicates = 1;

    rc = ble_gap_disc(
        own_addr_type,
        SCAN_MS,
        &params,
        gap_event,
        nullptr);

    if (rc != 0) {
        set_radio(Radio::ScanFailed);
        ESP_LOGE(TAG, "SCAN_START FAIL rc=%d", rc);
        return;
    }

    ESP_LOGI(TAG, "SCAN_START PASS duration_ms=%d", SCAN_MS);
}

static void request_scan() {
    portENTER_CRITICAL(&registry_lock);
    bool ready = radio == Radio::Ready || radio == Radio::ScanFailed;
    if (ready) {
        radio = Radio::Scanning;
        scan_start_pending = true;
    }
    portEXIT_CRITICAL(&registry_lock);
    if (ready) ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &scan_event);
}

Discovery brvd_ble_discovery() { return {read_page, request_scan}; }

static void on_sync() {
    ESP_LOGI(TAG, "NIMBLE_SYNC PASS");
    portENTER_CRITICAL(&registry_lock);
    radio = Radio::Scanning;
    scan_start_pending = true;
    portEXIT_CRITICAL(&registry_lock);
    start_scan(nullptr);
}

static void on_reset(int reason)
{
    portENTER_CRITICAL(&registry_lock);
    radio = Radio::Unavailable;
    scan_start_pending = false;
    portEXIT_CRITICAL(&registry_lock);
    ESP_LOGE(TAG, "NIMBLE_RESET reason=%d", reason);
}

static void host_task(void*)
{
    ESP_LOGI(TAG, "NIMBLE_HOST_TASK START");

    nimble_port_run();
    nimble_port_freertos_deinit();
}

static void initialize_ble()
{
    ESP_LOGI(TAG, "BRVD P2.5.3 RC1 INTEGRATED BLE");
    ESP_LOGI(TAG, "NO GATT / NO OBD / NO OTA REQUEST");

    esp_err_t err = nvs_flash_init();

    if (err != ESP_OK) {
        set_radio(Radio::Unavailable);
        ESP_LOGE(TAG, "NVS_INIT FAIL: %s",
                 esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "NVS_INIT PASS");

    err = nimble_port_init();

    if (err != ESP_OK) {
        set_radio(Radio::Unavailable);
        ESP_LOGE(TAG, "NIMBLE_INIT FAIL: %s",
                 esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "NIMBLE_INIT PASS");

    ble_npl_event_init(&scan_event, start_scan, nullptr);
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sync_cb = on_sync;

    nimble_port_freertos_init(host_task);
}


static void ble_init_task(void*)
{
    initialize_ble();
    vTaskDelete(nullptr);
}

bool brvd_ble_start()
{
    const bool started = xTaskCreate(
        ble_init_task,
        "brvd_ble_init",
        8192,
        nullptr,
        5,
        nullptr
    ) == pdPASS;
    if (!started) set_radio(Radio::Unavailable);
    return started;
}
