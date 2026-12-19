#include "ble_manager.hpp"
#include "elm_init.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <limits>
#ifndef BRVD_BLE_HOST_TEST
#include <sys/time.h>
#endif
#include "nimble/nimble_npl.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_uuid.h"
#include "host/ble_hs_id.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "os/os_mbuf.h"

#if defined(MYNEWT_VAL)
#if MYNEWT_VAL(BLE_ROLE_PERIPHERAL)
#define BRVD_PHONE_CTS_ENABLED 1
#else
#define BRVD_PHONE_CTS_ENABLED 0
#endif
#else
#define BRVD_PHONE_CTS_ENABLED 1
#endif
#if BRVD_PHONE_CTS_ENABLED
extern "C" void ble_store_config_init(void);
#endif

static const char* TAG = "BRVD_BLE";

static constexpr int SCAN_MS = 15000;
static constexpr int32_t CONNECT_MS = 10000;
static constexpr unsigned MAX_DEVICES = 128;
static constexpr uint16_t kObdServiceUuid16 = 0x18F0;
static constexpr uint16_t kObdRxCharUuid16 = 0x2AF0;
static constexpr uint16_t kObdTxCharUuid16 = 0x2AF1;

static constexpr uint16_t kAnsServiceUuid16 = 0x1811;
static constexpr uint16_t kCtsServiceUuid16 = 0x1805;
static constexpr uint16_t kCtsCurrentTimeCharUuid16 = 0x2A2B;
static constexpr uint16_t kWatchAppearance = 0x00C0;
static constexpr std::uint32_t kPhoneBootWaitMs = 8000u;
static constexpr std::uint32_t kPhoneBootReadGraceMs = 8000u;
static constexpr std::uint32_t kPhoneManualPairWaitMs = 60000u;
static constexpr unsigned kMaxPhoneCtsAttempts = 6u;
static constexpr std::uint32_t kPhoneCtsRetryIntervalMs = 1000u;
static constexpr std::uint32_t kPhoneSecFallbackMs = 1500u;
static constexpr std::uint32_t kPhoneVgateDropWaitMs = 1500u;
static constexpr std::int64_t kMinValidUtcEpochSec = 1735689600LL; // 2025-01-01 00:00:00 UTC
static constexpr std::int64_t kIctOffsetSec = 7 * 3600LL;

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

