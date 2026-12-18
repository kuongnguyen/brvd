#include "bluetooth_graphite_view.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>

LV_FONT_DECLARE(brvd_bold_14)
LV_FONT_DECLARE(brvd_bold_16)
LV_FONT_DECLARE(brvd_bold_22)

namespace brvd::bluetooth {
namespace {
lv_color_t color(unsigned hex) { return lv_color_hex(hex); }
void caption(lv_obj_t* label, const char* value) {
    if (std::strcmp(lv_label_get_text(label), value) != 0) lv_label_set_text(label, value);
}
void enable(lv_obj_t* object, bool enabled) { lv_obj_set_state(object, LV_STATE_DISABLED, !enabled); }
void show(lv_obj_t* object, bool visible) { lv_obj_set_flag(object, LV_OBJ_FLAG_HIDDEN, !visible); }
const char* radio_text(Radio state) {
    switch (state) {
    case Radio::Starting: return "Starting Bluetooth";
    case Radio::Unavailable: return "Bluetooth unavailable";
    case Radio::Scanning: return "Scanning...";
    case Radio::ScanFailed: return "Scan failed - tap Scan";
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
const char* empty_text(Radio state) {
    switch (state) {
    case Radio::Starting: return "Starting Bluetooth...";
    case Radio::Unavailable: return "Bluetooth unavailable";
    case Radio::Scanning: return "Scanning for devices...";
    case Radio::ScanFailed: return "Scan failed - tap SCAN to retry";
    case Radio::Ready: return "No devices found - tap SCAN";
    }
    return "";
}
}

lv_obj_t* GraphiteBluetoothView::box(lv_obj_t* parent, int x, int y, int w, int h, lv_style_t* style) {
    auto* object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_pos(object, x, y);
    lv_obj_set_size(object, w, h);
    lv_obj_add_style(object, style, 0);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    return object;
}

lv_obj_t* GraphiteBluetoothView::text(lv_obj_t* parent, const char* value, const lv_font_t* font, lv_style_t* style,
                                      int x, int y, int w, int h, lv_text_align_t align) {
    auto* label = lv_label_create(parent);
    lv_label_set_text(label, value);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, w, h);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_align(label, align, 0);
    lv_obj_add_style(label, style, 0);
    lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE);
    return label;
}

lv_obj_t* GraphiteBluetoothView::button(lv_obj_t* parent, int x, int y, int w, int h, const char* label_text,
                                        const lv_font_t* font, bool primary) {
    auto* object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_pos(object, x, y);
    lv_obj_set_size(object, w, h);
    lv_obj_add_style(object, &st_button_, 0);
    if (primary) lv_obj_add_style(object, &st_primary_, 0);
    lv_obj_add_style(object, &st_pressed_, LV_STATE_PRESSED);
    lv_obj_add_style(object, &st_disabled_, LV_STATE_DISABLED);
    lv_obj_add_flag(object, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    auto* label = lv_label_create(object);
    lv_label_set_text(label, label_text);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    const int line = lv_font_get_line_height(font);
    lv_obj_set_pos(label, 0, (h - 2 - line) / 2);
    lv_obj_set_size(label, w - 2, line);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(object, clicked, LV_EVENT_CLICKED, this);
    return object;
}

void GraphiteBluetoothView::mount(lv_obj_t* home) {
    home_ = home;
    for (auto* style : {&st_bg_, &st_card_, &st_line_, &st_txt_, &st_muted_, &st_accent_, &st_button_, &st_pressed_,
                        &st_checked_, &st_primary_, &st_disabled_, &st_dot_})
        lv_style_init(style);
    styles_ready_ = true;
    lv_style_set_bg_opa(&st_bg_, LV_OPA_COVER);
    lv_style_set_bg_opa(&st_card_, LV_OPA_COVER);
    lv_style_set_border_width(&st_card_, 1);
    lv_style_set_radius(&st_card_, gfx::kCardRadius);
    lv_style_set_bg_opa(&st_line_, LV_OPA_COVER);
    lv_style_set_bg_opa(&st_button_, LV_OPA_COVER);
    lv_style_set_radius(&st_button_, 8);
    lv_style_set_border_width(&st_button_, 1);
    lv_style_set_bg_opa(&st_primary_, LV_OPA_COVER);
    lv_style_set_border_width(&st_primary_, 1);
    lv_style_set_bg_opa(&st_checked_, LV_OPA_COVER);
    lv_style_set_border_width(&st_checked_, 2);
    lv_style_set_opa(&st_pressed_, LV_OPA_70);
    lv_style_set_opa(&st_disabled_, LV_OPA_40);
    lv_style_set_bg_opa(&st_dot_, LV_OPA_COVER);
    lv_style_set_radius(&st_dot_, LV_RADIUS_CIRCLE);

    screen_ = lv_obj_create(nullptr);
    lv_obj_remove_style_all(screen_);
    lv_obj_add_style(screen_, &st_bg_, 0);
    lv_obj_remove_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);

    // Header: shared 48 px icon-first status bar (BLE, Wi-Fi, Time).
    header_.build(screen_, theme_);

    content_ = lv_obj_create(screen_);
    lv_obj_remove_style_all(content_);
    lv_obj_set_pos(content_, 0, 48);
    lv_obj_set_size(content_, 800, 372);
    lv_obj_remove_flag(content_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(content_, LV_OBJ_FLAG_CLICKABLE);

    // Title row with Phone Time status, Unpair Phone, and LIVE / SIM segmented source selector.
    text(content_, "Bluetooth", &brvd_bold_22, &st_txt_, 16, 6, 146, 26);
    phone_status_ = text(content_, "", &brvd_bold_14, &st_muted_, 168, 13, 266, 18, LV_TEXT_ALIGN_RIGHT);
    forget_phone_button_ = button(content_, 442, 4, 142, 36, "UNPAIR PHONE", &brvd_bold_14);
    show(phone_status_, false);
    show(forget_phone_button_, false);
    live_button_ = button(content_, 594, 4, 84, 36, "LIVE", &brvd_bold_14);
    sim_button_ = button(content_, 686, 4, 84, 36, "SIM", &brvd_bold_14);
    lv_obj_add_style(live_button_, &st_primary_, LV_STATE_CHECKED);
    lv_obj_add_style(sim_button_, &st_primary_, LV_STATE_CHECKED);

    // Discovery status strip + scan.
    box(content_, 16, 40, 768, 44, &st_card_);
    status_ = text(content_, "", &brvd_bold_16, &st_txt_, 30, 52, 590, 20);
    scan_button_ = button(content_, 640, 44, 132, 36, "SCAN", &brvd_bold_16);

    // Device list card (4 rows per page, same page size as the Manager).
    box(content_, 16, 92, 768, 184, &st_card_);
    empty_ = text(content_, "", &brvd_bold_16, &st_muted_, 30, 176, 740, 20, LV_TEXT_ALIGN_CENTER);
    const int name_line = lv_font_get_line_height(&brvd_bold_16);
    const int small_line = lv_font_get_line_height(&brvd_bold_14);
    for (unsigned i = 0; i < page_size; ++i) {
        auto& row = rows_[i];
        row.button = button(content_, 30, 100 + 44 * static_cast<int>(i), 740, 40, "", &brvd_bold_16);
        lv_obj_add_style(row.button, &st_checked_, LV_STATE_CHECKED);
        lv_obj_delete(lv_obj_get_child(row.button, 0));     // rows draw their own columns
        row.name = text(row.button, "", &brvd_bold_16, &st_txt_, 14, (38 - name_line) / 2, 262, name_line);
        row.address = text(row.button, "", &brvd_bold_14, &st_muted_, 286, (38 - small_line) / 2, 170, small_line);
        row.type = text(row.button, "", &brvd_bold_14, &st_muted_, 462, (38 - small_line) / 2, 80, small_line);
        row.rssi = text(row.button, "", &brvd_bold_14, &st_muted_, 590, (38 - small_line) / 2, 134, small_line,
                        LV_TEXT_ALIGN_RIGHT);
    }

    // Pager row.
    previous_button_ = button(content_, 16, 284, 110, 36, "PREVIOUS", &brvd_bold_16);
    next_button_ = button(content_, 134, 284, 110, 36, "NEXT", &brvd_bold_16);
    range_ = text(content_, "", &brvd_bold_14, &st_muted_, 256, 293, 150, 18);
    saved_ = text(content_, "", &brvd_bold_14, &st_muted_, 420, 293, 364, 18, LV_TEXT_ALIGN_RIGHT);

    // Link card.
    box(content_, 16, 326, 768, 44, &st_card_);
    link_ = text(content_, "", &brvd_bold_16, &st_txt_, 30, 330, 740, 20);
    peer_ = text(content_, "", &brvd_bold_14, &st_muted_, 30, 351, 200, 16);
    detail_ = text(content_, "", &brvd_bold_14, &st_muted_, 240, 351, 530, 16);

    // Bottom bar (60 px, buttons >= 48 px like the main navigation).
    box(screen_, 0, 420, 800, 1, &st_line_);
    back_button_ = button(screen_, 16, 426, 140, 48, "BACK", &brvd_bold_16);
    phone_button_ = button(screen_, 166, 426, 200, 48, "PAIR PHONE", &brvd_bold_16);
    show(phone_button_, false);
    forget_button_ = button(screen_, 376, 426, 198, 48, "FORGET SAVED", &brvd_bold_16);
    show(forget_button_, false);
    action_button_ = button(screen_, 584, 426, 200, 48, "CONNECT", &brvd_bold_16, true);

    apply_palette();
}

PhoneTimeStatus GraphiteBluetoothView::read_phone_time() const {
    return phone_time_.read ? phone_time_.read() : PhoneTimeStatus{};
}

void GraphiteBluetoothView::sync_phone_handoff(std::uint32_t now) {
    if (phone_time_.tick) {
        phone_time_.tick(now);
    }
    const auto ps = read_phone_time();
    if (phone_was_active_ && !ps.active) {
        phone_was_active_ = false;
        if (resume_vgate_after_phone_ && !manager.simulated() && manager.has_saved_peer()) {
            resume_vgate_after_phone_ = false;
            manager.resume_saved_reconnect(now);
        }
    } else if (ps.active) {
        phone_was_active_ = true;
    }
}

void GraphiteBluetoothView::apply_palette() {
    const auto& c = gfx::palette(theme_);
    lv_style_set_bg_color(&st_bg_, color(c.bg));
    lv_style_set_bg_color(&st_card_, color(c.panel));
    lv_style_set_border_color(&st_card_, color(c.line));
    lv_style_set_bg_color(&st_line_, color(c.line));
    lv_style_set_text_color(&st_txt_, color(c.text));
    lv_style_set_text_color(&st_muted_, color(c.muted));
    lv_style_set_text_color(&st_accent_, color(c.accent));
    lv_style_set_bg_color(&st_button_, color(c.panel));
    lv_style_set_border_color(&st_button_, color(c.line));
    lv_style_set_text_color(&st_button_, color(c.accent));
    lv_style_set_bg_color(&st_primary_, color(c.accent));
    lv_style_set_border_color(&st_primary_, color(c.accent));
    lv_style_set_text_color(&st_primary_, color(c.bg));
    lv_style_set_bg_color(&st_checked_, color(c.panel));
    lv_style_set_border_color(&st_checked_, color(c.accent));
    lv_style_set_bg_color(&st_dot_, color(c.accent));
    for (auto* style : {&st_bg_, &st_card_, &st_line_, &st_txt_, &st_muted_, &st_accent_, &st_button_, &st_pressed_,
                        &st_checked_, &st_primary_, &st_disabled_, &st_dot_})
        lv_obj_report_style_change(style);
    header_.set_theme(theme_);
}

void GraphiteBluetoothView::set_theme(gfx::Theme theme) {
    theme_ = theme;
    if (styles_ready_) {
        apply_palette();
        if (screen_ && lv_screen_active() == screen_) render();
    }
}

void GraphiteBluetoothView::set_header_status(const gfx::HeaderStatus& status) {
    if (!screen_) return;
    header_.update(status);
}

void GraphiteBluetoothView::set_badges(const char* source, const char* ble, const char*) {
    if (!screen_) return;
    auto hs = header_.status();
    hs.source = source ? source : "SIMULATED";
    if (ble && std::strcmp(ble, "BLE ON") == 0) {
        hs.ble = gfx::LinkIndicator::Connected;
    } else if (source && std::strcmp(source, "LIVE OBD") == 0) {
        hs.ble = gfx::LinkIndicator::Off;
    } else {
        hs.ble = gfx::LinkIndicator::Unavailable;
    }
    header_.update(hs);
}

void GraphiteBluetoothView::clicked(lv_event_t* event) {
    auto* view = static_cast<GraphiteBluetoothView*>(lv_event_get_user_data(event));
    view->handle(static_cast<lv_obj_t*>(lv_event_get_current_target(event)));
}

void GraphiteBluetoothView::open(gfx::Theme theme) {
    theme_ = theme;
    apply_palette();
    const auto now = lv_tick_get();
    sync_phone_handoff(now);
    if (!read_phone_time().active) {
        manager.tick(now);
    }
    lv_screen_load(screen_);
    render();
}

void GraphiteBluetoothView::handle(lv_obj_t* target) {
    const auto now = lv_tick_get();
    sync_phone_handoff(now);
    if (!read_phone_time().active) {
        manager.tick(now);
    }
    if (target == back_button_) { lv_screen_load(home_); return; }
    if (target == phone_button_ && !manager.simulated() && phone_time_.start) {
        const auto ps = read_phone_time();
        if (ps.active) {
            if (phone_time_.stop) phone_time_.stop();
            sync_phone_handoff(now);
            if (!read_phone_time().active) manager.tick(now);
        } else {
            resume_vgate_after_phone_ = manager.has_saved_peer();
            if (manager.busy() || manager.auto_reconnect_active()) {
                manager.disconnect();
            }
            if (phone_time_.start(true)) {
                phone_was_active_ = true;
            } else if (resume_vgate_after_phone_) {
                resume_vgate_after_phone_ = false;
                manager.resume_saved_reconnect(now);
                manager.tick(now);
            }
        }
    } else if (target == forget_phone_button_ && !manager.simulated() && phone_time_.forget) {
        phone_time_.forget();
        sync_phone_handoff(now);
    } else if (target == live_button_) { if (manager.simulated()) { manager.switch_source(); first_ = 0; } }
    else if (target == sim_button_) { if (!manager.simulated()) { manager.switch_source(); first_ = 0; } }
    else if (target == scan_button_) { manager.scan(now); first_ = 0; }
    else if (target == previous_button_ && first_ >= page_size) first_ -= page_size;
    else if (target == next_button_ && first_ + page_size < shown_.count) first_ += page_size;
    else if (target == forget_button_) manager.forget_saved();
    else if (target == action_button_) {
        if (manager.state() == Link::Pairing) manager.pair();
        else if (manager.busy()) manager.disconnect();
        else manager.connect(now);
    } else {
        for (unsigned i = 0; i < page_size; ++i)
            if (target == rows_[i].button && shown_.rows[i].address[0]) manager.select(shown_.rows[i]);
    }
    render();
}

void GraphiteBluetoothView::update(std::uint32_t now) {
    if (now - last_ < 100) return;
    last_ = now;
    sync_phone_handoff(now);
    if (!read_phone_time().active) {
        manager.tick(now);
    }
    if (screen_ && lv_screen_active() == screen_) render();
}

void GraphiteBluetoothView::render() {
    const auto& c = gfx::palette(theme_);
    shown_ = manager.page(first_);
    if (first_ && first_ >= shown_.count) { first_ = 0; shown_ = manager.page(0); }
    char line[224];

    const bool sim = manager.simulated();
    const auto ps = read_phone_time();
    const bool phone_supported = !sim && phone_time_.start != nullptr;
    const bool phone_busy = phone_supported && ps.active;

    show(phone_status_, phone_supported);
    show(phone_button_, phone_supported);
    show(forget_phone_button_, phone_supported && phone_time_.forget != nullptr && ps.bonded && !ps.active);

    if (phone_supported) {
        unsigned phone_color = c.muted;
        if (ps.active) {
            phone_color = c.warn;
            if (ps.state == PhoneSync::ReadingTime) {
                std::snprintf(line, sizeof(line), "iPhone: Reading time...");
            } else if (ps.state == PhoneSync::WaitingBoot) {
                std::snprintf(line, sizeof(line), "iPhone boot sync (%us)", ps.remaining_sec);
            } else {
                std::snprintf(line, sizeof(line), "iOS BT -> BRVD (%us)", ps.remaining_sec);
            }
        } else if (ps.time_synced && ps.time_text[0] && ps.bonded) {
            phone_color = c.accent;
            std::snprintf(line, sizeof(line), "iPhone: %s", ps.time_text);
        } else if (ps.state == PhoneSync::Failed) {
            phone_color = c.danger;
            std::snprintf(line, sizeof(line), "iPhone: Sync failed");
        } else if (ps.bonded && !ps.time_synced && ps.state == PhoneSync::TimedOut) {
            phone_color = c.warn;
            std::snprintf(line, sizeof(line), "iPhone: Paired (no time)");
        } else if (ps.bonded) {
            std::snprintf(line, sizeof(line), "iPhone: Paired");
        } else {
            std::snprintf(line, sizeof(line), "iPhone: Not paired");
        }
        caption(phone_status_, line);
        lv_obj_set_style_text_color(phone_status_, color(phone_color), 0);

        const char* phone_cmd = ps.active ? "STOP PAIR" : (ps.bonded ? "SYNC PHONE" : "PAIR PHONE");
        caption(lv_obj_get_child(phone_button_, 0), phone_cmd);
        const bool can_phone = shown_.radio != Radio::Unavailable && (ps.active || shown_.radio != Radio::Starting);
        enable(phone_button_, can_phone);
    }

    if (phone_busy) {
        std::snprintf(line, sizeof(line), "iPhone BLE time sync  |  Advertising BRVD  |  %us", ps.remaining_sec);
    } else {
        std::snprintf(line, sizeof(line), "%s  |  %s  |  %u devices",
                      sim ? "Simulated discovery" : "Live BLE discovery",
                      radio_text(shown_.radio), shown_.count);
    }
    caption(status_, line);

    lv_obj_set_state(live_button_, LV_STATE_CHECKED, !sim);
    lv_obj_set_state(sim_button_, LV_STATE_CHECKED, sim);
    lv_obj_set_style_text_color(lv_obj_get_child(live_button_, 0), color(sim ? c.muted : c.bg), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(sim_button_, 0), color(sim ? c.bg : c.muted), 0);
    enable(live_button_, !manager.busy() && !phone_busy);
    enable(sim_button_, !manager.busy() && !phone_busy);
    enable(scan_button_, !manager.busy() && !phone_busy &&
                         (shown_.radio == Radio::Ready || shown_.radio == Radio::ScanFailed));

    for (unsigned i = 0; i < page_size; ++i) {
        auto& row = shown_.rows[i];
        auto& widget = rows_[i];
        show(widget.button, row.address[0] != '\0');
        if (!row.address[0]) continue;
        const bool selected = !std::strcmp(row.address, manager.peer().address) &&
                              row.address_type == manager.peer().address_type;
        lv_obj_set_state(widget.button, LV_STATE_CHECKED, selected);
        caption(widget.name, row.name[0] ? row.name : "Unknown");
        lv_obj_set_style_text_color(widget.name, color(selected ? c.accent : c.text), 0);
        caption(widget.address, row.address);
        caption(widget.type, row.address_type ? "random" : "public");
        std::snprintf(line, sizeof(line), "%d dBm", row.rssi);
        caption(widget.rssi, line);
        enable(widget.button, !manager.busy() && !phone_busy && shown_.radio == Radio::Ready);
    }
    show(empty_, shown_.count == 0);
    caption(empty_, phone_busy ? "Waiting for iPhone Current Time Service (0x1805)..." : empty_text(shown_.radio));

    enable(previous_button_, first_ > 0);
    enable(next_button_, first_ + page_size < shown_.count);
    if (shown_.count) {
        std::snprintf(line, sizeof(line), "%u-%u of %u", first_ + 1, std::min(first_ + page_size, shown_.count),
                      shown_.count);
    } else {
        line[0] = '\0';
    }
    caption(range_, line);

    const bool show_saved = !sim && manager.has_saved_peer();
    show(saved_, show_saved);
    show(forget_button_, show_saved);
    enable(forget_button_, !phone_busy);
    if (show_saved) {
        const auto& saved = manager.saved();
        std::snprintf(line, sizeof(line), "Saved: %s", saved.name[0] ? saved.name : saved.address);
        caption(saved_, line);
    }

    if (phone_busy) {
        const char* phase_text = ps.state == PhoneSync::ReadingTime
            ? "Reading Current Time (0x2A2B)..."
            : (ps.state == PhoneSync::WaitingBoot ? "Waiting for paired iPhone..." : "Advertising BRVD for iPhone...");
        std::snprintf(line, sizeof(line), "iPhone CTS: %s", phase_text);
        caption(link_, line);
        lv_obj_set_style_text_color(link_, color(c.warn), 0);
        caption(peer_, "Peripheral: BRVD");
        caption(detail_, ps.detail);
        lv_obj_set_style_text_color(detail_, color(c.muted), 0);
    } else {
        const auto state = manager.state();
        std::snprintf(line, sizeof(line), "%s: %s", manager.active_link_simulated() ? "Simulated link" : "BLE GATT link",
                      link_text(state));
        caption(link_, line);
        unsigned link_color = c.text;
        if (state == Link::Connected) link_color = c.accent;
        else if (state == Link::Connecting || state == Link::Pairing) link_color = c.warn;
        else if (state == Link::Failed || state == Link::TimedOut) link_color = c.danger;
        lv_obj_set_style_text_color(link_, color(link_color), 0);

        caption(peer_, manager.peer().address[0] ? manager.peer().address : "Select a device");
        char detail[96]{};
        manager.link_detail(detail, sizeof(detail));
        if (!detail[0] && phone_supported && ps.detail[0]) {
            std::snprintf(detail, sizeof(detail), "%s", ps.detail);
        }
        caption(detail_, detail);
        const bool err = state == Link::Failed || state == Link::TimedOut;
        lv_obj_set_style_text_color(detail_, color(err ? c.danger : c.muted), 0);
    }

    const auto state = manager.state();
    const char* command = "CONNECT";
    switch (state) {
    case Link::Pairing: command = "CONFIRM PAIRING"; break;
    case Link::Connected: command = "DISCONNECT"; break;
    case Link::Connecting: command = "CANCEL"; break;
    case Link::Failed: case Link::TimedOut: command = "RETRY"; break;
    default: break;
    }
    caption(lv_obj_get_child(action_button_, 0), command);
    enable(action_button_, !phone_busy && manager.peer().address[0] && (shown_.radio == Radio::Ready || manager.busy()));
}
}
