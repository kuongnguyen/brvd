#pragma once
#include <lvgl.h>
#include <array>
#include <cstdint>
#include <functional>
#include <string>
namespace brvd::desktop {
struct Host {
    static constexpr std::size_t bytes=768000;
    std::array<std::uint8_t,bytes> pixels{};
    lv_display_t* display=nullptr;
    bool valid=true,quit=false;
    unsigned frames=0;
    double flush_us=0,capture_us=0;
    std::function<void(int)> key;
    Host();
    ~Host();
    void render();
    bool pump();
    bool capture(const std::string& prefix) const;
    const char* driver() const;
    void title(const std::string& value);
    static std::uint32_t now();
private:
    double flush_started_=0;
    static void event(lv_event_t*);
};
}
