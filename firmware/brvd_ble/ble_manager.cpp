#include "ble_manager.hpp"
#include "elm_init.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <limits>
#include "nimble/nimble_npl.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_uuid.h"
#include "host/ble_hs_id.h"
#include "os/os_mbuf.h"

static const char* TAG = "BRVD_BLE";

static constexpr int SCAN_MS = 15000;
static constexpr int32_t CONNECT_MS = 10000;
static constexpr unsigned MAX_DEVICES = 128;
static constexpr uint16_t kObdServiceUuid16 = 0x18F0;
static constexpr uint16_t kObdRxCharUuid16 = 0x2AF0;
static constexpr uint16_t kObdTxCharUuid16 = 0x2AF1;

using namespace brvd::bluetooth;
struct Entry {
    ble_addr_t addr;
    Device value;
};

enum class GattPhase {
    Idle,
    Connecting,
    ExchangingMtu,
    DiscoveringSvc,
    DiscoveringChr,
    DiscoveringDsc,
    SubscribingCccd,
    ElmInit,
    Ready,
    Disconnecting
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
static ble_npl_event connect_event;
static ble_npl_event disconnect_event;
static ble_npl_event obd_tx_event;
static bool scan_start_pending = false;

// Shared GATT control/status (protected by registry_lock, short critical sections only).
static GattPhase gatt_phase = GattPhase::Idle;
static Link gatt_link = Link::Disconnected;
static ble_addr_t gatt_target_addr{};
static bool connect_pending = false;
static bool disconnect_pending = false;
static unsigned elm_step_seq = 0;
static std::uint32_t elm_step_timeout_ms = 2500;
static unsigned elm_step_rx_bytes = 0;
static char gatt_detail[96]{};

// Shared live Mode 01 OBD transport buffers (protected by registry_lock).
static ElmInitInfo ready_elm_info{};
static bool obd_tx_pending = false;
static char obd_tx_buf[8]{};
static uint16_t obd_tx_len = 0;
static std::uint64_t obd_tx_seq = 0;
static std::uint64_t obd_active_tx = 0;
static bool obd_rx_overflow = false;
static char obd_rx_buf[brvd::kResponseLimit]{};
static std::size_t obd_rx_len = 0;
static std::uint64_t obd_rx_tx_id = 0;

// NimBLE-host-task-only GATT session state.
static uint16_t gatt_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t negotiated_mtu = 23;
static bool svc_found = false;
static uint16_t svc_start_handle = 0;
static uint16_t svc_end_handle = 0;
static uint16_t rx_val_handle = 0;
static uint16_t rx_end_handle = 0;
static uint8_t rx_props = 0;
static uint16_t tx_val_handle = 0;
static uint8_t tx_props = 0;
static uint16_t cccd_handle = 0;
static ElmInit elm_init{};

static void clear_obd_session_locked() {
    ready_elm_info = {};
    obd_tx_pending = false;
    obd_tx_len = 0;
    obd_active_tx = 0;
    obd_rx_overflow = false;
    obd_rx_len = 0;
    obd_rx_tx_id = 0;
}

static void set_radio(Radio value) {
    portENTER_CRITICAL(&registry_lock);
    radio = value;
    portEXIT_CRITICAL(&registry_lock);
}

static void set_gatt_detail(const char* text) {
    char copy[sizeof(gatt_detail)]{};
    if (text && text[0]) {
        std::snprintf(copy, sizeof(copy), "%s", text);
    }
    portENTER_CRITICAL(&registry_lock);
    std::memcpy(gatt_detail, copy, sizeof(gatt_detail));
    portEXIT_CRITICAL(&registry_lock);
}

static void reset_gatt_handles() {
    negotiated_mtu = 23;
    svc_found = false;
    svc_start_handle = 0;
    svc_end_handle = 0;
    rx_val_handle = 0;
    rx_end_handle = 0;
    rx_props = 0;
    tx_val_handle = 0;
    tx_props = 0;
    cccd_handle = 0;
    elm_init.reset();
}

static ble_uuid16_t make_uuid16(uint16_t value) {
    ble_uuid16_t uuid{};
    uuid.u.type = BLE_UUID_TYPE_16;
    uuid.value = value;
    return uuid;
}

static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool parse_mac(const char* text, uint8_t out[6]) {
    if (!text) return false;
    for (int i = 0; i < 6; ++i) {
        const int hi = hex_nibble(text[i * 3]);
        const int lo = hex_nibble(text[i * 3 + 1]);
        if (hi < 0 || lo < 0) return false;
        if (i < 5 && text[i * 3 + 2] != ':') return false;
        out[5 - i] = static_cast<uint8_t>(hi * 16 + lo);
    }
    return text[17] == '\0';
}

static void fail_gatt(uint16_t conn_handle) {
    const bool has_conn = conn_handle != BLE_HS_CONN_HANDLE_NONE;
    reset_gatt_handles();
    portENTER_CRITICAL(&registry_lock);
    clear_obd_session_locked();
    gatt_link = Link::Failed;
    gatt_phase = has_conn ? GattPhase::Disconnecting : GattPhase::Idle;
    portEXIT_CRITICAL(&registry_lock);

    if (has_conn) {
        const int rc = ble_gap_terminate(conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        if (rc != 0) {
            gatt_conn_handle = BLE_HS_CONN_HANDLE_NONE;
            portENTER_CRITICAL(&registry_lock);
            gatt_phase = GattPhase::Idle;
            portEXIT_CRITICAL(&registry_lock);
            ESP_LOGW(TAG, "GATT_TERMINATE rc=%d", rc);
        }
    }
}

static int on_tx_written(uint16_t conn_handle,
                         const struct ble_gatt_error* error,
                         struct ble_gatt_attr*,
                         void*) {
    if (!error || error->status == 0) return 0;
    char detail[96];
    std::snprintf(detail, sizeof(detail), "ERR: TX cb (%u) step %u", error->status, elm_init.step_index());
    set_gatt_detail(detail);
    ESP_LOGE(TAG, "ELM_TX_CB FAIL status=%u", error->status);
    if (conn_handle == gatt_conn_handle) fail_gatt(conn_handle);
    return 0;
}

static void send_next_elm_command(uint16_t conn_handle) {
    const auto cmd = elm_init.current_command();
    if (cmd.empty()) {
        set_gatt_detail("ERR: ELM empty cmd");
        ESP_LOGE(TAG, "ELM_TX EMPTY_CMD");
        fail_gatt(conn_handle);
        return;
    }
    const unsigned step = elm_init.step_index();
    const std::size_t cmd_len = (!cmd.empty() && cmd.back() == '\r') ? cmd.size() - 1 : cmd.size();
    char detail[96];
    std::snprintf(detail, sizeof(detail), "ELM step %u (%.*s) | MTU %u",
                  step, static_cast<int>(cmd_len), cmd.data(), negotiated_mtu);
    set_gatt_detail(detail);

    const auto timeout_ms = elm_init.current_timeout_ms();
    ESP_LOGI(TAG, "ELM_TX step=%u cmd=%.*s timeout_ms=%" PRIu32 " mtu=%u",
             step, static_cast<int>(cmd_len), cmd.data(), timeout_ms, negotiated_mtu);
    elm_init.mark_sent();
    portENTER_CRITICAL(&registry_lock);
    ++elm_step_seq;
    elm_step_timeout_ms = timeout_ms;
    elm_step_rx_bytes = 0;
    portEXIT_CRITICAL(&registry_lock);

    int rc = 0;
    if (tx_props & BLE_GATT_CHR_PROP_WRITE) {
        rc = ble_gattc_write_flat(conn_handle, tx_val_handle,
                                  cmd.data(), static_cast<uint16_t>(cmd.size()),
                                  on_tx_written, nullptr);
    } else {
        rc = ble_gattc_write_no_rsp_flat(conn_handle, tx_val_handle,
                                         cmd.data(), static_cast<uint16_t>(cmd.size()));
    }
    if (rc != 0) {
        std::snprintf(detail, sizeof(detail), "ERR: TX step %u rc=%d", step, rc);
        set_gatt_detail(detail);
        ESP_LOGE(TAG, "ELM_TX FAIL step=%u rc=%d", step, rc);
        fail_gatt(conn_handle);
    }
}

static int on_cccd_written(uint16_t conn_handle,
                           const struct ble_gatt_error* error,
                           struct ble_gatt_attr*,
                           void*) {
    if (conn_handle != gatt_conn_handle) return 0;
    if (!error || error->status != 0) {
        char detail[96];
        std::snprintf(detail, sizeof(detail), "ERR: CCCD write (%u)", error ? error->status : 0xFFFFu);
        set_gatt_detail(detail);
        ESP_LOGE(TAG, "GATT_CCCD FAIL status=%u", error ? error->status : 0xFFFFu);
        fail_gatt(conn_handle);
        return 0;
    }
    ESP_LOGI(TAG, "GATT_CCCD PASS handle=%u", cccd_handle);
    elm_init.begin();
    portENTER_CRITICAL(&registry_lock);
    gatt_phase = GattPhase::ElmInit;
    portEXIT_CRITICAL(&registry_lock);
    send_next_elm_command(conn_handle);
    return 0;
}

static int on_dsc_discovered(uint16_t conn_handle,
                             const struct ble_gatt_error* error,
                             uint16_t,
                             const struct ble_gatt_dsc* dsc,
                             void*) {
    if (conn_handle != gatt_conn_handle) return 0;
    if (error && error->status == 0 && dsc) {
        if (ble_uuid_u16(&dsc->uuid.u) == BLE_GATT_DSC_CLT_CFG_UUID16) {
            cccd_handle = dsc->handle;
        }
        return 0;
    }
    if (!error || error->status != BLE_HS_EDONE) {
        char detail[96];
        std::snprintf(detail, sizeof(detail), "ERR: DSC (%u)", error ? error->status : 0xFFFFu);
        set_gatt_detail(detail);
        ESP_LOGE(TAG, "GATT_DSC FAIL status=%u", error ? error->status : 0xFFFFu);
        fail_gatt(conn_handle);
        return 0;
    }
    if (cccd_handle == 0) {
        set_gatt_detail("ERR: CCCD 0x2902 missing");
        ESP_LOGE(TAG, "GATT_CCCD_2902 MISSING");
        fail_gatt(conn_handle);
        return 0;
    }
    set_gatt_detail("Subscribing CCCD 0x2902...");
    portENTER_CRITICAL(&registry_lock);
    gatt_phase = GattPhase::SubscribingCccd;
    portEXIT_CRITICAL(&registry_lock);

    const uint8_t value[2] = {
        static_cast<uint8_t>((rx_props & BLE_GATT_CHR_PROP_NOTIFY) ? 0x01 : 0x02),
        0x00
    };
    const int rc = ble_gattc_write_flat(conn_handle, cccd_handle, value, sizeof(value),
                                        on_cccd_written, nullptr);
    if (rc != 0) {
        char detail[96];
        std::snprintf(detail, sizeof(detail), "ERR: CCCD start rc=%d", rc);
        set_gatt_detail(detail);
        ESP_LOGE(TAG, "GATT_CCCD_WRITE FAIL rc=%d", rc);
        fail_gatt(conn_handle);
    }
    return 0;
}

static int on_chr_discovered(uint16_t conn_handle,
                             const struct ble_gatt_error* error,
                             const struct ble_gatt_chr* chr,
                             void*) {
    if (conn_handle != gatt_conn_handle) return 0;
    if (error && error->status == 0 && chr) {
        const uint16_t uuid16 = ble_uuid_u16(&chr->uuid.u);
        if (rx_val_handle != 0 && chr->def_handle > rx_val_handle &&
            static_cast<uint16_t>(chr->def_handle - 1) < rx_end_handle) {
            rx_end_handle = static_cast<uint16_t>(chr->def_handle - 1);
        }
        if (uuid16 == kObdRxCharUuid16) {
            rx_val_handle = chr->val_handle;
            rx_end_handle = svc_end_handle;
            rx_props = chr->properties;
        } else if (uuid16 == kObdTxCharUuid16) {
            tx_val_handle = chr->val_handle;
            tx_props = chr->properties;
        }
        return 0;
    }
    if (!error || error->status != BLE_HS_EDONE) {
        char detail[96];
        std::snprintf(detail, sizeof(detail), "ERR: CHR (%u)", error ? error->status : 0xFFFFu);
        set_gatt_detail(detail);
        ESP_LOGE(TAG, "GATT_CHR FAIL status=%u", error ? error->status : 0xFFFFu);
        fail_gatt(conn_handle);
        return 0;
    }
    const bool rx_ok = rx_val_handle != 0 &&
        (rx_props & (BLE_GATT_CHR_PROP_NOTIFY | BLE_GATT_CHR_PROP_INDICATE)) != 0;
    const bool tx_ok = tx_val_handle != 0 &&
        (tx_props & (BLE_GATT_CHR_PROP_WRITE | BLE_GATT_CHR_PROP_WRITE_NO_RSP)) != 0;
    if (!rx_ok || !tx_ok || rx_val_handle >= rx_end_handle) {
        char detail[96];
        std::snprintf(detail, sizeof(detail), "ERR: CHRS rx=%02x tx=%02x", rx_props, tx_props);
        set_gatt_detail(detail);
        ESP_LOGE(TAG, "GATT_CHRS INVALID rx_h=%u rx_props=0x%02x tx_h=%u tx_props=0x%02x",
                 rx_val_handle, rx_props, tx_val_handle, tx_props);
        fail_gatt(conn_handle);
        return 0;
    }
    ESP_LOGI(TAG, "GATT_CHRS PASS rx_h=%u rx_props=0x%02x tx_h=%u tx_props=0x%02x",
             rx_val_handle, rx_props, tx_val_handle, tx_props);

    portENTER_CRITICAL(&registry_lock);
    gatt_phase = GattPhase::DiscoveringDsc;
    portEXIT_CRITICAL(&registry_lock);

    const int rc = ble_gattc_disc_all_dscs(conn_handle, rx_val_handle, rx_end_handle,
                                           on_dsc_discovered, nullptr);
    if (rc != 0) {
        char detail[96];
        std::snprintf(detail, sizeof(detail), "ERR: DSC start rc=%d", rc);
        set_gatt_detail(detail);
        ESP_LOGE(TAG, "GATT_DSC_START FAIL rc=%d", rc);
        fail_gatt(conn_handle);
    }
    return 0;
}

static int on_svc_discovered(uint16_t conn_handle,
                             const struct ble_gatt_error* error,
                             const struct ble_gatt_svc* service,
                             void*) {
    if (conn_handle != gatt_conn_handle) return 0;
    if (error && error->status == 0 && service) {
        svc_found = true;
        svc_start_handle = service->start_handle;
        svc_end_handle = service->end_handle;
        return 0;
    }
    if (!error || error->status != BLE_HS_EDONE) {
        char detail[96];
        std::snprintf(detail, sizeof(detail), "ERR: SVC (%u)", error ? error->status : 0xFFFFu);
        set_gatt_detail(detail);
        ESP_LOGE(TAG, "GATT_SVC FAIL status=%u", error ? error->status : 0xFFFFu);
        fail_gatt(conn_handle);
        return 0;
    }
    if (!svc_found || svc_start_handle == 0 || svc_end_handle < svc_start_handle) {
        char detail[96];
        std::snprintf(detail, sizeof(detail), "ERR: 0x18F0 missing (MTU %u)", negotiated_mtu);
        set_gatt_detail(detail);
        ESP_LOGE(TAG, "GATT_SVC_18F0 MISSING");
        fail_gatt(conn_handle);
        return 0;
    }
    ESP_LOGI(TAG, "GATT_SVC_18F0 PASS handles=%u..%u", svc_start_handle, svc_end_handle);

    portENTER_CRITICAL(&registry_lock);
    gatt_phase = GattPhase::DiscoveringChr;
    portEXIT_CRITICAL(&registry_lock);

    const int rc = ble_gattc_disc_all_chrs(conn_handle, svc_start_handle, svc_end_handle,
                                           on_chr_discovered, nullptr);
    if (rc != 0) {
        char detail[96];
        std::snprintf(detail, sizeof(detail), "ERR: CHR start rc=%d", rc);
        set_gatt_detail(detail);
        ESP_LOGE(TAG, "GATT_CHR_START FAIL rc=%d", rc);
        fail_gatt(conn_handle);
    }
    return 0;
}

static void start_service_discovery(uint16_t conn_handle) {
    char detail[96];
    std::snprintf(detail, sizeof(detail), "Discovering 0x18F0 (MTU %u)...", negotiated_mtu);
    set_gatt_detail(detail);

    portENTER_CRITICAL(&registry_lock);
    gatt_phase = GattPhase::DiscoveringSvc;
    portEXIT_CRITICAL(&registry_lock);

    const auto svc_uuid = make_uuid16(kObdServiceUuid16);
    const int rc = ble_gattc_disc_svc_by_uuid(conn_handle, &svc_uuid.u,
                                              on_svc_discovered, nullptr);
    if (rc != 0) {
        std::snprintf(detail, sizeof(detail), "ERR: SVC start rc=%d", rc);
        set_gatt_detail(detail);
        ESP_LOGE(TAG, "GATT_SVC_START FAIL rc=%d", rc);
        fail_gatt(conn_handle);
    }
}

static int on_mtu_exchanged(uint16_t conn_handle,
                            const struct ble_gatt_error* error,
                            uint16_t mtu,
                            void*) {
    if (conn_handle != gatt_conn_handle) return 0;
    if (error && error->status == 0 && mtu >= 23) {
        negotiated_mtu = mtu;
    }
    ESP_LOGI(TAG, "GATT_MTU status=%u mtu=%u", error ? error->status : 0xFFFFu, negotiated_mtu);
    start_service_discovery(conn_handle);
    return 0;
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
    case BLE_GAP_EVENT_CONNECT: {
        portENTER_CRITICAL(&registry_lock);
        const bool expected = gatt_phase == GattPhase::Connecting;
        portEXIT_CRITICAL(&registry_lock);

        if (event->connect.status != 0) {
            char detail[96];
            std::snprintf(detail, sizeof(detail), "ERR: GAP connect (%d)", event->connect.status);
            set_gatt_detail(detail);
            ESP_LOGE(TAG, "GATT_CONNECT FAIL status=%d", event->connect.status);
            reset_gatt_handles();
            portENTER_CRITICAL(&registry_lock);
            if (gatt_phase == GattPhase::Connecting) {
                gatt_phase = GattPhase::Idle;
                gatt_link = Link::Failed;
            }
            portEXIT_CRITICAL(&registry_lock);
            break;
        }
        if (!expected) {
            ESP_LOGW(TAG, "GATT_CONNECT UNEXPECTED handle=%u; terminating", event->connect.conn_handle);
            (void)ble_gap_terminate(event->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
            break;
        }
        gatt_conn_handle = event->connect.conn_handle;
        reset_gatt_handles();
        set_gatt_detail("Exchanging MTU...");
        ESP_LOGI(TAG, "GATT_CONNECT PASS handle=%u", gatt_conn_handle);

        portENTER_CRITICAL(&registry_lock);
        gatt_phase = GattPhase::ExchangingMtu;
        portEXIT_CRITICAL(&registry_lock);

        const int rc = ble_gattc_exchange_mtu(gatt_conn_handle, on_mtu_exchanged, nullptr);
        if (rc != 0) {
            ESP_LOGW(TAG, "GATT_MTU_START rc=%d; continuing with MTU=23", rc);
            start_service_discovery(gatt_conn_handle);
        }
        break;
    }

    case BLE_GAP_EVENT_MTU: {
        if (event->mtu.conn_handle == gatt_conn_handle && event->mtu.value >= 23) {
            negotiated_mtu = event->mtu.value;
            ESP_LOGI(TAG, "GATT_MTU_EVENT mtu=%u", negotiated_mtu);
        }
        break;
    }

    case BLE_GAP_EVENT_NOTIFY_RX: {
        if (event->notify_rx.conn_handle != gatt_conn_handle ||
            event->notify_rx.attr_handle != rx_val_handle ||
            !event->notify_rx.om) {
            break;
        }
        portENTER_CRITICAL(&registry_lock);
        const GattPhase phase = gatt_phase;
        portEXIT_CRITICAL(&registry_lock);
        if (phase != GattPhase::ElmInit && phase != GattPhase::Ready) break;

        const uint16_t total = OS_MBUF_PKTLEN(event->notify_rx.om);
        if (total == 0) break;
        char chunk[256];
        const uint16_t copy_len = total > sizeof(chunk) ? static_cast<uint16_t>(sizeof(chunk)) : total;
        if (os_mbuf_copydata(event->notify_rx.om, 0, copy_len, chunk) != 0) {
            if (phase == GattPhase::ElmInit) {
                set_gatt_detail("ERR: notify copy");
                ESP_LOGE(TAG, "GATT_NOTIFY_COPY FAIL");
                fail_gatt(gatt_conn_handle);
            } else {
                ESP_LOGW(TAG, "OBD_NOTIFY_COPY FAIL");
            }
            break;
        }
        if (phase == GattPhase::Ready) {
            portENTER_CRITICAL(&registry_lock);
            if (gatt_phase == GattPhase::Ready && obd_active_tx != 0) {
                if (total > sizeof(chunk) || obd_rx_len + copy_len > sizeof(obd_rx_buf)) {
                    obd_rx_overflow = true;
                    obd_rx_len = 0;
                } else if (!obd_rx_overflow) {
                    std::memcpy(obd_rx_buf + obd_rx_len, chunk, copy_len);
                    obd_rx_len += copy_len;
                    obd_rx_tx_id = obd_active_tx;
                }
            }
            portEXIT_CRITICAL(&registry_lock);
            break;
        }

        const auto next = elm_init.feed(std::string_view(chunk, copy_len));
        const unsigned buffered = static_cast<unsigned>(elm_init.buffered_bytes());
        portENTER_CRITICAL(&registry_lock);
        elm_step_rx_bytes = buffered;
        portEXIT_CRITICAL(&registry_lock);

        if (next == ElmInitState::NextCommand) {
            send_next_elm_command(gatt_conn_handle);
        } else if (next == ElmInitState::Ready || next == ElmInitState::AdapterReadyNoEcu) {
            const auto& info = elm_init.info();
            char detail[96];
            if (info.ecu_online) {
                std::snprintf(detail,
                              sizeof(detail),
                              "%s | %" PRIX32 " | %s | MTU %u tx%02x",
                              info.banner[0] ? info.banner : "ELM",
                              info.ecu_header,
                              info.protocol[0] ? info.protocol : "?",
                              negotiated_mtu,
                              tx_props);
            } else {
                std::snprintf(detail,
                              sizeof(detail),
                              "%s | ECU OFFLINE | MTU %u tx%02x",
                              info.banner[0] ? info.banner : "ELM",
                              negotiated_mtu,
                              tx_props);
            }
            set_gatt_detail(detail);
            ESP_LOGI(TAG,
                     "ELM_INIT PASS banner=%s ecu=%s header=0x%08" PRIx32 " proto=%s pids00=0x%08" PRIx32 " mtu=%u",
                     info.banner[0] ? info.banner : "(none)",
                     info.ecu_online ? "ONLINE" : "OFFLINE",
                     info.ecu_header,
                     info.protocol[0] ? info.protocol : "(none)",
                     info.supported_pids,
                     negotiated_mtu);
            portENTER_CRITICAL(&registry_lock);
            clear_obd_session_locked();
            ready_elm_info = info;
            gatt_phase = GattPhase::Ready;
            gatt_link = Link::Connected;
            portEXIT_CRITICAL(&registry_lock);
        } else if (next == ElmInitState::Failed) {
            char last_line[28]{};
            elm_init.copy_last_line(last_line, sizeof(last_line));
            char detail[96];
            if (last_line[0]) {
                std::snprintf(detail, sizeof(detail), "ERR: ELM step %u (%s)", elm_init.step_index(), last_line);
            } else {
                std::snprintf(detail, sizeof(detail), "ERR: ELM step %u", elm_init.step_index());
            }
            set_gatt_detail(detail);
            ESP_LOGE(TAG, "ELM_INIT FAIL step=%u last=%s", elm_init.step_index(), last_line[0] ? last_line : "(empty)");
            fail_gatt(gatt_conn_handle);
        }
        break;
    }

    case BLE_GAP_EVENT_DISCONNECT: {
        const uint16_t dropped = event->disconnect.conn.conn_handle;
        if (dropped == gatt_conn_handle) {
            gatt_conn_handle = BLE_HS_CONN_HANDLE_NONE;
            reset_gatt_handles();
            portENTER_CRITICAL(&registry_lock);
            const GattPhase prev = gatt_phase;
            clear_obd_session_locked();
            gatt_phase = GattPhase::Idle;
            if (prev == GattPhase::Ready) {
                gatt_link = Link::Disconnected;
            } else if (prev == GattPhase::Disconnecting) {
                if (gatt_link != Link::Failed && gatt_link != Link::TimedOut) {
                    gatt_link = Link::Disconnected;
                }
            } else if (prev != GattPhase::Idle) {
                gatt_link = Link::Failed;
            }
            portEXIT_CRITICAL(&registry_lock);

            if (prev == GattPhase::Ready) {
                char detail[96];
                std::snprintf(detail, sizeof(detail), "Peer disconnected (%d)", event->disconnect.reason);
                set_gatt_detail(detail);
            } else if (prev != GattPhase::Idle && prev != GattPhase::Disconnecting) {
                char detail[96];
                std::snprintf(detail, sizeof(detail), "ERR: Drop (%d)", event->disconnect.reason);
                set_gatt_detail(detail);
            }
        }
        ESP_LOGI(TAG, "GATT_DISCONNECT reason=%d", event->disconnect.reason);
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

static void start_connect(ble_npl_event*) {
    ble_addr_t target{};
    portENTER_CRITICAL(&registry_lock);
    if (!connect_pending || gatt_phase != GattPhase::Connecting || radio == Radio::Unavailable) {
        connect_pending = false;
        portEXIT_CRITICAL(&registry_lock);
        return;
    }
    connect_pending = false;
    target = gatt_target_addr;
    portEXIT_CRITICAL(&registry_lock);

    if (gatt_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        set_gatt_detail("ERR: GATT busy");
        ESP_LOGW(TAG, "GATT_CONNECT BUSY handle=%u", gatt_conn_handle);
        fail_gatt(gatt_conn_handle);
        return;
    }

    if (ble_gap_disc_active()) {
        (void)ble_gap_disc_cancel();
        portENTER_CRITICAL(&registry_lock);
        if (radio == Radio::Scanning) radio = Radio::Ready;
        portEXIT_CRITICAL(&registry_lock);
    }

    uint8_t own_addr_type = 0;
    int rc = ble_hs_id_infer_auto(0, &own_addr_type);
    if (rc != 0) {
        char detail[96];
        std::snprintf(detail, sizeof(detail), "ERR: addr init rc=%d", rc);
        set_gatt_detail(detail);
        ESP_LOGE(TAG, "GATT_ADDR_INIT FAIL rc=%d", rc);
        fail_gatt(BLE_HS_CONN_HANDLE_NONE);
        return;
    }

    rc = ble_gap_connect(own_addr_type, &target, CONNECT_MS, nullptr, gap_event, nullptr);
    if (rc != 0) {
        char detail[96];
        std::snprintf(detail, sizeof(detail), "ERR: connect start rc=%d", rc);
        set_gatt_detail(detail);
        ESP_LOGE(TAG, "GATT_CONNECT_START FAIL rc=%d", rc);
        fail_gatt(BLE_HS_CONN_HANDLE_NONE);
        return;
    }
    ESP_LOGI(TAG, "GATT_CONNECT_START PASS type=%u", target.type);
}

static void start_disconnect(ble_npl_event*) {
    portENTER_CRITICAL(&registry_lock);
    if (!disconnect_pending) {
        portEXIT_CRITICAL(&registry_lock);
        return;
    }
    disconnect_pending = false;
    const GattPhase phase = gatt_phase;
    portEXIT_CRITICAL(&registry_lock);

    reset_gatt_handles();
    if (gatt_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        const int rc = ble_gap_terminate(gatt_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        if (rc != 0) {
            gatt_conn_handle = BLE_HS_CONN_HANDLE_NONE;
            portENTER_CRITICAL(&registry_lock);
            gatt_phase = GattPhase::Idle;
            portEXIT_CRITICAL(&registry_lock);
            ESP_LOGW(TAG, "GATT_DISCONNECT_TERM rc=%d", rc);
        }
        return;
    }
    if (phase == GattPhase::Connecting || phase == GattPhase::Disconnecting) {
        (void)ble_gap_conn_cancel();
        portENTER_CRITICAL(&registry_lock);
        gatt_phase = GattPhase::Idle;
        portEXIT_CRITICAL(&registry_lock);
    }
}

namespace {
class GattTransport final : public ConnectionTransport {
public:
    void start(const Device& peer, bool, std::uint32_t now) override {
        ble_addr_t addr{};
        addr.type = static_cast<uint8_t>(peer.address_type);
        if (!parse_mac(peer.address, addr.val)) {
            set_gatt_detail("ERR: invalid MAC");
            portENTER_CRITICAL(&registry_lock);
            gatt_phase = GattPhase::Idle;
            gatt_link = Link::Failed;
            portEXIT_CRITICAL(&registry_lock);
            return;
        }
        set_gatt_detail("Connecting BLE...");
        bool enqueue = false;
        portENTER_CRITICAL(&registry_lock);
        gatt_target_addr = addr;
        gatt_phase = GattPhase::Connecting;
        gatt_link = Link::Connecting;
        disconnect_pending = false;
        elm_step_seq = 0;
        elm_step_timeout_ms = 2500;
        elm_step_rx_bytes = 0;
        if (!connect_pending) {
            connect_pending = true;
            enqueue = true;
        }
        portEXIT_CRITICAL(&registry_lock);
        observed_step_seq_ = 0;
        observed_step_at_ = now;
        if (enqueue) ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &connect_event);
    }

    Link poll(std::uint32_t now) override {
        GattPhase phase = GattPhase::Idle;
        Link link = Link::Disconnected;
        unsigned seq = 0;
        std::uint32_t step_timeout = 2500;
        unsigned rx_bytes = 0;
        portENTER_CRITICAL(&registry_lock);
        phase = gatt_phase;
        link = gatt_link;
        seq = elm_step_seq;
        step_timeout = elm_step_timeout_ms;
        rx_bytes = elm_step_rx_bytes;
        portEXIT_CRITICAL(&registry_lock);

        if (phase == GattPhase::ElmInit) {
            if (seq != observed_step_seq_) {
                observed_step_seq_ = seq;
                observed_step_at_ = now;
            } else if (seq > 0 && now - observed_step_at_ >= step_timeout) {
                char detail[96];
                std::snprintf(detail, sizeof(detail), "ERR: Timeout ELM step %u (%uB)", seq - 1, rx_bytes);
                set_gatt_detail(detail);
                request_disconnect(Link::TimedOut);
                return Link::TimedOut;
            }
        } else {
            observed_step_seq_ = 0;
            observed_step_at_ = now;
        }
        return link;
    }

    void pair() override {}

    void disconnect() override {
        set_gatt_detail("");
        request_disconnect(Link::Disconnected);
    }

    void copy_detail(char* out, std::size_t size) const override {
        if (!out || size == 0) return;
        char copy[sizeof(gatt_detail)]{};
        portENTER_CRITICAL(&registry_lock);
        std::memcpy(copy, gatt_detail, sizeof(copy));
        portEXIT_CRITICAL(&registry_lock);
        std::snprintf(out, size, "%s", copy);
    }

private:
    static void request_disconnect(Link final_link) {
        bool enqueue = false;
        portENTER_CRITICAL(&registry_lock);
        const bool was_active = gatt_phase != GattPhase::Idle || connect_pending;
        connect_pending = false;
        clear_obd_session_locked();
        gatt_link = final_link;
        if (was_active) {
            gatt_phase = GattPhase::Disconnecting;
            if (!disconnect_pending) {
                disconnect_pending = true;
                enqueue = true;
            }
        }
        portEXIT_CRITICAL(&registry_lock);
        if (enqueue) ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &disconnect_event);
    }

    unsigned observed_step_seq_{0};
    std::uint32_t observed_step_at_{0};
};

static int on_obd_tx_written(uint16_t,
                             const struct ble_gatt_error* error,
                             struct ble_gatt_attr*,
                             void*) {
    if (error && error->status != 0) {
        ESP_LOGW(TAG, "OBD_TX_CB FAIL status=%u", error->status);
    }
    return 0;
}

static void start_obd_tx(ble_npl_event*) {
    char payload[sizeof(obd_tx_buf)]{};
    uint16_t len = 0;
    portENTER_CRITICAL(&registry_lock);
    const bool ready = gatt_phase == GattPhase::Ready && obd_tx_pending && obd_active_tx != 0;
    if (ready) {
        obd_tx_pending = false;
        len = obd_tx_len;
        std::memcpy(payload, obd_tx_buf, len);
    } else {
        obd_tx_pending = false;
    }
    portEXIT_CRITICAL(&registry_lock);

    if (!ready || len == 0 || gatt_conn_handle == BLE_HS_CONN_HANDLE_NONE || tx_val_handle == 0) {
        return;
    }
    int rc = 0;
    if (tx_props & BLE_GATT_CHR_PROP_WRITE) {
        rc = ble_gattc_write_flat(gatt_conn_handle, tx_val_handle,
                                  payload, len, on_obd_tx_written, nullptr);
    } else {
        rc = ble_gattc_write_no_rsp_flat(gatt_conn_handle, tx_val_handle, payload, len);
    }
    if (rc != 0) {
        ESP_LOGW(TAG, "OBD_TX FAIL rc=%d", rc);
    }
}

class BleObdTransport final : public brvd::IObdTransport {
public:
    brvd::Status connect() noexcept override {
        return connected() ? brvd::Status::Ok : brvd::Status::Disconnected;
    }

    void disconnect() noexcept override {
        cancel();
    }

    bool connected() const noexcept override {
        portENTER_CRITICAL(&registry_lock);
        const bool ok = gatt_phase == GattPhase::Ready;
        portEXIT_CRITICAL(&registry_lock);
        return ok;
    }

    brvd::Status submit(std::string_view request, std::uint64_t& transaction) noexcept override {
        const auto parsed = brvd::parse_request(request);
        if (!parsed) return brvd::Status::InvalidRequest;
        const auto canonical = brvd::request_text(*parsed);
        if (canonical.empty() || canonical.size() + 1 > sizeof(obd_tx_buf)) {
            return brvd::Status::InvalidRequest;
        }

        portENTER_CRITICAL(&registry_lock);
        if (gatt_phase != GattPhase::Ready) {
            portEXIT_CRITICAL(&registry_lock);
            return brvd::Status::Disconnected;
        }
        if (obd_active_tx != 0) {
            portEXIT_CRITICAL(&registry_lock);
            return brvd::Status::Busy;
        }
        if (obd_tx_seq == std::numeric_limits<std::uint64_t>::max()) {
            portEXIT_CRITICAL(&registry_lock);
            return brvd::Status::Exhausted;
        }
        std::memcpy(obd_tx_buf, canonical.data(), canonical.size());
        obd_tx_buf[canonical.size()] = '\r';
        obd_tx_len = static_cast<uint16_t>(canonical.size() + 1);
        ++obd_tx_seq;
        obd_active_tx = obd_tx_seq;
        obd_tx_pending = true;
        obd_rx_overflow = false;
        obd_rx_len = 0;
        obd_rx_tx_id = 0;
        transaction = obd_tx_seq;
        portEXIT_CRITICAL(&registry_lock);

        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &obd_tx_event);
        return brvd::Status::Ok;
    }

    brvd::Status receive(brvd::ResponseChunk& chunk) noexcept override {
        chunk = {};
        portENTER_CRITICAL(&registry_lock);
        if (gatt_phase != GattPhase::Ready) {
            portEXIT_CRITICAL(&registry_lock);
            return brvd::Status::Disconnected;
        }
        if (obd_rx_overflow) {
            obd_rx_overflow = false;
            obd_rx_len = 0;
            portEXIT_CRITICAL(&registry_lock);
            return brvd::Status::Overflow;
        }
        if (obd_rx_len == 0) {
            portEXIT_CRITICAL(&registry_lock);
            return brvd::Status::NoResponse;
        }
        chunk.transaction = obd_rx_tx_id;
        chunk.size = obd_rx_len;
        std::memcpy(chunk.bytes.data(), obd_rx_buf, obd_rx_len);
        obd_rx_len = 0;
        portEXIT_CRITICAL(&registry_lock);
        return brvd::Status::Ok;
    }

    void cancel() noexcept override {
        portENTER_CRITICAL(&registry_lock);
        obd_active_tx = 0;
        obd_tx_pending = false;
        obd_rx_overflow = false;
        obd_rx_len = 0;
        obd_rx_tx_id = 0;
        portEXIT_CRITICAL(&registry_lock);
    }
};

struct StoredPeer {
    uint32_t magic;
    uint8_t version;
    uint8_t address_type;
    uint16_t reserved;
    char address[18];
    char name[32];
};

constexpr uint32_t kStoredPeerMagic = 0x42525644u; // "BRVD"
constexpr uint8_t kStoredPeerVersion = 1;
constexpr char kPeerNvsNamespace[] = "brvd_ble";
constexpr char kPeerNvsKey[] = "peer";

class NvsPeerStore final : public PeerStore {
public:
    bool load(Device& out) const override {
        nvs_handle_t handle = 0;
        if (nvs_open(kPeerNvsNamespace, NVS_READONLY, &handle) != ESP_OK) {
            return false;
        }
        StoredPeer stored{};
        std::size_t len = sizeof(stored);
        const esp_err_t err = nvs_get_blob(handle, kPeerNvsKey, &stored, &len);
        nvs_close(handle);
        if (err != ESP_OK || len != sizeof(stored)) return false;
        if (stored.magic != kStoredPeerMagic || stored.version != kStoredPeerVersion || stored.address_type > 1) {
            return false;
        }
        stored.address[sizeof(stored.address) - 1] = '\0';
        stored.name[sizeof(stored.name) - 1] = '\0';
        uint8_t mac[6]{};
        if (!parse_mac(stored.address, mac)) return false;

        out = Device{};
        std::memcpy(out.address, stored.address, sizeof(out.address));
        std::memcpy(out.name, stored.name, sizeof(out.name));
        out.address_type = stored.address_type;
        ESP_LOGI(TAG, "NVS_PEER LOAD name=%s addr=%s type=%u",
                 out.name[0] ? out.name : "(unknown)", out.address, out.address_type);
        return true;
    }

    bool save(const Device& peer) override {
        uint8_t mac[6]{};
        if (!parse_mac(peer.address, mac) || peer.address_type > 1) return false;
        StoredPeer stored{};
        stored.magic = kStoredPeerMagic;
        stored.version = kStoredPeerVersion;
        stored.address_type = static_cast<uint8_t>(peer.address_type);
        std::memcpy(stored.address, peer.address, sizeof(stored.address));
        stored.address[sizeof(stored.address) - 1] = '\0';
        std::memcpy(stored.name, peer.name, sizeof(stored.name));
        stored.name[sizeof(stored.name) - 1] = '\0';

        nvs_handle_t handle = 0;
        esp_err_t err = nvs_open(kPeerNvsNamespace, NVS_READWRITE, &handle);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "NVS_PEER OPEN FAIL: %s", esp_err_to_name(err));
            return false;
        }
        err = nvs_set_blob(handle, kPeerNvsKey, &stored, sizeof(stored));
        if (err == ESP_OK) err = nvs_commit(handle);
        nvs_close(handle);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "NVS_PEER SAVE FAIL: %s", esp_err_to_name(err));
            return false;
        }
        ESP_LOGI(TAG, "NVS_PEER SAVE name=%s addr=%s type=%u",
                 stored.name[0] ? stored.name : "(unknown)", stored.address, stored.address_type);
        return true;
    }

