#include "ble_manager.hpp"
#include "ble_registry_test_platform.hpp"
#include "live_poller.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

using brvd::bluetooth::Device;
using brvd::bluetooth::Link;
using brvd::bluetooth::LivePoller;
using brvd::bluetooth::Manager;
using brvd::bluetooth::Radio;
using brvd::bluetooth::SimulatedTransport;

namespace {

bool in_critical = false;
ble_npl_eventq event_queue{};
std::deque<ble_npl_event*> queued_events;

int (*gap_cb)(ble_gap_event*, void*) = nullptr;
void* gap_arg = nullptr;
bool scan_active = false;
unsigned scan_cancels = 0;
unsigned conn_cancels = 0;
unsigned terminates = 0;
unsigned write_with_rsp_count = 0;
unsigned write_no_rsp_count = 0;
ble_addr_t last_connect_addr{};
uint16_t active_conn = BLE_HS_CONN_HANDLE_NONE;

// Configurable simulated GATT/ELM327 peer behavior.
struct PeerProfile {
    bool mtu_fail{false};
    uint16_t mtu_value{185};
    bool has_svc_18f0{true};
    bool has_rx_2af0{true};
    bool has_tx_2af1{true};
    uint8_t rx_props{BLE_GATT_CHR_PROP_NOTIFY};
    uint8_t tx_props{BLE_GATT_CHR_PROP_WRITE};
    bool has_cccd_2902{true};
    bool cccd_fail{false};
    bool atz_invalid{false};
    bool ecu_offline{false};
    bool silent_on_atz{false};
    bool slow_searching_0100{false};
    std::size_t notify_chunk_size{20};
};

PeerProfile peer{};
std::vector<std::string> tx_log;
std::string last_elm_pass_log;

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL %s\n", message);
        std::exit(EXIT_FAILURE);
    }
}

void drain_events() {
    while (!queued_events.empty()) {
        auto* ev = queued_events.front();
        queued_events.pop_front();
        ev->run(ev);
    }
}

void deliver_notify_chunks(uint16_t conn_handle, uint16_t attr_handle, const std::string& payload) {
    std::size_t offset = 0;
    while (offset < payload.size()) {
        const std::size_t n = std::min(peer.notify_chunk_size, payload.size() - offset);
        os_mbuf mbuf{reinterpret_cast<const uint8_t*>(payload.data() + offset), static_cast<uint16_t>(n)};
        ble_gap_event ev{};
        ev.type = BLE_GAP_EVENT_NOTIFY_RX;
        ev.notify_rx.conn_handle = conn_handle;
        ev.notify_rx.attr_handle = attr_handle;
        ev.notify_rx.om = &mbuf;
        gap_cb(&ev, gap_arg);
        offset += n;
    }
}

void respond_to_elm(uint16_t conn_handle, const std::string& cmd) {
    tx_log.push_back(cmd);
    if (cmd == "ATZ\r") {
        if (peer.silent_on_atz) return;
        if (peer.atz_invalid) {
            deliver_notify_chunks(conn_handle, 0x0012, "?\r\r>");
            return;
        }
        deliver_notify_chunks(conn_handle, 0x0012, "\r\rELM327 v2.3\r\r>");
        return;
    }
    if (cmd == "ATE0\r") {
        deliver_notify_chunks(conn_handle, 0x0012, "ATE0\rOK\r\r>");
        return;
    }
    if (cmd == "ATL0\r" || cmd == "ATS0\r" || cmd == "ATH1\r" || cmd == "ATSP0\r" || cmd == "ATST32\r") {
        deliver_notify_chunks(conn_handle, 0x0012, "OK\r\r>");
        return;
    }
    if (cmd == "0100\r") {
        if (peer.slow_searching_0100) {
            deliver_notify_chunks(conn_handle, 0x0012, "SEARCHING...\r");
            return;
        }
        if (peer.ecu_offline) {
            deliver_notify_chunks(conn_handle, 0x0012, "SEARCHING...\rUNABLE TO CONNECT\r\r>");
            return;
        }
        // Exact Honda BR-V 3-ECU 29-bit CAN 0100 reply from live capture.
        deliver_notify_chunks(
            conn_handle,
            0x0012,
            "SEARCHING...\r18DAF1EF06410090188011\r18DAF110064100B63CA813\r18DAF11E06410090188003\r\r>");
        return;
    }
    if (cmd == "ATDPN\r") {
        deliver_notify_chunks(conn_handle, 0x0012, "A7\r\r>");
        return;
    }
    if (peer.ecu_offline) {
        deliver_notify_chunks(conn_handle, 0x0012, "NO DATA\r\r>");
        return;
    }
    if (cmd == "010D\r") {
        deliver_notify_chunks(conn_handle, 0x0012, "18DAF11003410D00\r18DAF11E03410D00\r\r>");
        return;
    }
    if (cmd == "010C\r") {
        deliver_notify_chunks(conn_handle, 0x0012, "18DAF1EF04410C0BEC\r18DAF11004410C0BE8\r18DAF11E04410C0BE0\r\r>");
        return;
    }
    if (cmd == "0111\r") {
        deliver_notify_chunks(conn_handle, 0x0012, "18DAF11003411128\r\r>");
        return;
    }
    if (cmd == "0167\r") {
        deliver_notify_chunks(conn_handle, 0x0012, "18DAF110054167037D6E\r\r>");
        return;
    }
    if (cmd == "0142\r") {
        deliver_notify_chunks(conn_handle, 0x0012, "18DAF1EF044142378E\r18DAF1100441423831\r18DAF11E0441423769\r\r>");
        return;
    }
    // UX5 extended poller vectors (bitmaps from the BR-V scan; VIN is a synthetic SAMPLE).
    if (cmd == "0120\r") { deliver_notify_chunks(conn_handle, 0x0012, "18DAF110064120901DA001\r\r>"); return; }
    if (cmd == "0140\r") { deliver_notify_chunks(conn_handle, 0x0012, "18DAF11006414072C08C01\r\r>"); return; }
    if (cmd == "0160\r") { deliver_notify_chunks(conn_handle, 0x0012, "18DAF11006416007100001\r\r>"); return; }
    if (cmd == "0180\r") { deliver_notify_chunks(conn_handle, 0x0012, "18DAF11006418000000002\r\r>"); return; }
    if (cmd == "0104\r") { deliver_notify_chunks(conn_handle, 0x0012, "18DAF1100341043E\r\r>"); return; }
    if (cmd == "0902\r") {
        deliver_notify_chunks(conn_handle, 0x0012,
            "18DAF11010144902015A5341\r18DAF110214D504C45303030\r18DAF1102230303030303031\r\r>");
        return;
    }
    if (cmd == "03\r") {      // two stored codes, P0133 and P0301 (synthetic), single CAN frame
        deliver_notify_chunks(conn_handle, 0x0012, "18DAF11006430201330301\r\r>");
        return;
    }
    deliver_notify_chunks(conn_handle, 0x0012, "?\r\r>");
}

void emit_disconnect(uint16_t conn_handle, int reason) {
    active_conn = BLE_HS_CONN_HANDLE_NONE;
    ble_gap_event ev{};
    ev.type = BLE_GAP_EVENT_DISCONNECT;
    ev.disconnect.reason = reason;
    ev.disconnect.conn.conn_handle = conn_handle;
    gap_cb(&ev, gap_arg);
}

void emit_scan_complete(int reason) {
    scan_active = false;
    ble_gap_event ev{};
    ev.type = BLE_GAP_EVENT_DISC_COMPLETE;
    ev.disc_complete.reason = reason;
    gap_cb(&ev, gap_arg);
}

Device vgate_device() {
    Device d{};
    std::strcpy(d.name, "IOS-Vlink");
    std::strcpy(d.address, "D2:E0:2F:8D:56:06");
    d.rssi = -53;
    d.address_type = 1;
    return d;
}

} // namespace

int test_scan_start_result = 0;

void portENTER_CRITICAL(portMUX_TYPE* lock) {
    check(!*lock && !in_critical, "unexpected nested lock");
    *lock = in_critical = true;
}

void portEXIT_CRITICAL(portMUX_TYPE* lock) {
    check(*lock && in_critical, "unmatched unlock");
    *lock = in_critical = false;
}

