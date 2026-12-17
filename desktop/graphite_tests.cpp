// Graphite Automotive UX5 view tests (LVGL 9.4.0 software render via the SDL dummy driver).
#include "graphite_scene.hpp"
#include "runtime.hpp"
#include "view.hpp"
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
void bluetooth(void* context) { ++*static_cast<int*>(context); }
}
int main(int argc, char** argv) try {
    require(argc == 2, "case required");
    const std::string_view selected = argv[1];
    if (selected == "lifecycle") {
        std::size_t expected_free = 0;
        for (int cycle = 0; cycle < 20; ++cycle) {
            {
                desktop::Host host; gfx::View view(lv_screen_active());
                const auto scene = desktop::make_scene(desktop::SceneKind::Normal, false);
                for (int page = 0; page < 5; ++page) show(host, view, scene, static_cast<gfx::Page>(page), page % 2 ? gfx::Theme::Light : gfx::Theme::Dark);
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
        // Source/BLE/OBD badges are mandatory on every screen and follow the snapshot source.
        for (bool live : {false, true}) {
            const auto scene = desktop::make_scene(desktop::SceneKind::Normal, live);
            const auto model = gfx::present(scene.snapshot, scene.trip);
            require(std::strcmp(model.source_badge, live ? "LIVE OBD" : "SIMULATED") == 0, "source badge");
            require(std::strcmp(model.ble_badge, live ? "BLE ON" : "BLE OFF") == 0, "ble badge");
            require(std::strcmp(model.obd_badge, live ? "OBD LIVE" : "OBD MOCK") == 0, "obd badge");
        }
    } else if (selected == "navigation") {
        const auto scene = desktop::make_scene(desktop::SceneKind::Normal, false);
        view.update(gfx::present(scene.snapshot, scene.trip));
        view.on_bluetooth(bluetooth, &g_bluetooth);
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
