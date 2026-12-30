#include "../src/net/replication.hpp"
#include "../src/fixes/coop_hud.hpp"
#include "../src/fixes/train_movie.hpp"
#include <cstdio>
#include <io.h>
#include <fcntl.h>
namespace em2dx { void log_line(const char*,...) {} }
#include "../src/net/train.hpp"
using namespace em2dx::net;
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"dialog failed at %d\n",__LINE__);return 1;} } while(0)

int main(int argc,char** argv) {
    if (argc==2) {
        _setmode(_fileno(stdin),_O_BINARY);
        _setmode(_fileno(stdout),_O_BINARY);
        bool train=!strcmp(argv[1],"train");
        std::vector<uint8_t> hud(train?em2dx::coop::kShopSize:em2dx::coop::kDiscHudSize);
        CHECK(fread(hud.data(),1,hud.size(),stdin)==hud.size());
        if (train) {CHECK(em2dx::coop::extendTrain(hud.data(),unsigned(hud.size())));}
        else CHECK(em2dx::coop::extendHud(hud.data(),unsigned(hud.size()),!strcmp(argv[1],"horizontal")));
        CHECK(fwrite(hud.data(),1,hud.size(),stdout)==hud.size());
        return 0;
    }
    // Standard CRC-32 check plus unaligned buffers and all tail lengths.
    const auto* digits=reinterpret_cast<const uint8_t*>("123456789");
    CHECK(em2dx::ui::movieCrc(digits,9)==0xcbf43926u);
    uint8_t data[258]{};
    uint32_t crc=~0u;
    for (unsigned i=0;i<257;++i) {
        data[i+1]=uint8_t(i*137);
        crc^=data[i+1];
        for (int bit=0;bit<8;++bit) crc=(crc>>1)^((crc&1)?0xedb88320u:0u);
        CHECK(em2dx::ui::movieCrc(data+1,i+1)==~crc);
    }
    DialogSync overlay;
    CHECK(overlay.observe(false,500,10,220,0));
    CHECK(overlay.absent(600) && !overlay.poll(false,900).turn);
    CHECK(overlay.observe(false,1000,10,220,0) && overlay.poll(false,1050).turn);
    CHECK(overlay.absent(2000) && !overlay.absent(10000));
    overlay.reconnect();
    CHECK(overlay.observe(false,60000,10,220,0));
    CHECK(!overlay.observe(false,91000,10,220,0));
    // A guest can close a timed prompt while the host answer is in flight.
    // Reopening the identical text must require a new host selection.
    for (bool retry:{false,true}) {
        DialogSync host,guest;
        CHECK(host.observe(true,10,10,220,1) && guest.observe(false,10,10,220,0));
        auto ready=guest.poll(false,20);
        CHECK(host.receive(true,ready,10,true));
        auto delayed=host.poll(true,30);
        CHECK(delayed.answer==1);
        guest.cancel();
        CHECK(guest.observe(false,40,10,220,0));
        auto reopened=guest.poll(false,50);
        if (retry) {host.reconnect();guest.reconnect();}
        CHECK(guest.receive(false,delayed,10,true) && !guest.dispatch(false));
        CHECK(host.receive(true,reopened,10,true));
        CHECK(!host.poll(true,100).answer);
        CHECK(host.reselect && host.observe(true,101,10,220,1) && !host.current.answer);
        CHECK(host.observe(true,105,10,220,0) && !host.reselect);
        CHECK(host.observe(true,110,10,220,2));
        CHECK(host.receive(true,ready,10,true));
        auto changed=host.poll(true,200);
        CHECK(changed.answer==2 && guest.receive(false,changed,10,true));
        CHECK(guest.dispatch(false)==2);
        guest.finish(false);
        CHECK(host.receive(true,guest.poll(false,250),10,true) && host.dispatch(true)==2);
        host.finish(true);
    }
    puts("Repeated prompt after native cancel rejected stale answer and ready, including reconnect");
    unsigned tickets=0;
    for (unsigned from=0;from<4;++from) for (unsigned mask=0;mask<8;++mask) {
        auto map=travel::key(Train::maps[from]);
        Train a(map),b(map);
        CHECK(!a.add(0,Train::names[from],true));
        for (unsigned i=0;i<3;++i) {
            auto card=Train::names[(from+1+i)%4];
            CHECK(a.add(i,card,(mask>>i)&1) && b.add(2-i,card,(mask>>i)&1));
        }
        CHECK(a.key() && a.key()==b.key() && a.pick(4)==Train::back);
        for (unsigned i=0;i<4;++i) {
            unsigned station=a.pick(i+1);
            if (!station) {CHECK(i<3 && !(mask&(1u<<i)));continue;}
            DialogSync host,guest;
            CHECK(host.observe(true,10,map,a.key(),station));
            CHECK(guest.observe(false,10,map,b.key(),0));
            CHECK(host.receive(true,guest.poll(false,20),map,true));
            CHECK(guest.receive(false,host.poll(true,30),map,true));
            CHECK(guest.dispatch(false)==station);
            if (station!=Train::back) CHECK(b.index(station)==2-int(i));
            guest.finish(false);
            CHECK(host.receive(true,guest.poll(false,40),map,false));
            CHECK(host.dispatch(true)==station);
            host.finish(true);
            ++tickets;
        }
    }
    CHECK(tickets==80);
    puts("80 train choices and cancellations passed across four stations and reversed card order");
    constexpr Positions spawn{{{1,2,3},{4,5,6}}};
    constexpr auto room=travel::key("meanstreet_south"),dest=travel::key("ost_center");
    const auto route=travel::identify(room,dest,"OST_Center.Main_Visit2");
    CHECK(route);
    for (unsigned answer:{1u,2u}) for (unsigned stage=0;stage<6;++stage) {
        Replication h,g;
        h.begin(true,room,123,60,spawn); g.begin(false,room,123,60,spawn);
        h.session=134;
        h.checkpoint=g.checkpoint=23;
        auto connect=[&]{
            auto a=h.hello(),b=g.hello();
            if (!g.receive(&a,sizeof(a)) || !h.receive(&b,sizeof(b))) return false;
            auto ar=h.header(Kind::Ready),br=g.header(Kind::Ready);
            return g.receive(&ar,sizeof(ar)) && h.receive(&br,sizeof(br));
        };
        CHECK(connect());
        CHECK(!h.dialog.dispatch(true) && !g.dialog.dispatch(false));
        CHECK(h.dialog.observe(true,100,room,221,answer));
        CHECK(h.dialog.observe(true,101,room,221,3-answer)); // first press wins
        CHECK(g.dialog.observe(false,100,room,222,3-answer));
        auto wrong=g.question(g.dialog.poll(false,102));
        CHECK(h.receive(&wrong,sizeof(wrong)) && !h.dialog.poll(true,102).answer);
        g.dialog.cancel();
        CHECK(g.dialog.observe(false,103,room,221,3-answer));
        auto bad=g.question({room,221,1,1});
        CHECK(!h.receive(&bad,sizeof(bad)) && !h.receive(&bad,sizeof(bad)-1));
        unsigned guestCalls=0,hostCalls=0;
        for (unsigned i=0;i<18;++i) {
            if (i==stage) {
                CHECK(h.reopen(h.level,spawn) && g.reopen(g.level,spawn));
                CHECK(connect());
            }
            auto now=200+100*i;
            auto deliver=[&](Replication& a,Replication& b,bool drop) {
                auto report=a.dialog.poll(a.host,now);
                if (!report.turn) return true;
                auto msg=a.question(report);
                auto previous=b.received;
                return drop || (b.receive(&msg,sizeof(msg)) && b.receive(&msg,sizeof(msg)) && b.received==previous);
            };
            CHECK(deliver(g,h,i==0 || (i>=2 && i<=5)));
            CHECK(deliver(h,g,i==0));
            if (auto decision=g.dialog.dispatch(false)) {
                CHECK(decision==answer && !guestCalls++);
                g.dialog.finish(false);
                auto arrived=g.arrive(dest,spawn,route);
                CHECK(h.receive(&arrived,sizeof(arrived)));
            }
            if (auto decision=h.dialog.dispatch(true)) {
                CHECK(decision==answer && guestCalls==1 && !hostCalls++);
                h.dialog.finish(true);
                auto arrived=h.arrive(dest,spawn,route);
                CHECK(g.receive(&arrived,sizeof(arrived)));
            }
        }
        CHECK(h.together() && g.together() && hostCalls==1 && guestCalls==1);
        CHECK(g.dialog.observe(false,4800,dest,221,0));
        auto stale=h.question({room,221,1,uint16_t(answer),1});
        CHECK(g.receive(&stale,sizeof(stale)) && !g.dialog.dispatch(false));
        CHECK(h.dialog.observe(true,4800,dest,221,answer));
        CHECK(!h.dialog.observe(true,184800,dest,221,answer));
    }
    puts("12 dialog reconnect cases passed, including lost acknowledgments after arrival");
    return 0;
}
