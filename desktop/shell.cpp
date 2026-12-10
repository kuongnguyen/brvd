#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <lvgl.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

namespace {
constexpr int width = 800, height = 480, stride = width * 2;
constexpr std::size_t frame_bytes = stride * height;
static_assert(LV_COLOR_DEPTH == 16 && sizeof(std::uint16_t) == 2);
struct Capture {
    std::array<std::uint8_t, frame_bytes> pixels{};
    unsigned completed_frames = 0;
    bool valid = true;
};
Capture capture;
bool quit_requested = false;

void flush_finished(lv_event_t* event) {
    auto* display = static_cast<lv_display_t*>(lv_event_get_target(event));
    if (!lv_display_flush_is_last(display)) return;
    auto* buffer = lv_display_get_buf_active(display);
    if (!buffer || !buffer->data || buffer->header.w != width || buffer->header.h != height ||
        buffer->header.stride != stride || buffer->header.cf != LV_COLOR_FORMAT_RGB565 ||
        buffer->data_size < frame_bytes || lv_display_get_horizontal_resolution(display) != width ||
        lv_display_get_vertical_resolution(display) != height) {
        capture.valid = false;
        return;
    }
    // The official synchronous SDL flush has returned (present + flush_ready).
    std::memcpy(capture.pixels.data(), buffer->data, frame_bytes);
    ++capture.completed_frames;
}

int watch_event(void*, SDL_Event* event) {
    if (event->type == SDL_KEYDOWN && event->key.keysym.sym == SDLK_ESCAPE) quit_requested = true;
    return 0;
}

void label(lv_obj_t* parent, const char* text, int x, int y, bool large = false, std::uint32_t color = 0xebf3f7) {
    auto* object = lv_label_create(parent);
    lv_label_set_text(object, text);
    lv_obj_set_style_text_color(object, lv_color_hex(color), 0);
    lv_obj_set_style_text_font(object, large ? &lv_font_montserrat_28 : &lv_font_montserrat_14, 0);
    lv_obj_set_pos(object, x, y);
}

void make_smoke_view() {
    auto* screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x07111a), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    label(screen, "BRVD P1.7 / LVGL 9.4.0", 40, 32, true);
    label(screen, "SIMULATED - BLE OFF - OBD MOCK", 40, 85, false, 0x19cbe7);
    label(screen, "800 x 480 / RGB565 / SDL2 SOFTWARE", 40, 125, true);
    constexpr std::array<std::uint32_t, 4> colors{0xff0000, 0x00ff00, 0x0000ff, 0x19cbe7};
    for (std::size_t i = 0; i < colors.size(); ++i) {
        auto* swatch = lv_obj_create(screen);
        lv_obj_remove_style_all(swatch);
        lv_obj_set_pos(swatch, 40 + static_cast<int>(i) * 180, 195);
        lv_obj_set_size(swatch, 160, 80);
        lv_obj_set_style_bg_color(swatch, lv_color_hex(colors[i]), 0);
        lv_obj_set_style_bg_opa(swatch, LV_OPA_COVER, 0);
    }
    label(screen, "Glyph probe: --  -40  65.535  100%  215 \xc2\xb0" "C", 40, 310, true);
    label(screen, "U2 SHELL / NOT RC1 DASHBOARD / NO TELEMETRY", 40, 380);
    label(screen, "Close with Escape or X", 40, 425, false, 0x9cb3c0);
}

bool write_capture(const std::string& prefix) {
    if (!capture.valid || capture.completed_frames == 0) return false;
    std::ofstream raw(prefix + ".rgb565", std::ios::binary);
    raw.write(reinterpret_cast<const char*>(capture.pixels.data()), frame_bytes);
    if (!raw.good()) return false;
    std::ofstream ppm(prefix + ".ppm", std::ios::binary);
    ppm << "P6\n800 480\n255\n";
    for (std::size_t i = 0; i < frame_bytes; i += 2) {
        const unsigned pixel = capture.pixels[i] | (static_cast<unsigned>(capture.pixels[i + 1]) << 8);
        const unsigned r = (pixel >> 11) & 31, g = (pixel >> 5) & 63, b = pixel & 31;
        const std::array<char, 3> rgb{static_cast<char>((r << 3) | (r >> 2)),
            static_cast<char>((g << 2) | (g >> 4)), static_cast<char>((b << 3) | (b >> 2))};
        ppm.write(rgb.data(), rgb.size());
    }
    return ppm.good();
}

