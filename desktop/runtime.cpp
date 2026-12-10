#define SDL_MAIN_HANDLED
#include "runtime.hpp"
#include <SDL.h>
#include <chrono>
#include <cstring>
#include <fstream>
#include <stdexcept>
namespace brvd::desktop {
namespace {
double microseconds(){return std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now().time_since_epoch()).count();}
int watch(void* data,SDL_Event* event){auto& host=*static_cast<Host*>(data);if(event->type==SDL_KEYDOWN){if(event->key.keysym.sym==SDLK_ESCAPE)host.quit=true;else if(host.key)host.key(event->key.keysym.sym);}return 0;}
}
Host::Host(){
    SDL_SetMainReady();lv_init();display=lv_sdl_window_create(800,480);
    if(!display || !lv_sdl_window_get_window(display) || !lv_sdl_window_get_renderer(display))throw std::runtime_error(SDL_GetError());
    if(lv_display_get_color_format(display)!=LV_COLOR_FORMAT_RGB565)throw std::runtime_error("RGB565 required");
    lv_sdl_window_set_resizeable(display,false);lv_sdl_window_set_title(display,"BRVD 0.1.0 Drive Focus RC1 / SIMULATED");
    lv_display_add_event_cb(display,event,LV_EVENT_FLUSH_START,this);lv_display_add_event_cb(display,event,LV_EVENT_FLUSH_FINISH,this);
    SDL_AddEventWatch(watch,this);
}
Host::~Host(){
    SDL_DelEventWatch(watch,this);
    if(lv_is_initialized()){while(auto* object=lv_display_get_next(nullptr))lv_display_delete(object);lv_sdl_quit();lv_deinit();}
}
void Host::event(lv_event_t* event){
    auto& host=*static_cast<Host*>(lv_event_get_user_data(event));
    if(lv_event_get_code(event)==LV_EVENT_FLUSH_START){host.flush_started_=microseconds();return;}
    host.flush_us=microseconds()-host.flush_started_;
    if(!lv_display_flush_is_last(host.display))return;
    auto* buffer=lv_display_get_buf_active(host.display);
    if(!buffer || buffer->header.w!=800 || buffer->header.h!=480 || buffer->header.stride!=1600 || buffer->header.cf!=LV_COLOR_FORMAT_RGB565 || buffer->data_size<bytes){host.valid=false;return;}
    auto begin=microseconds();std::memcpy(host.pixels.data(),buffer->data,bytes);host.capture_us=microseconds()-begin;++host.frames;
}
void Host::render(){lv_refr_now(display);}
bool Host::pump(){if(!lv_is_initialized() || !lv_display_get_next(nullptr))return false;lv_timer_handler();return !quit && lv_is_initialized() && lv_display_get_next(nullptr);}
bool Host::capture(const std::string& prefix) const {if(!valid || frames==0)return false;std::ofstream file(prefix+".rgb565",std::ios::binary);file.write(reinterpret_cast<const char*>(pixels.data()),bytes);return file.good();}
const char* Host::driver() const {return SDL_GetCurrentVideoDriver();}
void Host::title(const std::string& value){lv_sdl_window_set_title(display,value.c_str());}
std::uint32_t Host::now(){return SDL_GetTicks();}
}