// Shared BLE iPhone CTS (0x1805) time-sync state (protected by registry_lock).
static PhoneSync phone_state = PhoneSync::Idle;
static bool phone_active = false;
static bool phone_manual = false;
static bool phone_bonded = false;
static bool phone_time_synced = false;
static bool host_synced = false;
static bool boot_has_saved_vgate = false;
static bool phone_start_pending = false;
static bool phone_start_manual_arg = false;
static bool phone_stop_pending = false;
static bool phone_forget_pending = false;
static bool phone_wait_vgate_drop = false;
static bool phone_wait_vgate_manual = false;
static std::uint32_t phone_wait_vgate_since_ms = 0;
static bool phone_retry_pending = false;
static std::uint32_t phone_retry_due_ms = 0;
static bool phone_sec_fallback_armed = false;
static std::uint32_t phone_sec_fallback_due_ms = 0;
static std::uint32_t phone_started_ms = 0;
static std::uint32_t phone_window_ms = kPhoneBootWaitMs;
static char phone_detail[64]{};
static ble_npl_event phone_start_event;
static ble_npl_event phone_stop_event;
static ble_npl_event phone_forget_event;
static ble_npl_event phone_retry_event;
#if BRVD_PHONE_CTS_ENABLED
static void start_phone_window_on_host(bool manual_pairing);
#endif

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
        bool launch_phone_after_drop = false;
        bool launch_phone_manual = false;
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
            if (phone_wait_vgate_drop) {
                phone_wait_vgate_drop = false;
                launch_phone_after_drop = phone_active;
                launch_phone_manual = phone_wait_vgate_manual;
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
#if BRVD_PHONE_CTS_ENABLED
        if (launch_phone_after_drop) {
            start_phone_window_on_host(launch_phone_manual);
        }
#endif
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
    if (phone_active) {
        connect_pending = false;
        gatt_phase = GattPhase::Idle;
        gatt_link = Link::Disconnected;
        portEXIT_CRITICAL(&registry_lock);
        return;
    }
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
        if (rc != 0 && rc != BLE_HS_EALREADY) {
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

static std::uint32_t current_ms() {
    return static_cast<std::uint32_t>(esp_timer_get_time() / 1000);
}

static std::int64_t read_system_clock_utc() {
#ifdef BRVD_BLE_HOST_TEST
    return test_ble_get_system_time_utc();
#else
    return static_cast<std::int64_t>(std::time(nullptr));
#endif
}

static void write_system_clock_utc(std::int64_t utc_epoch_sec) {
#ifdef BRVD_BLE_HOST_TEST
    test_ble_set_system_time_utc(utc_epoch_sec);
#else
    struct timeval tv{};
    tv.tv_sec = static_cast<time_t>(utc_epoch_sec);
    tv.tv_usec = 0;
    (void)settimeofday(&tv, nullptr);
#endif
}

static bool system_clock_valid() {
    return read_system_clock_utc() >= kMinValidUtcEpochSec;
}

static void set_phone_detail(const char* text) {
    char copy[sizeof(phone_detail)]{};
    if (text && text[0]) {
        std::snprintf(copy, sizeof(copy), "%s", text);
    }
    portENTER_CRITICAL(&registry_lock);
    std::memcpy(phone_detail, copy, sizeof(phone_detail));
    portEXIT_CRITICAL(&registry_lock);
}

static bool is_leap_year(int y) noexcept {
    return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

static unsigned days_in_month(int y, unsigned m) noexcept {
    static constexpr unsigned kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m < 1 || m > 12) return 0;
    if (m == 2 && is_leap_year(y)) return 29;
    return kDays[m - 1];
}

static std::int64_t days_from_civil(int y, unsigned m, unsigned d) noexcept {
    y -= (m <= 2);
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const int mp = static_cast<int>(m) + (m > 2 ? -3 : 9);
    const unsigned doy = static_cast<unsigned>((153 * mp + 2) / 5) + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

bool brvd_ble_parse_cts_time(const std::uint8_t* data, std::size_t len, std::int64_t& out_utc_epoch) {
    if (!data || len < 7) return false;
    const unsigned year = static_cast<unsigned>(data[0]) | (static_cast<unsigned>(data[1]) << 8);
    const unsigned month = data[2];
    const unsigned day = data[3];
    const unsigned hour = data[4];
    const unsigned minute = data[5];
    const unsigned second = data[6];
    if (year < 2025u || year > 2099u) return false;
    const unsigned max_day = days_in_month(static_cast<int>(year), month);
    if (max_day == 0 || day < 1u || day > max_day) return false;
    if (hour > 23u || minute > 59u || second > 59u) return false;

    const std::int64_t local_days = days_from_civil(static_cast<int>(year), month, day);
    const std::int64_t local_sec = local_days * 86400LL +
        static_cast<std::int64_t>(hour) * 3600LL +
        static_cast<std::int64_t>(minute) * 60LL +
        static_cast<std::int64_t>(second);
    const std::int64_t utc_sec = local_sec - kIctOffsetSec;
    if (utc_sec < kMinValidUtcEpochSec) return false;
    out_utc_epoch = utc_sec;
    return true;
}

void brvd_ble_format_ict_time(std::int64_t utc_epoch_seconds, char* out, std::size_t size) {
    if (!out || size == 0) return;
    const std::int64_t local = utc_epoch_seconds + kIctOffsetSec;
    std::int64_t days = local / 86400;
    std::int64_t rem = local % 86400;
    if (rem < 0) {
        rem += 86400;
        --days;
    }
    const int hour = static_cast<int>(rem / 3600);
    const int minute = static_cast<int>((rem % 3600) / 60);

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

#if BRVD_PHONE_CTS_ENABLED
static constexpr char kPhoneBondNvsKey[] = "phone_bond";

// NimBLE-host-task-only iPhone CTS session state.
static uint16_t phone_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t phone_cts_svc_start = 0;
static uint16_t phone_cts_svc_end = 0;
static uint16_t phone_cts_chr_handle = 0;
static uint16_t phone_cts_chr_end_handle = 0;
static uint8_t phone_cts_chr_props = 0;
static uint16_t phone_cts_cccd_handle = 0;
static uint16_t phone_ancs_svc_start = 0;
static uint16_t phone_ancs_svc_end = 0;
static uint16_t phone_ancs_notif_handle = 0;
static uint16_t phone_ancs_notif_end_handle = 0;
static uint8_t phone_ancs_notif_props = 0;
static uint16_t phone_ancs_cccd_handle = 0;
static unsigned phone_cts_attempts = 0;
static bool phone_cts_in_flight = false;
static bool phone_post_sync_subscribing = false;
static bool phone_synced_this_session = false;
static bool phone_keep_window_on_drop = false;
static bool phone_timeout_triggered = false;
static PhoneSync phone_closing_outcome = PhoneSync::Failed;

static void reset_phone_gatt_state() {
    phone_cts_svc_start = 0;
    phone_cts_svc_end = 0;
    phone_cts_chr_handle = 0;
    phone_cts_chr_end_handle = 0;
    phone_cts_chr_props = 0;
    phone_cts_cccd_handle = 0;
    phone_ancs_svc_start = 0;
    phone_ancs_svc_end = 0;
    phone_ancs_notif_handle = 0;
    phone_ancs_notif_end_handle = 0;
    phone_ancs_notif_props = 0;
    phone_ancs_cccd_handle = 0;
    phone_cts_attempts = 0;
    phone_cts_in_flight = false;
    phone_post_sync_subscribing = false;
}

static bool load_nvs_phone_bond_flag() {
    nvs_handle_t handle = 0;
    if (nvs_open(kPeerNvsNamespace, NVS_READONLY, &handle) != ESP_OK) return false;
    uint8_t val = 0;
    const esp_err_t err = nvs_get_u8(handle, kPhoneBondNvsKey, &val);
    nvs_close(handle);
    return err == ESP_OK && val != 0;
}

static void save_nvs_phone_bond_flag(bool bonded) {
    nvs_handle_t handle = 0;
    if (nvs_open(kPeerNvsNamespace, NVS_READWRITE, &handle) != ESP_OK) return;
    esp_err_t err = bonded ? nvs_set_u8(handle, kPhoneBondNvsKey, 1u)
                           : nvs_erase_key(handle, kPhoneBondNvsKey);
    if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) {
        (void)nvs_commit(handle);
    }
    nvs_close(handle);
}

static bool refresh_phone_bonded_on_host() {
    ble_addr_t peers[8]{};
    int count = 0;
    const int rc = ble_store_util_bonded_peers(peers, &count, 8);
    const bool bonded = load_nvs_phone_bond_flag() || (rc == 0 && count > 0);
    portENTER_CRITICAL(&registry_lock);
    phone_bonded = bonded;
    portEXIT_CRITICAL(&registry_lock);
    return bonded;
}

static ble_uuid128_t make_ancs_uuid128() {
    // 7905F431-B5CE-4E99-A40F-4B1E122D00D0 (little-endian)
    static constexpr uint8_t kAncsBytes[16] = {
        0xd0, 0x00, 0x2d, 0x12, 0x1e, 0x4b, 0x0f, 0xa4,
        0x99, 0x4e, 0xce, 0xb5, 0x31, 0xf4, 0x05, 0x79
    };
    ble_uuid128_t uuid{};
    uuid.u.type = BLE_UUID_TYPE_128;
    std::memcpy(uuid.value, kAncsBytes, sizeof(kAncsBytes));
    return uuid;
}

static bool is_ancs_notif_src_uuid(const ble_uuid_t* uuid) {
    // 9FBF120D-6301-42D9-8C58-25E699A21DBD (little-endian)
    static constexpr uint8_t kAncsNotifSrcBytes[16] = {
        0xbd, 0x1d, 0xa2, 0x99, 0xe6, 0x25, 0x58, 0x8c,
        0xd9, 0x42, 0x01, 0x63, 0x0d, 0x12, 0xbf, 0x9f
    };
    if (!uuid || uuid->type != BLE_UUID_TYPE_128) return false;
    const auto* u128 = reinterpret_cast<const ble_uuid128_t*>(uuid);
    return std::memcmp(u128->value, kAncsNotifSrcBytes, sizeof(kAncsNotifSrcBytes)) == 0;
}

static int phone_gap_event(struct ble_gap_event* event, void* arg);

static void finish_phone_window_on_host(PhoneSync final_state, const char* detail) {
    phone_cts_in_flight = false;
    phone_post_sync_subscribing = false;
    portENTER_CRITICAL(&registry_lock);
    phone_wait_vgate_drop = false;
    phone_retry_due_ms = 0;
    phone_sec_fallback_armed = false;
    portEXIT_CRITICAL(&registry_lock);

    if (ble_gap_adv_active()) {
        (void)ble_gap_adv_stop();
    }
    if (phone_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        phone_keep_window_on_drop = false;
        phone_closing_outcome = final_state;
        if (detail) set_phone_detail(detail);
        const int rc = ble_gap_terminate(phone_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        if (rc == 0 || rc == BLE_HS_EALREADY) {
            return; // Wait for BLE_GAP_EVENT_DISCONNECT before handing BLE to Vgate.
        }
        phone_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    }

    char copy[sizeof(phone_detail)]{};
    const bool update_detail = (detail != nullptr);
    if (update_detail && detail[0]) {
        std::snprintf(copy, sizeof(copy), "%s", detail);
    }

    bool start_boot_scan = false;
    portENTER_CRITICAL(&registry_lock);
    const bool was_boot_starting = (radio == Radio::Starting);
    const bool has_vgate = boot_has_saved_vgate;
    phone_active = false;
    phone_manual = false;
    phone_state = final_state;
    if (update_detail) {
        std::memcpy(phone_detail, copy, sizeof(phone_detail));
    }
    if (was_boot_starting) {
        if (has_vgate) {
            radio = Radio::Ready;
        } else {
            radio = Radio::Scanning;
            scan_start_pending = true;
            start_boot_scan = true;
        }
    } else if (radio != Radio::Unavailable && gatt_phase == GattPhase::Idle) {
        radio = Radio::Ready;
    }
    portEXIT_CRITICAL(&registry_lock);

    ESP_LOGI(TAG, "PHONE_SYNC_HANDOFF state=%d vgate_saved=%d",
             static_cast<int>(final_state), start_boot_scan ? 0 : 1);
    if (start_boot_scan) {
        start_scan(nullptr);
    }
}

static bool start_phone_advertising_on_host(int32_t duration_ms) {
    if (ble_gap_adv_active()) {
        (void)ble_gap_adv_stop();
    }
    uint8_t own_addr_type = 0;
    int rc = ble_hs_id_infer_auto(0, &own_addr_type);
    if (rc != 0) {
        ESP_LOGE(TAG, "PHONE_ADDR_INIT FAIL rc=%d", rc);
        return false;
    }

    // 29-byte primary advertisement: Flags (3B) + ANS 0x1811 (4B, iOS Settings visibility) +
    // CTS 0x1805 solicitation (4B) + ANCS 128-bit solicitation (18B, iOS background auto-reconnect).
    const ble_uuid16_t ans_uuid = make_uuid16(kAnsServiceUuid16);
    const ble_uuid16_t cts_uuid = make_uuid16(kCtsServiceUuid16);
    const ble_uuid128_t ancs_uuid = make_ancs_uuid128();
    struct ble_hs_adv_fields adv_fields{};
    adv_fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    adv_fields.uuids16 = &ans_uuid;
    adv_fields.num_uuids16 = 1;
    adv_fields.uuids16_is_complete = 1;
    adv_fields.sol_uuids16 = &cts_uuid;
    adv_fields.sol_num_uuids16 = 1;
    adv_fields.sol_uuids128 = &ancs_uuid;
    adv_fields.sol_num_uuids128 = 1;

    rc = ble_gap_adv_set_fields(&adv_fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "PHONE_ADV_FIELDS FAIL rc=%d", rc);
        return false;
    }

    static constexpr char kAdvName[] = "BRVD";
    struct ble_hs_adv_fields rsp_fields{};
    rsp_fields.name = reinterpret_cast<const uint8_t*>(kAdvName);
    rsp_fields.name_len = static_cast<uint8_t>(sizeof(kAdvName) - 1);
    rsp_fields.name_is_complete = 1;
    rsp_fields.appearance = kWatchAppearance;
    rsp_fields.appearance_is_present = 1;
    rsp_fields.tx_pwr_lvl = BLE_HS_ADV_TX_PWR_LVL_AUTO;
    rsp_fields.tx_pwr_lvl_is_present = 1;

    rc = ble_gap_adv_rsp_set_fields(&rsp_fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "PHONE_SCAN_RSP FAIL rc=%d", rc);
        return false;
    }

    struct ble_gap_adv_params adv_params{};
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    adv_params.itvl_min = 48; // 30 ms fast advertising so iOS connects within ~1-2 s at ignition on
    adv_params.itvl_max = 96; // 60 ms
    rc = ble_gap_adv_start(own_addr_type, nullptr, duration_ms, &adv_params, phone_gap_event, nullptr);
    if (rc != 0) {
        ESP_LOGE(TAG, "PHONE_ADV_START FAIL rc=%d", rc);
        return false;
    }
    ESP_LOGI(TAG, "PHONE_ADV_START PASS duration_ms=%" PRId32, duration_ms);
    return true;
}

static void start_phone_window_on_host(bool manual_pairing) {
    const std::uint32_t now = current_ms();
    const std::uint32_t window = manual_pairing ? kPhoneManualPairWaitMs : kPhoneBootWaitMs;
    reset_phone_gatt_state();
    phone_synced_this_session = false;
    phone_keep_window_on_drop = manual_pairing;
    phone_closing_outcome = PhoneSync::TimedOut;

    const char* initial_detail = manual_pairing
        ? "iPhone Settings -> Bluetooth -> BRVD"
        : "Waiting for paired iPhone (8s)...";
    char copy[sizeof(phone_detail)]{};
    std::snprintf(copy, sizeof(copy), "%s", initial_detail);

    portENTER_CRITICAL(&registry_lock);
    phone_wait_vgate_drop = false;
    phone_retry_due_ms = 0;
    phone_sec_fallback_armed = false;
    phone_active = true;
    phone_manual = manual_pairing;
    phone_state = manual_pairing ? PhoneSync::Pairing : PhoneSync::WaitingBoot;
    phone_started_ms = now;
    phone_window_ms = window;
    std::memcpy(phone_detail, copy, sizeof(phone_detail));
    portEXIT_CRITICAL(&registry_lock);

    if (!start_phone_advertising_on_host(static_cast<int32_t>(window))) {
        finish_phone_window_on_host(PhoneSync::Failed, "ERR: Phone BLE advertise failed");
    }
}

// Post-sync sequential CCCD (0x2902 = 0x0001) subscriptions on CTS 0x2A2B and ANCS Notification
// Source (9FBF120D-6301-42D9-8C58-25E699A21DBD) so iOS bluetoothd maintains background auto-reconnect
// on future ignition cycles. Any missing service/CCCD or denied permission is non-fatal.
static int on_phone_ancs_cccd_written(uint16_t conn_handle,
                                      const struct ble_gatt_error* error,
                                      struct ble_gatt_attr*,
                                      void*) {
    if (conn_handle != phone_conn_handle) return 0;
    ESP_LOGI(TAG, "PHONE_ANCS_CCCD status=%u", error ? error->status : 0xFFFFu);
    finish_phone_window_on_host(PhoneSync::Synced, nullptr);
    return 0;
}

static int on_phone_ancs_dsc_discovered(uint16_t conn_handle,
                                        const struct ble_gatt_error* error,
                                        uint16_t,
                                        const struct ble_gatt_dsc* dsc,
                                        void*) {
    if (conn_handle != phone_conn_handle) return 0;
    if (error && error->status == 0 && dsc) {
        if (ble_uuid_u16(&dsc->uuid.u) == BLE_GATT_DSC_CLT_CFG_UUID16) {
            phone_ancs_cccd_handle = dsc->handle;
        }
        return 0;
    }
    if (error && error->status == BLE_HS_EDONE && phone_ancs_cccd_handle != 0) {
        static constexpr uint8_t kNotifyEnable[2] = {0x01, 0x00};
        if (ble_gattc_write_flat(conn_handle, phone_ancs_cccd_handle,
                                 kNotifyEnable, sizeof(kNotifyEnable),
                                 on_phone_ancs_cccd_written, nullptr) == 0) {
            return 0;
        }
    }
    finish_phone_window_on_host(PhoneSync::Synced, nullptr);
    return 0;
}

static int on_phone_ancs_chr_discovered(uint16_t conn_handle,
                                        const struct ble_gatt_error* error,
                                        const struct ble_gatt_chr* chr,
                                        void*) {
    if (conn_handle != phone_conn_handle) return 0;
    if (error && error->status == 0 && chr) {
        if (phone_ancs_notif_handle != 0 && chr->def_handle > phone_ancs_notif_handle &&
            static_cast<uint16_t>(chr->def_handle - 1) < phone_ancs_notif_end_handle) {
            phone_ancs_notif_end_handle = static_cast<uint16_t>(chr->def_handle - 1);
        }
        if (is_ancs_notif_src_uuid(&chr->uuid.u)) {
            phone_ancs_notif_handle = chr->val_handle;
            phone_ancs_notif_end_handle = phone_ancs_svc_end;
            phone_ancs_notif_props = chr->properties;
        }
        return 0;
    }
    if (error && error->status == BLE_HS_EDONE &&
        phone_ancs_notif_handle != 0 &&
        (phone_ancs_notif_props & BLE_GATT_CHR_PROP_NOTIFY) != 0 &&
        phone_ancs_notif_handle < phone_ancs_notif_end_handle) {
        phone_ancs_cccd_handle = 0;
        if (ble_gattc_disc_all_dscs(conn_handle, phone_ancs_notif_handle, phone_ancs_notif_end_handle,
                                    on_phone_ancs_dsc_discovered, nullptr) == 0) {
            return 0;
        }
    }
    finish_phone_window_on_host(PhoneSync::Synced, nullptr);
    return 0;
}

static int on_phone_ancs_svc_discovered(uint16_t conn_handle,
                                        const struct ble_gatt_error* error,
                                        const struct ble_gatt_svc* service,
                                        void*) {
    if (conn_handle != phone_conn_handle) return 0;
    if (error && error->status == 0 && service) {
        phone_ancs_svc_start = service->start_handle;
        phone_ancs_svc_end = service->end_handle;
        return 0;
    }
    if (error && error->status == BLE_HS_EDONE &&
        phone_ancs_svc_start != 0 && phone_ancs_svc_end >= phone_ancs_svc_start) {
        phone_ancs_notif_handle = 0;
        phone_ancs_notif_end_handle = 0;
        phone_ancs_notif_props = 0;
        if (ble_gattc_disc_all_chrs(conn_handle, phone_ancs_svc_start, phone_ancs_svc_end,
                                    on_phone_ancs_chr_discovered, nullptr) == 0) {
            return 0;
        }
    }
    finish_phone_window_on_host(PhoneSync::Synced, nullptr);
    return 0;
}

static void start_phone_ancs_subscribe(uint16_t conn_handle) {
    if (conn_handle == BLE_HS_CONN_HANDLE_NONE) {
        finish_phone_window_on_host(PhoneSync::Synced, nullptr);
        return;
    }
    phone_ancs_svc_start = 0;
    phone_ancs_svc_end = 0;
    const ble_uuid128_t ancs_uuid = make_ancs_uuid128();
    if (ble_gattc_disc_svc_by_uuid(conn_handle, &ancs_uuid.u,
                                   on_phone_ancs_svc_discovered, nullptr) != 0) {
        finish_phone_window_on_host(PhoneSync::Synced, nullptr);
    }
}

static int on_phone_cts_cccd_written(uint16_t conn_handle,
                                     const struct ble_gatt_error* error,
                                     struct ble_gatt_attr*,
                                     void*) {
    if (conn_handle != phone_conn_handle) return 0;
    ESP_LOGI(TAG, "PHONE_CTS_CCCD status=%u", error ? error->status : 0xFFFFu);
    start_phone_ancs_subscribe(conn_handle);
    return 0;
}

static int on_phone_cts_dsc_discovered(uint16_t conn_handle,
                                       const struct ble_gatt_error* error,
                                       uint16_t,
                                       const struct ble_gatt_dsc* dsc,
                                       void*) {
    if (conn_handle != phone_conn_handle) return 0;
    if (error && error->status == 0 && dsc) {
        if (ble_uuid_u16(&dsc->uuid.u) == BLE_GATT_DSC_CLT_CFG_UUID16) {
            phone_cts_cccd_handle = dsc->handle;
        }
        return 0;
    }
    if (error && error->status == BLE_HS_EDONE && phone_cts_cccd_handle != 0) {
        static constexpr uint8_t kNotifyEnable[2] = {0x01, 0x00};
        if (ble_gattc_write_flat(conn_handle, phone_cts_cccd_handle,
                                 kNotifyEnable, sizeof(kNotifyEnable),
                                 on_phone_cts_cccd_written, nullptr) == 0) {
            return 0;
        }
    }
    start_phone_ancs_subscribe(conn_handle);
    return 0;
}

static void start_phone_post_sync_subscriptions(uint16_t conn_handle) {
    phone_cts_in_flight = false;
    if (conn_handle == BLE_HS_CONN_HANDLE_NONE) {
        finish_phone_window_on_host(PhoneSync::Synced, nullptr);
        return;
    }
    phone_post_sync_subscribing = true;
    if (phone_cts_chr_handle != 0 &&
        (phone_cts_chr_props & BLE_GATT_CHR_PROP_NOTIFY) != 0 &&
        phone_cts_chr_handle < phone_cts_chr_end_handle) {
        phone_cts_cccd_handle = 0;
        if (ble_gattc_disc_all_dscs(conn_handle, phone_cts_chr_handle, phone_cts_chr_end_handle,
                                    on_phone_cts_dsc_discovered, nullptr) == 0) {
            return;
        }
    }
    start_phone_ancs_subscribe(conn_handle);
}

static bool record_phone_cts_mbuf(const os_mbuf* om, uint16_t& out_pkt_len) {
    out_pkt_len = om ? OS_MBUF_PKTLEN(om) : 0;
    uint8_t raw[10]{};
    const uint16_t copy_len = out_pkt_len > sizeof(raw) ? static_cast<uint16_t>(sizeof(raw)) : out_pkt_len;
    std::int64_t utc_epoch = 0;
    if (!om || copy_len < 7 || os_mbuf_copydata(om, 0, copy_len, raw) != 0 ||
        !brvd_ble_parse_cts_time(raw, copy_len, utc_epoch)) {
        return false;
    }

    write_system_clock_utc(utc_epoch);
    save_nvs_phone_bond_flag(true);

    char formatted[24]{};
    brvd_ble_format_ict_time(utc_epoch, formatted, sizeof(formatted));
    char detail[64]{};
    std::snprintf(detail, sizeof(detail), "Synced %s -> Vgate", formatted);

    portENTER_CRITICAL(&registry_lock);
    phone_bonded = true;
    phone_time_synced = true;
    phone_retry_due_ms = 0;
    phone_sec_fallback_armed = false;
    std::memcpy(phone_detail, detail, sizeof(phone_detail));
    portEXIT_CRITICAL(&registry_lock);

    phone_synced_this_session = true;
    phone_keep_window_on_drop = false;
    ESP_LOGI(TAG, "PHONE_TIME_SYNC PASS ict=%s", formatted);
    return true;
}

static void schedule_phone_cts_retry_or_fail(uint16_t status, const char* fail_detail) {
    phone_cts_in_flight = false;
    if (phone_synced_this_session) {
        if (!phone_post_sync_subscribing) {
            start_phone_post_sync_subscriptions(phone_conn_handle);
        }
        return;
    }
    if (phone_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
        return;
    }

    ++phone_cts_attempts;
    if (phone_cts_attempts < kMaxPhoneCtsAttempts) {
        const uint16_t att_err = status & 0xFFu;
        if (att_err == 0x05u || att_err == 0x08u || att_err == 0x0Fu) {
            (void)ble_gap_security_initiate(phone_conn_handle);
        }
        set_phone_detail("Waiting iOS CTS ready - retrying...");
        const std::uint32_t due = current_ms() + kPhoneCtsRetryIntervalMs;
        portENTER_CRITICAL(&registry_lock);
        phone_retry_due_ms = due;
        portEXIT_CRITICAL(&registry_lock);
        ESP_LOGW(TAG, "PHONE_CTS_RETRY attempt=%u/%u status=0x%x",
                 phone_cts_attempts, kMaxPhoneCtsAttempts, status);
        return;
    }

    finish_phone_window_on_host(PhoneSync::Failed, fail_detail);
}

static int on_phone_cts_read(uint16_t conn_handle,
                             const struct ble_gatt_error* error,
                             struct ble_gatt_attr* attr,
                             void*) {
    if (conn_handle != phone_conn_handle) return 0;
    if (phone_synced_this_session) {
        if (!phone_post_sync_subscribing) {
            start_phone_post_sync_subscriptions(conn_handle);
        }
        return 0;
    }
    if (!error || error->status != 0 || !attr || !attr->om) {
        const uint16_t st = error ? error->status : 0xFFFFu;
        ESP_LOGW(TAG, "PHONE_CTS_READ FAIL status=%u", st);
        schedule_phone_cts_retry_or_fail(st, "ERR: CTS 0x2A2B read failed");
        return 0;
    }

    uint16_t pkt_len = 0;
    if (!record_phone_cts_mbuf(attr->om, pkt_len)) {
        ESP_LOGW(TAG, "PHONE_CTS_PARSE FAIL len=%u", pkt_len);
        schedule_phone_cts_retry_or_fail(0xFFFEu, "ERR: Invalid CTS time payload");
        return 0;
    }

    // Subscribe CTS/ANCS CCCDs for future background auto-reconnect, then disconnect -> Vgate.
    start_phone_post_sync_subscriptions(conn_handle);
    return 0;
}

static int on_phone_cts_chr_discovered(uint16_t conn_handle,
                                       const struct ble_gatt_error* error,
                                       const struct ble_gatt_chr* chr,
                                       void*) {
    if (conn_handle != phone_conn_handle) return 0;
    if (error && error->status == 0 && chr) {
        if (phone_cts_chr_handle != 0 && chr->def_handle > phone_cts_chr_handle &&
            static_cast<uint16_t>(chr->def_handle - 1) < phone_cts_chr_end_handle) {
            phone_cts_chr_end_handle = static_cast<uint16_t>(chr->def_handle - 1);
        }
        if (ble_uuid_u16(&chr->uuid.u) == kCtsCurrentTimeCharUuid16) {
            phone_cts_chr_handle = chr->val_handle;
            phone_cts_chr_end_handle = phone_cts_svc_end;
            phone_cts_chr_props = chr->properties;
        }
        return 0;
    }
    if (!error || error->status != BLE_HS_EDONE) {
        const uint16_t st = error ? error->status : 0xFFFFu;
        ESP_LOGW(TAG, "PHONE_CTS_CHR FAIL status=%u", st);
        schedule_phone_cts_retry_or_fail(st, "ERR: CTS characteristic discovery");
        return 0;
    }
    if (phone_cts_chr_handle == 0) {
        ESP_LOGW(TAG, "PHONE_CTS_2A2B MISSING");
        schedule_phone_cts_retry_or_fail(0xFFFDu, "ERR: CTS 0x2A2B missing on phone");
        return 0;
    }
    if (phone_synced_this_session) {
        start_phone_post_sync_subscriptions(conn_handle);
        return 0;
    }
    const int rc = ble_gattc_read(conn_handle, phone_cts_chr_handle, on_phone_cts_read, nullptr);
    if (rc != 0) {
        ESP_LOGW(TAG, "PHONE_CTS_READ_START FAIL rc=%d", rc);
        schedule_phone_cts_retry_or_fail(static_cast<uint16_t>(rc), "ERR: CTS read start failed");
    }
    return 0;
}

static int on_phone_cts_svc_discovered(uint16_t conn_handle,
                                       const struct ble_gatt_error* error,
                                       const struct ble_gatt_svc* service,
                                       void*) {
    if (conn_handle != phone_conn_handle) return 0;
    if (error && error->status == 0 && service) {
        phone_cts_svc_start = service->start_handle;
        phone_cts_svc_end = service->end_handle;
        return 0;
    }
    if (!error || error->status != BLE_HS_EDONE) {
        const uint16_t st = error ? error->status : 0xFFFFu;
        ESP_LOGW(TAG, "PHONE_CTS_SVC FAIL status=%u", st);
        schedule_phone_cts_retry_or_fail(st, "ERR: CTS service discovery");
        return 0;
    }
    if (phone_cts_svc_start == 0 || phone_cts_svc_end < phone_cts_svc_start) {
        ESP_LOGW(TAG, "PHONE_CTS_1805 MISSING");
        schedule_phone_cts_retry_or_fail(0xFFFCu, "ERR: CTS 0x1805 missing on phone");
        return 0;
    }
    const int rc = ble_gattc_disc_all_chrs(conn_handle, phone_cts_svc_start, phone_cts_svc_end,
                                           on_phone_cts_chr_discovered, nullptr);
    if (rc != 0) {
        ESP_LOGW(TAG, "PHONE_CTS_CHR_START FAIL rc=%d", rc);
        schedule_phone_cts_retry_or_fail(static_cast<uint16_t>(rc), "ERR: CTS chr start failed");
    }
    return 0;
}

static void start_phone_cts_discovery(uint16_t conn_handle) {
    if (conn_handle == BLE_HS_CONN_HANDLE_NONE || phone_cts_in_flight || phone_post_sync_subscribing) {
        return;
    }
    phone_cts_svc_start = 0;
    phone_cts_svc_end = 0;
    phone_cts_chr_handle = 0;
    phone_cts_chr_end_handle = 0;
    phone_cts_chr_props = 0;
    phone_cts_cccd_handle = 0;
    phone_cts_in_flight = true;
    portENTER_CRITICAL(&registry_lock);
    phone_retry_due_ms = 0;
    portEXIT_CRITICAL(&registry_lock);
    set_phone_detail("Reading iPhone time (0x1805)...");
    const ble_uuid16_t cts_uuid = make_uuid16(kCtsServiceUuid16);
    const int rc = ble_gattc_disc_svc_by_uuid(conn_handle, &cts_uuid.u, on_phone_cts_svc_discovered, nullptr);
    if (rc != 0) {
        ESP_LOGW(TAG, "PHONE_CTS_SVC_START FAIL rc=%d", rc);
        schedule_phone_cts_retry_or_fail(static_cast<uint16_t>(rc), "ERR: CTS svc start failed");
    }
}

static int phone_gap_event(struct ble_gap_event* event, void*) {
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT: {
        if (event->connect.status != 0) {
            ESP_LOGW(TAG, "PHONE_CONNECT FAIL status=%d", event->connect.status);
            finish_phone_window_on_host(PhoneSync::Failed, "Phone BLE connect failed");
            return 0;
        }
        bool still_active = false;
        portENTER_CRITICAL(&registry_lock);
        still_active = phone_active;
        if (still_active) {
            phone_state = PhoneSync::ReadingTime;
            phone_retry_due_ms = 0;
            phone_sec_fallback_armed = false;
        }
        portEXIT_CRITICAL(&registry_lock);
        if (!still_active) {
            (void)ble_gap_terminate(event->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
            return 0;
        }

        phone_conn_handle = event->connect.conn_handle;
        reset_phone_gatt_state();
        set_phone_detail("iPhone connected - securing...");
        ESP_LOGI(TAG, "PHONE_CONNECT PASS handle=%u", phone_conn_handle);

        struct ble_gap_conn_desc desc{};
        if (ble_gap_conn_find(phone_conn_handle, &desc) == 0 && desc.sec_state.encrypted) {
            save_nvs_phone_bond_flag(true);
            portENTER_CRITICAL(&registry_lock);
            phone_bonded = true;
            portEXIT_CRITICAL(&registry_lock);
            start_phone_cts_discovery(phone_conn_handle);
            return 0;
        }

        // If NimBLE already holds a phone bond, iOS Central automatically sends LL_START_ENC_REQ
        // on reconnect; sending a Slave SMP Security Request immediately collides on iOS (status=13).
        // Defer ble_gap_security_initiate by 1500 ms so automatic encryption wins cleanly while
        // still popping up pairing if iOS forgot its bond.
        ble_addr_t bonded_peers[8]{};
        int bonded_count = 0;
        if (ble_store_util_bonded_peers(bonded_peers, &bonded_count, 8) == 0 && bonded_count > 0) {
            const std::uint32_t fallback_due = current_ms() + kPhoneSecFallbackMs;
            portENTER_CRITICAL(&registry_lock);
            phone_sec_fallback_armed = true;
            phone_sec_fallback_due_ms = fallback_due;
            portEXIT_CRITICAL(&registry_lock);
            ESP_LOGI(TAG, "PHONE_SEC_WAIT_CENTRAL bonds=%d timeout_ms=%" PRIu32,
                     bonded_count, kPhoneSecFallbackMs);
            return 0;
        }

        const int rc = ble_gap_security_initiate(phone_conn_handle);
        if (rc != 0 && rc != BLE_HS_EALREADY) {
            ESP_LOGW(TAG, "PHONE_SEC_INIT rc=%d; attempting direct CTS read", rc);
            start_phone_cts_discovery(phone_conn_handle);
        }
        return 0;
    }

    case BLE_GAP_EVENT_ENC_CHANGE: {
        if (event->enc_change.conn_handle != phone_conn_handle) return 0;
        portENTER_CRITICAL(&registry_lock);
        phone_sec_fallback_armed = false;
        portEXIT_CRITICAL(&registry_lock);
        if (event->enc_change.status != 0) {
            ESP_LOGW(TAG, "PHONE_ENC_CHANGE FAIL status=%d", event->enc_change.status);
            finish_phone_window_on_host(PhoneSync::Failed, "Phone pairing declined or key mismatch");
            return 0;
        }
        save_nvs_phone_bond_flag(true);
        portENTER_CRITICAL(&registry_lock);
        phone_bonded = true;
        portEXIT_CRITICAL(&registry_lock);
        ESP_LOGI(TAG, "PHONE_ENC_CHANGE PASS handle=%u", phone_conn_handle);
        if (!phone_synced_this_session && !phone_cts_in_flight && !phone_post_sync_subscribing) {
            start_phone_cts_discovery(phone_conn_handle);
        }
        return 0;
    }

    case BLE_GAP_EVENT_NOTIFY_RX: {
        if (event->notify_rx.conn_handle != phone_conn_handle || phone_synced_this_session) return 0;
        if (phone_cts_chr_handle != 0 && event->notify_rx.attr_handle == phone_cts_chr_handle &&
            event->notify_rx.om != nullptr) {
            uint16_t pkt_len = 0;
            if (record_phone_cts_mbuf(event->notify_rx.om, pkt_len) &&
                !phone_cts_in_flight && !phone_post_sync_subscribing) {
                start_phone_post_sync_subscriptions(phone_conn_handle);
            }
        }
        return 0;
    }

    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        struct ble_gap_conn_desc desc{};
        if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
            (void)ble_store_util_delete_peer(&desc.peer_id_addr);
            ESP_LOGI(TAG, "PHONE_REPEAT_PAIRING replaced previous bond");
        }
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }

    case BLE_GAP_EVENT_ADV_COMPLETE: {
        if (phone_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
            return 0; // Advertising stopped because phone connected.
        }
        bool active_now = false;
        portENTER_CRITICAL(&registry_lock);
        active_now = phone_active;
        portEXIT_CRITICAL(&registry_lock);
        if (active_now) {
            ESP_LOGI(TAG, "PHONE_ADV_TIMEOUT reason=%d -> opening Vgate", event->adv_complete.reason);
            finish_phone_window_on_host(PhoneSync::TimedOut, "Phone timeout - switched to Vgate");
        }
        return 0;
    }

    case BLE_GAP_EVENT_DISCONNECT: {
        if (event->disconnect.conn.conn_handle != phone_conn_handle) return 0;
        phone_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        phone_cts_in_flight = false;
        phone_post_sync_subscribing = false;
        portENTER_CRITICAL(&registry_lock);
        phone_retry_due_ms = 0;
        phone_sec_fallback_armed = false;
        portEXIT_CRITICAL(&registry_lock);
        ESP_LOGI(TAG, "PHONE_DISCONNECT reason=%d synced=%d",
                 event->disconnect.reason, phone_synced_this_session ? 1 : 0);

        if (phone_synced_this_session) {
            finish_phone_window_on_host(PhoneSync::Synced, nullptr);
            return 0;
        }

        std::uint32_t started = 0;
        std::uint32_t window = 0;
        bool active_now = false;
        portENTER_CRITICAL(&registry_lock);
        active_now = phone_active;
        started = phone_started_ms;
        window = phone_window_ms;
        portEXIT_CRITICAL(&registry_lock);

        const std::uint32_t elapsed = current_ms() - started;
        if (active_now && phone_keep_window_on_drop && elapsed + 1000u < window) {
            portENTER_CRITICAL(&registry_lock);
            phone_state = PhoneSync::Pairing;
            portEXIT_CRITICAL(&registry_lock);
            set_phone_detail("iPhone Settings -> Bluetooth -> BRVD");
            if (start_phone_advertising_on_host(static_cast<int32_t>(window - elapsed))) {
                return 0;
            }
        }
        finish_phone_window_on_host(phone_closing_outcome, nullptr);
        return 0;
    }

    default:
        break;
    }
    return 0;
}

