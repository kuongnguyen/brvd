#include "ble_manager.hpp"
#include "ble_registry_test_platform.hpp"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

using brvd::bluetooth::Radio;
using brvd::bluetooth::page_size;

namespace {
bool in_critical = false;
ble_npl_eventq event_queue{};
int (*discovery_callback)(ble_gap_event*, void*) = nullptr;
void* discovery_arg = nullptr;
unsigned scan_starts = 0;
unsigned completed_devices = 0;
unsigned completed_reports = 0;
unsigned completed_overflows = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL %s\n", message);
        std::exit(EXIT_FAILURE);
    }
}

void advertise(uint8_t id, int8_t rssi, const uint8_t* data = nullptr, uint8_t size = 0) {
    ble_gap_event event{};
    event.type = BLE_GAP_EVENT_DISC;
    event.disc = {{1, {id, 0x89, 0x67, 0x45, 0x23, 0x01}}, rssi, data, size};
    discovery_callback(&event, discovery_arg);
}

void complete_scan(int reason) {
    ble_gap_event event{};
    event.type = BLE_GAP_EVENT_DISC_COMPLETE;
    event.disc_complete.reason = reason;
    discovery_callback(&event, discovery_arg);
}
}  // namespace

void portENTER_CRITICAL(portMUX_TYPE* lock) {
    check(!*lock && !in_critical, "unexpected nested registry lock");
    *lock = in_critical = true;
}

void portEXIT_CRITICAL(portMUX_TYPE* lock) {
    check(*lock && in_critical, "unmatched registry unlock");
    *lock = in_critical = false;
}

void test_ble_log(const char*, const char* format, ...) {
    check(!in_critical, "BLE logging inside the registry lock");
    if (std::strncmp(format, "SCAN_COMPLETE ", sizeof("SCAN_COMPLETE ") - 1) == 0) {
        va_list args;
        va_start(args, format);
        (void)va_arg(args, int);
        completed_devices = va_arg(args, unsigned);
        completed_reports = va_arg(args, unsigned);
        completed_overflows = va_arg(args, unsigned);
        va_end(args);
    }
}

ble_npl_eventq* nimble_port_get_dflt_eventq() { return &event_queue; }

void ble_npl_eventq_put(ble_npl_eventq* queue, ble_npl_event* event) {
    check(!in_critical && !queue->pending, "invalid scan event enqueue");
    queue->pending = event;
}

int ble_gap_disc(uint8_t, int, const ble_gap_disc_params*,
                 int (*callback)(ble_gap_event*, void*), void* arg) {
    check(!in_critical, "NimBLE scan started inside the registry lock");
    discovery_callback = callback;
    discovery_arg = arg;
    ++scan_starts;
    return 0;
}

int main() {
    const auto discovery = brvd_ble_discovery();
    check(brvd_ble_start() && ble_hs_cfg.sync_cb, "initialize BLE host");
    ble_hs_cfg.sync_cb();
    check(scan_starts == 1 && discovery_callback, "start initial discovery");

    advertise(0, -72);
    const auto first = discovery.read(0);
    check(first.count == 1 && first.radio == Radio::Scanning &&
          std::strcmp(first.rows[0].address, "01:23:45:67:89:00") == 0 &&
          first.rows[0].address_type == 1 && !first.rows[0].name[0],
          "G6-R01 first device registration");

    advertise(0, -48);
    const auto duplicate = discovery.read(0);
    check(duplicate.count == 1, "G6-R02 duplicate MAC updates the existing entry");
    check(duplicate.rows[0].rssi == -48 && first.rows[0].rssi == -72,
          "G6-R03 refreshed RSSI and independent snapshot");

    const uint8_t name[] = {5, 0x09, 'B', 'R', 'V', 'D'};
    advertise(0, -60, name, sizeof(name));
    check(std::strcmp(discovery.read(0).rows[0].name, "BRVD") == 0,
          "G6-R04 later advertisement supplies the name");
    advertise(0, -51);
    const auto nameless = discovery.read(0);
    check(std::strcmp(nameless.rows[0].name, "BRVD") == 0 && nameless.rows[0].rssi == -51,
          "G6-R05 nameless advertisement preserves the name and updates RSSI");

    for (unsigned i = 1; i < 128; ++i) {
        advertise(static_cast<uint8_t>(i), -64);
    }
    check(discovery.read(127).count == 128 &&
          std::strcmp(discovery.read(127).rows[0].address, "01:23:45:67:89:7F") == 0,
          "G6-R06 registry holds exactly 128 devices");
    advertise(128, -80);
    check(discovery.read(128).count == 128 && !discovery.read(128).rows[0].address[0] &&
          discovery.read(127).rows[0].rssi == -64 && discovery.read(0).rows[0].rssi == -51,
          "G6-R07 overflow leaves existing entries intact");
    advertise(127, -42);
    check(discovery.read(127).rows[0].rssi == -42, "G6-R07 duplicate still updates at capacity");

    const char* addresses[] = {"01:23:45:67:89:00", "01:23:45:67:89:01",
                               "01:23:45:67:89:02", "01:23:45:67:89:03"};
    static_assert(page_size == 4);
    const auto full = discovery.read(0);
    for (unsigned i = 0; i < page_size; ++i) {
        check(std::strcmp(full.rows[i].address, addresses[i]) == 0, "G6-R08 bounded page order");
    }
    const auto tail = discovery.read(125);
    check(std::strcmp(tail.rows[0].address, "01:23:45:67:89:7D") == 0 &&
          std::strcmp(tail.rows[2].address, "01:23:45:67:89:7F") == 0 && !tail.rows[3].address[0],
          "G6-R08 partial page leaves unused rows empty");
    const auto beyond = discovery.read(std::numeric_limits<unsigned>::max());
    for (const auto& row : beyond.rows) {
        check(!row.address[0], "G6-R08 out-of-range page is empty");
    }

    complete_scan(0);
    check(discovery.read(0).radio == Radio::Ready && completed_devices == 128 &&
          completed_reports == 133 && completed_overflows == 1, "G6-R09 scan completion totals");
    discovery.scan();
    auto* pending = event_queue.pending;
    check(discovery.read(0).radio == Radio::Scanning && pending && scan_starts == 1,
          "G6-R09 rescan is deferred to the host event queue");
    discovery.scan();
    event_queue.pending = nullptr;
    pending->run(pending);
    check(discovery.read(0).count == 0 && scan_starts == 2, "G6-R09 rescan clears the registry");
    advertise(0, -40);
    check(!discovery.read(0).rows[0].name[0], "G6-R09 new scan does not reuse a stale name");
    complete_scan(1);
    check(discovery.read(0).radio == Radio::ScanFailed && completed_devices == 1 &&
          completed_reports == 1 && completed_overflows == 0, "G6-R09 scan failure and counter reset");

    std::puts("G6-R01 through G6-R09 passed");
}
