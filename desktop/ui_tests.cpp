#include "runtime.hpp"
#include "view.hpp"
#include "playback.hpp"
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
    }else return 2;
    view.update(fixture());host.render();require(host.valid && host.frames>0,"RGB565 flush");require(view.bounds_ok(),"final bounds");const char* capture=std::getenv("BRVD_TEST_CAPTURE_PREFIX");require(host.capture(capture?capture:"build-desktop-p17/U3-extreme"),"capture");
    std::cout<<selected<<" PASS\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