static void handle_phone_start(ble_npl_event*) {
    bool manual = true;
    portENTER_CRITICAL(&registry_lock);
    if (!phone_start_pending || radio == Radio::Unavailable) {
        phone_start_pending = false;
        portEXIT_CRITICAL(&registry_lock);
        return;
    }
    phone_start_pending = false;
    manual = phone_start_manual_arg;
    connect_pending = false;
    scan_start_pending = false;
    portEXIT_CRITICAL(&registry_lock);

    if (ble_gap_disc_active()) {
        (void)ble_gap_disc_cancel();
    }
    reset_gatt_handles();
    if (gatt_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        const int rc = ble_gap_terminate(gatt_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        if (rc == 0 || rc == BLE_HS_EALREADY) {
            // Defer phone advertising until BLE_GAP_EVENT_DISCONNECT confirms Vgate link closed.
            const std::uint32_t wait_since = current_ms();
            portENTER_CRITICAL(&registry_lock);
            clear_obd_session_locked();
            gatt_phase = GattPhase::Disconnecting;
            gatt_link = Link::Disconnected;
            phone_wait_vgate_drop = true;
            phone_wait_vgate_manual = manual;
            phone_wait_vgate_since_ms = wait_since;
            portEXIT_CRITICAL(&registry_lock);
            set_phone_detail("Closing Vgate link...");
            return;
        }
        gatt_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        portENTER_CRITICAL(&registry_lock);
        clear_obd_session_locked();
        gatt_phase = GattPhase::Idle;
        gatt_link = Link::Disconnected;
        portEXIT_CRITICAL(&registry_lock);
    } else {
        bool was_connecting = false;
        portENTER_CRITICAL(&registry_lock);
        was_connecting = (gatt_phase == GattPhase::Connecting || gatt_phase == GattPhase::Disconnecting);
        clear_obd_session_locked();
        gatt_phase = GattPhase::Idle;
        gatt_link = Link::Disconnected;
        portEXIT_CRITICAL(&registry_lock);
        if (was_connecting) {
            (void)ble_gap_conn_cancel();
        }
    }

    start_phone_window_on_host(manual);
}

static void handle_phone_retry(ble_npl_event*) {
    const std::uint32_t now = current_ms();
    bool active_now = false;
    bool vgate_drop_timeout = false;
    bool vgate_drop_manual = true;
    bool sec_fallback_due = false;
    bool cts_retry_due = false;

    portENTER_CRITICAL(&registry_lock);
    phone_retry_pending = false;
    active_now = phone_active;
    if (active_now) {
        if (phone_wait_vgate_drop && now - phone_wait_vgate_since_ms >= kPhoneVgateDropWaitMs) {
            phone_wait_vgate_drop = false;
            vgate_drop_timeout = true;
            vgate_drop_manual = phone_wait_vgate_manual;
        }
        if (phone_sec_fallback_armed && static_cast<std::int32_t>(now - phone_sec_fallback_due_ms) >= 0) {
            phone_sec_fallback_armed = false;
            sec_fallback_due = true;
        }
        if (phone_retry_due_ms != 0 && static_cast<std::int32_t>(now - phone_retry_due_ms) >= 0) {
            phone_retry_due_ms = 0;
            cts_retry_due = true;
        }
    } else {
        phone_wait_vgate_drop = false;
        phone_sec_fallback_armed = false;
        phone_retry_due_ms = 0;
    }
    portEXIT_CRITICAL(&registry_lock);

    if (!active_now) return;

    if (vgate_drop_timeout) {
        gatt_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        portENTER_CRITICAL(&registry_lock);
        gatt_phase = GattPhase::Idle;
        portEXIT_CRITICAL(&registry_lock);
        ESP_LOGW(TAG, "PHONE_VGATE_DROP_TIMEOUT -> starting phone advertise");
        start_phone_window_on_host(vgate_drop_manual);
        return;
    }

    if (sec_fallback_due && phone_conn_handle != BLE_HS_CONN_HANDLE_NONE && !phone_synced_this_session) {
        struct ble_gap_conn_desc desc{};
        if (ble_gap_conn_find(phone_conn_handle, &desc) == 0 && desc.sec_state.encrypted) {
            start_phone_cts_discovery(phone_conn_handle);
        } else {
            ESP_LOGI(TAG, "PHONE_SEC_FALLBACK_INIT handle=%u", phone_conn_handle);
            const int rc = ble_gap_security_initiate(phone_conn_handle);
            if (rc != 0 && rc != BLE_HS_EALREADY) {
                start_phone_cts_discovery(phone_conn_handle);
            }
        }
    }

    if (cts_retry_due && phone_conn_handle != BLE_HS_CONN_HANDLE_NONE &&
        !phone_synced_this_session && !phone_cts_in_flight && !phone_post_sync_subscribing) {
        start_phone_cts_discovery(phone_conn_handle);
    }
}

static void handle_phone_stop(ble_npl_event*) {
    bool timed_out = false;
    bool active_now = false;
    portENTER_CRITICAL(&registry_lock);
    if (!phone_stop_pending) {
        portEXIT_CRITICAL(&registry_lock);
        return;
    }
    phone_stop_pending = false;
    phone_wait_vgate_drop = false;
    phone_retry_due_ms = 0;
    phone_sec_fallback_armed = false;
    timed_out = phone_timeout_triggered;
    phone_timeout_triggered = false;
    active_now = phone_active;
    portEXIT_CRITICAL(&registry_lock);

    if (!active_now) return;
    if (timed_out) {
        ESP_LOGI(TAG, "PHONE_WINDOW_TIMEOUT -> switching to Vgate");
        finish_phone_window_on_host(PhoneSync::TimedOut, "Phone timeout - switched to Vgate");
    } else {
        ESP_LOGI(TAG, "PHONE_WINDOW_STOP -> switching to Vgate");
        finish_phone_window_on_host(PhoneSync::Idle, "Phone sync cancelled");
    }
}

static void handle_phone_forget(ble_npl_event*) {
    portENTER_CRITICAL(&registry_lock);
    if (!phone_forget_pending) {
        portEXIT_CRITICAL(&registry_lock);
        return;
    }
    phone_forget_pending = false;
    phone_wait_vgate_drop = false;
    phone_retry_due_ms = 0;
    phone_sec_fallback_armed = false;
    portEXIT_CRITICAL(&registry_lock);

    finish_phone_window_on_host(PhoneSync::Idle, "Phone unpaired");

    ble_addr_t peers[8]{};
    int count = 0;
    if (ble_store_util_bonded_peers(peers, &count, 8) == 0) {
        for (int i = 0; i < count; ++i) {
            (void)ble_store_util_delete_peer(&peers[i]);
        }
    }
    save_nvs_phone_bond_flag(false);
    portENTER_CRITICAL(&registry_lock);
    phone_bonded = false;
    phone_state = PhoneSync::Idle;
    portEXIT_CRITICAL(&registry_lock);
    set_phone_detail("Phone unpaired");
    ESP_LOGI(TAG, "PHONE_BOND CLEAR removed=%d", count);
}
#endif // BRVD_PHONE_CTS_ENABLED

static void request_scan() {
    portENTER_CRITICAL(&registry_lock);
    bool ready = !phone_active &&
                 (radio == Radio::Ready || radio == Radio::ScanFailed) &&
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

PhoneTimeStatus brvd_ble_phone_time_status() {
    const std::int64_t now_utc = read_system_clock_utc();
    const bool clock_ok = now_utc >= kMinValidUtcEpochSec;
    const std::uint32_t now = current_ms();
    PhoneTimeStatus out{};
    portENTER_CRITICAL(&registry_lock);
    phone_time_synced = clock_ok;
    out.state = phone_state;
    out.active = phone_active;
    out.bonded = phone_bonded;
    out.time_synced = phone_time_synced;
    if (phone_active) {
        const std::uint32_t elapsed = now - phone_started_ms;
        out.remaining_sec = elapsed < phone_window_ms
            ? static_cast<unsigned>((phone_window_ms - elapsed + 999u) / 1000u)
            : 0u;
    }
    std::memcpy(out.detail, phone_detail, sizeof(out.detail));
    portEXIT_CRITICAL(&registry_lock);

    if (out.time_synced && clock_ok) {
        brvd_ble_format_ict_time(now_utc, out.time_text, sizeof(out.time_text));
    }
    return out;
}

bool brvd_ble_start_phone_sync(bool manual_pairing) {
#if BRVD_PHONE_CTS_ENABLED
    const std::uint32_t now = current_ms();
    bool enqueue = false;
    portENTER_CRITICAL(&registry_lock);
    if (!host_synced || radio == Radio::Unavailable) {
        portEXIT_CRITICAL(&registry_lock);
        return false;
    }
    phone_start_manual_arg = manual_pairing;
    phone_active = true;
    phone_manual = manual_pairing;
    phone_state = manual_pairing ? PhoneSync::Pairing : PhoneSync::WaitingBoot;
    phone_started_ms = now;
    phone_window_ms = manual_pairing ? kPhoneManualPairWaitMs : kPhoneBootWaitMs;
    phone_retry_due_ms = 0;
    phone_sec_fallback_armed = false;
    if (!phone_start_pending) {
        phone_start_pending = true;
        enqueue = true;
    }
    portEXIT_CRITICAL(&registry_lock);
    if (enqueue) {
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &phone_start_event);
    }
    return true;
#else
    (void)manual_pairing;
    return false;
#endif
}

void brvd_ble_stop_phone_sync() {
#if BRVD_PHONE_CTS_ENABLED
    bool enqueue = false;
    portENTER_CRITICAL(&registry_lock);
    phone_start_pending = false;
    phone_wait_vgate_drop = false;
    phone_retry_due_ms = 0;
    phone_sec_fallback_armed = false;
    if (phone_active && !phone_stop_pending) {
        phone_stop_pending = true;
        phone_timeout_triggered = false;
        enqueue = true;
    }
    portEXIT_CRITICAL(&registry_lock);
    if (enqueue) {
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &phone_stop_event);
    }
#endif
}

