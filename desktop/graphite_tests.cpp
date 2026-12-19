// Graphite Automotive UX5 view tests (LVGL 9.4.0 software render via the SDL dummy driver).
#include "bluetooth_graphite_view.hpp"
#include "graphite_scene.hpp"
#include "runtime.hpp"
#include "view.hpp"
#include "wifi_graphite_view.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <stdexcept>
using namespace brvd;
namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
const char* kPageFile[] = {"drive", "vehicle", "journeys", "health", "settings"};
void show(desktop::Host& host, gfx::View& view, const desktop::Scene& scene, gfx::Page page, gfx::Theme theme) {
    view.set_theme(theme); view.set_page(page); view.update(gfx::present(scene.snapshot, scene.trip));
    host.render();
}
void capture(desktop::Host& host, const char* tag, gfx::Page page, gfx::Theme theme) {
    const char* prefix = std::getenv("BRVD_TEST_CAPTURE_PREFIX");
    if (!prefix) return;
    std::string name = std::string(prefix) + "-" + tag + "-" + kPageFile[static_cast<int>(page)] + (theme == gfx::Theme::Dark ? "-dark" : "-light");
    require(host.capture(name), "capture");
}
void click(lv_obj_t* object) { lv_obj_send_event(object, LV_EVENT_CLICKED, nullptr); }
int g_bluetooth = 0;
int g_wifi = 0;
void open_bluetooth(void* context) { ++*static_cast<int*>(context); }
void open_wifi(void* context) { ++*static_cast<int*>(context); }

struct DemoBleEnv {
    static inline bluetooth::Radio radio = bluetooth::Radio::Ready;
    static inline bluetooth::PhoneTimeStatus phone{};
    static bluetooth::Page read(unsigned) {
        bluetooth::Page p{};
        p.radio = radio;
        p.count = 1;
        std::snprintf(p.rows[0].name, sizeof(p.rows[0].name), "%s", "IOS-Vlink");
        std::snprintf(p.rows[0].address, sizeof(p.rows[0].address), "%s", "D2:E0:2F:8D:56:06");
        p.rows[0].rssi = -51;
        p.rows[0].address_type = 1;
        return p;
    }
    static void scan() { radio = bluetooth::Radio::Ready; }
    static bluetooth::PhoneTimeStatus read_phone() { return phone; }
    static bool start_phone(bool manual) {
        phone.active = true;
        phone.state = manual ? bluetooth::PhoneSync::Pairing : bluetooth::PhoneSync::WaitingBoot;
        phone.remaining_sec = manual ? 60 : 8;
        std::snprintf(phone.detail, sizeof(phone.detail), "%s", "iPhone Settings -> Bluetooth -> BRVD");
        return true;
    }
    static void stop_phone() {
        phone.active = false;
        phone.state = bluetooth::PhoneSync::Idle;
    }
    static void forget_phone() {
        phone = bluetooth::PhoneTimeStatus{};
    }
    static void tick_phone(std::uint32_t) {}
};

struct DemoBleLiveTransport final : bluetooth::ConnectionTransport {
    bluetooth::Link st{bluetooth::Link::Disconnected};
    unsigned starts{};
    void start(const bluetooth::Device&, bool, std::uint32_t) override {
        ++starts;
        st = bluetooth::Link::Connected;
    }
    bluetooth::Link poll(std::uint32_t) override { return st; }
    void pair() override {}
    void disconnect() override { st = bluetooth::Link::Disconnected; }
};

struct DemoBleStore final : bluetooth::PeerStore {
    bluetooth::Device peer{};
    bool has{};
    bool load(bluetooth::Device& out) const override {
        if (!has) return false;
        out = peer;
        return true;
    }
    bool save(const bluetooth::Device& d) override { peer = d; has = true; return true; }
    void clear() override { peer = bluetooth::Device{}; has = false; }
};