    void clear() override {
        nvs_handle_t handle = 0;
        if (nvs_open(kPeerNvsNamespace, NVS_READWRITE, &handle) != ESP_OK) {
            return;
        }
        const esp_err_t err = nvs_erase_key(handle, kPeerNvsKey);
        if (err == ESP_OK) (void)nvs_commit(handle);
        nvs_close(handle);
        if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) {
            ESP_LOGI(TAG, "NVS_PEER CLEAR");
        } else {
            ESP_LOGW(TAG, "NVS_PEER CLEAR FAIL: %s", esp_err_to_name(err));
        }
    }
};

GattTransport gatt_transport{};
BleObdTransport ble_obd_transport{};
NvsPeerStore nvs_peer_store{};
} // namespace

static void request_scan() {
    portENTER_CRITICAL(&registry_lock);
    bool ready = (radio == Radio::Ready || radio == Radio::ScanFailed) &&
                 gatt_phase == GattPhase::Idle;
    if (ready) {
        radio = Radio::Scanning;
        scan_start_pending = true;
    }
    portEXIT_CRITICAL(&registry_lock);
    if (ready) ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &scan_event);
}

Discovery brvd_ble_discovery() { return {read_page, request_scan}; }

ConnectionTransport& brvd_ble_gatt_transport() { return gatt_transport; }