void brvd_ble_forget_phone() {
#if BRVD_PHONE_CTS_ENABLED
    bool enqueue = false;
    portENTER_CRITICAL(&registry_lock);
    phone_start_pending = false;
    phone_wait_vgate_drop = false;
    phone_retry_due_ms = 0;
    phone_sec_fallback_armed = false;
    if (host_synced && radio != Radio::Unavailable) {
        if (!phone_forget_pending) {
            phone_forget_pending = true;
            enqueue = true;
        }
    } else {
        phone_bonded = false;
    }
    portEXIT_CRITICAL(&registry_lock);
    if (enqueue) {
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &phone_forget_event);
    } else {
        save_nvs_phone_bond_flag(false);
    }
#endif
}

void brvd_ble_phone_sync_tick(std::uint32_t now_ms) {
#if BRVD_PHONE_CTS_ENABLED
    bool enqueue_stop = false;
    bool enqueue_retry = false;
    portENTER_CRITICAL(&registry_lock);
    if (phone_active && !phone_stop_pending && !phone_start_pending) {
        const std::uint32_t limit = (!phone_manual && phone_state == PhoneSync::ReadingTime)
            ? (kPhoneBootWaitMs + kPhoneBootReadGraceMs)
            : phone_window_ms;
        if (!phone_wait_vgate_drop && now_ms - phone_started_ms >= limit) {
            phone_stop_pending = true;
            phone_timeout_triggered = true;
            enqueue_stop = true;
        } else {
            const bool vgate_due = phone_wait_vgate_drop &&
                                   (now_ms - phone_wait_vgate_since_ms >= kPhoneVgateDropWaitMs);
            const bool sec_due = phone_sec_fallback_armed &&
                                 static_cast<std::int32_t>(now_ms - phone_sec_fallback_due_ms) >= 0;
            const bool cts_due = phone_retry_due_ms != 0 &&
                                 static_cast<std::int32_t>(now_ms - phone_retry_due_ms) >= 0;
            if ((vgate_due || sec_due || cts_due) && !phone_retry_pending) {
                phone_retry_pending = true;
                enqueue_retry = true;
            }
        }
    }
    portEXIT_CRITICAL(&registry_lock);
    if (enqueue_stop) {
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &phone_stop_event);
    }
    if (enqueue_retry) {
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &phone_retry_event);
    }
