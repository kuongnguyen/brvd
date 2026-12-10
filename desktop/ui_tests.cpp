#include "runtime.hpp"
#include "view.hpp"
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
brvd::Snapshot fixture(){brvd::Snapshot s;s.connection=brvd::Connection::Connected;const double values[]{255,16383.75,-40,100,65.535};for(int i=0;i<5;++i)s.signals[i]={values[i],0,brvd::Validity::Valid,true,brvd::Status::Ok,false};return s;}
int main(int argc,char** argv){try{
    require(argc==2,"case required");std::string selected=argv[1];
    brvd::desktop::Host host;brvd::ui::View view(lv_screen_active());auto s=fixture();
    if(selected=="format"){
        auto m=brvd::ui::present(s);require(std::strcmp(m.readings[1].text.data(),"16384")==0,"RPM rounding");require(std::strcmp(m.readings[4].text.data(),"65.5")==0,"voltage");require(m.readings[1].sweep==10000 && m.readings[2].sweep==0,"sweep only");
        for(auto& x:s.signals)x.value=0;auto z=brvd::ui::present(s);require(std::strcmp(z.readings[0].text.data(),"0")==0,"zero missing");
    }else if(selected=="validity"){
        for(auto validity:{brvd::Validity::Stale,brvd::Validity::Invalid,brvd::Validity::Unavailable}){s.signals[0].validity=validity;auto m=brvd::ui::present(s);require(std::strcmp(m.readings[0].text.data(),"--")==0 && m.readings[1].current,"independent validity");}
        s.connection=brvd::Connection::Disconnected;for(const auto& r:brvd::ui::present(s).readings)require(!r.current,"disconnect");
    }else if(selected=="bounds"){
        for(double rpm:{0.0,800.0,16383.75})for(double temperature:{-40.0,0.0,215.0}){s.signals[1].value=rpm;s.signals[2].value=temperature;view.update(s);host.render();require(view.bounds_ok(),"text/bounds");}
        s.connection=brvd::Connection::Disconnected;view.update(s);host.render();require(view.bounds_ok(),"disconnected text");
    }else if(selected=="reuse"){
        s.signals[0].validity=brvd::Validity::Stale;view.update(s);host.render();s.signals[0].validity=brvd::Validity::Valid;
        view.update(s);host.render();auto count=view.object_count();lv_mem_monitor_t before{},after{};lv_mem_monitor(&before);
        for(int i=0;i<1000;++i){s.signals[0].validity=i%2?brvd::Validity::Valid:brvd::Validity::Stale;view.update(s);host.render();}
        lv_mem_monitor(&after);require(count==view.object_count(),"object growth");require(after.free_size==before.free_size,"LVGL retained heap growth");require(lv_mem_test()==LV_RESULT_OK,"heap integrity");
        std::cout<<"objects="<<count<<" free_before="<<before.free_size<<" free_after="<<after.free_size<<'\n';
    }else return 2;
    view.update(fixture());host.render();require(host.valid && host.frames>0,"RGB565 flush");require(view.bounds_ok(),"final bounds");const char* capture=std::getenv("BRVD_TEST_CAPTURE_PREFIX");require(host.capture(capture?capture:"build-desktop-p17/U3-extreme"),"capture");
    std::cout<<selected<<" PASS\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
