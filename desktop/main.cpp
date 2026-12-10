#include "runtime.hpp"
#include "view.hpp"
#include <chrono>
#include <iostream>
#include <thread>
int main(int argc,char** argv){
    try{
        std::string prefix="build-desktop-p17/dashboard";unsigned duration=0;
        for(int i=1;i<argc;++i){std::string arg=argv[i];if(arg=="--capture" && i+1<argc)prefix=argv[++i];else if(arg=="--auto-exit-ms" && i+1<argc)duration=std::stoul(argv[++i]);else return 2;}
        brvd::desktop::Host host;brvd::ui::View view(lv_screen_active());brvd::Snapshot snapshot;
        view.update(snapshot);host.render();
        if(!view.bounds_ok() || !host.capture(prefix))return 3;
        std::cout<<"U3_VIEW_PASS driver="<<host.driver()<<" 800x480 RGB565 bytes="<<host.bytes<<" objects="<<view.object_count()<<std::endl;
        const auto start=host.now();while(host.pump() && (!duration || host.now()-start<duration))std::this_thread::sleep_for(std::chrono::milliseconds(5));
        std::cout<<"ORDERLY_SHUTDOWN_PASS\n";return 0;
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