#else
    (void)now_ms;
#endif
}

PhoneTimeControl brvd_ble_phone_time_control() {
    return {
        &brvd_ble_phone_time_status,
        &brvd_ble_start_phone_sync,
        &brvd_ble_stop_phone_sync,
        &brvd_ble_forget_phone,
        &brvd_ble_phone_sync_tick
    };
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
#if BRVD_PHONE_CTS_ENABLED
    (void)ble_hs_util_ensure_addr(0);
    const bool bonded = refresh_phone_bonded_on_host();
    Device saved_vgate{};
    const bool has_vgate = nvs_peer_store.load(saved_vgate);
    portENTER_CRITICAL(&registry_lock);
    host_synced = true;
    boot_has_saved_vgate = has_vgate;
    portEXIT_CRITICAL(&registry_lock);

    if (bonded && !system_clock_valid()) {
        portENTER_CRITICAL(&registry_lock);
        radio = Radio::Starting;
        portEXIT_CRITICAL(&registry_lock);
        ESP_LOGI(TAG, "PHONE_BOOT_SYNC START wait_ms=%" PRIu32 " vgate_saved=%d",
                 kPhoneBootWaitMs, has_vgate ? 1 : 0);
        start_phone_window_on_host(false);
        return;
    }
#endif
    portENTER_CRITICAL(&registry_lock);
    radio = Radio::Scanning;
    scan_start_pending = true;
    portEXIT_CRITICAL(&registry_lock);
    start_scan(nullptr);
}