brvd::IObdTransport& brvd_ble_obd_transport() { return ble_obd_transport; }

ElmInitInfo brvd_ble_elm_info() {
    ElmInitInfo copy{};
    portENTER_CRITICAL(&registry_lock);
    copy = ready_elm_info;
    portEXIT_CRITICAL(&registry_lock);
    return copy;
}

bool brvd_ble_init_nvs() {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        err = nvs_flash_erase();
        if (err == ESP_OK) {
            err = nvs_flash_init();
        }
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS_INIT FAIL: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

PeerStore& brvd_ble_peer_store() { return nvs_peer_store; }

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
    gatt_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    reset_gatt_handles();
    portENTER_CRITICAL(&registry_lock);
    const bool was_active = gatt_phase != GattPhase::Idle;
    clear_obd_session_locked();
    radio = Radio::Unavailable;
    scan_start_pending = false;
    connect_pending = false;
    disconnect_pending = false;
    if (was_active) {
        gatt_link = Link::Failed;
    }
    gatt_phase = GattPhase::Idle;
    portEXIT_CRITICAL(&registry_lock);
    if (was_active) {
        set_gatt_detail("ERR: BLE host reset");
    }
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
    ESP_LOGI(TAG, "BRVD P2.7A INTEGRATED BLE GATT, NVS AUTO-RECONNECT & LIVE OBD");
    ESP_LOGI(TAG, "READ-ONLY ELM327 ATH1 INIT + ALLOWLISTED MODE 01 LIVE POLLING");

    if (!brvd_ble_init_nvs()) {
        set_radio(Radio::Unavailable);
        return;
    }

    ESP_LOGI(TAG, "NVS_INIT PASS");

    const esp_err_t err = nimble_port_init();

    if (err != ESP_OK) {
        set_radio(Radio::Unavailable);
        ESP_LOGE(TAG, "NIMBLE_INIT FAIL: %s",
                 esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "NIMBLE_INIT PASS");

    ble_npl_event_init(&scan_event, start_scan, nullptr);
    ble_npl_event_init(&connect_event, start_connect, nullptr);
    ble_npl_event_init(&disconnect_event, start_disconnect, nullptr);
    ble_npl_event_init(&obd_tx_event, start_obd_tx, nullptr);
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
