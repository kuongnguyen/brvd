#include "bluetooth_view.hpp"
#include "runtime.hpp"
#include "view.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace brvd::bluetooth;
namespace {
Radio radio = Radio::Unavailable;
unsigned scans{};
std::uint32_t now = 100;
lv_indev_data_t pointer{};
Page discovery(unsigned first) {
    Page result{};
    result.radio = radio;
    if (radio == Radio::Ready) {
        result.count = 5;
        for (unsigned i = 0; i < page_size && first + i < result.count; ++i) {
            auto& row = result.rows[i];
            std::snprintf(row.address, sizeof(row.address), "02:AA:00:00:00:%02u", first + i);
            row.rssi = -53;
        }
    }
    return result;
}
void request_scan() { ++scans; radio = Radio::Scanning; }
void check(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "FAIL %s\n", message); std::exit(1); }
}
bool contains(lv_obj_t* obj, const char* text) {
    if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return false;
    if (lv_obj_check_type(obj, &lv_label_class) && std::strstr(lv_label_get_text(obj), text)) return true;
    for (unsigned i = 0; i < lv_obj_get_child_count(obj); ++i)
        if (contains(lv_obj_get_child(obj, i), text)) return true;
    return false;
}
void expect(const char* label) { check(contains(lv_screen_active(), label), label); }
}
int main() {
    static brvd::desktop::Host host;
    lv_tick_set_cb([] { return now; });
    auto* home = lv_screen_active();
    brvd::ui::View drive(home);
    SimulatedTransport transport;
    BluetoothView view({discovery, request_scan}, transport);
    view.mount(home);
    auto* input = lv_indev_create();
    lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(input, [](lv_indev_t*, lv_indev_data_t* data) { *data = pointer; });
    auto tap = [&](int x, int y) {
        lv_obj_update_layout(lv_screen_active());
        pointer.point = {x, y};
        pointer.state = LV_INDEV_STATE_PRESSED;
        lv_indev_read(input);
        pointer.state = LV_INDEV_STATE_RELEASED;
        lv_indev_read(input);
        now += 120;
        view.update(now);
        host.render();
    };
    auto advance = [&](unsigned ms) { now += ms; view.update(now); };
    tap(550, 24); expect("Bluetooth unavailable");
    tap(700, 93); check(!scans, "unavailable scan disabled");
    radio = Radio::Ready; advance(120);
    tap(220, 365); expect("02:AA:00:00:00:04"); expect("-53 dBm");
    tap(80, 365); expect("02:AA:00:00:00:00");
    tap(360, 152); expect("> Unknown"); tap(670, 430); advance(650); expect("Simulated link: Connected");
    radio = Radio::Unavailable; advance(120); expect("Connection failed"); expect("Select a device");
    radio = Radio::Ready; advance(120);
    tap(700, 93); expect("Scanning..."); check(scans == 1, "live scan requested");
    radio = Radio::ScanFailed; advance(120); expect("Scan failed");
    tap(700, 93); check(scans == 2, "scan retry");
    tap(660, 34); tap(700, 93); expect("Scanning..."); advance(650); expect("4 devices");
    auto act = [&] { tap(670, 430); };
    tap(360, 152); act(); expect("Connecting..."); act(); expect("Disconnected");
    act(); advance(650); expect("Simulated link: Connected"); act(); expect("Disconnected");
    tap(360, 205); act(); advance(650); expect("Pairing requested"); advance(8000); expect("Timed out");
    act(); advance(650); expect("Pairing requested"); act(); expect("Simulated link: Connected"); act();
    tap(360, 257); act(); advance(8100); expect("Timed out"); act(); expect("Connecting..."); act();
    tap(360, 309); act(); advance(650); expect("Connection failed"); act(); advance(650); expect("Simulated link: Connected");
    tap(80, 34); check(lv_screen_active() == home, "returned to Drive Focus");
    tap(550, 24); expect("Simulated link: Connected"); act();
    tap(700, 93); advance(650); expect("Select a device");
    check(host.frames > 0 && host.valid, "800x480 RGB565 render");
    std::puts("BM01-BM10 simulated LVGL pointer workflow passed");
}