static void on_reset(int reason)
{
    gatt_conn_handle = BLE_HS_CONN_HANDLE_NONE;
#if BRVD_PHONE_CTS_ENABLED
    phone_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    reset_phone_gatt_state();
    phone_keep_window_on_drop = false;
    phone_timeout_triggered = false;
#endif
    reset_gatt_handles();
    portENTER_CRITICAL(&registry_lock);
    const bool was_active = gatt_phase != GattPhase::Idle;
    clear_obd_session_locked();
    radio = Radio::Unavailable;
    host_synced = false;
    scan_start_pending = false;
    connect_pending = false;
    disconnect_pending = false;
    phone_active = false;
    phone_start_pending = false;
    phone_stop_pending = false;
    phone_forget_pending = false;
    phone_wait_vgate_drop = false;
    phone_retry_pending = false;
    phone_retry_due_ms = 0;
    phone_sec_fallback_armed = false;
    if (phone_state == PhoneSync::WaitingBoot ||
        phone_state == PhoneSync::Pairing ||
        phone_state == PhoneSync::ReadingTime) {
        phone_state = PhoneSync::Failed;
    }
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

#if BRVD_PHONE_CTS_ENABLED
    const bool nvs_bonded = load_nvs_phone_bond_flag();
    portENTER_CRITICAL(&registry_lock);
    phone_bonded = nvs_bonded;
    phone_state = PhoneSync::Idle;
    phone_active = false;
    phone_detail[0] = '\0';
    portEXIT_CRITICAL(&registry_lock);
#endif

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
#if BRVD_PHONE_CTS_ENABLED
    ble_npl_event_init(&phone_start_event, handle_phone_start, nullptr);
    ble_npl_event_init(&phone_stop_event, handle_phone_stop, nullptr);
    ble_npl_event_init(&phone_forget_event, handle_phone_forget, nullptr);
    ble_npl_event_init(&phone_retry_event, handle_phone_retry, nullptr);

    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    ble_svc_gap_init();
    ble_svc_gatt_init();
    (void)ble_svc_gap_device_name_set("BRVD");
    ble_store_config_init();
#endif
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
