#include "../src/net/replication.hpp"
#include <cstdio>
#include "../src/net/recovery.hpp"
#include <limits>
using namespace em2dx::net;
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"party failed at %d\n",__LINE__);return 1;} } while(0)
template <class T> bool deliver(Replication& peer,const T& packet) {
    return peer.receive(&packet,sizeof(packet));
}
bool connect(Replication& a,Replication& b) {
    auto x=a.hello(),y=b.hello();
    if (!deliver(a,y) || !deliver(b,x)) return false;
    auto h=a.header(Kind::Ready),g=b.header(Kind::Ready);
    return deliver(a,g) && deliver(b,h);
}
int main() {
    const Positions start{{{1,2,3},{4,5,6}}},spawn{{{101,2,3},{104,5,6}}};
    Replication a,b;
    a.begin(true,9,42,60,start);b.begin(false,9,42,60,start);
    a.session=987;
    a.checkpoint=b.checkpoint=101;
    CHECK(connect(a,b) && a.pairedCheckpoint && b.pairedCheckpoint);
    {
        auto host=a,guest=b;
        host.hosted=guest.hosted=true;
        host.story.record(1,3);
        guest.story.record(1,4);
        CHECK(host.party.begin());
        auto pending=host.resetting();
        CHECK(!pending.story.present && deliver(guest,pending) && guest.story.value[1]==4);
        host.party.settled=true;host.party.here=spawn;
        host.story.record(storyCount-1,1);
        auto restored=host.resetting();
        CHECK(deliver(guest,restored) && guest.story==host.story);
        CHECK(guest.party.begin());
        auto forged=guest.resetting();
        forged.story=host.story;
        CHECK(!deliver(host,forged));
        CHECK(deliver(host,guest.resetting()));
    }
    {
        PartySync host;
        host.checkpoint=111;
        for(unsigned i=1;i<=22;i++) {
            CHECK(host.receive({1,1,spawn,111},i));
            CHECK(!host.follow(i*100,true,true));
            if (i==10) host.reconnect();
        }
        CHECK(!host.run && !host.requested);
    }
    {
        PartySync visitor{};
        CHECK(visitor.receive({1,0,{},321},1));
        CHECK(!visitor.beginLocal(false,true) && visitor.localBehind());
        CHECK(!visitor.followVisit(50,false,true));
        CHECK(!visitor.checkpoint);
        CHECK(visitor.receive({1,1,spawn,321},2));
        CHECK(!visitor.beginLocal(false,true) && !visitor.run);
        CHECK(!visitor.followVisit(100,true,true));
        CHECK(!visitor.followVisit(100,false,true));
        CHECK(!visitor.followVisit(500,false,true));
        visitor.reconnect();
        CHECK(!visitor.followVisit(501,false,true));
        for (unsigned i=1;i<=5;++i) {
            CHECK(visitor.receive({1,1,spawn,321},i));
            CHECK(!visitor.beginLocal(false,true) && visitor.localBehind());
            CHECK(visitor.followVisit(500+i*100,false,true)==(i==5));
        }
        CHECK(visitor.sameCheckpoint());
        CHECK(!visitor.nativeVisit(0,7,7) && !visitor.nativeVisit(322,7,7));
        CHECK(!visitor.nativeVisit(321,0,0) && !visitor.nativeVisit(321,7,8));
        CHECK(visitor.nativeVisit(321,7,7));
        {
            auto stalled=visitor;
            CHECK(!stalled.nativePending(1000));
            stalled.requested=1;
            CHECK(stalled.nativePending(1100) && stalled.nativePending(3599));
            CHECK(!stalled.nativePending(3600));
            stalled.requested=3;
            CHECK(stalled.nativePending(4100) && !stalled.nativePending(9100));
            CHECK(stalled.begin() && !stalled.nativePending(9200));
        }
        auto mirror=visitor;
        mirror.requested=1;
        CHECK(!mirror.beginLocal(false,true));
        mirror.requested=3;
        CHECK(mirror.beginLocal(false,true) && mirror.run==1);
        CHECK(visitor.begin());
        CHECK(!visitor.followVisit(1100,false,true));
        CHECK(!visitor.begin() && !visitor.mismatch());
        visitor.observe(1200,true,spawn);
        visitor.observe(1400,true,spawn);
        visitor.observe(1600,true,spawn);
        CHECK(visitor.report(11).arrived && visitor.finish(11));
        CHECK(!visitor.pending && !visitor.checkpoint);
        CHECK(visitor.beginLocal(false,false));
        PartySync leader{};
        CHECK(leader.beginLocal(true,false));
    }
    {
        Alignment a{};
        CHECK(!a.observe(50,9,1,spawn) && !a.observe(100,9,1,spawn));
        CHECK(!a.observe(150,9,2,spawn) && !a.observe(200,9,3,start));
        CHECK(!a.observe(210,9,4,start) && !a.observe(220,10,5,start));
        CHECK(!a.observe(800,10,6,start) && !a.observe(820,10,7,start));
        CHECK(a.observe(830,10,8,start) && !a.observe(850,10,7,start));
        CHECK(!a.observe(860,10,9,{}));
    }
    // Joining during a film needs the observed entrance as well as the
    // final checkpoint. An unrelated movie must not reuse that entrance.
    for (auto branch:{"ftl_prescottsarena.paint","ftl_prescottsarena.thinner"}) {
        const auto map=travel::prescottRoom, initial=travel::key(branch);
        const auto inside=travel::key("ftl_prescottsarena.inside");
        travel::OpeningStream opening{};
        opening.observe(10,map,initial,0);
        opening.observe(510,map,inside,77);
        opening.observe(16000,map,inside,77);
        CHECK(opening.entrance(map,inside,77)==initial);
        CHECK(!opening.entrance(map,inside,78) && !opening.entrance(map,initial,77));
        Replication h,g;
        h.begin(true,map,42,60,spawn);
        g.begin(false,travel::key("rbc_falls"),42,60,start);
        h.entry=inside;g.entry=travel::key("rbc_falls.main");
        h.session=86;h.checkpoint=200;g.checkpoint=201;
        auto intro=h.hello();
        intro.entrance=initial;
        CHECK(!deliver(g,intro));
        intro.introFilm=77;intro.entrance=g.entry;
        CHECK(!deliver(g,intro));
        intro.entrance=initial;
        CHECK(deliver(g,intro) && g.joinTarget==inside && g.joinEntrance==initial && g.borrowed);
        opening.observe(16100,map,inside,0);
        CHECK(!opening.entrance(map,inside,77));
        opening.observe(17000,0,0,0);
        opening.observe(17010,map,initial,0);
        opening.observe(26010,map,inside,78);
        CHECK(!opening.entrance(map,inside,78));
    }
    // Verify both handshake orders and reject bogus destination or mod data.
    for(auto entry:travel::entries) for(bool reverse:{false,true}) {
        auto map=travel::key(entry.substr(0,entry.find('.')));
        Replication h,g;
        auto town=travel::key("rbc_falls");
        h.begin(true,map,42,60,spawn);g.begin(false,town,42,90,start);
        h.entry=travel::key(entry);g.entry=travel::key("rbc_falls.main");
        h.session=55;h.checkpoint=100;g.checkpoint=101;
        auto x=h.hello(),y=g.hello();
        {
            Replication same;
            same.begin(false,map,42,60,spawn);
            same.entry=h.entry;
            same.checkpoint=h.checkpoint;
            auto matching=same;
            CHECK(deliver(matching,x) && matching.hosted && matching.borrowed && !matching.joinTarget);
            auto intro=x;
            intro.introFilm=99;
            CHECK(deliver(same,intro) && same.joinTarget==h.entry && same.borrowed);
            auto fake=y;
            fake.introFilm=99;
            fake.session=h.session;
            CHECK(!deliver(h,fake) && !h.introduced);
        }
        auto bad=x;
        bad.entry=travel::key("untrusted");
        CHECK(!deliver(g,bad) && !g.introduced);
        bad=x;bad.manifest++;
        CHECK(!deliver(g,bad) && !g.introduced);
        if(reverse) {CHECK(deliver(g,x) && deliver(h,y));}
        else {CHECK(deliver(h,y) && deliver(g,x));}
        CHECK(h.together() && g.together() && g.level==map && h.level==map);
        CHECK(g.borrowed && h.borrowed && g.checkpoint==100 && h.checkpoint==100);
        CHECK(g.joinTarget==(x.entry==y.entry?0:x.entry) && !h.joinTarget);
        CHECK(deliver(g,h.header(Kind::Ready)) && deliver(h,g.header(Kind::Ready)));
        CHECK(g.party.begin() && !deliver(h,g.resetting()) && !h.party.pending);
        CHECK(!h.party.run && h.level==map);
        h.resume(map,start);
        g.resume(map,spawn);
        CHECK(!deliver(h,g.hello()) && !h.party.pending && !h.party.run);
    }
    {
        auto host=a,guest=b;
        auto bad=host.resetting();
        CHECK(!deliver(guest,bad));
        bad.state.run=2;CHECK(!deliver(guest,bad));
        bad.state.run=1;bad.state.arrived=2;CHECK(!deliver(guest,bad));
        bad.state.arrived=1;CHECK(!deliver(guest,bad));
        bad.state.spawn=start;bad.state.spawn.player[1].x=std::numeric_limits<float>::quiet_NaN();
        CHECK(!deliver(guest,bad));
        bad.state.arrived=0;bad.state.spawn=spawn;
        CHECK(!deliver(guest,bad) && !guest.party.pending);
        CHECK(host.party.begin() && !host.party.begin());
        host.party.checkpoint=777;
        guest.party.checkpoint=777;
        auto first=host.resetting();
        CHECK(deliver(guest,first) && guest.party.localBehind());
        for (unsigned t=100;t<2000;t+=50) CHECK(!guest.party.follow(t,false,true));
        CHECK(!guest.party.follow(2000,false,false));
        for (unsigned t=2100;t<=3100;t+=100) {
            CHECK(deliver(guest,host.resetting()));
            CHECK(!guest.party.follow(t,true,true));
        }
        CHECK(!guest.party.compatible(3,true));
        host.resume(9,spawn);guest.resume(9,start);
        guest.checkpoint++;
        CHECK(!connect(host,guest));
    }
    {
        PartySync trial{};
        CHECK(trial.begin());
        trial.observe(100,true,start);
        trial.observe(250,false,start);
        trial.observe(410,true,start);
        trial.observe(900,true,start);
        trial.observe(1100,true,start);
        CHECK(!trial.settled);
        trial.observe(1250,true,start);
        CHECK(trial.holding(1250) && !trial.holding(15901));
        CHECK(trial.receive({1,1,spawn},1) && trial.mismatch());
        trial.report(7);
        CHECK(!trial.finish(7));
        CHECK(!trial.receive({1,1,start},2));
        CHECK(!trial.receive({1,0,{}},3));
        CHECK(!trial.begin());
    }
    {
        PartySync gate{};
        CHECK(gate.receive({1,0,{},321},1));
        CHECK(!gate.follow(1,false,true));
        CHECK(gate.receive({1,0,{},321},2));
        CHECK(!gate.follow(201,false,true));
        gate.checkpoint=123;
        CHECK(gate.mismatch() && !gate.follow(401,false,true));
        CHECK(!gate.receive({1,0,{},123},3));
        CHECK(!gate.receive({1,0,{},0},4));
        CHECK(!PartySync{}.compatible(0,true));
    }
    {
        PartySync changed{};
        changed.checkpoint=42;
        for (unsigned i=1;i<=5;++i) {
            CHECK(changed.receive({1,0,{},42},i));
            CHECK(changed.follow(i*100,false,true)==(i==5));
        }
        CHECK(!changed.confirmFollow(43) && changed.mismatch() && !changed.requested);
        CHECK(!changed.follow(600,false,true));
    }
    for (unsigned hz:{30,45,60,90,120}) for (unsigned retry=0;retry<4;retry++)
    for (unsigned delay:{0,350,1300,4200}) for (bool guestFirst:{false,true}) {
        auto host=a,guest=b;
        auto& lead=guestFirst?guest:host;
        auto& late=guestFirst?host:guest;
        lead.world.players[0]={1,5};
        lead.localAim.direction.x=1;
        Snapshot before{};
        CHECK(lead.sendFrame({1,0,255,2345},start,[&](auto p,int n){
            memcpy(&before,p,n);return late.receive(p,n);
        }));
        const int bytes=guestFirst?sizeof(InputFrame):sizeof(Snapshot);
        CHECK(late.remote.right && lead.party.begin());
        CHECK(!lead.sendFrame({},start,[](auto,int){return true;}));
        lead.party.checkpoint=late.party.checkpoint=202;
        auto lost=lead.resetting();
        CHECK(deliver(late,lead.resetting()));
        CHECK(late.party.localBehind() && !late.correction && !late.activeAim().present());
        CHECK(late.receive(&before,bytes) && deliver(late,lost) && !late.consume(true).right);
        unsigned calls=0,packets=0;
        bool reconnected=false;
        for (unsigned i=0;i<10*hz;i++) {
            unsigned t=100+1000*i/hz;
            if (t>=100+delay && !late.party.run) CHECK(late.party.begin());
            if (retry && !reconnected && t>=(retry==1?140u:retry==2?520u:820u)) {
                lead.resume(9,spawn);
                late.resume(9,late.party.run?spawn:start);
                CHECK(connect(host,guest));reconnected=true;
            }
            for (auto* from:{&host,&guest}) {
                auto& to=from==&host?guest:host;
                auto& party=from->party;
                if (!party.pending) {
                    CHECK(from->sendFrame({},spawn,[&](auto p,int n){return to.receive(p,n);}));
                    continue;
                }
                if (party.follow(t,from->host,true) && !calls) {
                    CHECK(!guestFirst && t>=500);
                    ++calls;
                }
                party.observe(t,party.run && t>=(&late==from?400+delay:180),spawn);
                if (party.finish(from->echoed)) continue;
                if (i%(hz/10)) continue;
                if (party.localBehind()) {CHECK(deliver(to,from->idle(true)));continue;}
                auto packet=from->resetting();
                if (++packets%4==2) continue;
                CHECK(deliver(to,packet) && deliver(to,packet));
            }
            if (!lead.party.pending && !late.party.pending && (!retry || reconnected)) break;
        }
        CHECK(!host.party.pending && !guest.party.pending && host.party.run==1 && guest.party.run==1);
        CHECK(guestFirst?!calls:(delay<1300 || calls==1));
        CHECK(host.sendFrame({},spawn,[&](auto p,int n){return guest.receive(p,n);}));
        CHECK(guest.correction && !guest.consume(true).right && !guest.world.players[0].current);
        CHECK(host.party.begin() && host.party.run==2 && !host.party.begin());
        host.arrive(89,start);
        CHECK(!host.party.run && !host.party.pending);
    }
    // Complete two wipes without leaving this room. A stale victory or
    // position from the first attempt cannot count as the second spawn.
    auto host=a,guest=b;
    for (unsigned run=1;run<=2;++run) {
        CHECK(host.party.begin() && guest.party.begin());
        auto pos=run==1?spawn:start;
        for (auto* p:{&host,&guest}) {
            p->party.checkpoint=777+run;
            for (unsigned i=1;i<=5;i++) p->party.observe(run*1000+i*100,true,pos);
        }
        auto old=host.resetting();
        CHECK(deliver(guest,old) && deliver(host,guest.resetting()));
        CHECK(host.party.sameCheckpoint() && host.party.finish(host.echoed));
        CHECK(!guest.party.finish(guest.echoed));
        CHECK(host.sendFrame({},pos,[&](auto p,int n){return guest.receive(p,n);}));
        CHECK(!guest.correction && guest.party.finish(guest.echoed));
        CHECK(host.party.run==run && guest.party.run==run && !guest.party.remoteCheckpoint);
        CHECK(deliver(guest,old) && !guest.party.pending);
    }
    PartySync wrap{};
    CHECK(wrap.begin() && wrap.receive({1,1,start},UINT32_MAX));
    wrap.observe(100,true,start);wrap.observe(300,true,start);wrap.observe(500,true,start);
    CHECK(wrap.report(UINT32_MAX).arrived && !wrap.finish(UINT32_MAX-1) && wrap.finish(0));
    puts("160 staggered party restart cases passed with loss, duplicates and reconnects");
}
