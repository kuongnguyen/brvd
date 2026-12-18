// Interactive Graphite UX5 emulator (SDL window, mouse = touch). Fixtures are synthetic; saved trips are SAMPLE data.
// Keys: 1-5 page, D/L theme, N normal, X disconnected, S stale, E toggle saved trips (empty history), V live/sim badges,
//       C capture current frame, Esc close. `--shots <prefix>` renders the Journeys review set and exits (headless ok).
#include "graphite_scene.hpp"
#include "runtime.hpp"
#include "view.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <thread>
using namespace brvd;
namespace {
struct Demo {
    desktop::Host host;
    gfx::View view{lv_screen_active()};
    JourneyHistory history;
    desktop::SceneKind kind{desktop::SceneKind::Normal};
    bool live{false}, empty{false};
    std::string shot_prefix{"graphite-demo"};
    void fill_history() {
        history.clear();
        if (empty) return;
        struct Row { std::uint32_t km10, min, moving_min; std::uint32_t vmax, rpm, cool; double l; };
        const Row rows[] = {{62, 14, 10, 58, 3050, 88, 0.52}, {314, 48, 41, 92, 3480, 90, 2.31}, {128, 25, 17, 64, 2910, 87, 1.05},
                            {31, 9, 6, 41, 2650, 76, 0.31}, {489, 62, 55, 104, 3920, 91, 3.40}, {246, 38, 29, 76, 3120, 89, 1.92},
                            {94, 21, 13, 55, 2780, 85, 0.88}, {562, 71, 64, 98, 3600, 92, 3.77}, {157, 33, 22, 62, 3010, 88, 1.31},
                            {223, 40, 30, 71, 3260, 89, 1.79}, {78, 18, 11, 52, 2700, 82, 0.69}};
        std::uint32_t id = 17;
        for (const auto& r : rows) {
            TripRecord t; t.id = id++; t.distance_m = r.km10 * 100; t.engine_s = r.min * 60; t.moving_s = r.moving_min * 60;
            t.fuel_ml = static_cast<std::uint32_t>(r.l * 1000); t.fuel_distance_m = t.distance_m; t.max_speed_dkmh = r.vmax * 10;
            t.max_rpm = r.rpm; t.peak_coolant_c = static_cast<std::int32_t>(r.cool);
            t.flags = TripRecord::kFuel | TripRecord::kCoolant;
            history.upsert(t);
        }
    }
    void refresh() {
        const auto scene = desktop::make_scene(kind, live);
        view.update(gfx::present(scene.snapshot, scene.trip));
        view.refresh_journeys();
        char title[160];
        std::snprintf(title, sizeof title, "BRVD Graphite demo / %s / %s | 1-5 page, D L theme, N X S state, K stored codes, E empty history, V live, C capture, Esc",
                      live ? "LIVE badges" : "SIMULATED", empty ? "no saved trips" : "SAMPLE saved trips");
        host.title(title);
        host.render();
    }
    void click(int action) {
        auto* button = view.journey_button(action);
        if (button) lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
        host.render();
    }
    void shot(const char* tag) {
        host.render();
        if (!view.bounds_ok()) throw std::runtime_error(std::string("text bounds/overlap in ") + tag);
        if (!host.capture(shot_prefix + "-" + tag)) throw std::runtime_error("capture");
    }
    void set_state(desktop::SceneKind k, bool l, bool e) { kind = k; live = l; empty = e; fill_history(); view.set_history(&history); refresh(); }
};
}
int main(int argc, char** argv) try {
    Demo demo;
    if (!demo.host.valid) throw std::runtime_error("host");
    const bool shots = argc == 3 && std::strcmp(argv[1], "--shots") == 0;
    if (shots) demo.shot_prefix = argv[2];
    else lv_sdl_mouse_create();
    demo.fill_history();
    demo.view.set_history(&demo.history);
    demo.view.on_health_save([](void* ctx) {
        auto* d = static_cast<Demo*>(ctx);
        const auto scene = desktop::make_scene(d->kind, d->live);
        const auto m = gfx::present(scene.snapshot, scene.trip);
        char line[gfx::kHealthLogLineMax];
        const auto n = gfx::format_health_log(m, 1234, line, sizeof line);
        if (n > 0) {
            std::cout << "HEALTH_LOG_SAVED " << line << std::flush;
            d->view.set_health_save_status("SAVED", gfx::Tone::Accent);
        }
    }, &demo);
    demo.view.set_page(gfx::Page::Journeys);
    demo.refresh();
    if (shots) {
        for (auto theme : {gfx::Theme::Dark, gfx::Theme::Light}) {
            demo.view.set_theme(theme);
            const char* t = theme == gfx::Theme::Dark ? "dark" : "light";
            demo.set_state(desktop::SceneKind::Normal, false, false);  demo.shot((std::string("normal-") + t).c_str());
            demo.click(2); demo.shot((std::string("selected-") + t).c_str());                 // saved trip chosen from the chart
            demo.click(gfx::View::kJourneyOlder); demo.shot((std::string("older-") + t).c_str());
            demo.click(gfx::View::kJourneyLive); demo.shot((std::string("back-live-") + t).c_str());
            demo.set_state(desktop::SceneKind::Normal, true, false);   demo.shot((std::string("live-") + t).c_str());
            demo.set_state(desktop::SceneKind::Stale, true, false);    demo.shot((std::string("stale-") + t).c_str());
            demo.set_state(desktop::SceneKind::Disconnected, true, false); demo.shot((std::string("disconnected-") + t).c_str());
            demo.set_state(desktop::SceneKind::Normal, false, true);   demo.shot((std::string("empty-") + t).c_str());
        }
        demo.view.set_page(gfx::Page::Health);
        for (auto theme : {gfx::Theme::Dark, gfx::Theme::Light}) {
            demo.view.set_theme(theme);
            const std::string t = theme == gfx::Theme::Dark ? "dark" : "light";
            demo.view.set_health_tab(gfx::View::HealthTab::Codes);
            demo.set_state(desktop::SceneKind::Codes, true, false);        demo.shot(("health-codes-" + t).c_str());
            lv_obj_send_event(demo.view.health_save_button(), LV_EVENT_CLICKED, nullptr);
            demo.shot(("health-saved-" + t).c_str());
            demo.view.set_health_save_status("");
            demo.host.render(); lv_obj_send_event(demo.view.health_button(4), LV_EVENT_CLICKED, nullptr);
            demo.shot(("health-codes-page2-" + t).c_str());
            demo.set_state(desktop::SceneKind::Normal, false, false);      demo.shot(("health-nocodes-" + t).c_str());
            demo.set_state(desktop::SceneKind::Faults, true, false);       demo.shot(("health-nodata-" + t).c_str());
            demo.set_state(desktop::SceneKind::Disconnected, true, false); demo.shot(("health-disconnected-" + t).c_str());
            demo.set_state(desktop::SceneKind::Codes, true, false);
            demo.view.set_health_tab(gfx::View::HealthTab::Ready);         demo.shot(("health-ready-" + t).c_str());
            demo.view.set_health_tab(gfx::View::HealthTab::Engine);        demo.shot(("health-engine-" + t).c_str());
            demo.view.set_health_tab(gfx::View::HealthTab::Codes);
        }
        std::cout << "GRAPHITE_JOURNEYS_SHOTS_OK bounds_ok objects=" << demo.view.object_count() << '\n';
        return 0;
    }
    demo.host.key = [&demo](int key) {
        switch (key) {
        case '1': case '2': case '3': case '4': case '5': demo.view.set_page(static_cast<gfx::Page>(key - '1')); break;
        case 'd': demo.view.set_theme(gfx::Theme::Dark); break;
        case 'l': demo.view.set_theme(gfx::Theme::Light); break;
        case 'n': demo.kind = desktop::SceneKind::Normal; break;
        case 'k': demo.kind = desktop::SceneKind::Codes; demo.live = true; break;
        case 'x': demo.kind = desktop::SceneKind::Disconnected; break;
        case 's': demo.kind = desktop::SceneKind::Stale; break;
        case 'e': demo.empty = !demo.empty; demo.fill_history(); demo.view.set_history(&demo.history); break;
        case 'v': demo.live = !demo.live; break;
        case 'c': demo.shot("manual"); std::cout << "CAPTURED " << demo.shot_prefix << "-manual\n"; return;
        default: return;
        }
        demo.refresh();
    };
    std::cout << "GRAPHITE_DEMO_READY 800x480, mouse = touch (click chart bars, < > LIVE)\n" << std::flush;
    while (demo.host.pump()) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return 0;
} catch (const std::exception& error) {
    std::cerr << "GRAPHITE_DEMO_FAIL " << error.what() << '\n';
    return 1;
}