struct DemoWifiEnv {
    static inline wifi::Radio radio = wifi::Radio::Ready;
    static inline unsigned count = 0;
    static inline wifi::Network nets[6]{};
    static wifi::Page read(unsigned first) {
        wifi::Page p{};
        p.radio = radio;
        p.count = count;
        for (unsigned i = 0; i < wifi::kPageSize && first + i < count; ++i) p.rows[i] = nets[first + i];
        return p;
    }
    static void scan() {
        radio = wifi::Radio::Ready;
        count = 5;
        const char* names[] = {"KuongPhone5G", "BRV_Hotspot", "Garage_WiFi", "Cafe_Open", "Office_8021X"};
        const int rssis[] = {-44, -52, -65, -71, -76};
        const wifi::Security secs[] = {wifi::Security::Secured, wifi::Security::Secured, wifi::Security::Secured,
                                       wifi::Security::Open, wifi::Security::Enterprise};
        for (unsigned i = 0; i < 5; ++i) {
            std::snprintf(nets[i].ssid, sizeof(nets[i].ssid), "%s", names[i]);
            nets[i].rssi = rssis[i];
            nets[i].security = secs[i];
        }
    }
    static void set_enabled(bool en) { radio = en ? wifi::Radio::Ready : wifi::Radio::Disabled; }
};

struct DemoWifiTransport final : wifi::StationTransport {
    wifi::Status st{};
    wifi::Credentials last{};
    void start(const wifi::Credentials& creds, std::uint32_t) override {
        last = creds;
        st.link = wifi::Link::Connected;
        std::snprintf(st.ssid, sizeof(st.ssid), "%s", creds.ssid);
        std::snprintf(st.ip, sizeof(st.ip), "%s", "192.168.43.10");
        st.rssi = -44;
        st.time_synced = true;
        std::snprintf(st.time_text, sizeof(st.time_text), "%s", "2026-12-17 15:45");
        std::snprintf(st.detail, sizeof(st.detail), "%s", "NTP time verified");
    }
    wifi::Status poll(std::uint32_t) override { return st; }
    void disconnect() override { st.link = wifi::Link::Disconnected; st.ip[0] = '\0'; }
};