bool check_swatches() {
    constexpr std::array<unsigned, 3> expected{0xf800, 0x07e0, 0x001f};
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const std::size_t offset = (235 * width + 120 + i * 180) * 2;
        const unsigned actual = capture.pixels[offset] | (static_cast<unsigned>(capture.pixels[offset + 1]) << 8);
        if (actual != expected[i]) return false;
    }
    return true;
}
}

int main(int argc, char** argv) {
    std::string prefix = "u0-smoke", require_driver;
    unsigned duration = 0;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--capture") == 0 && i + 1 < argc) prefix = argv[++i];
        else if (std::strcmp(argv[i], "--auto-exit-ms") == 0 && i + 1 < argc) duration = static_cast<unsigned>(std::strtoul(argv[++i], nullptr, 10));
        else if (std::strcmp(argv[i], "--require-driver") == 0 && i + 1 < argc) require_driver = argv[++i];
        else { std::fprintf(stderr, "Invalid argument\n"); return 2; }
    }
    const std::uint16_t endian_probe = 1;
    if (*reinterpret_cast<const std::uint8_t*>(&endian_probe) != 1) return 3;
    SDL_SetMainReady();
    lv_init();
    auto* display = lv_sdl_window_create(width, height);
    if (!display || !lv_sdl_window_get_window(display) || !lv_sdl_window_get_renderer(display)) {
        std::fprintf(stderr, "SDL display creation failed: %s\n", SDL_GetError()); return 4;
    }
    const char* driver = SDL_GetCurrentVideoDriver();
    if (!driver || (!require_driver.empty() && require_driver != driver)) {
        std::fprintf(stderr, "Unexpected SDL driver: %s\n", driver ? driver : "NULL"); return 5;
    }
    if (lv_display_get_color_format(display) != LV_COLOR_FORMAT_RGB565) return 6;
    lv_sdl_window_set_title(display, "BRVD P1.7 U2 - 800x480 RGB565");
    lv_sdl_window_set_resizeable(display, false);
    lv_display_add_event_cb(display, flush_finished, LV_EVENT_FLUSH_FINISH, nullptr);
    SDL_AddEventWatch(watch_event, nullptr);
    make_smoke_view();
    lv_refr_now(display);
    if (!check_swatches() || !write_capture(prefix)) {
        std::fprintf(stderr, "Completed RGB565 capture validation failed; frames=%u valid=%d\n", capture.completed_frames, capture.valid); return 7;
    }
    int actual_width = 0, actual_height = 0;
    SDL_GetWindowSize(lv_sdl_window_get_window(display), &actual_width, &actual_height);
    if (actual_width != width || actual_height != height) return 8;
    SDL_version sdl_version{};
    SDL_GetVersion(&sdl_version);
    if (sdl_version.major != 2 || sdl_version.minor != 32 || sdl_version.patch != 10) return 9;
    std::printf("LVGL=%d.%d.%d SDL=%u.%u.%u DRIVER=%s WINDOW=%dx%d SHOWN=%u\n",
        LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR, LVGL_VERSION_PATCH, sdl_version.major, sdl_version.minor, sdl_version.patch,
        driver, actual_width, actual_height, static_cast<unsigned>(SDL_GetWindowFlags(lv_sdl_window_get_window(display)) & SDL_WINDOW_SHOWN));
    std::printf("RGB565_CAPTURE_PASS width=800 height=480 stride=1600 bytes=%zu completed_frames=%u capture=%s\n", frame_bytes, capture.completed_frames, prefix.c_str());
    std::fflush(stdout);
    const auto started = SDL_GetTicks();
    while (!quit_requested && lv_is_initialized() && lv_display_get_next(nullptr) != nullptr &&
           (duration == 0 || SDL_GetTicks() - started < duration)) {
        lv_timer_handler();
        SDL_Delay(5);
    }
    const bool was_initialized = lv_is_initialized();
    const bool window_closed = !was_initialized || lv_display_get_next(nullptr) == nullptr;
    SDL_DelEventWatch(watch_event, nullptr);
    lv_sdl_quit();
    if (lv_is_initialized()) lv_deinit();
    std::printf("ORDERLY_SHUTDOWN_PASS reason=%s\n", quit_requested ? "escape" : window_closed ? "window-close" : "auto-exit");
    return 0;
}
