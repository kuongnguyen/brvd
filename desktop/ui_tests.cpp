#include "runtime.hpp"
#include "view.hpp"
#include "playback.hpp"
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <vector>
void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
brvd::Snapshot fixture(){brvd::Snapshot s;s.connection=brvd::Connection::Connected;const double values[]{255,16383.75,-40,100,65.535};for(int i=0;i<5;++i)s.signals[i]={values[i],0,brvd::Validity::Valid,true,brvd::Status::Ok,false};return s;}
int main(int argc,char** argv){try{
    require(argc==2,"case required");std::string selected=argv[1];
    if(selected=="lifecycle"){
        std::size_t expected_free=0;
        for(int cycle=0;cycle<20;++cycle){
            {brvd::desktop::Host h;brvd::ui::View v(lv_screen_active());brvd::desktop::Playback p;
            for(std::size_t id=0;id<10;++id){p.select(id,0);for(std::size_t j=0;j<p.frames.count;++j){v.update(p.frames.values[j].snapshot);h.render();require(v.bounds_ok(),"lifecycle layout");}}
            lv_mem_monitor_t memory{};lv_mem_monitor(&memory);if(cycle==0)expected_free=memory.free_size;
            require(v.object_count()==46 && memory.free_size==expected_free && lv_mem_test()==LV_RESULT_OK,"lifecycle heap/object trend");}
            require(!lv_is_initialized(),"LVGL shutdown incomplete");
        }std::cout<<"LIFECYCLE_PASS cycles=20 LVGL_free="<<expected_free<<'\n';return 0;
    }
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
    }else if(selected=="pipeline"){
        for(std::size_t i=0;i<10;++i){brvd::desktop::Playback p;p.select(i,0);const auto original=brvd::run_scenario(brvd::kScenarioIds[i]);require(original.passed && original.checks==p.result.checks && original.signature==p.result.signature,"scenario observer changed assertions/signature");
            for(std::size_t j=0;j<p.frames.count;++j){view.update(p.frames.values[j].snapshot);host.render();require(view.bounds_ok(),"actual pipeline bounds");require(p.frames.values[j].snapshot.source==brvd::Source::Simulated,"source");}
            std::cout<<brvd::kScenarioIds[i]<<" frames="<<p.frames.count<<" signature="<<p.result.signature<<'\n';}
    }else if(selected=="timeout"){
        brvd::desktop::Playback p;p.select(4,0);bool before=false,after=false;
        for(std::size_t i=0;i<p.frames.count;++i){const auto& f=p.frames.values[i];const auto m=brvd::ui::present(f.snapshot);
            if(std::strcmp(f.event.data(),"freshness_1999")==0){require(f.snapshot.timestamp==1999 && m.readings[0].current && m.readings[1].current,"1999 threshold");before=true;}
            if(std::strcmp(f.event.data(),"freshness_2000")==0){require(f.snapshot.timestamp==2000 && !m.readings[0].current && m.readings[1].current && std::strcmp(m.readings[0].text.data(),"--")==0,"2000 independent freshness");after=true;}}
        require(before && after,"freshness samples absent");
    }else if(selected=="recovery"){
        brvd::desktop::Playback p;p.select(6,0);bool reconnect=false,partial=false;
        for(std::size_t i=0;i<p.frames.count;++i){const auto& f=p.frames.values[i];const auto m=brvd::ui::present(f.snapshot);
            if(std::strcmp(f.event.data(),"reconnect")==0){for(const auto& r:m.readings)require(!r.current,"reconnect resurrected history");reconnect=true;}
            if(reconnect && std::strcmp(f.event.data(),"010D")==0){require(m.readings[0].current && !m.readings[1].current,"partial recovery");partial=true;}}
        require(reconnect && partial,"recovery samples absent");
    }else if(selected=="controls"){
        brvd::desktop::Playback p;p.control('n',0);auto frame=p.index;auto time=p.current().snapshot.timestamp;
        p.tick(100000);require(p.index==frame && p.current().snapshot.timestamp==time,"pause time advanced");p.control(' ',100000);p.tick(100499);require(p.index==frame,"resume skipped");p.tick(100500);require(p.index==frame+1,"resume did not advance");
        p.control('0',100501);require(p.scenario==9 && p.index==0,"switch");for(const auto& r:brvd::ui::present(p.current().snapshot).readings)require(!r.current,"cross-scenario leakage");p.control('n',100502);p.control('r',100503);require(p.index==0 && !p.playing,"restart/pause");
    }else if(selected=="normal"){
        const std::array<std::array<const char*,5>,4> expected{{{{"10","1500","--","4","--"}},{{"0","800","85","0","14.0"}},{{"100","2500","85","50","14.0"}},{{"0","0","0","0","0.0"}}}};
        for(std::size_t id=0;id<4;++id){brvd::desktop::Playback p;p.select(id,0);auto m=brvd::ui::present(p.frames.values[p.frames.count-1].snapshot);for(std::size_t signal=0;signal<5;++signal)require(std::strcmp(m.readings[signal].text.data(),expected[id][signal])==0,"decoded normal/zero presentation");}
    }else if(selected=="faults"){
        brvd::desktop::Playback p;p.select(7,0);bool invalid=false;
        for(std::size_t j=0;j<p.frames.count;++j){const auto& snapshot=p.frames.values[j].snapshot;if(snapshot.signals[0].validity==brvd::Validity::Invalid){auto m=brvd::ui::present(snapshot);require(!m.readings[0].current && std::strcmp(m.readings[0].text.data(),"--")==0 && snapshot.signals[0].value==42,"malformed history");invalid=true;}}
        require(invalid && p.frames.values[p.frames.count-1].snapshot.signals[0].value==43,"malformed recovery");
        p.select(8,0);bool unsupported=false;for(std::size_t j=0;j<p.frames.count;++j){const auto& snapshot=p.frames.values[j].snapshot;if(snapshot.signals[0].unsupported){auto m=brvd::ui::present(snapshot);require(!m.readings[0].current && std::strcmp(m.readings[0].state,"UNSUPPORTED")==0,"unsupported data visible");unsupported=true;}}require(unsupported,"unsupported fixture not observed");
    }else if(selected=="source"){
        brvd::desktop::Playback p;
        for(std::size_t id=0;id<10;++id){p.select(id,0);for(std::size_t j=0;j<p.frames.count;++j){view.update(p.frames.values[j].snapshot);host.render();unsigned markers=0;for(std::uint32_t k=0;k<lv_obj_get_child_count(lv_screen_active());++k){auto* child=lv_obj_get_child(lv_screen_active(),k);if(lv_obj_check_type(child,&lv_label_class)){const auto* t=lv_label_get_text(child);if(std::strcmp(t,"SIMULATED")==0 || std::strcmp(t,"BLE OFF")==0 || std::strcmp(t,"OBD MOCK")==0 || std::strcmp(t,"NOT IMPLEMENTED")==0)++markers;}}require(markers==4,"persistent source/trip markers");}}
    }else if(selected=="determinism"){
        brvd::desktop::Playback p;p.select(2,0);view.update(p.frames.values[p.frames.count-1].snapshot);host.render();std::vector<std::uint8_t> first(host.pixels.begin(),host.pixels.end());
        lv_obj_invalidate(lv_screen_active());host.render();require(std::equal(first.begin(),first.end(),host.pixels.begin()),"logical RGB565 determinism");std::cout<<"RGB565_PIXEL_DIFF=0 bytes=768000\n";
    }else return 2;
    if(selected=="format" || selected=="validity" || selected=="bounds" || selected=="reuse")view.update(fixture());
    else {brvd::desktop::Playback p;p.select(2,0);view.update(p.frames.values[p.frames.count-1].snapshot);}
    host.render();require(host.valid && host.frames>0,"RGB565 flush");require(view.bounds_ok(),"final bounds");const char* capture=std::getenv("BRVD_TEST_CAPTURE_PREFIX");require(host.capture(capture?capture:"build-desktop-p17/U3-extreme"),"capture");
    std::cout<<selected<<" PASS\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