void test_ble_log(const char*, const char* format, ...) {
    check(!in_critical, "BLE logging inside critical section");
    char line[256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    if (std::strncmp(line, "ELM_INIT PASS ", 14) == 0) {
        last_elm_pass_log = line;
    }
}

ble_npl_eventq* nimble_port_get_dflt_eventq() { return &event_queue; }

void ble_npl_eventq_put(ble_npl_eventq*, ble_npl_event* event) {
    check(!in_critical, "event enqueue inside critical section");
    queued_events.push_back(event);
}

int os_mbuf_copydata(const os_mbuf* om, int off, int len, void* dst) {
    if (!om || off < 0 || len < 0 || static_cast<unsigned>(off + len) > om->len) return -1;
    std::memcpy(dst, om->data + off, static_cast<std::size_t>(len));
    return 0;
}

int ble_gap_disc(uint8_t, int, const ble_gap_disc_params*,
                 int (*callback)(ble_gap_event*, void*), void* arg) {
    check(!in_critical, "ble_gap_disc inside lock");
    gap_cb = callback;
    gap_arg = arg;
    scan_active = (test_scan_start_result == 0);
    return test_scan_start_result;
}

int ble_gap_disc_active() { return scan_active ? 1 : 0; }

int ble_gap_disc_cancel() {
    check(!in_critical, "ble_gap_disc_cancel inside lock");
    scan_active = false;
    ++scan_cancels;
    return 0;
}

int ble_gap_connect(uint8_t, const ble_addr_t* peer_addr, int32_t, const ble_gap_conn_params*,
                    int (*callback)(ble_gap_event*, void*), void* arg) {
    check(!in_critical, "ble_gap_connect inside lock");
    check(peer_addr != nullptr, "peer_addr required");
    last_connect_addr = *peer_addr;
    gap_cb = callback;
    gap_arg = arg;
    return 0;
}

int ble_gap_conn_cancel() {
    check(!in_critical, "ble_gap_conn_cancel inside lock");
    ++conn_cancels;
    return 0;
}

uint16_t phone_active_conn = BLE_HS_CONN_HANDLE_NONE;
bool phone_has_cts_1805 = true;
bool phone_has_chr_2a2b = true;
bool phone_has_ancs = true;
bool defer_vgate_terminate_disconnect = false;
unsigned phone_cts_cccd_writes = 0;
unsigned phone_ancs_cccd_writes = 0;
uint8_t phone_cts_payload[10] = {0xEA, 0x07, 12, 18, 9, 35, 42, 5, 0, 1}; // 2026-12-18 09:35:42 Fri

int ble_gap_terminate(uint16_t conn_handle, uint8_t) {
    check(!in_critical, "ble_gap_terminate inside lock");
    ++terminates;
    if (conn_handle == active_conn) {
        if (!defer_vgate_terminate_disconnect) {
            emit_disconnect(conn_handle, 0x16);
        }
    } else if (conn_handle == phone_active_conn && test_phone_gap_cb) {
        phone_active_conn = BLE_HS_CONN_HANDLE_NONE;
        ble_gap_event ev{};
        ev.type = BLE_GAP_EVENT_DISCONNECT;
        ev.disconnect.reason = 0x16;
        ev.disconnect.conn.conn_handle = conn_handle;
        test_phone_gap_cb(&ev, test_phone_gap_arg);
    }
    return 0;
}

int ble_gattc_exchange_mtu(uint16_t conn_handle,
                           int (*cb)(uint16_t, const ble_gatt_error*, uint16_t, void*),
                           void* arg) {
    check(!in_critical, "ble_gattc_exchange_mtu inside lock");
    ble_gatt_error err{};
    err.status = peer.mtu_fail ? 1 : 0;
    cb(conn_handle, &err, peer.mtu_fail ? 23 : peer.mtu_value, arg);
    return 0;
}

int ble_gattc_disc_svc_by_uuid(uint16_t conn_handle, const ble_uuid_t* uuid,
                               int (*cb)(uint16_t, const ble_gatt_error*, const ble_gatt_svc*, void*),
                               void* arg) {
    check(!in_critical, "ble_gattc_disc_svc_by_uuid inside lock");
    if (uuid && uuid->type == BLE_UUID_TYPE_128) {
        static constexpr uint8_t kAncsSvc[16] = {
            0xd0, 0x00, 0x2d, 0x12, 0x1e, 0x4b, 0x0f, 0xa4,
            0x99, 0x4e, 0xce, 0xb5, 0x31, 0xf4, 0x05, 0x79
        };
        const auto* u128 = reinterpret_cast<const ble_uuid128_t*>(uuid);
        check(std::memcmp(u128->value, kAncsSvc, sizeof(kAncsSvc)) == 0, "expected ANCS 128-bit UUID");
        ble_gatt_error err{};
        if (phone_has_ancs) {
            ble_gatt_svc svc{};
            svc.start_handle = 0x0040;
            svc.end_handle = 0x0046;
            svc.uuid.u128 = *u128;
            err.status = 0;
            cb(conn_handle, &err, &svc, arg);
        }
        err.status = BLE_HS_EDONE;
        cb(conn_handle, &err, nullptr, arg);
        return 0;
    }
    const uint16_t u16 = ble_uuid_u16(uuid);
    if (u16 == 0x1805) {
        ble_gatt_error err{};
        if (phone_has_cts_1805) {
            ble_gatt_svc svc{};
            svc.start_handle = 0x0030;
            svc.end_handle = 0x0034;
            svc.uuid.u16.u.type = BLE_UUID_TYPE_16;
            svc.uuid.u16.value = 0x1805;
            err.status = 0;
            cb(conn_handle, &err, &svc, arg);
        }
        err.status = BLE_HS_EDONE;
        cb(conn_handle, &err, nullptr, arg);
        return 0;
    }
    check(u16 == 0x18F0, "expected 0x18F0 or 0x1805 service lookup");
    ble_gatt_error err{};
    if (peer.has_svc_18f0) {
        ble_gatt_svc svc{};
        svc.start_handle = 0x0010;
        svc.end_handle = 0x0018;
        svc.uuid.u16.u.type = BLE_UUID_TYPE_16;
        svc.uuid.u16.value = 0x18F0;
        err.status = 0;
        cb(conn_handle, &err, &svc, arg);
    }
    err.status = BLE_HS_EDONE;
    cb(conn_handle, &err, nullptr, arg);
    return 0;
}

int ble_gattc_disc_all_chrs(uint16_t conn_handle, uint16_t start_handle, uint16_t end_handle,
                            int (*cb)(uint16_t, const ble_gatt_error*, const ble_gatt_chr*, void*),
                            void* arg) {
    check(!in_critical, "ble_gattc_disc_all_chrs inside lock");
    if (start_handle == 0x0030 && end_handle == 0x0034) {
        ble_gatt_error err{};
        if (phone_has_chr_2a2b) {
            ble_gatt_chr cts{};
            cts.def_handle = 0x0031;
            cts.val_handle = 0x0032;
            cts.properties = BLE_GATT_CHR_PROP_READ | BLE_GATT_CHR_PROP_NOTIFY;
            cts.uuid.u16.u.type = BLE_UUID_TYPE_16;
            cts.uuid.u16.value = 0x2A2B;
            err.status = 0;
            cb(conn_handle, &err, &cts, arg);
        }
        err.status = BLE_HS_EDONE;
        cb(conn_handle, &err, nullptr, arg);
        return 0;
    }
    if (start_handle == 0x0040 && end_handle == 0x0046) {
        static constexpr uint8_t kAncsNotifSrc[16] = {
            0xbd, 0x1d, 0xa2, 0x99, 0xe6, 0x25, 0x58, 0x8c,
            0xd9, 0x42, 0x01, 0x63, 0x0d, 0x12, 0xbf, 0x9f
        };
        ble_gatt_error err{};
        ble_gatt_chr ns{};
        ns.def_handle = 0x0041;
        ns.val_handle = 0x0042;
        ns.properties = BLE_GATT_CHR_PROP_NOTIFY;
        ns.uuid.u128.u.type = BLE_UUID_TYPE_128;
        std::memcpy(ns.uuid.u128.value, kAncsNotifSrc, sizeof(kAncsNotifSrc));
        err.status = 0;
        cb(conn_handle, &err, &ns, arg);

        // Trailing ANCS Data Source characteristic to verify end-handle tightening to 0x0043.
        ble_gatt_chr ds{};
        ds.def_handle = 0x0044;
        ds.val_handle = 0x0045;
        ds.properties = BLE_GATT_CHR_PROP_NOTIFY;
        ds.uuid.u128.u.type = BLE_UUID_TYPE_128;
        cb(conn_handle, &err, &ds, arg);

        err.status = BLE_HS_EDONE;
        cb(conn_handle, &err, nullptr, arg);
        return 0;
    }
    check(start_handle == 0x0010 && end_handle == 0x0018, "service handle range");
    ble_gatt_error err{};
    if (peer.has_rx_2af0) {
        ble_gatt_chr rx{};
        rx.def_handle = 0x0011;
        rx.val_handle = 0x0012;
        rx.properties = peer.rx_props;
        rx.uuid.u16.u.type = BLE_UUID_TYPE_16;
        rx.uuid.u16.value = 0x2AF0;
        err.status = 0;
        cb(conn_handle, &err, &rx, arg);
    }
    if (peer.has_tx_2af1) {
        ble_gatt_chr tx{};
        tx.def_handle = 0x0014;
        tx.val_handle = 0x0015;
        tx.properties = peer.tx_props;
        tx.uuid.u16.u.type = BLE_UUID_TYPE_16;
        tx.uuid.u16.value = 0x2AF1;
        err.status = 0;
        cb(conn_handle, &err, &tx, arg);
    }
    err.status = BLE_HS_EDONE;
    cb(conn_handle, &err, nullptr, arg);
    return 0;
}

int ble_gattc_disc_all_dscs(uint16_t conn_handle, uint16_t start_val_handle, uint16_t end_handle,
                            int (*cb)(uint16_t, const ble_gatt_error*, uint16_t, const ble_gatt_dsc*, void*),
                            void* arg) {
    check(!in_critical, "ble_gattc_disc_all_dscs inside lock");
    if (start_val_handle == 0x0032 && end_handle == 0x0034) {
        ble_gatt_error err{};
        ble_gatt_dsc dsc{};
        dsc.handle = 0x0033;
        dsc.uuid.u16.u.type = BLE_UUID_TYPE_16;
        dsc.uuid.u16.value = BLE_GATT_DSC_CLT_CFG_UUID16;
        err.status = 0;
        cb(conn_handle, &err, start_val_handle, &dsc, arg);
        err.status = BLE_HS_EDONE;
        cb(conn_handle, &err, start_val_handle, nullptr, arg);
        return 0;
    }
    if (start_val_handle == 0x0042 && end_handle == 0x0043) {
        ble_gatt_error err{};
        ble_gatt_dsc dsc{};
        dsc.handle = 0x0043;
        dsc.uuid.u16.u.type = BLE_UUID_TYPE_16;
        dsc.uuid.u16.value = BLE_GATT_DSC_CLT_CFG_UUID16;
        err.status = 0;
        cb(conn_handle, &err, start_val_handle, &dsc, arg);
        err.status = BLE_HS_EDONE;
        cb(conn_handle, &err, start_val_handle, nullptr, arg);
        return 0;
    }
    check(start_val_handle == 0x0012 && end_handle == 0x0013, "RX descriptor range tightened before TX");
    ble_gatt_error err{};
    if (peer.has_cccd_2902) {
        ble_gatt_dsc dsc{};
        dsc.handle = 0x0013;
        dsc.uuid.u16.u.type = BLE_UUID_TYPE_16;
        dsc.uuid.u16.value = BLE_GATT_DSC_CLT_CFG_UUID16;
        err.status = 0;
        cb(conn_handle, &err, start_val_handle, &dsc, arg);
    }
    err.status = BLE_HS_EDONE;
    cb(conn_handle, &err, start_val_handle, nullptr, arg);
    return 0;
}

int ble_gattc_write_flat(uint16_t conn_handle, uint16_t attr_handle,
                         const void* data, uint16_t data_len,
                         int (*cb)(uint16_t, const ble_gatt_error*, ble_gatt_attr*, void*),
                         void* arg) {
    check(!in_critical, "ble_gattc_write_flat inside lock");
    ble_gatt_error err{};
    ble_gatt_attr attr{attr_handle};
    if (attr_handle == 0x0013) {
        const auto* bytes = static_cast<const uint8_t*>(data);
        check(data_len == 2 && bytes[0] == 0x01 && bytes[1] == 0x00, "CCCD notify enable payload");
        err.status = peer.cccd_fail ? 5 : 0;
        if (cb) cb(conn_handle, &err, &attr, arg);
        return 0;
    }
    if (attr_handle == 0x0033 || attr_handle == 0x0043) {
        const auto* bytes = static_cast<const uint8_t*>(data);
        check(data_len == 2 && bytes[0] == 0x01 && bytes[1] == 0x00, "Phone CCCD notify enable payload");
        if (attr_handle == 0x0033) ++phone_cts_cccd_writes;
        else ++phone_ancs_cccd_writes;
        err.status = 0;
        if (cb) cb(conn_handle, &err, &attr, arg);
        return 0;
    }
    check(attr_handle == 0x0015, "TX handle 0x2AF1");
    ++write_with_rsp_count;
    err.status = 0;
    if (cb) cb(conn_handle, &err, &attr, arg);
    respond_to_elm(conn_handle, std::string(static_cast<const char*>(data), data_len));
    return 0;
}

int ble_gattc_write_no_rsp_flat(uint16_t conn_handle, uint16_t attr_handle,
                                const void* data, uint16_t data_len) {
    check(!in_critical, "ble_gattc_write_no_rsp_flat inside lock");
    check(attr_handle == 0x0015, "TX no-rsp handle 0x2AF1");
    ++write_no_rsp_count;
    respond_to_elm(conn_handle, std::string(static_cast<const char*>(data), data_len));
    return 0;
}

static void emit_connect_ok(uint16_t handle) {
    active_conn = handle;
    ble_gap_event ev{};
    ev.type = BLE_GAP_EVENT_CONNECT;
    ev.connect.status = 0;
    ev.connect.conn_handle = handle;
    gap_cb(&ev, gap_arg);
}

int main() {
    check(brvd_ble_start() && ble_hs_cfg.sync_cb, "G7 init BLE host");
    ble_hs_cfg.sync_cb();
    emit_scan_complete(0);

    SimulatedTransport sim;
    Manager manager(brvd_ble_discovery(), brvd_ble_gatt_transport(), sim);
    check(!manager.active_link_simulated(), "live mode uses GattTransport");

    char detail[96]{};

    // G7-R01: Full Honda BR-V IOS-Vlink happy path (BLE_ADDR_RANDOM, 20B chunks, 3-ECU 0100, ATDPN=A7).
    peer = PeerProfile{};
    tx_log.clear();
    last_elm_pass_log.clear();
    manager.select(vgate_device());
    manager.connect(1000);
    check(manager.state() == Link::Connecting, "G7-R01 connecting state");
    manager.link_detail(detail, sizeof(detail));
    check(std::strcmp(detail, "Connecting BLE...") == 0, "G7-R01 initial connecting detail");
    drain_events();
    const uint8_t expected_mac[6] = {0x06, 0x56, 0x8D, 0x2F, 0xE0, 0xD2};
    check(last_connect_addr.type == 1 && std::memcmp(last_connect_addr.val, expected_mac, 6) == 0,
          "G7-R01 exact BLE_ADDR_RANDOM and MAC");
    emit_connect_ok(1);
    manager.tick(1200);
    check(manager.state() == Link::Connected, "G7-R01 reached Connected");
    const std::vector<std::string> expected_cmds = {
        "ATZ\r", "ATE0\r", "ATL0\r", "ATS0\r", "ATH1\r", "ATSP0\r", "ATST32\r", "0100\r", "ATDPN\r"
    };
    check(tx_log == expected_cmds, "G7-R01 exact read-only ATH1 command sequence");
    check(last_elm_pass_log.find("ecu=ONLINE") != std::string::npos &&
          last_elm_pass_log.find("header=0x18daf110") != std::string::npos &&
          last_elm_pass_log.find("proto=A7") != std::string::npos &&
          last_elm_pass_log.find("pids00=0xb63ca813") != std::string::npos &&
          last_elm_pass_log.find("mtu=185") != std::string::npos,
          "G7-R01 Honda BR-V ECM header, protocol, bitmap, and MTU recorded");
    manager.link_detail(detail, sizeof(detail));
    check(std::string(detail) == "ELM327 v2.3 | 18DAF110 | A7 | MTU 185 tx08",
          "G7-R01 concise on-screen summary matches Honda BR-V capture");
    check(write_with_rsp_count == 9 && write_no_rsp_count == 0, "G7-R01 used write-with-response");

    // G7-R08: Spontaneous peer disconnect (Vgate auto-sleep) while Connected updates Manager cleanly.
    emit_disconnect(1, 0x08);
    manager.tick(1300);
    check(manager.state() == Link::Disconnected, "G7-R08 spontaneous disconnect visible to UI");
    manager.link_detail(detail, sizeof(detail));
    check(std::string(detail) == "Peer disconnected (8)", "G7-R08 disconnect reason surfaced");

    // G7-R02: Ignition-OFF / bench mode (0100 -> UNABLE TO CONNECT) completes adapter-ready without ATDPN.
    peer = PeerProfile{};
    peer.ecu_offline = true;
    tx_log.clear();
    last_elm_pass_log.clear();
    manager.connect(2000);
    drain_events();
    emit_connect_ok(2);
    manager.tick(2200);
    check(manager.state() == Link::Connected &&
          tx_log.size() == 8 && tx_log.back() == "0100\r" &&
          last_elm_pass_log.find("ecu=OFFLINE") != std::string::npos,
          "G7-R02 adapter ready with ECU offline");
    manager.link_detail(detail, sizeof(detail));
    check(std::string(detail) == "ELM327 v2.3 | ECU OFFLINE | MTU 185 tx08",
          "G7-R02 ECU OFFLINE summary surfaced");
    manager.disconnect();
    drain_events();
    check(manager.state() == Link::Disconnected, "G7-R02 clean user disconnect");
    manager.link_detail(detail, sizeof(detail));
    check(detail[0] == '\0', "G7-R02 user disconnect clears detail");

    // G7-R03: Missing 0x18F0 service fails and terminates cleanly.
    peer = PeerProfile{};
    peer.has_svc_18f0 = false;
    const unsigned terms_before = terminates;
    manager.connect(3000);
    drain_events();
    emit_connect_ok(3);
    manager.tick(3100);
    check(manager.state() == Link::Failed && terminates == terms_before + 1,
          "G7-R03 missing 0x18F0 fails cleanly");
    manager.link_detail(detail, sizeof(detail));
    check(std::string(detail) == "ERR: 0x18F0 missing (MTU 185)", "G7-R03 missing 0x18F0 detail surfaced");

    // G7-R04: Missing 0x2902 CCCD fails cleanly.
    peer = PeerProfile{};
    peer.has_cccd_2902 = false;
    manager.connect(4000);
    drain_events();
    emit_connect_ok(4);
    manager.tick(4100);
    check(manager.state() == Link::Failed, "G7-R04 missing CCCD fails cleanly");
    manager.link_detail(detail, sizeof(detail));
    check(std::string(detail) == "ERR: CCCD 0x2902 missing", "G7-R04 missing CCCD detail surfaced");

    // G7-R05: Invalid ATZ banner fails cleanly.
    peer = PeerProfile{};
    peer.atz_invalid = true;
    manager.connect(5000);
    drain_events();
    emit_connect_ok(5);
    manager.tick(5100);
    check(manager.state() == Link::Failed, "G7-R05 non-ELM327 ATZ rejected");
    manager.link_detail(detail, sizeof(detail));
    check(std::string(detail) == "ERR: ELM step 0 (?)", "G7-R05 ATZ step error and reply surfaced");

    // G7-R06 & G7-R07: WRITE_NO_RSP-only adapter + MTU exchange failure fallback to 23 bytes.
    peer = PeerProfile{};
    peer.tx_props = BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    peer.mtu_fail = true;
    write_no_rsp_count = 0;
    last_elm_pass_log.clear();
    manager.connect(6000);
    drain_events();
    emit_connect_ok(6);
    manager.tick(6100);
    check(manager.state() == Link::Connected && write_no_rsp_count == 9 &&
          last_elm_pass_log.find("mtu=23") != std::string::npos,
          "G7-R06/R07 write-no-rsp and MTU=23 fallback");
    manager.link_detail(detail, sizeof(detail));
    check(std::string(detail) == "ELM327 v2.3 | 18DAF110 | A7 | MTU 23 tx04",
          "G7-R06/R07 MTU 23 and tx04 surfaced");
    manager.disconnect();
    drain_events();

    // G7-R09: Per-step ELM327 timeout (silent ATZ >= 2500 ms) times out and terminates.
    peer = PeerProfile{};
    peer.silent_on_atz = true;
    manager.connect(10000);
    drain_events();
    emit_connect_ok(7);
    manager.tick(10100);
    check(manager.state() == Link::Connecting, "G7-R09 still waiting before 2500ms");
    manager.tick(12599);
    check(manager.state() == Link::Connecting, "G7-R09 waiting at 2499ms");
    manager.tick(12600);
    drain_events();
    check(manager.state() == Link::TimedOut, "G7-R09 ELM ATZ step timeout");
    manager.link_detail(detail, sizeof(detail));
    check(std::string(detail) == "ERR: Timeout ELM step 0 (0B)", "G7-R09 ELM timeout step and rx bytes surfaced");

    // G7-R09b: 0100 after ATSP0 allows up to 10000 ms for SEARCHING... and reports rx byte count on timeout.
    peer = PeerProfile{};
    peer.slow_searching_0100 = true;
    manager.connect(15000);
    drain_events();
    emit_connect_ok(8);
    manager.tick(15100);
    manager.tick(19500);
    check(manager.state() == Link::Connecting, "G7-R09b 0100 still searching past old 3500ms limit");
    manager.tick(25099);
    check(manager.state() == Link::Connecting, "G7-R09b 0100 waiting at 9999ms");
    manager.tick(25100);
    drain_events();
    check(manager.state() == Link::TimedOut, "G7-R09b 0100 times out at 10000ms");
    manager.link_detail(detail, sizeof(detail));
    check(std::string(detail) == "ERR: Timeout ELM step 7 (13B)",
          "G7-R09b 0100 timeout reports 13B SEARCHING... rx count");

    // G7-R10: Cancel during Connecting calls ble_gap_conn_cancel; Simulator isolation stays intact.
    peer = PeerProfile{};
    const unsigned cancels_before = conn_cancels;
    manager.connect(30000);
    drain_events();
    manager.disconnect();
    drain_events();
    check(conn_cancels == cancels_before + 1 && manager.state() == Link::Disconnected,
          "G7-R10 cancel during connecting");

    // Switch to Use simulator mode and verify SimulatedTransport works independently.
    manager.switch_source();
    check(manager.simulated() && manager.active_link_simulated(), "G7-R10 switched to simulator");
    manager.scan(31000);
    manager.tick(31600);
    const auto sim_page = manager.page(0);
    check(sim_page.count == 4, "G7-R10 simulator fixtures");
    manager.select(sim_page.rows[0]);
    manager.connect(32000);
    manager.tick(32650);
    check(manager.state() == Link::Connected, "G7-R10 simulator connects");
    manager.link_detail(detail, sizeof(detail));
    check(detail[0] == '\0', "G7-R10 simulator keeps empty link_detail");
    manager.disconnect();

    // G7-R11: P2.6B Live BleObdTransport allowlist enforcement + Honda BR-V LivePoller (0167 coolant).
    manager.switch_source();
    check(!manager.simulated() && !manager.active_link_simulated(), "G7-R11 back to live mode");
    peer = PeerProfile{};
    tx_log.clear();
    manager.select(vgate_device());
    manager.connect(40000);
    drain_events();
    emit_connect_ok(9);
    manager.tick(40100);
    check(manager.state() == Link::Connected && brvd_ble_obd_transport().connected(),
          "G7-R11 GATT + BleObdTransport ready");

    // Verify strict read-only allowlist enforcement at BleObdTransport::submit boundary.
    {
        std::uint64_t bad_id = 777;
        check(brvd_ble_obd_transport().submit("04", bad_id) == brvd::Status::InvalidRequest && bad_id == 777,
              "G7-R11 reject DTC clear 04");
        check(brvd_ble_obd_transport().submit("ATZ", bad_id) == brvd::Status::InvalidRequest && bad_id == 777,
              "G7-R11 reject arbitrary AT command");
        check(brvd_ble_obd_transport().submit("0903", bad_id) == brvd::Status::InvalidRequest && bad_id == 777,
              "G7-R11 reject non-allowlisted Mode 09 PID 03");
    }

    brvd::FakeClock clock;
    clock.advance(40100);
    LivePoller poller(clock, brvd_ble_obd_transport());
    const auto elm_info = brvd_ble_elm_info();
    check(elm_info.ecu_online && elm_info.ecu_header == 0x18DAF110u && elm_info.supported_pids == 0xB63CA813u,
          "G7-R11 ElmInitInfo exported cleanly");

    // Activate poller and complete 5 live Honda BR-V PIDs (010D, 010C, 0111, 0167, 0142).
    tx_log.clear();
    check(poller.step(true, elm_info), "G7-R11 poller activates");
    check(poller.active() && poller.ecu_online() && poller.coolant_pid() == 0x67,
          "G7-R11 selects 0167 when 0100 bit 5 is 0");
    for (int i = 0; i < 5; ++i) {
        poller.step(true, elm_info);
        drain_events();
        clock.advance(30);
        check(poller.step(true, elm_info), "G7-R11 completes one live PID");
        clock.advance(25);
    }
    const std::vector<std::string> expected_live_cmds = {"010D\r", "010C\r", "0111\r", "0167\r", "0142\r"};
    check(tx_log == expected_live_cmds, "G7-R11 polled exact 5 Honda BR-V PIDs with 0167");
    const auto snap = poller.snapshot();
    check(snap.source == brvd::Source::Live && snap.connection == brvd::Connection::Connected,
          "G7-R11 Snapshot marks Source::Live Connected");
    check(snap.signals[0].validity == brvd::Validity::Valid && snap.signals[0].value == 0.0,
          "G7-R11 live Speed 0 km/h");
    check(snap.signals[1].validity == brvd::Validity::Valid && snap.signals[1].value == 762.0,
          "G7-R11 live RPM 762 from ECM 18DAF110");
    check(snap.signals[2].validity == brvd::Validity::Valid && snap.signals[2].value == 85.0,
          "G7-R11 live Coolant 85 C from PID 0167");
    check(snap.signals[3].validity == brvd::Validity::Valid &&
          std::abs(snap.signals[3].value - (100.0 * 0x28 / 255.0)) < 1e-6,
          "G7-R11 live Throttle 15.69%");
    check(snap.signals[4].validity == brvd::Validity::Valid &&
          std::abs(snap.signals[4].value - 14.385) < 1e-9,
          "G7-R11 live ECU Voltage 14.385 V from ECM 18DAF110");

    // G7-R16: UX5 extended poller. After the first core cycle it reads support bitmaps (only while the
    // previous bitmap advertises another range), the VIN once, then Fast/Slow PIDs between core cycles.
    {
        const std::size_t base = tx_log.size();
        std::vector<brvd::Millis> core_stamps;
        for (int i = 0; i < 120; ++i) {
            const std::size_t before = tx_log.size();
            poller.step(true, elm_info);
            drain_events();
            if (tx_log.size() > before && tx_log.back() == "010D\r") core_stamps.push_back(clock.now());
            clock.advance(30);
            poller.step(true, elm_info);
            clock.advance(25);
        }
        const std::vector<std::string> expected_discovery = {"0120\r", "0140\r", "0160\r", "0180\r", "0902\r", "03\r"};
        check(tx_log.size() > base + 6 &&
              std::vector<std::string>(tx_log.begin() + base, tx_log.begin() + base + 6) == expected_discovery,
              "G7-R16 discovery 0120..0180, VIN, then stored DTCs (03) follow the first core cycle");
        check(std::count(tx_log.begin() + base, tx_log.end(), "0902\r") == 1, "G7-R16 VIN read exactly once");
        check(std::count(tx_log.begin() + base, tx_log.end(), "03\r") == 1, "G7-R16 Mode 03 read once inside the 60 s period");
        check(std::count(tx_log.begin() + base, tx_log.end(), "04\r") == 0, "G7-R16 Mode 04 (clear) is never sent");
        check(std::count(tx_log.begin() + base, tx_log.end(), "0100\r") == 0, "G7-R16 no 0100 re-probe while online");
        bool all_allowed = true;
        for (std::size_t i = base; i < tx_log.size(); ++i) {
            const std::string& cmd = tx_log[i];
            all_allowed = all_allowed && cmd.back() == '\r' &&
                          (cmd == "03\r" ? brvd::parse_request("03").has_value() :
                           cmd.size() == 5 && brvd::parse_request(std::string_view(cmd.data(), 4)).has_value());
        }
        check(all_allowed, "G7-R16 every poller request is inside the read-only allowlist");
        check(std::count(tx_log.begin() + base, tx_log.end(), "0104\r") >= 1, "G7-R16 extended PID 0104 polled");
        check(std::count(tx_log.begin() + base, tx_log.end(), "0105\r") == 0, "G7-R16 unsupported 0105 never requested");
        check(core_stamps.size() >= 5, "G7-R16 core cycle keeps running");
        brvd::Millis worst_gap = 0;
        for (std::size_t i = 1; i < core_stamps.size(); ++i) worst_gap = std::max(worst_gap, core_stamps[i] - core_stamps[i - 1]);
        check(worst_gap > 0 && worst_gap < 2000, "G7-R16 core PIDs refreshed inside the 2000 ms freshness window");
        const auto ext = poller.snapshot();
        check(poller.ecu_online() && poller.discovery_done() && poller.extended_pid_count() > 0,
              "G7-R16 ECU stays online; discovery complete; extended list built");
        check(poller.support_bitmap(0) == 0xB63CA813u && ext.support[1] == 0x901DA001u && ext.support[2] == 0x72C08C01u &&
              ext.support[3] == 0x07100001u && poller.support_bitmap(4) == 0x00000002u, "G7-R16 support bitmaps recorded");
        check(ext.vin.validity == brvd::Validity::Valid && std::string(ext.vin.text.data()) == "ZSAMPLE0000000001",
              "G7-R16 VIN (synthetic sample) read once through ISO-TP");
        const auto& load = ext.channels[static_cast<std::size_t>(brvd::Ch::EngineLoad)];
        check(ext.dtc.validity == brvd::Validity::Valid && ext.dtc.report.reported == 2 && ext.dtc.report.count == 2 &&
              std::string(ext.dtc.report.codes[0].data()) == "P0133" && std::string(ext.dtc.report.codes[1].data()) == "P0301",
              "G7-R16 stored DTCs P0133 and P0301 decoded through the poller");
        check(load.validity == brvd::Validity::Valid && std::abs(load.value - 62.0 * 100.0 / 255.0) < 1e-6,
              "G7-R16 extended engine load decoded (0x3E)");
    }

    // G7-R12: Ignition-OFF NO DATA backoff (2000ms), ECU recovery, and BLE disconnect to Unavailable (--).
    peer.ecu_offline = true;
    for (int i = 0; i < 40 && poller.ecu_online(); ++i) {
        poller.step(true, elm_info);
        drain_events();
        clock.advance(30);
        poller.step(true, elm_info);
        clock.advance(60);
    }
    check(!poller.ecu_online(), "G7-R12 marks ECU offline after 3 consecutive NO DATA");
    const std::size_t tx_before_backoff = tx_log.size();
    clock.advance(1500);
    poller.step(true, elm_info);
    drain_events();
    check(tx_log.size() == tx_before_backoff, "G7-R12 respects 2000ms backoff while ECU offline");

    // Ignition back ON: 0100 probe recovers ECU online after 2000ms backoff.
    peer.ecu_offline = false;
    clock.advance(600);
    poller.step(true, elm_info);
    drain_events();
    clock.advance(30);
    check(poller.step(true, elm_info), "G7-R12 0100 probe completes");
    check(tx_log.back() == "0100\r" && poller.ecu_online() && poller.coolant_pid() == 0x67,
          "G7-R12 ECU recovered online with 0167");

    // Spontaneous BLE disconnect clears BleObdTransport and transitions all Drive Focus signals to Unavailable.
    emit_disconnect(9, 0x08);
    check(!brvd_ble_obd_transport().connected(), "G7-R12 BleObdTransport disconnects immediately");
    check(poller.step(false, brvd::bluetooth::ElmInitInfo{}), "G7-R12 poller handles disconnect");
    const auto disconnected_snap = poller.snapshot();
    check(disconnected_snap.source == brvd::Source::Live &&
          disconnected_snap.connection == brvd::Connection::Disconnected,
          "G7-R12 stays Source::Live Disconnected (no fake simulator reversion)");
    for (std::size_t i = 0; i < 5; ++i) {
        check(disconnected_snap.signals[i].validity == brvd::Validity::Unavailable,
              "G7-R12 all signals Unavailable on BLE disconnect");
    }

    // G7-R13: P2.7A NVS save on live connect + cold-boot direct auto-connect (cancels boot scan).
    test_nvs_reset();
    check(brvd_ble_init_nvs(), "G7-R13 NVS init");
    {
        Manager saved_mgr(brvd_ble_discovery(), brvd_ble_gatt_transport(), sim, &brvd_ble_peer_store());
        check(!saved_mgr.has_saved_peer(), "G7-R13 starts with empty NVS");
        peer = PeerProfile{};
        saved_mgr.select(vgate_device());
        saved_mgr.connect(45000);
        drain_events();
        emit_connect_ok(10);
        saved_mgr.tick(45100);
        check(saved_mgr.state() == Link::Connected && saved_mgr.has_saved_peer(),
              "G7-R13 saved IOS-Vlink to NVS on live connect");
        check(std::strcmp(saved_mgr.saved().address, "D2:E0:2F:8D:56:06") == 0 &&
              saved_mgr.saved().address_type == 1 &&
              std::strcmp(saved_mgr.saved().name, "IOS-Vlink") == 0,
              "G7-R13 persisted exact MAC, type, and name");
        saved_mgr.disconnect();
        drain_events();
    }

    // Simulate cold boot: NimBLE sync starts scan, fresh Manager loads NVS and auto-connects immediately.
    ble_hs_cfg.sync_cb();
    {
        const unsigned cancels_before_boot = scan_cancels;
        Manager boot_mgr(brvd_ble_discovery(), brvd_ble_gatt_transport(), sim, &brvd_ble_peer_store());
        check(boot_mgr.has_saved_peer() && boot_mgr.auto_reconnect_active(),
              "G7-R13 fresh boot loads saved peer and enables auto-reconnect");
        check(std::strcmp(boot_mgr.peer().name, "IOS-Vlink") == 0,
              "G7-R13 saved peer pre-selected on boot");
        boot_mgr.tick(50000);
        check(boot_mgr.state() == Link::Connecting, "G7-R13 auto-connect starts immediately without waiting 15s scan");
        drain_events();
        check(scan_cancels == cancels_before_boot + 1, "G7-R13 direct connect cancelled active boot scan");
        emit_connect_ok(11);
        boot_mgr.tick(50100);
        check(boot_mgr.state() == Link::Connected, "G7-R13 cold-boot auto-connect reached Connected");

        // G7-R14: Spontaneous disconnect triggers 5s first backoff, then 10s steady backoff, then auto-recovers.
        emit_disconnect(11, 0x08);
        boot_mgr.tick(51000);
        check(boot_mgr.state() == Link::Disconnected && boot_mgr.auto_reconnect_active(),
              "G7-R14 spontaneous disconnect keeps auto-reconnect active");
        boot_mgr.tick(55999);
        check(boot_mgr.state() == Link::Disconnected, "G7-R14 waits full 5000ms before first retry");
        boot_mgr.tick(56000);
        check(boot_mgr.state() == Link::Connecting, "G7-R14 first retry starts at +5000ms");
        drain_events();
        {
            ble_gap_event fail_ev{};
            fail_ev.type = BLE_GAP_EVENT_CONNECT;
            fail_ev.connect.status = 13;
            fail_ev.connect.conn_handle = BLE_HS_CONN_HANDLE_NONE;
            gap_cb(&fail_ev, gap_arg);
        }
        boot_mgr.tick(56200);
        check(boot_mgr.state() == Link::Failed, "G7-R14 failed retry recorded");
        boot_mgr.tick(66199);
        check(boot_mgr.state() == Link::Failed, "G7-R14 waits full 10000ms before steady retry");
        boot_mgr.tick(66200);
        check(boot_mgr.state() == Link::Connecting, "G7-R14 steady retry starts at +10000ms");
        drain_events();
        emit_connect_ok(12);
        boot_mgr.tick(66300);
        check(boot_mgr.state() == Link::Connected, "G7-R14 auto-reconnect recovered cleanly");

        // G7-R15: Manual disconnect pauses auto-reconnect; forget_saved clears NVS; corrupt NVS rejected.
        boot_mgr.disconnect();
        drain_events();
        check(!boot_mgr.auto_reconnect_active(), "G7-R15 manual disconnect pauses auto-reconnect");
        boot_mgr.tick(90000);
        check(boot_mgr.state() == Link::Disconnected, "G7-R15 stays disconnected after manual disconnect");
        boot_mgr.forget_saved();
        check(!boot_mgr.has_saved_peer(), "G7-R15 forget_saved clears active saved peer");
    }
    {
        Manager after_forget(brvd_ble_discovery(), brvd_ble_gatt_transport(), sim, &brvd_ble_peer_store());
        check(!after_forget.has_saved_peer(), "G7-R15 NVS remains empty after forget_saved");
    }
    {
        test_nvs_blob[0] = 0xFF;
        test_nvs_len = 16;
        test_nvs_present = true;
        Manager corrupt_mgr(brvd_ble_discovery(), brvd_ble_gatt_transport(), sim, &brvd_ble_peer_store());
        check(!corrupt_mgr.has_saved_peer(), "G7-R15 corrupted NVS blob safely rejected");
        test_nvs_reset();
    }

    // G7-R16: Pure BLE CTS (0x2A2B) 10-byte parser & ICT formatter validation.
    {
        std::int64_t utc_sec = 0;
        const uint8_t valid_cts[10] = {0xEA, 0x07, 12, 18, 9, 35, 42, 5, 0, 1}; // 2026-12-18 09:35:42 ICT
        check(brvd_ble_parse_cts_time(valid_cts, sizeof(valid_cts), utc_sec), "G7-R16 valid 10-byte CTS accepted");
        char formatted[24]{};
        brvd_ble_format_ict_time(utc_sec, formatted, sizeof(formatted));
        check(std::strcmp(formatted, "2026-12-18 09:35") == 0, "G7-R16 round-trip ICT formatting exact");

        const uint8_t leap_ok[10] = {0xEC, 0x07, 2, 29, 0, 5, 0, 2, 0, 0}; // 2028-02-29 00:05:00
        check(brvd_ble_parse_cts_time(leap_ok, sizeof(leap_ok), utc_sec), "G7-R16 leap day 2028-02-29 accepted");
        const uint8_t leap_bad[10] = {0xEA, 0x07, 2, 29, 12, 0, 0, 0, 0, 0}; // 2026-02-29 invalid
        check(!brvd_ble_parse_cts_time(leap_bad, sizeof(leap_bad), utc_sec), "G7-R16 non-leap Feb 29 rejected");
        const uint8_t old_year[10] = {0xE8, 0x07, 12, 31, 23, 59, 0, 0, 0, 0}; // 2024 rejected
        check(!brvd_ble_parse_cts_time(old_year, sizeof(old_year), utc_sec), "G7-R16 pre-2025 year rejected");
        check(!brvd_ble_parse_cts_time(valid_cts, 6, utc_sec), "G7-R16 truncated <7 byte payload rejected");
    }

    // Hook ble_gattc_read to return the 10-byte iOS CTS 0x2A2B characteristic payload.
    test_gattc_read_hook = [](uint16_t conn_handle, uint16_t attr_handle,
                              int (*cb)(uint16_t, const ble_gatt_error*, ble_gatt_attr*, void*), void* arg) -> int {
        check(!in_critical, "ble_gattc_read inside lock");
        check(attr_handle == 0x0032, "expected CTS 0x2A2B val_handle");
        os_mbuf mbuf{phone_cts_payload, sizeof(phone_cts_payload)};
        ble_gatt_attr attr{};
        attr.handle = attr_handle;
        attr.om = &mbuf;
        ble_gatt_error err{};
        err.status = 0;
        cb(conn_handle, &err, &attr, arg);
        return 0;
    };

    // G7-R17: Manual iPhone Pairing (60s window) -> SMP ENC_CHANGE -> CTS 0x1805/0x2A2B read ->
    // immediate phone disconnect & adv stop -> automatic handoff to saved Vgate (IOS-Vlink).
    test_nvs_reset();
    test_bonded_peer_count = 0;
    test_ble_system_epoch_sec = 0;
    test_ble_now_us = 100000LL * 1000LL;
    check(brvd_ble_peer_store().save(vgate_device()), "G7-R17 save Vgate peer");
    ble_hs_cfg.sync_cb();
    {
        Manager mgr(brvd_ble_discovery(), brvd_ble_gatt_transport(), sim, &brvd_ble_peer_store());
        check(!brvd_ble_phone_time_status().bonded && !brvd_ble_phone_time_status().active,
              "G7-R17 starts with no bonded phone");

        mgr.disconnect();
        drain_events();
        check(brvd_ble_start_phone_sync(true), "G7-R17 start manual 60s phone pairing");
        drain_events();
        check(test_adv_active && test_last_adv_duration_ms == 60000, "G7-R17 advertising started for 60000ms");
        check(test_last_adv_uuid16 == 0x1811 && test_last_sol_uuid16 == 0x1805 && test_last_sol_num_128 == 1 &&
              std::strcmp(test_last_rsp_name, "BRVD") == 0,
              "G7-R17 advertises ANS 0x1811 + CTS 0x1805 solicitation + ANCS solicitation + BRVD name");

        // Simulate iPhone connecting as Central to BRVD Peripheral (conn_handle = 41), then SMP encryption passing.
        phone_active_conn = 41;
        test_adv_active = false; // controller stops adv upon connection
        {
            ble_gap_event cev{};
            cev.type = BLE_GAP_EVENT_CONNECT;
            cev.connect.status = 0;
            cev.connect.conn_handle = 41;
            test_phone_gap_cb(&cev, test_phone_gap_arg);
        }
        check(brvd_ble_phone_time_status().state == brvd::bluetooth::PhoneSync::ReadingTime,
              "G7-R17 enters ReadingTime on phone connect");
        {
            test_bonded_peer_count = 1;
            ble_gap_event eev{};
            eev.type = BLE_GAP_EVENT_ENC_CHANGE;
            eev.enc_change.status = 0;
            eev.enc_change.conn_handle = 41;
            test_phone_gap_cb(&eev, test_phone_gap_arg);
        }

        // Reading 0x2A2B immediately set system clock, stopped adv, terminated phone_active_conn, and handed off!
        const auto st = brvd_ble_phone_time_status();
        check(!st.active && st.state == brvd::bluetooth::PhoneSync::Synced && st.bonded && st.time_synced,
              "G7-R17 phone sync completed, bonded, and inactive after immediate disconnect");
        check(phone_active_conn == BLE_HS_CONN_HANDLE_NONE && !test_adv_active,
              "G7-R17 iPhone link disconnected and advertising off");
        check(std::strcmp(st.time_text, "2026-12-18 09:35") == 0,
              "G7-R17 system clock updated to exact iPhone CTS time");
        check(brvd_ble_discovery().read(0).radio == Radio::Ready,
              "G7-R17 BLE radio immediately Ready for Vgate handoff");

        // Handoff to saved Vgate peer succeeds immediately!
        mgr.resume_saved_reconnect(102000);
        mgr.tick(102000);
        check(mgr.state() == Link::Connecting, "G7-R17 Vgate connection launched right after phone disconnect");
        drain_events();
        emit_connect_ok(21);
        mgr.tick(102100);
        check(mgr.state() == Link::Connected, "G7-R17 Vgate ELM327 session Connected after phone time sync");
        emit_disconnect(21, 0x13);
        mgr.disconnect();
        drain_events();
    }

    // G7-R18A: Cold boot with bonded iPhone + saved Vgate (clock unverified):
    // Waits for iPhone first (holds off Vgate), reads time at t=2.0s, disconnects iPhone, then opens Vgate!
    test_ble_system_epoch_sec = 0;
    test_ble_now_us = 200000LL * 1000LL;
    phone_cts_payload[4] = 14; // 14:20:10
    phone_cts_payload[5] = 20;
    phone_cts_payload[6] = 10;
    ble_hs_cfg.sync_cb();
    {
        Manager boot_mgr(brvd_ble_discovery(), brvd_ble_gatt_transport(), sim, &brvd_ble_peer_store());
        const auto boot_ps = brvd_ble_phone_time_status();
        check(boot_ps.active && boot_ps.state == brvd::bluetooth::PhoneSync::WaitingBoot &&
              test_adv_active && test_last_adv_duration_ms == 8000,
              "G7-R18A boot enters 8000ms phone time-sync window automatically");
        check(brvd_ble_discovery().read(0).radio == Radio::Starting,
              "G7-R18A radio stays Starting during boot phone sync so Vgate waits");
        boot_mgr.tick(201000);
        check(boot_mgr.state() == Link::Disconnected, "G7-R18A Vgate held off while waiting for iPhone");

        // At t = +2000ms, bonded iPhone auto-connects in background, encrypts, and serves CTS 0x2A2B.
        test_ble_now_us = 202000LL * 1000LL;
        phone_active_conn = 42;
        test_adv_active = false;
        {
            ble_gap_event cev{};
            cev.type = BLE_GAP_EVENT_CONNECT;
            cev.connect.status = 0;
            cev.connect.conn_handle = 42;
            test_phone_gap_cb(&cev, test_phone_gap_arg);

            ble_gap_event eev{};
            eev.type = BLE_GAP_EVENT_ENC_CHANGE;
            eev.enc_change.status = 0;
            eev.enc_change.conn_handle = 42;
            test_phone_gap_cb(&eev, test_phone_gap_arg);
        }
        const auto done_ps = brvd_ble_phone_time_status();
        check(!done_ps.active && done_ps.state == brvd::bluetooth::PhoneSync::Synced &&
              std::strcmp(done_ps.time_text, "2026-12-18 14:20") == 0 &&
              phone_active_conn == BLE_HS_CONN_HANDLE_NONE,
              "G7-R18A boot iPhone time synced and iPhone immediately disconnected at t=2.0s");
        check(brvd_ble_discovery().read(0).radio == Radio::Ready,
              "G7-R18A radio transitions to Ready as soon as iPhone disconnects");

        // On the very next tick, Vgate auto-connects without waiting for the remaining 6 seconds!
        boot_mgr.tick(202050);
        check(boot_mgr.state() == Link::Connecting, "G7-R18A Vgate connects immediately at t=2.05s");
        drain_events();
        emit_connect_ok(22);
        boot_mgr.tick(202150);
        check(boot_mgr.state() == Link::Connected, "G7-R18A Vgate Connected after boot phone handoff");
        emit_disconnect(22, 0x13);
        boot_mgr.disconnect();
        drain_events();
    }

    // G7-R18B: Cold boot with bonded iPhone NOT in range -> waits 8000ms max, stops adv, and connects Vgate!
    test_ble_system_epoch_sec = 0;
    test_ble_now_us = 300000LL * 1000LL;
    ble_hs_cfg.sync_cb();
    {
        Manager absent_mgr(brvd_ble_discovery(), brvd_ble_gatt_transport(), sim, &brvd_ble_peer_store());
        check(brvd_ble_phone_time_status().active && test_adv_active,
              "G7-R18B advertising active at boot");
        test_ble_now_us = 307999LL * 1000LL;
        brvd_ble_phone_sync_tick(307999);
        drain_events();
        absent_mgr.tick(307999);
        check(brvd_ble_phone_time_status().active && absent_mgr.state() == Link::Disconnected,
              "G7-R18B still waiting at 7999ms");

        test_ble_now_us = 308000LL * 1000LL;
        brvd_ble_phone_sync_tick(308000);
        drain_events();
        check(!brvd_ble_phone_time_status().active &&
              brvd_ble_phone_time_status().state == brvd::bluetooth::PhoneSync::TimedOut &&
              !test_adv_active &&
              brvd_ble_discovery().read(0).radio == Radio::Ready,
              "G7-R18B 8000ms timeout stops phone advertising and releases BLE radio");

        absent_mgr.tick(308000);
        check(absent_mgr.state() == Link::Connecting,
              "G7-R18B Vgate auto-connect starts immediately at 8000ms after phone timeout");
        drain_events();
        emit_connect_ok(23);
        absent_mgr.tick(308100);
        check(absent_mgr.state() == Link::Connected, "G7-R18B Vgate Connected after phone absence fallback");
        emit_disconnect(23, 0x13);
        absent_mgr.disconnect();
        drain_events();
    }

    // G7-R19: Unpairing phone clears NimBLE bond + phone_bond NVS key while keeping Vgate peer intact.
    brvd_ble_forget_phone();
    drain_events();
    check(!brvd_ble_phone_time_status().bonded && test_bonded_peer_count == 0 && !test_nvs_phone_bond_present,
          "G7-R19 forget_phone cleared NimBLE bonds and phone_bond NVS flag");
    {
        Device check_vgate{};
        check(brvd_ble_peer_store().load(check_vgate) && std::strcmp(check_vgate.name, "IOS-Vlink") == 0,
              "G7-R19 Vgate saved peer preserved when unpairing phone");
    }
    // Verify G7-R17 and G7-R18A subscribed both CTS 0x2A2B CCCD and ANCS Notification Source CCCD.
    check(phone_cts_cccd_writes == 2 && phone_ancs_cccd_writes == 2,
          "G7-R20 CTS and ANCS CCCD 0x2902 subscribed before disconnecting");

    // G7-R20A/B/C: iOS CTS transient auth retry (0x0105), bonded reconnect Security Request avoidance,
    // 1500ms forgotten-bond security fallback, and clean Vgate disconnect wait before advertising.
    {
        static unsigned sec_init_calls = 0;
        static unsigned transient_auth_failures_left = 0;
        test_security_initiate_hook = [](uint16_t) -> int {
            check(!in_critical, "ble_gap_security_initiate inside lock");
            ++sec_init_calls;
            return 0;
        };
        test_gattc_read_hook = [](uint16_t conn_handle, uint16_t attr_handle,
                                  int (*cb)(uint16_t, const ble_gatt_error*, ble_gatt_attr*, void*), void* arg) -> int {
            check(!in_critical, "ble_gattc_read inside lock");
            check(attr_handle == 0x0032, "expected CTS 0x2A2B val_handle");
            if (transient_auth_failures_left > 0) {
                --transient_auth_failures_left;
                ble_gatt_error err{};
                err.status = 0x0105; // ATT_ERR_INSUFFICIENT_AUTHEN while iOS pairing/ANCS modal completes
                cb(conn_handle, &err, nullptr, arg);
                return 0;
            }
            os_mbuf mbuf{phone_cts_payload, sizeof(phone_cts_payload)};
            ble_gatt_attr attr{};
            attr.handle = attr_handle;
            attr.om = &mbuf;
            ble_gatt_error err{};
            err.status = 0;
            cb(conn_handle, &err, &attr, arg);
            return 0;
        };

        test_nvs_reset();
        test_bonded_peer_count = 0;
        test_ble_system_epoch_sec = 0;
        test_ble_now_us = 400000LL * 1000LL;
        phone_cts_payload[4] = 16; // 16:45:00
        phone_cts_payload[5] = 45;
        phone_cts_payload[6] = 0;
        phone_cts_cccd_writes = 0;
        phone_ancs_cccd_writes = 0;
        check(brvd_ble_peer_store().save(vgate_device()), "G7-R20 save Vgate");
        ble_hs_cfg.sync_cb();

        Manager mgr(brvd_ble_discovery(), brvd_ble_gatt_transport(), sim, &brvd_ble_peer_store());
        mgr.tick(400000);
        drain_events();
        emit_connect_ok(25);
        mgr.tick(400100);
        check(mgr.state() == Link::Connected, "G7-R20C Vgate initially connected");

        // G7-R20C: Tapping PAIR PHONE while Vgate is still terminating defers ble_gap_adv_start until Vgate drops!
        defer_vgate_terminate_disconnect = true;
        check(brvd_ble_start_phone_sync(true), "G7-R20C start manual phone sync while Vgate active");
        drain_events();
        check(!test_adv_active, "G7-R20C phone advertising waits for Vgate BLE_GAP_EVENT_DISCONNECT");
        defer_vgate_terminate_disconnect = false;
        emit_disconnect(25, 0x16);
        check(test_adv_active && test_last_adv_duration_ms == 60000,
              "G7-R20C phone advertising starts immediately when Vgate disconnect completes");

        // G7-R20A: Unbonded first-time pairing calls ble_gap_security_initiate at t=0, survives two transient
        // 0x0105 ATT auth errors without dropping link, retries at +1000ms intervals, and syncs time + CCCDs!
        sec_init_calls = 0;
        transient_auth_failures_left = 2;
        phone_active_conn = 51;
        test_adv_active = false;
        {
            ble_gap_event cev{};
            cev.type = BLE_GAP_EVENT_CONNECT;
            cev.connect.status = 0;
            cev.connect.conn_handle = 51;
            test_phone_gap_cb(&cev, test_phone_gap_arg);
        }
        check(sec_init_calls == 1, "G7-R20A unbonded connect initiates SMP security immediately");
        {
            test_bonded_peer_count = 1;
            ble_gap_event eev{};
            eev.type = BLE_GAP_EVENT_ENC_CHANGE;
            eev.enc_change.status = 0;
            eev.enc_change.conn_handle = 51;
            test_phone_gap_cb(&eev, test_phone_gap_arg);
        }
        // Attempt #1 failed with 0x0105 -> link MUST remain connected and active!
        check(phone_active_conn == 51 && brvd_ble_phone_time_status().active && !brvd_ble_phone_time_status().time_synced,
              "G7-R20A link kept open after transient 0x0105 CTS read error");

        // Advance +1000ms -> Attempt #2 (still 1 transient failure left -> schedules Attempt #3).
        test_ble_now_us = 401100LL * 1000LL;
        brvd_ble_phone_sync_tick(401100);
        drain_events();
        check(phone_active_conn == 51 && transient_auth_failures_left == 0 && brvd_ble_phone_time_status().active,
              "G7-R20A second attempt retried at +1000ms and kept link open");

        // Advance +1000ms -> Attempt #3 succeeds, writes CTS + ANCS CCCDs, and disconnects cleanly!
        test_ble_now_us = 402100LL * 1000LL;
        brvd_ble_phone_sync_tick(402100);
        drain_events();
        const auto synced = brvd_ble_phone_time_status();
        check(!synced.active && synced.state == brvd::bluetooth::PhoneSync::Synced &&
              synced.time_synced && std::strcmp(synced.time_text, "2026-12-18 16:45") == 0 &&
              phone_active_conn == BLE_HS_CONN_HANDLE_NONE &&
              phone_cts_cccd_writes == 1 && phone_ancs_cccd_writes == 1,
              "G7-R20A third attempt synced clock, subscribed CTS+ANCS CCCDs, and disconnected");

        // G7-R20B: Bonded iPhone reconnect does NOT call ble_gap_security_initiate at t=0 (preventing iOS status=13),
        // and falls back to ble_gap_security_initiate at +1500ms if iOS forgot its bond.
        test_ble_system_epoch_sec = 0;
        test_ble_now_us = 500000LL * 1000LL;
        ble_hs_cfg.sync_cb();
        check(brvd_ble_phone_time_status().active && test_adv_active, "G7-R20B boot sync started for bonded iPhone");

        sec_init_calls = 0;
        phone_active_conn = 52;
        test_adv_active = false;
        {
            ble_gap_event cev{};
            cev.type = BLE_GAP_EVENT_CONNECT;
            cev.connect.status = 0;
            cev.connect.conn_handle = 52;
            test_phone_gap_cb(&cev, test_phone_gap_arg);
        }
        check(sec_init_calls == 0, "G7-R20B bonded reconnect avoids immediate Slave Security Request collision");

        // Still 0 at +1499ms; if iOS didn't encrypt (e.g. forgot bond), +1500ms triggers fallback security initiate.
        test_ble_now_us = 501499LL * 1000LL;
        brvd_ble_phone_sync_tick(501499);
        drain_events();
        check(sec_init_calls == 0, "G7-R20B waits full 1500ms for Central LL_START_ENC_REQ");

        test_ble_now_us = 501500LL * 1000LL;
        brvd_ble_phone_sync_tick(501500);
        drain_events();
        check(sec_init_calls == 1, "G7-R20B 1500ms fallback triggers security initiate when unencrypted");

        {
            ble_gap_event eev{};
            eev.type = BLE_GAP_EVENT_ENC_CHANGE;
            eev.enc_change.status = 0;
            eev.enc_change.conn_handle = 52;
            test_phone_gap_cb(&eev, test_phone_gap_arg);
        }
        check(!brvd_ble_phone_time_status().active &&
              brvd_ble_phone_time_status().state == brvd::bluetooth::PhoneSync::Synced &&
              phone_active_conn == BLE_HS_CONN_HANDLE_NONE,
              "G7-R20B completed time sync after security fallback");

        test_security_initiate_hook = nullptr;
        test_nvs_reset();
    }

    std::puts("G7-R01 through G7-R20 BLE GATT, ELM327 ATH1, LivePoller, NVS & iPhone CTS time-sync tests passed");
}