struct DemoWifiStore final : wifi::CredentialStore {
    wifi::Credentials creds{};
    bool has{};
    bool en{true};
    bool load(wifi::Credentials& out, bool& enabled_out) const override {
        enabled_out = en;
        if (!has) return false;
        out = creds;
        return true;
    }
    bool save(const wifi::Credentials& c) override { creds = c; has = true; return true; }
    void clear() override { creds = wifi::Credentials{}; has = false; }
    bool save_enabled(bool e) override { en = e; return true; }
};
}
int main(int argc, char** argv) try {
    require(argc == 2, "case required");
    const std::string_view selected = argv[1];
    if (selected == "lifecycle") {
        std::size_t expected_free = 0;
        for (int cycle = 0; cycle < 20; ++cycle) {
            {
                desktop::Host host; gfx::View view(lv_screen_active());
                DemoBleLiveTransport bt_live; bluetooth::SimulatedTransport bt_sim; DemoBleStore bt_store;
                bluetooth::GraphiteBluetoothView bview(
                    {&DemoBleEnv::read, &DemoBleEnv::scan}, bt_live, bt_sim, &bt_store,
                    {&DemoBleEnv::read_phone, &DemoBleEnv::start_phone, &DemoBleEnv::stop_phone,
                     &DemoBleEnv::forget_phone, &DemoBleEnv::tick_phone});
                bview.mount(lv_screen_active());
                DemoWifiTransport wt; DemoWifiStore ws;
                wifi::GraphiteWifiView wview({&DemoWifiEnv::read, &DemoWifiEnv::scan, &DemoWifiEnv::set_enabled}, wt, &ws);
                wview.mount(lv_screen_active());
                const auto scene = desktop::make_scene(desktop::SceneKind::Normal, false);
                for (int page = 0; page < 5; ++page) show(host, view, scene, static_cast<gfx::Page>(page), page % 2 ? gfx::Theme::Light : gfx::Theme::Dark);
                bview.open(gfx::Theme::Dark); host.render();
                click(bview.back_button()); host.render();
                wview.open(gfx::Theme::Dark); host.render();
                click(wview.back_button()); host.render();
                lv_mem_monitor_t memory{}; lv_mem_monitor(&memory);
                if (cycle == 0) expected_free = memory.free_size;
                require(memory.free_size == expected_free && lv_mem_test() == LV_RESULT_OK, "lifecycle heap trend");
            }
            require(!lv_is_initialized(), "LVGL shutdown incomplete");
        }
        std::cout << "GRAPHITE_LIFECYCLE_PASS cycles=20 LVGL_free=" << expected_free << '\n';
        return 0;
    }
    desktop::Host host; gfx::View view(lv_screen_active());
    require(host.valid, "host");
    if (selected == "render" || selected == "states") {
        const bool render = selected == "render";
        const desktop::SceneKind kinds_render[] = {desktop::SceneKind::Normal};
        const desktop::SceneKind kinds_states[] = {desktop::SceneKind::Disconnected, desktop::SceneKind::Stale,
                                                   desktop::SceneKind::Faults, desktop::SceneKind::Empty};
        const char* names_states[] = {"disconnected", "stale", "faults", "empty"};
        const std::size_t count = render ? 1 : 4;
        for (std::size_t k = 0; k < count; ++k) {
            for (bool live : {false, true}) {
                if (!render && live && k > 0 && k != 2) continue;
                const auto scene = desktop::make_scene(render ? kinds_render[k] : kinds_states[k], live);
                for (int theme = 0; theme < 2; ++theme)
                    for (int page = 0; page < 5; ++page) {
                        show(host, view, scene, static_cast<gfx::Page>(page), static_cast<gfx::Theme>(theme));
                        require(view.bounds_ok(), "text bounds/overlap");
                        require(host.valid && host.frames > 0, "RGB565 flush");
                        if (!live) capture(host, render ? "normal" : names_states[k], static_cast<gfx::Page>(page), static_cast<gfx::Theme>(theme));
                    }
            }
        }
    } else if (selected == "badges") {
        // Source/BLE/OBD model fields + icon-first top StatusBar (BLE, Wi-Fi, Time) across all states.
        for (bool live : {false, true}) {
            const auto scene = desktop::make_scene(desktop::SceneKind::Normal, live);
            const auto model = gfx::present(scene.snapshot, scene.trip);
            require(std::strcmp(model.source_badge, live ? "LIVE OBD" : "SIMULATED") == 0, "source badge");
            require(std::strcmp(model.ble_badge, live ? "BLE ON" : "BLE OFF") == 0, "ble badge");
            require(std::strcmp(model.obd_badge, live ? "OBD LIVE" : "OBD MOCK") == 0, "obd badge");
        }

        // 1. Default uninitialized state: all three items show "Unavailable" next to their icons.
        const auto sim_scene = desktop::make_scene(desktop::SceneKind::Normal, false);
        show(host, view, sim_scene, gfx::Page::Drive, gfx::Theme::Dark);
        const auto& bar = view.status_bar();
        require(std::strcmp(lv_label_get_text(bar.ble_label()), "Unavailable") == 0 &&
                !lv_obj_has_flag(bar.ble_label(), LV_OBJ_FLAG_HIDDEN), "ble unavailable");
        require(std::strcmp(lv_label_get_text(bar.wifi_label()), "Unavailable") == 0 &&
                !lv_obj_has_flag(bar.wifi_label(), LV_OBJ_FLAG_HIDDEN), "wifi unavailable");
        require(std::strcmp(lv_label_get_text(bar.time_label()), "Unavailable") == 0 &&
                !lv_obj_has_flag(bar.time_label(), LV_OBJ_FLAG_HIDDEN), "time unavailable");
        require(view.bounds_ok(), "header all-unavailable bounds");

        // 2. Transitional iPhone time sync + Wi-Fi connecting: compact tags, time still Unavailable.
        gfx::HeaderStatus hs{};
        hs.source = "LIVE OBD";
        hs.source_tone = gfx::Tone::Muted;
        hs.ble = gfx::LinkIndicator::PhoneSync;
        hs.wifi = gfx::LinkIndicator::Connecting;
        hs.time_valid = false;
        view.set_header_status(hs);
        host.render();
        require(std::strcmp(lv_label_get_text(bar.ble_label()), "PHONE") == 0, "ble phone tag");
        require(std::strcmp(lv_label_get_text(bar.wifi_label()), "...") == 0, "wifi connecting tag");
        require(std::strcmp(lv_label_get_text(bar.time_label()), "Unavailable") == 0, "time still unavailable");
        require(view.bounds_ok(), "header transitional bounds");

        // 3. Connected BLE + Off Wi-Fi + Synced clock: BLE & Wi-Fi collapse to icon-only, Time shows HH:MM.
        hs.source_tone = gfx::Tone::Accent;
        hs.ble = gfx::LinkIndicator::Connected;
        hs.wifi = gfx::LinkIndicator::Off;
        hs.time_valid = gfx::extract_hm("2026-12-18 08:56", hs.time_hm);
        require(hs.time_valid, "extract_hm YYYY-MM-DD HH:MM");
        view.set_header_status(hs);
        for (auto th : {gfx::Theme::Dark, gfx::Theme::Light}) {
            view.set_theme(th);
            host.render();
            require(lv_obj_has_flag(bar.ble_label(), LV_OBJ_FLAG_HIDDEN), "ble connected icon-only");
            require(lv_obj_has_flag(bar.wifi_label(), LV_OBJ_FLAG_HIDDEN), "wifi off icon-only");
            require(std::strcmp(lv_label_get_text(bar.time_label()), "08:56") == 0 &&
                    !lv_obj_has_flag(bar.time_label(), LV_OBJ_FLAG_HIDDEN), "time HH:MM shown");
            require(view.bounds_ok(), "header connected bounds");
        }
    } else if (selected == "navigation") {
        const auto scene = desktop::make_scene(desktop::SceneKind::Normal, false);
        view.update(gfx::present(scene.snapshot, scene.trip));
        view.on_bluetooth(open_bluetooth, &g_bluetooth);
        view.on_wifi(open_wifi, &g_wifi);
        for (int page = 0; page < 5; ++page) {
            click(view.nav_button(static_cast<gfx::Page>(page)));
            host.render();
            require(view.page() == static_cast<gfx::Page>(page), "nav target");
            require(lv_obj_has_state(view.nav_button(static_cast<gfx::Page>(page)), LV_STATE_CHECKED), "nav checked");
            require(view.bounds_ok(), "nav bounds");
        }
        click(view.theme_button(gfx::Theme::Light)); host.render();
        require(view.theme() == gfx::Theme::Light && lv_obj_has_state(view.theme_button(gfx::Theme::Light), LV_STATE_CHECKED) &&
                !lv_obj_has_state(view.theme_button(gfx::Theme::Dark), LV_STATE_CHECKED), "theme light");
        click(view.theme_button(gfx::Theme::Dark)); host.render();
        require(view.theme() == gfx::Theme::Dark, "theme dark");
        click(view.bluetooth_button()); require(g_bluetooth == 1, "bluetooth callback");
        click(view.wifi_button()); require(g_wifi == 1, "wifi callback");
        // Wide 32-character SSID and SNTP timestamp must fit Settings rows without overlap.
        view.set_wifi_status("WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", true);
        view.set_time_text("2026-12-17 15:45");
        host.render();
        require(view.bounds_ok(), "settings wifi/time bounds");
        const auto count = view.object_count();
        for (int i = 0; i < 500; ++i) { view.update(gfx::present(scene.snapshot, scene.trip)); view.set_theme(i % 2 ? gfx::Theme::Light : gfx::Theme::Dark); }
        host.render();
        require(view.object_count() == count, "object growth");
        lv_mem_monitor_t before{}, after{};
        lv_mem_monitor(&before);
        for (int i = 0; i < 500; ++i) { view.update(gfx::present(scene.snapshot, scene.trip)); view.set_theme(i % 2 ? gfx::Theme::Light : gfx::Theme::Dark); }
        lv_mem_monitor(&after);
        require(after.free_size == before.free_size && lv_mem_test() == LV_RESULT_OK, "retained heap growth");
        std::cout << "objects=" << count << " LVGL_free=" << after.free_size << '\n';
    } else if (selected == "alerts") {
        const auto scene = desktop::make_scene(desktop::SceneKind::Normal, false);
        const auto drive = [&](double speed, double rpm, double coolant) {
            auto m = gfx::present(scene.snapshot, scene.trip);
            m.speed_kmh = speed; m.rpm_value = rpm; m.coolant_c = coolant;
            std::snprintf(m.speed.text.data(), m.speed.text.size(), "%.0f", speed);
            std::snprintf(m.rpm.text.data(), m.rpm.text.size(), "%.0f", rpm);
            m.rpm.ratio = static_cast<int>(rpm / 8000.0 * 10000.0);
            return m;
        };
        const auto text_is = [](lv_obj_t* object, unsigned hex) { return lv_color_eq(lv_obj_get_style_text_color(object, LV_PART_MAIN), lv_color_hex(hex)); };
        for (auto theme : {gfx::Theme::Dark, gfx::Theme::Light}) {
            const auto& p = gfx::palette(theme);
            view.set_theme(theme); view.set_page(gfx::Page::Drive);
            view.set_alerts(gfx::AlertConfig{});
            view.update(drive(64, 1850, 86)); host.render();
            require(view.speed_level() == gfx::Level::Normal && view.rpm_level() == gfx::Level::Normal, "levels normal");
            require(text_is(view.speed_object(), p.text) && text_is(view.rpm_object(), p.accent), "normal colours");
            view.update(drive(76, 3600, 86)); host.render();
            require(view.speed_level() == gfx::Level::Caution && view.rpm_level() == gfx::Level::Caution, "levels caution");
            require(text_is(view.speed_object(), p.warn) && text_is(view.rpm_object(), p.warn), "amber colours");
            capture(host, theme == gfx::Theme::Dark ? "alert-caution" : "alert-caution", gfx::Page::Drive, theme);
            view.update(drive(82, 5200, 86)); host.render();
            require(view.speed_level() == gfx::Level::Alarm && view.rpm_level() == gfx::Level::Alarm, "levels alarm");
            require(text_is(view.speed_object(), p.danger) && text_is(view.rpm_object(), p.danger), "red colours");
            require(view.bounds_ok(), "alarm text bounds");
            capture(host, "alert-alarm", gfx::Page::Drive, theme);
            view.update(drive(79, 4950, 86)); require(view.speed_level() == gfx::Level::Alarm && view.rpm_level() == gfx::Level::Alarm, "hysteresis hold");
            view.update(drive(77, 4850, 86)); require(view.speed_level() == gfx::Level::Caution && view.rpm_level() == gfx::Level::Caution, "hysteresis release");
            view.update(drive(30, 2600, 40)); require(view.rpm_level() == gfx::Level::Caution, "cold amber");
            view.update(drive(30, 3600, 40)); require(view.rpm_level() == gfx::Level::Alarm, "cold red");
            view.update(drive(30, 3600, 70)); require(view.rpm_level() == gfx::Level::Caution, "warm amber");
            auto stale = drive(200, 6500, 86);
            stale.speed.current = false; stale.rpm.current = false; stale.speed.state = "STALE"; stale.rpm.state = "STALE";
            view.update(stale); host.render();
            require(view.speed_level() == gfx::Level::Normal && view.rpm_level() == gfx::Level::Normal, "stale level");
            require(text_is(view.speed_object(), p.muted) && text_is(view.rpm_object(), p.muted), "stale is grey");
            capture(host, "alert-stale", gfx::Page::Drive, theme);
            auto off = gfx::AlertConfig{}; off.enabled = false; view.set_alerts(off);
            view.update(drive(120, 6000, 86));
            require(view.speed_level() == gfx::Level::Normal && view.rpm_level() == gfx::Level::Normal, "alerts off");
            view.set_alerts(gfx::AlertConfig{});
        }
        // Settings -> Storage SAVE LOG button + Alerts panel: open/close, controls, change notifications.
        static int save_clicks = 0;
        view.on_storage_save([](void* ctx) {
            ++save_clicks;
            static_cast<gfx::View*>(ctx)->set_storage_text("SAVED", gfx::Tone::Accent);
        }, &view);
        static int changes = 0; static gfx::AlertConfig last;
        view.on_alerts_changed([](void*, const gfx::AlertConfig& c) { ++changes; last = c; }, nullptr);
        view.set_theme(gfx::Theme::Dark);
        view.update(drive(64, 1850, 86));
        click(view.nav_button(gfx::Page::Settings)); host.render();
        require(!view.alerts_open() && view.bounds_ok(), "settings bounds");
        require(view.storage_save_button() != nullptr, "storage SAVE LOG button mounted");
        click(view.storage_save_button()); host.render();
        require(save_clicks == 1 && view.bounds_ok(), "storage SAVE LOG click & bounds");
        view.set_storage_text("USB BUSY", gfx::Tone::Warn); host.render();
        require(view.bounds_ok(), "storage USB BUSY bounds");
        view.set_storage_text("LOG 4 MB"); host.render();
        capture(host, "settings-with-alerts", gfx::Page::Settings, gfx::Theme::Dark);
        click(view.alert_button(gfx::View::AlertAction::Open)); host.render();
        require(view.alerts_open() && view.bounds_ok(), "panel open bounds");
        capture(host, "alerts-panel", gfx::Page::Settings, gfx::Theme::Dark);
        click(view.alert_button(gfx::View::AlertAction::Preset4)); host.render();
        require(view.alerts().speed_limit_kmh == 100 && changes == 1 && last.speed_limit_kmh == 100, "preset 100");
        click(view.alert_button(gfx::View::AlertAction::SpeedMinus));
        require(view.alerts().speed_limit_kmh == 95 && changes == 2, "speed minus");
        click(view.alert_button(gfx::View::AlertAction::Preset4)); click(view.alert_button(gfx::View::AlertAction::Preset4));
        require(changes == 3 && view.alerts().speed_limit_kmh == 100, "no change -> no notification");
        click(view.alert_button(gfx::View::AlertAction::CautionPlus));
        require(view.alerts().rpm_caution == 3600 && changes == 4, "caution plus");
        for (int i = 0; i < 20; ++i) click(view.alert_button(gfx::View::AlertAction::CautionPlus));
        require(view.alerts().rpm_caution == 4900 && view.alerts().rpm_alarm == 5000, "caution cannot reach alarm");
        for (int i = 0; i < 20; ++i) click(view.alert_button(gfx::View::AlertAction::AlarmMinus));
        require(view.alerts().rpm_alarm == 5000, "alarm cannot reach caution");
        for (int i = 0; i < 30; ++i) click(view.alert_button(gfx::View::AlertAction::AlarmPlus));
        require(view.alerts().rpm_alarm == 8000, "alarm max");
        click(view.alert_button(gfx::View::AlertAction::Enable)); click(view.alert_button(gfx::View::AlertAction::Cold));
        require(!view.alerts().enabled && !view.alerts().cold_rule, "toggles");
        host.render(); require(view.bounds_ok(), "panel bounds after edits");
        capture(host, "alerts-panel-edited", gfx::Page::Settings, gfx::Theme::Dark);
        view.set_theme(gfx::Theme::Light); host.render();
        require(view.bounds_ok(), "panel light bounds");
        capture(host, "alerts-panel", gfx::Page::Settings, gfx::Theme::Light);
        click(view.alert_button(gfx::View::AlertAction::Back)); host.render();
        require(!view.alerts_open() && view.bounds_ok(), "panel closed");
        click(view.alert_button(gfx::View::AlertAction::Open));
        click(view.nav_button(gfx::Page::Drive)); require(!view.alerts_open(), "leaving Settings closes the panel");
    } else if (selected == "bluetooth") {
        DemoBleEnv::radio = bluetooth::Radio::Ready;
        DemoBleEnv::phone = bluetooth::PhoneTimeStatus{};
        DemoBleLiveTransport bt_live;
        bluetooth::SimulatedTransport bt_sim;
        DemoBleStore bt_store;
        bluetooth::Device saved_vgate{};
        std::snprintf(saved_vgate.name, sizeof(saved_vgate.name), "%s", "IOS-Vlink");
        std::snprintf(saved_vgate.address, sizeof(saved_vgate.address), "%s", "D2:E0:2F:8D:56:06");
        saved_vgate.address_type = 1;
        bt_store.save(saved_vgate);

        bluetooth::GraphiteBluetoothView bview(
            {&DemoBleEnv::read, &DemoBleEnv::scan}, bt_live, bt_sim, &bt_store,
            {&DemoBleEnv::read_phone, &DemoBleEnv::start_phone, &DemoBleEnv::stop_phone,
             &DemoBleEnv::forget_phone, &DemoBleEnv::tick_phone});
        lv_obj_t* main_scr = lv_screen_active();
        bview.mount(main_scr);
        const auto scene = desktop::make_scene(desktop::SceneKind::Normal, true);
        const auto model = gfx::present(scene.snapshot, scene.trip);
        view.update(model);
        bview.set_badges(model.source_badge, model.ble_badge, model.obd_badge);

        // Opening with saved Vgate auto-connects Vgate; tapping PAIR PHONE disconnects Vgate and advertises BRVD.
        bview.open(gfx::Theme::Dark);
        bview.update(200);
        host.render();
        require(lv_screen_active() == bview.screen(), "bluetooth screen opened");
        require(bview.device_manager().state() == bluetooth::Link::Connected, "saved Vgate auto-connected");

        click(bview.phone_button());
        host.render();
        require(DemoBleEnv::phone.active && bview.device_manager().state() == bluetooth::Link::Disconnected,
                "PAIR PHONE paused Vgate and started phone CTS advertising");
        require(std::strcmp(lv_label_get_text(lv_obj_get_child(bview.phone_button(), 0)), "STOP PAIR") == 0,
                "phone button switched to STOP PAIR");

        // Simulate iPhone CTS time read completing and disconnecting -> Vgate automatically reconnects!
        DemoBleEnv::phone.active = false;
        DemoBleEnv::phone.state = bluetooth::PhoneSync::Synced;
        DemoBleEnv::phone.bonded = true;
        DemoBleEnv::phone.time_synced = true;
        std::snprintf(DemoBleEnv::phone.time_text, sizeof(DemoBleEnv::phone.time_text), "%s", "2026-12-18 09:35");
        std::snprintf(DemoBleEnv::phone.detail, sizeof(DemoBleEnv::phone.detail), "%s", "Synced 2026-12-18 09:35 -> Vgate");
        bview.update(400);
        bview.update(600);
        host.render();
        require(bview.device_manager().state() == bluetooth::Link::Connected && bt_live.starts >= 2,
                "Vgate automatically reconnected right after iPhone CTS sync disconnected");
        require(std::strcmp(lv_label_get_text(lv_obj_get_child(bview.phone_button(), 0)), "SYNC PHONE") == 0,
                "bonded phone shows SYNC PHONE");
        require(!lv_obj_has_flag(bview.forget_phone_button(), LV_OBJ_FLAG_HIDDEN),
                "UNPAIR PHONE visible when phone bonded");

        bview.set_theme(gfx::Theme::Light);
        host.render();
        click(bview.forget_phone_button());
        host.render();
        require(!DemoBleEnv::phone.bonded && lv_obj_has_flag(bview.forget_phone_button(), LV_OBJ_FLAG_HIDDEN),
                "UNPAIR PHONE cleared bond and hid button");
        click(bview.back_button());
        host.render();
        require(lv_screen_active() == main_scr, "returned to main screen from bluetooth");

        view.set_page(gfx::Page::Settings);
        view.set_time_text("2026-12-18 09:35");
        host.render();
        require(view.bounds_ok(), "settings bounds after BLE phone time sync");
    } else if (selected == "wifi") {
        DemoWifiEnv::radio = wifi::Radio::Ready;
        DemoWifiEnv::count = 0;
        DemoWifiTransport transport;
        DemoWifiStore store;
        wifi::GraphiteWifiView wview({&DemoWifiEnv::read, &DemoWifiEnv::scan, &DemoWifiEnv::set_enabled}, transport, &store);
        lv_obj_t* main_scr = lv_screen_active();
        wview.mount(main_scr);
        const auto scene = desktop::make_scene(desktop::SceneKind::Normal, true);
        const auto model = gfx::present(scene.snapshot, scene.trip);
        view.update(model);
        wview.set_badges(model.source_badge, model.ble_badge, model.obd_badge);

        wview.open(gfx::Theme::Dark);
        host.render();
        require(lv_screen_active() == wview.screen() && !wview.keyboard_open(), "wifi screen opened");

        // Scan 5 networks, page NEXT & PREVIOUS, select WPA2 network, and open virtual keyboard.
        click(wview.scan_button()); host.render();
        require(DemoWifiEnv::count == 5, "wifi scan populated");
        click(wview.next_button()); host.render();
        click(wview.previous_button()); host.render();
        click(wview.row_button(0)); host.render();
        require(std::strcmp(wview.manager().selected().ssid, "KuongPhone5G") == 0, "selected row 0");

        // Tapping CONNECT on an unsaved WPA2 network opens the virtual keyboard with JOIN disabled (< 8 chars).
        click(wview.action_button()); host.render();
        require(wview.keyboard_open(), "keyboard opened");
        require(lv_obj_has_state(wview.action_button(), LV_STATE_DISABLED), "JOIN disabled when empty");

        for (const char* p = "Brvd202"; *p; ++p) wview.type_char(*p);
        require(lv_obj_has_state(wview.action_button(), LV_STATE_DISABLED), "JOIN disabled at 7 chars");
        wview.type_char('6');
        wview.type_char('!');
        wview.backspace();
        require(std::strcmp(wview.password_buffer(), "Brvd2026") == 0, "typed & backspaced");
        require(!lv_obj_has_state(wview.action_button(), LV_STATE_DISABLED), "JOIN enabled at 8 chars");
        click(wview.show_hide_button()); host.render();
        require(wview.password_visible(), "password show toggle");
        capture(host, "wifi-keyboard", gfx::Page::Settings, gfx::Theme::Dark);

        // JOIN connects, closes keyboard, scrubs UI password buffer, persists to NVS, and reports SNTP time.
        click(wview.action_button());
        wview.update(500);
        host.render();
        require(!wview.keyboard_open() && wview.password_buffer()[0] == '\0', "keyboard closed & buffer scrubbed");
        require(wview.connected() && store.has && std::strcmp(store.creds.password, "Brvd2026") == 0, "connected & saved");
        capture(host, "wifi-connected", gfx::Page::Settings, gfx::Theme::Dark);

        // Light theme render check + Settings summary sync.
        wview.set_theme(gfx::Theme::Light); host.render();
        capture(host, "wifi-connected", gfx::Page::Settings, gfx::Theme::Light);
        char wifi_lbl[32]{}, time_lbl[32]{};
        wview.settings_wifi_label(wifi_lbl, sizeof(wifi_lbl));
        wview.settings_time_label(time_lbl, sizeof(time_lbl));
        require(std::strcmp(wifi_lbl, "KuongPhone5G") == 0 && std::strcmp(time_lbl, "2026-12-17 15:45") == 0, "settings sync labels");

        // Toggle radio OFF -> ON, forget saved, and return BACK to main screen.
        click(wview.off_button()); host.render();
        require(!wview.manager().enabled(), "wifi turned off");
        click(wview.on_button()); host.render();
        require(wview.manager().enabled(), "wifi turned on");
        click(wview.forget_button()); host.render();
        require(!wview.manager().has_saved() && !store.has, "wifi forgotten");
        click(wview.back_button()); host.render();
        require(lv_screen_active() == main_scr, "returned to main screen");

        view.set_page(gfx::Page::Settings);
        view.set_wifi_status(wifi_lbl, true);
        view.set_time_text(time_lbl);
        host.render();
        require(view.bounds_ok(), "settings bounds after live sync");
    } else if (selected == "determinism") {
        const auto scene = desktop::make_scene(desktop::SceneKind::Normal, false);
        show(host, view, scene, gfx::Page::Drive, gfx::Theme::Dark);
        std::vector<std::uint8_t> first(host.pixels.begin(), host.pixels.end());
        lv_obj_invalidate(lv_screen_active()); host.render();
        require(std::equal(first.begin(), first.end(), host.pixels.begin()), "RGB565 determinism");
    } else return 2;
    std::cout << "graphite " << selected << " PASS\n";
    return 0;
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
