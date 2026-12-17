#include "bluetooth_view.hpp"
#include <cstdio>
#include <cstring>

namespace brvd::bluetooth {
namespace {
void caption(lv_obj_t* label, const char* text) {
    if (std::strcmp(lv_label_get_text(label), text)) lv_label_set_text(label, text);
}
void enable(lv_obj_t* object, bool enabled) {
    lv_obj_set_state(object, LV_STATE_DISABLED, !enabled);
}
lv_obj_t* label(lv_obj_t* parent, int x, int y) {
    auto* result = lv_label_create(parent);
    lv_obj_set_pos(result, x, y);
    return result;
}
const char* radio_text(Radio state) {
    switch (state) {
    case Radio::Starting: return "Starting Bluetooth";
    case Radio::Unavailable: return "Bluetooth unavailable";
    case Radio::Scanning: return "Scanning...";
    case Radio::ScanFailed: return "Scan failed - tap Rescan";
    case Radio::Ready: return "Ready";
    }
    return "";
}
const char* link_text(Link state) {
    switch (state) {
    case Link::Disconnected: return "Disconnected";
    case Link::Connecting: return "Connecting...";
    case Link::Pairing: return "Pairing requested";
    case Link::Connected: return "Connected";
    case Link::TimedOut: return "Timed out";
    case Link::Failed: return "Connection failed";
    }
    return "";
}
}

lv_obj_t* BluetoothView::button(lv_obj_t* parent, int x, int y, int w, int h, const char* text) {
    auto* object = lv_button_create(parent);
    lv_obj_set_pos(object, x, y);
    lv_obj_set_size(object, w, h);
    auto* title = lv_label_create(object);
    lv_label_set_text(title, text);
    lv_obj_center(title);
    lv_obj_add_event_cb(object, clicked, LV_EVENT_CLICKED, this);
    return object;
}
void BluetoothView::mount(lv_obj_t* drive, bool with_entry, const char* back_caption) {
    home = drive;
    if (with_entry) entry = button(home, 491, 2, 145, 44, "Bluetooth");
    screen = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x101924), 0);
    lv_obj_set_style_text_color(screen, lv_color_white(), 0);
    back = button(screen, 16, 10, 134, 48, back_caption);
    lv_label_set_text(label(screen, 176, 24), "Bluetooth Device Manager");
    source = button(screen, 540, 10, 244, 48, "Use simulator");
    status = label(screen, 20, 88);
    scan = button(screen, 638, 72, 146, 48, "Scan / Rescan");
    for (unsigned i = 0; i < page_size; ++i)
        rows[i] = button(screen, 16, 130 + 52 * i, 768, 46, "");
    previous = button(screen, 16, 343, 134, 46, "Previous");
    next = button(screen, 160, 343, 134, 46, "Next");
    saved_hint = label(screen, 308, 356);
    lv_obj_set_width(saved_hint, 256);
    lv_obj_add_flag(saved_hint, LV_OBJ_FLAG_HIDDEN);
    forget = button(screen, 574, 343, 210, 46, "Forget saved");
    lv_obj_add_flag(forget, LV_OBJ_FLAG_HIDDEN);
    connection = label(screen, 20, 402);
    lv_obj_set_width(connection, 544);
    action = button(screen, 574, 402, 210, 58, "Connect");
}
void BluetoothView::clicked(lv_event_t* event) {
    auto* view = static_cast<BluetoothView*>(lv_event_get_user_data(event));
    view->handle(static_cast<lv_obj_t*>(lv_event_get_current_target(event)));
}
void BluetoothView::open() {
    manager.tick(lv_tick_get());
    lv_screen_load(screen);
    render();
}
void BluetoothView::handle(lv_obj_t* target) {
    const auto now = lv_tick_get();
    manager.tick(now);
    if (target == back) { lv_screen_load(home); return; }
    if (target == entry) lv_screen_load(screen);
    else if (target == source) { manager.switch_source(); first = 0; }
    else if (target == scan) { manager.scan(now); first = 0; }
    else if (target == previous && first >= page_size) first -= page_size;
    else if (target == next && first + page_size < shown.count) first += page_size;
    else if (target == forget) manager.forget_saved();
    else if (target == action) {
        if (manager.state() == Link::Pairing) manager.pair();
        else if (manager.busy()) manager.disconnect();
        else manager.connect(now);
    } else {
        for (unsigned i = 0; i < page_size; ++i)
            if (target == rows[i] && shown.rows[i].address[0]) manager.select(shown.rows[i]);
    }
    render();
}
void BluetoothView::update(std::uint32_t now) {
    if (now - last < 100) return;
    last = now;
    manager.tick(now);
    if (lv_screen_active() == screen) render();
}
void BluetoothView::render() {
    shown = manager.page(first);
    if (first && first >= shown.count) { first = 0; shown = manager.page(0); }
    char text[224];
    std::snprintf(text, sizeof(text), "%s  |  %s  |  %u devices",
                  manager.simulated() ? "Simulated discovery" : "Live BLE discovery",
                  radio_text(shown.radio), shown.count);
    caption(status, text);
    caption(lv_obj_get_child(source, 0), manager.simulated() ? "Use live discovery" : "Use simulator");
    enable(source, !manager.busy());
    enable(scan, !manager.busy() && (shown.radio == Radio::Ready || shown.radio == Radio::ScanFailed));
    for (unsigned i = 0; i < page_size; ++i) {
        auto& row = shown.rows[i];
        lv_obj_set_flag(rows[i], LV_OBJ_FLAG_HIDDEN, !row.address[0]);
        if (!row.address[0]) continue;
        const bool selected = !std::strcmp(row.address, manager.peer().address)
                              && row.address_type == manager.peer().address_type;
        std::snprintf(text, sizeof(text), "%s%s   %s (%s)   %d dBm", selected ? "> " : "",
                      row.name[0] ? row.name : "Unknown", row.address,
                      row.address_type ? "random" : "public", row.rssi);
        caption(lv_obj_get_child(rows[i], 0), text);
        enable(rows[i], !manager.busy() && shown.radio == Radio::Ready);
    }
    enable(previous, first > 0);
    enable(next, first + page_size < shown.count);
    const bool show_saved = !manager.simulated() && manager.has_saved_peer();
    lv_obj_set_flag(saved_hint, LV_OBJ_FLAG_HIDDEN, !show_saved);
    lv_obj_set_flag(forget, LV_OBJ_FLAG_HIDDEN, !show_saved);
    if (show_saved) {
        const auto& saved = manager.saved();
        std::snprintf(text, sizeof(text), "Saved: %s", saved.name[0] ? saved.name : saved.address);
        caption(saved_hint, text);
    }
    auto link = manager.state();
    char detail[96]{};
    manager.link_detail(detail, sizeof(detail));
    if (detail[0]) {
        std::snprintf(text, sizeof(text), "%s: %s\n%s\n%s",
                      manager.active_link_simulated() ? "Simulated link" : "BLE GATT link",
                      link_text(link),
                      manager.peer().address[0] ? manager.peer().address : "Select a device",
                      detail);
    } else {
        std::snprintf(text, sizeof(text), "%s: %s\n%s",
                      manager.active_link_simulated() ? "Simulated link" : "BLE GATT link",
                      link_text(link),
                      manager.peer().address[0] ? manager.peer().address : "Select a device");
    }
    caption(connection, text);
    const char* command = "Connect";
    switch (link) {
    case Link::Pairing: command = "Confirm pairing"; break;
    case Link::Connected: command = "Disconnect"; break;
    case Link::Connecting: command = "Cancel"; break;
    case Link::Failed: case Link::TimedOut: command = "Retry"; break;
    default: break;
    }
    caption(lv_obj_get_child(action, 0), command);
    enable(action, manager.peer().address[0] && (shown.radio == Radio::Ready || manager.busy()));
}
}
