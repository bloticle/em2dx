#include <array>
#include "../src/net/replication.hpp"
#include <cstdio>
#include <limits>
#include "../src/net/recovery.hpp"
#include "../src/fixes/coop_clock.hpp"
#include "../src/fixes/arcade_loading.hpp"
using namespace em2dx::net;
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"replication failed at %d\n",__LINE__);return 1;} } while(0)
#include "race_script_test.hpp"
#include "../src/net/race_gates.hpp"
int main() {
    {
        // Rainbow Falls, guest tick 2330. The host is falling too, but
        // acknowledges the earlier, higher position after a packet gap.
        Replication r{};
        Prediction pred{};
        Positions here{{{1,1,1},{-13.04926f,-25.70294f,-178.14673f}}},next{};
        r.begin(false,23,13,60,here);
        r.tick=2330; r.ack=2325; r.received=35;
        r.authoritative=here;
        r.authoritative.player[1].y=-23.39556f;
        auto prev=here.player[1];
        prev.y=-25.46575f;
        pred.remember(2330,prev);
        prev.y=-24.36031f;
        pred.remember(2325,prev);
        pred.motion[1]={-24.4f,-25.23265f,-23.07022f,2328,0,33,2323,true,false,false};
        auto floor=pred;
        CHECK(pred.plan(r,here,next) && !distance2(next.player[1],here.player[1]));
        // A host that stayed on the ledge must still pull the guest back.
        floor.motion[1].hostY=r.authoritative.player[1].y;
        CHECK(floor.plan(r,here,next) && next.player[1].y>here.player[1].y);
    }
    for (unsigned hz:{30u,60u,90u,120u}) {
        WalkBasis basis;
        CHECK(basis.sample({1,0},true,hz).x==1);
        for(unsigned j=0;j<hz/20;++j) CHECK(basis.sample({},true,hz).x==1);
        CHECK(!basis.sample({},true,hz).present());
        basis.sample({1,0},true,hz);
        CHECK(!basis.sample({},false,hz).present() && !basis.sample({},true,hz).present());
    }
    {
        using namespace em2dx::guest_loading;
        begin(100);
        CHECK(until.load()==180100);
        CHECK(!filmReady(0,0,1,1,30,40,0));
        CHECK(!filmReady(5,6,1,1,30,40,0));
        CHECK(!filmReady(5,5,1,2,30,40,0));
        CHECK(!filmReady(5,5,1,1,30,40,251));
        CHECK(!filmReady(5,5,1,1,30,181,0));
        CHECK(filmReady(5,5,1,1,180,30,250));
        end();
        CHECK(!until.load());
    }
    {
        PathDrift drift{};
        for (unsigned t=100;t<4600;t+=100) CHECK(!drift.observe(42,true,t));
        CHECK(drift.observe(42,true,4600));
        CHECK(!drift.observe(42,false,4700) && !drift.name);
        CHECK(!drift.observe(42,true,4800) && !drift.observe(42,true,10000));
        CHECK(drift.samples==1);
        Replication p{};
        Pad shot{};shot.right=255;
        Aim ray{{1,0,0},{0,0,1}};
        CHECK(p.shotRay(shot,ray).present());
        CHECK(p.shotRay(shot,{}).present());
        CHECK(!p.shotRay(shot,{}).present());
        p.shotRay(shot,ray);
        p.clearActions();
        CHECK(!p.shotRay(shot,{}).present());
        p.shotRay(shot,ray);
        shot.left=255;shot.right=0;
        CHECK(!p.shotRay(shot,{}).present());
    }
    {
        // The guest has its own unrelated save. A checkpoint advance in
        // the same level must supersede the original Hello entry on death.
        constexpr auto map=CastleState::room,first=travel::key("darkbeautycastle_v1.stream_1"),
                       third=travel::key("darkbeautycastle_v1.stream_3");
        Replication h{},g{};
        for (auto p:{&h,&g}) {
            p->begin(p==&h,map,3,60,{});
            p->ready=p->hosted=p->introduced=true;p->session=71;p->remoteLevel=map;
        }
        ScriptClock clock{};
        CHECK(clock.sample(map,5)==1 && clock.sample(map,5.5f)==501);
        auto timed=ScriptHold{h.idle(false),121,0,{43333,100000}};
        CHECK(g.receive(&timed,sizeof timed) && g.remoteHold && g.remoteScriptTime==121);
        CHECK(g.worldTime.simulated==43333 && g.worldTime.wall==100000);
        CHECK(clock.ahead(501,g.remoteScriptTime,10) && !clock.ahead(501,g.remoteScriptTime,460));
        CHECK(!clock.ahead(192,g.remoteScriptTime,50) && !clock.ahead(501,0,0));
        timed.h=g.idle(false);
        CHECK(!h.receive(&timed,sizeof timed));
        timed.h=h.idle(false);timed.time=ScriptClock::limit+1;
        CHECK(!g.receive(&timed,sizeof timed));
        auto standing=h.idle(true);
        CHECK(g.receive(&standing,sizeof standing) && !g.remoteHold && !g.remoteScriptTime);
        CHECK(clock.sample(0,0)==0 && clock.sample(map,40)==1);
        WorldPacket prev{};
        auto exchange=[&](Replication& from,Replication& to) {
            return from.scripts.flush(from.host,[&](auto s) {
                prev=from.worldPacket(s);
                return to.receive(&prev,sizeof prev);
            });
        };
        auto& host=h.scripts;auto& guest=g.scripts;
        host.publish(map,first);
        CHECK(exchange(h,g) && guest.entry==first);
        auto stale=prev;
        host.publish(map,third);
        CHECK(exchange(h,g) && guest.entry==third);
        CHECK(g.receive(&stale,sizeof stale) && guest.entry==third);
        CHECK(g.redirectRespawn(true,true,true,travel::key("rbc_falls"),guest.entry));
        CHECK(!guest.poll(false,11,1) && !host.poll(true,11,12));
        CHECK(exchange(h,g) && exchange(g,h) && !guest.poll(false,11,15));
        CHECK(exchange(h,g) && guest.poll(false,11,16) && host.poll(true,11,17));
        CHECK(!host.poll(true,11,18) && exchange(h,g) && !guest.poll(false,11,19));
        CHECK(!host.poll(true,11,20) && exchange(g,h) && exchange(h,g));
        CHECK(host.poll(true,11,23) && guest.poll(false,11,24));
        CHECK(!host.poll(true,11,25) && exchange(h,g) && !guest.poll(false,11,26));
        CHECK(exchange(g,h));
        // Lose the release when the connection closes. The host has
        // already advanced to the next call when the guest reconnects.
        CHECK(host.flush(true,[](auto){return true;}));
        CHECK(host.poll(true,11,27) && !host.poll(true,11,28));
        host.retry();
        CHECK(exchange(h,g) && guest.poll(false,11,29));
        CHECK(!guest.poll(false,11,30) && exchange(g,h) && exchange(h,g));
        CHECK(guest.poll(false,11,31) && host.poll(true,11,32));
        CHECK(host.submit({1,2,7,0}) && host.submit({2,1,8,0}));
        CHECK(exchange(h,g) && guest.pending() && guest.pending()->id==7);
        guest.applied++;
        CHECK(exchange(g,h) && host.ack==1);
        host.retry();
        CHECK(exchange(h,g) && guest.queued==2 && guest.pending()->id==8);
        guest.applied++;
        host.retry();
        CHECK(exchange(h,g) && !guest.pending() && exchange(g,h) && host.ack==2);
        auto invalid=h.worldPacket({WorldSignal::Baseline,host.generation,0,0,1234});
        CHECK(!g.receive(&invalid,sizeof invalid));
        invalid=g.worldPacket({WorldSignal::Action,host.generation,1,0,0,{1,2,7,0}});
        CHECK(!h.receive(&invalid,sizeof invalid));
        CHECK(!host.submit({1,2,0,0}) && !host.submit({1,2,7,NAN}));
        CHECK(!host.submit({1,2,81,0}) && !host.submit({1,2,508,0}));
        CHECK(!host.submit({0,0,537,0}) && !host.submit({1,2,7,1}));
        CHECK(!host.submit({0,0,508,3.14f}) && !host.submit({123,0,508,3.f,NAN,1}));
        CHECK(host.submit({123,0,508,3.14f,18.f,1}) && host.submit({0,0,536,0}));
        CHECK(exchange(h,g) && guest.pending()->travel==18.f && guest.pending()->reversed==1);
        MechanismPacket moving{};
        h.stamp(moving);
        moving.objects[0]={123,0,.5f,22.f,1};
        moving.objects[1]={234,342,.6f,3.f,0,1.f};
        moving.count=2;
        CHECK(g.receive(&moving,moving.bytes()) && g.mechanisms.count==2);
        CHECK(!h.receive(&moving,moving.bytes()) && !g.receive(&moving,moving.bytes()-1));
        auto bogus=moving;
        bogus.objects[0].motion=NAN;
        CHECK(!g.receive(&bogus,bogus.bytes()));
        bogus=moving;bogus.objects[1].position=1.1f;
        CHECK(!g.receive(&bogus,bogus.bytes()));
        bogus=moving;bogus.objects[1]=bogus.objects[0];
        CHECK(!g.receive(&bogus,bogus.bytes()));
        bogus=moving;bogus.count=100;
        CHECK(!g.receive(&bogus,sizeof bogus));
        auto local=moving.objects[1];
        local.position=.25f;
        CHECK(moving.objects[1].phaseCorrection(local)==.04f);
        local.segment++;
        CHECK(moving.objects[1].phaseCorrection(local)==0);
        g.mechanisms.count=0;
        CHECK(g.receive(&moving,moving.bytes()) && !g.mechanisms.count);
        host.publish(map,first,true);
        CHECK(exchange(h,g) && guest.generation==2 && guest.applied==0);
        moving.h.sequence++;
        CHECK(g.receive(&moving,moving.bytes()) && !g.mechanisms.count);
        auto prior=h.worldPacket({WorldSignal::Action,1,1,0,0,{1,2,7,0}});
        CHECK(g.receive(&prior,sizeof prior) && !guest.pending());
        CHECK(!host.poll(true,7,1000) && exchange(h,g));
        CHECK(!guest.poll(false,8,1001) && !guest.poll(false,8,22000) && guest.failed);
        CHECK(!host.poll(true,7,22000) && host.failed);
        const auto room=travel::key("rbc_falls"),entry=travel::key("rbc_falls.machineroomv1");
        Positions spawn{{{1,2,3},{2,3,4}}};
        {
            // Host script selected a campaign map without crossing a projector.
            // The visitor may have no idea where to go, or may already have
            // loaded the same level natively before receiving the arrival.
            const auto dragon=travel::key("ftl_blotworxdragon"),main=travel::key("ftl_blotworxdragon.main");
            CHECK(travel::directStream(map,dragon,main));
            CHECK(!travel::directStream(map,dragon,third));
            CHECK(!travel::directStream(travel::key("ftl_gulch"),dragon,main));
            CHECK(!travel::directStream(travel::prescottRoom,travel::key("meanstreet_south"),
                                        travel::key("meanstreet_south.visit1")));
            CHECK(!travel::directStream(travel::derby,dragon,main));
            SceneFlags before{},after{};
            CHECK(before.record(0,1) && after.record(0,0) && before.record(1,-1) &&
                  after.record(1,1) && after.record(2,0) && before.record(3,1));
            auto flags=after.atEntrance(before);
            CHECK(flags.read(0)==1 && flags.read(1)==-1 && flags.read(2)==0 &&
                  flags.read(3)==-2 && after.read(0)==0);
            auto a=h,b=g,c=g;
            auto arrival=a.arrive(dragon,spawn,0,main);
            CHECK(arrival.entry==main && !arrival.route);
            auto forged=arrival;
            forged.entrance=third;
            CHECK(!b.receive(&forged,sizeof forged));
            forged.entrance=main; forged.entry=0;
            CHECK(!b.receive(&forged,sizeof forged));
            CHECK(b.receive(&arrival,sizeof arrival) && b.respawnEntry==main && !b.respawnCheckpoint);
            auto reply=b.arrive(dragon,spawn,0,main);
            CHECK(!reply.entry && !b.respawnEntry && b.together());
            CHECK(a.receive(&reply,sizeof reply) && a.together());
            c.arrive(dragon,spawn);
            CHECK(c.receive(&arrival,sizeof arrival) && c.together() && !c.respawnEntry);
            const auto arena=travel::prescottRoom,inside=travel::key("ftl_prescottsarena.inside");
            const auto paint=travel::key("ftl_prescottsarena.paint");
            travel::Landing landing{};
            CHECK(!landing.observe(1000,dragon,arena,0,paint));
            CHECK(!landing.observe(1199,dragon,arena,0,inside));
            CHECK(landing.observe(1370,dragon,arena,0,inside) && landing.initial==paint);
            auto transition=a.arrive(arena,spawn,0,inside);
            transition.entrance=landing.initial;
            CHECK(b.receive(&transition,sizeof transition) && b.respawnEntry==inside && b.loadEntrance==paint);
            reply=b.arrive(arena,spawn,0,inside);
            CHECK(b.together() && !b.loadEntrance && !b.respawnEntry && !reply.entrance);
            CHECK(a.receive(&reply,sizeof reply) && a.together());
            const auto yard=travel::key("ftl_floatgraveyard");
            const auto branch=travel::identify(yard,arena,"ftl_prescottsarena.paint");
            landing={};
            CHECK(branch && !landing.observe(1000,yard,arena,branch,paint));
            CHECK(!landing.observe(1200,yard,arena,0,inside));
            CHECK(landing.observe(1400,yard,arena,0,inside) && landing.entry==branch);
            CHECK(!landing.observe(1800,yard,arena,0,inside) && !landing.entry);
        }
        h.party.pending=g.party.pending=true;
        g.party.other=1;g.party.remoteCheckpoint=234;
        auto arrival=h.arrive(room,spawn,0,entry);
        CHECK(arrival.entry==entry && !arrival.route);
        arrival.entry=third;
        CHECK(!g.receive(&arrival,sizeof arrival));
        arrival.entry=entry;
        CHECK(g.receive(&arrival,sizeof arrival) && !g.party.pending && g.respawnEntry==entry);
        CHECK(g.matchingRespawn(234) && !g.matchingRespawn(0) && !g.matchingRespawn(235));
        Positions entrance{{{-16,4,-23},{-18,4,-23}}};
        auto wrong=g;
        wrong.arrive(room,entrance,0,third);
        CHECK(wrong.incompatible && wrong.respawnEntry);
        auto reply=g.arrive(room,entrance,0,entry);
        CHECK(!g.respawnEntry && !g.matchingRespawn(234) && distance2(reply.start.player[0],spawn.player[0])==0);
        reply.entry=entry;
        CHECK(!h.receive(&reply,sizeof reply));
        reply.entry=0;
        CHECK(h.receive(&reply,sizeof reply) && h.together() && g.together());
    }
    {
        // Ten host updates per second at the engine's 33 ms ceiling.
        // The guest continues all 120 local polls. Samples may be absent,
        // delayed or cross both wrap points with unrelated clock origins.
        for (unsigned hz:{30u,60u,120u}) {
            GuestClock clock{};
            unsigned elapsed=0;
            for (unsigned poll=0;poll<10*hz;++poll) {
                unsigned n=poll/(hz/10);
                if (n%9!=3)
                    clock.observe(0xfffffff0u+n,{0xfffffff0u+n*33333u,100000*n},
                                  {elapsed,1000000*poll/hz});
                auto cap=GuestClock::cap(30,clock.scale(),1./hz);
                CHECK(cap>=30 && cap<=hz*10);
                elapsed+=1000000/(std::max)(hz,cap);
            }
            CHECK(elapsed>3300000 && elapsed<3360000);
            CHECK(clock.scale()>.30f && clock.scale()<.37f);
            CHECK(clock.sceneScale(133,100,100)>.30f && clock.sceneScale(133,100,100)<.37f);
            CHECK(clock.sceneScale(165,100,0)<.15f && clock.sceneScale(165,100,221)==1.f);
            clock.observe(123,{7500000,11000000},{elapsed,10000000});
            CHECK(clock.scale()==1.f);
        }
        CHECK(GuestClock::cap(30,1.f,.01)==30 && GuestClock::cap(0,.3f,.01)==0);
        CHECK(GuestClock::cap(30,.3f,.6)==30 && GuestClock::cap(30,.3f,0)==30);
        GuestClock jitter{};
        jitter.observe(1,{4000,3000},{1000,0});
        jitter.observe(3,{36000,35000},{39000,0});
        CHECK(jitter.scale()==1.f);
        jitter.observe(5,{68000,67000},{130000,0});
        CHECK(jitter.scale()==1.f);
        jitter.observe(4,{0,0},{0,0});
        CHECK(jitter.scale()==1.f);
        CastleState state{CastleState::Tool,0,0};
        CHECK(state.valid(CastleState::room,false) && !state.valid(1,false));
        state={CastleState::Turning,2,7123};
        CHECK(state.valid(CastleState::room,true) && !state.valid(CastleState::room,false));
        state.flags|=CastleState::Released;
        CHECK(!state.valid(CastleState::room,true));
    }
    for (unsigned hz:{30u,45u,60u,90u,120u}) for (uint8_t event:{2,4,6,8}) {
        using namespace cars;
        DerbyRun origin{},replica{};
        RaceStart hs{},gs{};
        Replication a{},b{};
        a.host=true;
        a.level=b.level=travel::derby;
        a.pairedCheckpoint=b.pairedCheckpoint=true;
        b.rate=hz;
        auto& host=a.localRace;
        auto& guest=b.localRace;
        const auto duration=float(durations[event]);
        host={duration,duration,1,1,event,0,0,9};
        guest={duration,duration,1,1,event,0,0,10};
        unsigned replacement=0;
        auto home=[&](unsigned n){return (n==1?replacement:0)+n;};
        auto away=[&](unsigned n){return home(n)+500;};
        auto missing=[](unsigned n){return n==60?0u:n;};
        auto duplicate=[](unsigned n){return n==60?59u:n;};
        auto never=[](unsigned,unsigned,unsigned){return false;};
        for (unsigned tick=0;tick<=4*hz;++tick) {
            const auto ms=1000*tick/hz;
            gs.poll(guest,host,false,ms,replica.prepare(guest,false,ms,missing));
            hs.poll(host,guest,true,ms,origin.prepare(host,true,ms,duplicate));
            CHECK(!guest.partner && !host.go && !replica.armed && !origin.armed);
        }
        CHECK(hs.timedOut && gs.timedOut && !hs.holding && !gs.holding);
        CHECK(replica.passThrough(19,away(1),away));
        ++host.run;++guest.run;
        gs.poll(guest,host,false,4001,replica.prepare(guest,false,4001,away));
        hs.poll(host,guest,true,4002,origin.prepare(host,true,4002,home));
        gs.poll(guest,host,false,4003,replica.prepare(guest,false,4003,away));
        CHECK(host.paired(guest));
        a.remoteRace=guest;b.remoteRace=host;
        origin.sync(a,4004,home,never);
        replica.sync(b,4004,away,never);
        CHECK(replica.armed && origin.armed && !replica.passThrough(19,away(1),away));
        replacement=100;
        CHECK(replica.passThrough(20,501,away) && origin.passThrough(19,1,home));
        CHECK(!origin.source.count && origin.passThrough(20,home(1),home));
        CHECK(origin.source.count==1 && origin.source.hits[0]==129);
        ++host.score;
        origin.sync(a,4005,home,never);
        b.remoteRace=host;b.derbyHits=a.derbyHits;
        b.correction=true;b.tick=b.ack=8;
        unsigned applied=0;
        auto fire=[&](unsigned n,unsigned d,unsigned id){
            ++applied;
            return n==1 && d==2 && id==away(1);
        };
        auto unloaded=[&](unsigned n){return n==1?0u:away(n);};
        replica.sync(b,4006,unloaded,fire);
        CHECK(!applied);
        replica.sync(b,4007,away,fire);
        replacement=200;
        CHECK(!replica.passThrough(20,away(1),away));
        replica.sync(b,4008,away,fire);
        CHECK(applied==1 && replica.receiver.dispatched==1);
    }
    puts("Derby roster: 4 events, 5 rates, timeout, retry, empty grant, ID reuse, streaming and pending score passed.");
    for (unsigned hz:{30u,45u,60u,90u,120u}) for (uint8_t event:{2,4,6,8}) {
        using namespace cars;
        Race host{float(durations[event]),58,1,1,event,1,0,102,41};
        Race here{host.duration,58,1,1,event,0,0,41,102};
        DerbySource source{};
        source.run=102;source.partner=41;
        DerbyReceiver remote{};
        unsigned calls=0,seen=0,car=0;
        bool visible=false;
        auto step=[&](const DerbyHits& packet,unsigned age=1) {
            return remote.advance(travel::derby,here,host,packet,age,hz,[&](unsigned n,unsigned d) {
                if (!visible) return false;
                seen=n;car=d;++calls;
                return true;
            });
        };
        CHECK(source.confirmed(host,here).valid(travel::derby,host));
        source.record(0,1);source.record(61,1);source.record(2,3);
        CHECK(!source.count);
        // Drop the entire first lap, including consecutive hits from both cars.
        for (unsigned i=0;i<60;++i) source.record(i+1,1+i%2);
        CHECK(!source.confirmed(host,here).run);
        host.score=60;
        auto batch=source.confirmed(host,here);
        CHECK(batch.valid(travel::derby,host) && !batch.valid(travel::trial,host));
        auto bad=batch;bad.hit[0]=128;CHECK(!step(bad));
        bad=batch;bad.hit[14]=189;CHECK(!step(bad));
        bad=batch;bad.first=61;CHECK(!step(bad));
        bad=batch;bad.first=UINT32_MAX;CHECK(!step(bad));
        bad=batch;bad.first=1;CHECK(!step(bad)); // nonzero tail
        bad.hit[59]=0;CHECK(bad.valid(travel::derby,host) && !step(bad)); // ahead of local
        bad={};bad.first=1;CHECK(!bad.valid(travel::derby,host));
        bad=batch;bad.partner=42;CHECK(!step(bad));
        bad=batch;bad.run=103;CHECK(!step(bad));
        CHECK(!step(batch)); // first target is still hidden
        visible=true;
        CHECK(!step(batch,hz/5+1));
        here.phase=2;CHECK(!step(batch));here.phase=1;
        here.left=56;CHECK(!step(batch));here.left=58;
        for (unsigned i=0;i<60;++i) {
            CHECK(step(batch) && seen==i+1 && car==1+i%2);
            for (unsigned j=0;j<5;++j) CHECK(!step(batch));
            ++here.score;
        }
        CHECK(!step(batch) && calls==60);
        for (unsigned i=0;i<70;++i) {
            source.record(31+i%20,2);
            ++host.score;
            CHECK(step(source.confirmed(host,here)) && seen==31+i%20 && car==2);
            ++here.score;
        }
        CHECK(calls==130 && !step(batch));
        // Miss more than two windows, then stall guest acknowledgements
        // at each boundary. Keep the same two run IDs and the reservation.
        const auto before=calls;
        for (unsigned i=0;i<137;++i) source.record(1+(i*11)%60,1+i%2);
        host.score+=137;
        auto stale=source.confirmed(host,here);
        auto window=stale;
        for (unsigned i=0;i<137;++i) {
            if (i && i%DerbyHits::capacity==0) {
                CHECK(!step(window));
                auto ack=here;
                ack.score-=DerbyHits::capacity;
                CHECK(!step(source.confirmed(host,ack)));
                window=source.confirmed(host,here);
                CHECK(window.first==here.score);
            }
            if (i>=DerbyHits::capacity) CHECK(!step(stale));
            CHECK(step(window) && seen==1+(i*11)%60 && car==1+i%2);
            CHECK(!step(source.confirmed(host,here)));
            ++here.score;
        }
        CHECK(calls==before+137 && !step(window));
        auto ahead=here;
        ++ahead.score;CHECK(!source.confirmed(host,ahead).run);
        ahead=here;++ahead.run;CHECK(!source.confirmed(host,ahead).run);
        while (source.count<Race::scoreLimit) source.record(27,2);
        source.record(17,1);
        host.score=Race::scoreLimit;
        here.score=host.score-1;
        auto last=source.confirmed(host,here);
        CHECK(last.first==here.score && step(last) && seen==27 && car==2);
        ++here.score;
        CHECK(!step(source.confirmed(host,here)) && source.count==Race::scoreLimit);
        here.score=0;
        here.run=42;host.partner=42;host.score=1;
        CHECK(!step(batch));
        source={};source.run=102;source.partner=42;source.record(19,1);
        CHECK(step(source.confirmed(host,here)) && seen==19 && car==1);
    }
    puts("Derby hit log: 4 events, 5 rates, visibility, both drivers, deferred points, repeats, retries, malformed records, 137 missing points, stale acknowledgements and score limit passed.");
#if defined(_M_IX86)
    CHECK(checkRaceScripts());
    puts("Steam event reader: eight launches, four native track loads, specialized opcodes and unrelated calls passed.");
#endif
    for (unsigned hz:{30u,45u,60u,90u,120u}) for (uint8_t event=1;event<=8;++event) {
        const auto level=event%2?travel::trial:travel::derby;
        const auto first=event<=4?3:2;
        for (unsigned car:{0u,1u}) for (unsigned leg:{0u,1u}) {
            const auto area=uint8_t(leg?5-first:first);
            cars::Race a{float(cars::durations[event]),30,1,uint8_t(leg?first:1),event,0,0,19,71};
            cars::Race b{a.duration,30,1,area,event,1,0,71,19};
            cars::Pair local{},remote{};
            local.slot[0].phase=2;
            local.slot[car]={2,area==2?Point{-102,.4f,-42}:Point{7,-2,-61},{1,0,0},{0,1,0}};
            remote=local;
            unsigned calls=0;
            cars::GateRecovery guard{};
            auto send=[&](unsigned g,unsigned driver) {
                calls+=g==area && driver==car+1?1:1000;
                return true;
            };
            auto sample=[&](unsigned elapsed,unsigned age) {
                a.left-=1.f/hz;
                b.left-=1.f/hz;
                return guard.observe(level,a,b,local,remote,elapsed,age,hz,send);
            };
            for (unsigned bad=0;bad<11;++bad) {
                auto oldA=a,oldB=b;
                if (bad==0) b.partner++;
                if (bad==1) b.phase=2;
                if (bad==2) b.gate=1;
                if (bad==3) b.gate=uint8_t(5-area);
                if (bad==4) b.go=0;
                if (bad==5) remote.slot[car].pos={};
                if (bad==6) b.left-=2;
                if (bad==7) a.left=.49f;
                if (bad==8) local.slot[car].phase=1;
                for (unsigned i=0;i<hz/3;++i)
                    CHECK(!sample(bad==9?hz:1,bad==10?hz:1));
                a=oldA;b=oldB;remote.slot[car].pos=local.slot[car].pos;local.slot[car].phase=2;
            }
            for (unsigned i=0;i<hz/3;++i) {
                a.left-=1.f/hz;b.left-=1.f/hz;
                CHECK(!guard.observe(travel::town,a,b,local,remote,1,1,hz,send));
                CHECK(!guard.observe(level,b,a,remote,local,1,1,hz,send));
            }
            for (unsigned i=0;i<hz/8;++i) CHECK(!sample(1,1));
            CHECK(!sample(0,0) && calls==0);
            for (unsigned i=0;i<hz;++i)
                CHECK(sample(1,1)==(i==(150*hz+999)/1000));
            CHECK(calls==1);
            guard.interrupt();
            for (unsigned i=0;i<hz;++i) CHECK(!sample(1,1));
            a.run=++b.partner;
            for (unsigned i=0;i<hz;++i) sample(1,1);
            CHECK(calls==2);
        }
    }
    puts("Ordered race gates: 8 events, both cars, 2 gates, 5 rates, invalid crossings, new attempt and duplicate suppression passed.");
    // Only the non-terminal lap transitions in AUT_PlayerHitsLap.
    for (unsigned hz:{30u,45u,60u,90u,120u}) for (uint8_t event=1;event<=8;++event)
    for (uint8_t marker:{1,2,3}) for (uint8_t phase:{1,2}) for (uint8_t next:{1,2})
    for (unsigned car:{0u,1u}) for (bool aligned:{false,true}) {
        const auto level=event%2?travel::trial:travel::derby;
        cars::Race a{float(cars::durations[event]),30,phase,marker,event,0,0,19,71};
        cars::Race b{a.duration,30,phase,marker,event,1,0,71,19};
        cars::Pair local{};
        local.slot[0].phase=local.slot[1].phase=2;
        local.slot[car].pos={26,4,37};
        cars::GateRecovery recovery{};
        unsigned calls=0;
        auto advance=[&]() {
            a.left-=1.f/hz;b.left-=1.f/hz;
            return recovery.observe(level,a,b,local,local,1,1,hz,[&](unsigned area,unsigned driver) {
                ++calls;
                return area==1 && driver==car+1;
            });
        };
        if (aligned) CHECK(!advance());
        b.phase=next;b.gate=1;
        const bool change=phase==1 && next==2 && (event==2 || event==3 || event==5 || event==7);
        const bool repeat=aligned && event%2==0 && phase==next && phase==(event==2?2:1);
        const bool expected=marker==(event<=4?2:3) && (change || repeat);
        for (unsigned i=0;i<hz;++i) {
            CHECK(advance()==(expected && i==(150*hz+999)/1000));
            if (i==hz/2) recovery.interrupt();
        }
        CHECK(calls==unsigned(expected));
        a.gate=1;a.phase=b.phase;
        CHECK(!advance());
    }
    puts("Lap line: 8 events, 5 rates, both cars, missing approach, duplicate and finishing lap suppression passed.");
    // Interrupt the opening exchange at every asymmetric delivery boundary.
    // Ready implies that the sender received Hello. The other direction can
    // still be delayed. A second loss must retain a learned session.
    unsigned attempts=0;
    for (unsigned stage:{0u,1u,2u,3u,7u,11u,15u}) for (unsigned hz:{30u,45u,60u,90u,120u}) {
        Replication a,b;
        Positions spawn{{{1,2,3},{4,5,6}}};
        a.begin(true,23,13,120,spawn);
        b.begin(false,23,13,hz,spawn);
        a.session=987;
        a.checkpoint=b.checkpoint=51;
        auto first=a.hello(),second=b.hello();
        if (stage&1) CHECK(b.receive(&first,sizeof(first)));
        if (stage&2) CHECK(a.receive(&second,sizeof(second)));
        if (stage&4) {
            auto msg=a.header(Kind::Ready);
            CHECK(b.receive(&msg,sizeof(msg)));
        }
        if (stage&8) {
            auto msg=b.header(Kind::Ready);
            CHECK(a.receive(&msg,sizeof(msg)));
        }
        for (int retry=0;retry<2;++retry) {
            if (!a.ready && !a.resuming) {
                CHECK(!a.reopen(42,spawn) && !a.reopen(23,spawn,77));
            }
            CHECK(a.reopen(23,spawn) && b.reopen(23,spawn));
            CHECK(!a.ready && !a.introduced && !b.ready && !b.introduced);
            CHECK(!a.sent && !b.sent && !a.received && !b.received);
            CHECK(a.checkpoint==51 && b.checkpoint==51);
            auto x=a.hello(),y=b.hello(),bad=y;
            CHECK(x.session==987 && y.session==((retry || (stage&1))?987:0));
            bad.session=123;
            CHECK(!a.receive(&bad,sizeof(bad)));
            bad=y;bad.checkpoint++;
            CHECK(!a.receive(&bad,sizeof(bad)));
            bad=y;bad.start.player[1].x+=20;
            CHECK(!a.receive(&bad,sizeof(bad)));
            bad=y;bad.manifest++;
            CHECK(!a.receive(&bad,sizeof(bad)));
            if (b.session) {
                bad=x;bad.session=765;
                CHECK(!b.receive(&bad,sizeof(bad)));
            }
            if (a.resuming || a.pairedCheckpoint) {
                bad=y;bad.checkpoint=0;
                CHECK(!a.receive(&bad,sizeof(bad)));
            }
            if (a.resuming || (retry && (stage&1))) {
                bad=y;bad.session=0;
                CHECK(!a.receive(&bad,sizeof(bad)));
            }
            CHECK(a.receive(&y,sizeof(y)) && b.receive(&x,sizeof(x)));
            CHECK(a.rate==hz && b.rate==hz && b.session==987);
            CHECK(!a.sendFrame({},spawn,[](auto,int){return true;}));
            ++attempts;
        }
        auto x=a.header(Kind::Ready),y=b.header(Kind::Ready);
        CHECK(a.receive(&y,sizeof(y)) && b.receive(&x,sizeof(x)));
        CHECK(a.sendFrame({},spawn,[&](auto p,int n){return b.receive(p,n);}));
        CHECK(b.resumeReady() && a.pairedCheckpoint && b.pairedCheckpoint);
    }
    printf("%u opening retries across seven delivery boundaries and five rates passed.\n",attempts);
    Replication host,guest;
    Positions p{{{0,0,0},{1,1,1}}};
    CHECK(validSpawn(p) && !validSpawn({}));
    host.begin(true,23,13,120,p);
    guest.begin(false,23,13,45,p);
    host.session=555;
    host.checkpoint=guest.checkpoint=110;
    auto offer=host.hello();
    auto wrongSave=offer;wrongSave.checkpoint=111;
    CHECK(!guest.receive(&wrongSave,sizeof(wrongSave)));
    for (int n=-1;n<int(sizeof(offer));++n) CHECK(!guest.receive(&offer,n));
    auto bad=offer;bad.host=0;CHECK(!guest.receive(&bad,sizeof(bad)));
    bad=offer;bad.entrance=travel::key("ftl_prescottsarena.paint");CHECK(!guest.receive(&bad,sizeof(bad)));
    bad=offer;bad.manifest=14;CHECK(!guest.receive(&bad,sizeof(bad)));
    bad=offer;bad.h.version++;CHECK(!guest.receive(&bad,sizeof(bad)));
    bad=offer;bad.h.level++;CHECK(!guest.receive(&bad,sizeof(bad)));
    bad=offer;bad.start.player[1].z=20;CHECK(!guest.receive(&bad,sizeof(bad)));
    bad=offer;bad.start.player[0].x=std::numeric_limits<float>::quiet_NaN();CHECK(!guest.receive(&bad,sizeof(bad)));
    auto reply=guest.hello();
    CHECK(guest.receive(&offer,sizeof(offer)) && host.receive(&reply,sizeof(reply)));
    CHECK(host.rate==45 && guest.rate==45);
    CHECK(host.frameHz()==120 && guest.frameHz()==45 && guest.remoteRate==120 && host.remoteRate==45);
    {
        auto a=host,b=guest;
        CHECK(a.reopen(23,p) && b.reopen(23,p));
        auto x=a.hello(),y=b.hello();
        CHECK(x.hz==120 && y.hz==45);
        CHECK(a.receive(&y,sizeof(y)) && b.receive(&x,sizeof(x)));
        CHECK(a.rate==45 && b.rate==45 && a.frameHz()==120 && b.frameHz()==45);
        a.resume(23,p); b.resume(23,p);
        CHECK(a.hello().hz==120 && b.hello().hz==45);
    }
    {
        Replication a=host,b=guest;
        a.level=b.level=a.remoteLevel=b.remoteLevel=travel::prescottRoom;
        a.ready=b.ready=true;
        const auto dest=travel::key("MeanStreet_South");
        const auto arcade=travel::key("MeanStreet_North");
        CHECK(travel::identify(travel::prescottRoom,dest,"MeanStreet_South.Visit1")==travel::prescottExit);
        travel::Follow afterMovie{};
        afterMovie.confirmed=travel::prescottRoom;
        auto attempt=[&](uint64_t ms,bool control=true){
            return afterMovie.poll(ms,travel::prescottRoom,dest,travel::prescottExit,control,uint32_t(ms));
        };
        CHECK(!attempt(100) && !attempt(15099) && !attempt(15100,false));
        for (unsigned t=20000;t<35000;t+=100) CHECK(!attempt(t));
        CHECK(!attempt(34999) && attempt(35000) && !attempt(56000));
        a.mechExit={MechExit::Paint,1};
        auto crossed=a.arrive(dest,p,travel::prescottExit);
        auto wrong=crossed;
        wrong.h.version=15;
        CHECK(!b.receive(&wrong,sizeof(wrong)));
        wrong=crossed;wrong.prescott.path=2;
        CHECK(!b.receive(&wrong,sizeof(wrong)));
        wrong=crossed;wrong.prescott.result=MechExit::Result(3);
        CHECK(!b.receive(&wrong,sizeof(wrong)));
        wrong=crossed;wrong.route=0;
        CHECK(!b.receive(&wrong,sizeof(wrong)));
        wrong=crossed;wrong.h.level=arcade;
        wrong.route=travel::identify(travel::prescottRoom,arcade,"MeanStreet_North.Visit_2");
        CHECK(wrong.route && !b.receive(&wrong,sizeof(wrong)));
        auto unpaired=b;
        unpaired.pairedCheckpoint=false;
        CHECK(!unpaired.receive(&crossed,sizeof(crossed)));
        CHECK(b.receive(&crossed,sizeof(crossed)) && !b.matchedMechExit());
        b.mechExit={MechExit::Thinner,1};
        CHECK(!b.matchedMechExit());
        auto conflict=b.arrive(dest,p,travel::prescottExit);
        CHECK(b.incompatible && a.receive(&conflict,sizeof(conflict)) && a.incompatible);
        CHECK(a.reopen(dest,p) && b.reopen(dest,p));
        auto x=a.hello(),y=b.hello();
        CHECK(!b.receive(&x,sizeof(x)) && !a.receive(&y,sizeof(y)));
        a.arrive(44,p);
        CHECK(!a.mechExit.result && !a.exitReport().result);
        puts("Prescott: rejected older protocol, wrong path, malformed, unpaired and opposite results.");
    }
    {
        Replication a=host,b=guest;
        Positions distant=p;distant.player[0].x+=200;
        a.resume(24,distant);b.resume(23,p);
        auto x=a.hello(),y=b.hello(),stale=y;
        stale.session++;
        CHECK(!a.receive(&stale,sizeof(stale)));
        CHECK(a.receive(&y,sizeof(y)) && b.receive(&x,sizeof(x)));
        auto r=a.header(Kind::Ready),s=b.header(Kind::Ready);
        CHECK(a.receive(&s,sizeof(s)) && b.receive(&r,sizeof(r)));
        CHECK(!a.together() && !b.together());
        CHECK(!a.sendFrame({},distant,[](auto,int){return true;}));
        auto joined=b.arrive(24,distant);
        CHECK(a.receive(&joined,sizeof(joined)) && a.together() && b.together());
    }
    auto ready=guest.header(Kind::Ready);
    CHECK(host.receive(&ready,sizeof(ready)));
    ready=host.header(Kind::Ready);
    Snapshot early{{host.header(Kind::Snapshot),{},0},p};
    CHECK(guest.receive(&early,sizeof(early)) && !guest.correction);
    CHECK(guest.receive(&ready,sizeof(ready)) && guest.ready);
    CHECK(guest.receive(&early,sizeof(early)) && guest.correction);
    {
        auto a=host,b=guest;
        auto map=travel::key("yensidslab");
        a.level=a.remoteLevel=b.level=b.remoteLevel=map;
        a.surfaces.record(81,1);
        Snapshot valid{};
        CHECK(a.sendFrame({},p,[&](auto data,int len){memcpy(&valid,data,len);return true;}));
        auto bad=valid;
        bad.surfaces.record(82,0);
        CHECK(!b.receive(&bad,sizeof(bad)) && b.received==guest.received && !b.surfaces.size());
        bad=valid;
        bad.surfaces.painted[1]=0x10;
        CHECK(!b.receive(&bad,sizeof(bad)) && b.received==guest.received && !b.surfaces.size());
        CHECK(b.receive(&valid,sizeof(valid)) && b.surfaces.get(81)==1);
        auto hold=a.idle(false);
        CHECK(b.receive(&hold,sizeof(hold)) && !b.surfaces.size() && !a.surfaces.size());
        CHECK(b.receive(&valid,sizeof(valid)) && !b.surfaces.size());
        a.surfaces.record(0,1);
        a.resume(map,p);
        CHECK(!a.surfaces.size());
    }
    {
        auto a=host,b=guest;
        a.world.fight=Fight::Dragon;
        a.world.present=13;
        a.world.values[0]=2;
        a.world.values[2]=1;
        a.world.armor={DragonArmor::bellyAndTail,1u<<6};
        Snapshot good{};
        CHECK(a.sendFrame({},p,[&](auto data,int len){memcpy(&good,data,len);return true;}));
        auto rejected=[&](Snapshot packet) {
            return !b.receive(&packet,sizeof(packet)) && !b.world.armor.known &&
                !b.world.masks.known && !b.world.mech.known && !b.lives.player[0].serial && b.received==guest.received;
        };
        auto bad=good;bad.input.h.version=14;CHECK(rejected(bad));
        bad=good;bad.surfaces.stroke[0]=1;CHECK(rejected(bad));
        bad=good;bad.surfaces.record(0,0);CHECK(rejected(bad));
        bad=good;bad.surfaces.painted[0]=1;CHECK(rejected(bad));
        bad=good;bad.world.masks={63,4,RidePhase::Active,1};CHECK(rejected(bad));
        bad.world={};bad.world.fight=Fight::Ride;
        bad.world.masks={63,4,RidePhase::Active,1};CHECK(rejected(bad));
        bad.world.present=1u<<17;CHECK(rejected(bad));
        bad.world.values[17]=1;
        bad.world.masks.phase=RidePhase::Stunned;CHECK(rejected(bad));
        bad.world.masks.painted=63;bad.world.masks.platform=5;CHECK(rejected(bad));
        bad.world.masks.platform=1;bad.world.masks.known=31;CHECK(rejected(bad));
        bad.world.masks={63,0,RidePhase::Active,1};CHECK(rejected(bad));
        bad=good;bad.lives.player[0]={0,LifePhase::Down};CHECK(rejected(bad));
        bad=good;bad.lives.player[0]={42,LifePhase::Unknown};CHECK(rejected(bad));
        bad=good;bad.lives.player[1]={2,LifePhase(9)};CHECK(rejected(bad));
        bad=good;bad.world.mech={31,1};CHECK(rejected(bad));
        bad.world={};bad.world.fight=Fight::Prescott;
        bad.world.present=(7u<<mechPath)|(31u<<mechDead);
        bad.world.mech={31,32};CHECK(rejected(bad));
        bad.world.mech={255,31};bad.world.values[damage]=0.5f;CHECK(rejected(bad));
        bad=good;bad.world.armor.painted|=1u<<17;CHECK(rejected(bad));
        bad=good;bad.world.armor.known=DragonArmor::all;CHECK(rejected(bad));
        bad=good;bad.world.values[2]=1.5f;CHECK(rejected(bad));
        bad=good;bad.world.present=0;CHECK(rejected(bad));
        bad=good;bad.world.fight=Fight::None;bad.world.present=0;CHECK(rejected(bad));
        CHECK(b.receive(&good,sizeof(good)) && b.world.armor.painted==(1u<<6));
        a.world.armor.painted=1u<<7;
        CHECK(a.sendFrame({},p,[&](auto data,int len){return b.receive(data,len);}));
        CHECK(b.receive(&good,sizeof(good)) && b.world.armor.painted==(1u<<7));
        auto idle=a.idle(false);
        CHECK(b.receive(&idle,sizeof(idle)) && !b.world.armor.known);
    }
    {
        auto a=host,b=guest;
        a.sent=b.received=UINT32_MAX;
        a.echoed=UINT32_MAX-1;
        auto wrapped=a.idle(true);
        CHECK(a.together() && b.together() && wrapped.sequence==0 && b.receive(&wrapped,sizeof(wrapped)) && b.received==0);
        auto reply=b.idle(true),invalid=reply;
        invalid.seen=1; // future
        CHECK(!a.receive(&invalid,sizeof(invalid)) && a.echoed==UINT32_MAX-1);
        invalid.seen=UINT32_MAX-2;
        CHECK(!a.receive(&invalid,sizeof(invalid)));
        CHECK(a.receive(&reply,sizeof(reply)) && a.echoed==0);
        auto prior=reply;
        prior.sequence--;prior.seen=UINT32_MAX;
        CHECK(a.receive(&prior,sizeof(prior)) && a.echoed==0);
    }
    {
        auto a=host,b=guest;
        auto watch=[](Replication& peer,bool vote=false,uint64_t film=88) {
            return peer.movie.observe(film,vote,peer.host,peer.echoed);
        };
        auto exchange=[](Replication& x,Replication& y) {
            auto data=x.screening();
            return y.receive(&data,sizeof(data));
        };
        CHECK(!watch(a,true) && !watch(b,false,99));
        CHECK(exchange(a,b) && exchange(b,a) && !watch(a) && !watch(b,false,99));
        CHECK(!a.movie.paired && !b.movie.paired);
        CHECK(!watch(b) && exchange(b,a) && !watch(a));
        auto packet=b.screening(),invalid=packet;
        invalid.showing.grant=invalid.showing.vote=1;
        auto before=a.received;
        CHECK(!a.receive(&invalid,sizeof(invalid)) && a.received==before);
        invalid=packet;invalid.showing.vote=2;
        CHECK(!a.receive(&invalid,sizeof(invalid)));
        invalid=packet;invalid.showing.run=0;
        CHECK(!a.receive(&invalid,sizeof(invalid)));
        CHECK(!a.receive(&packet,sizeof(packet)-1));
        invalid=packet;invalid.h.level++;
        CHECK(a.receive(&invalid,sizeof(invalid)) && a.received==before);
        for(int i=0;i<8;i++) {
            CHECK(exchange(a,b) && !watch(b) && exchange(b,a) && !watch(a));
            CHECK(!a.movie.local.grant && !b.movie.local.grant);
        }
        CHECK(a.movie.paired && b.movie.paired && a.remoteHold && b.remoteHold);
        auto replay=a;
        replay.movie.remote.run++;
        CHECK(!watch(replay) && !replay.movie.local.vote && !replay.movie.local.grant);
        auto waiting=a;
        waiting.movie.finish();
        CHECK(!waiting.movie.wait(900,false) && waiting.movie.wait(1000,true));
        CHECK(waiting.movie.wait(15999,true) && !waiting.movie.wait(16000,true));
        CHECK(!watch(b,true) && exchange(b,a) && !watch(a) && a.movie.local.grant);
        auto dropped=a.screening();
        CHECK(exchange(b,a) && !watch(a)); // no acknowledgement of grant
        CHECK(exchange(a,b) && watch(b));
        CHECK(b.receive(&dropped,sizeof(dropped)) && b.received!=dropped.h.sequence);
        b.movie.finish();
        CHECK(b.movie.wait(1000,true));
        auto beat=b.idle(true);
        CHECK(a.receive(&beat,sizeof(beat)) && watch(a));
        a.movie.finish();
        auto back=a.idle(true);
        CHECK(b.receive(&back,sizeof(back)) && !b.movie.wait(1100,true));
        CHECK(!a.movie.wait(1100,true) && !a.remoteHold && !b.remoteHold);
        CHECK(!watch(a) && !watch(b,true));
        CHECK(!a.movie.local.vote && !a.movie.local.grant);
        CHECK(!b.movie.observe(88,false,false,b.echoed));
        b.movie.remote=dropped.showing;
        CHECK(!watch(b) && !b.movie.paired); // grant from the previous run
        CHECK(exchange(b,a) && !watch(a) && exchange(a,b) && !watch(b));
        CHECK(!a.movie.local.grant && !b.movie.local.grant);
        a.resume(23,p);
        CHECK(!a.movie.watching() && !a.movie.holding && !a.movie.remote.film);
        b.arrive(24,p);
        CHECK(!b.movie.watching() && !b.movie.remote.film);
    }
    {
        using namespace travel;
        CHECK(roomKey(town,"TCY_autotopia_visit1.Visit2_DerbyActive")==derby);
        CHECK(roomKey(town,"tcy_autotopia_visit1.visit2_trialactive")==trial);
        CHECK(roomKey(town,"TCY_Autotopia_Visit1.SectionA_trial")==town);
        CHECK(!roomKey(town,"") && !roomKey(town,"empty_level") && !roomKey(town,"OST_Center.Main"));
        CHECK(!identify(trial,town,"TCY_autotopia_visit1.SectionA_derby"));
        auto a=host,b=guest;
        a.level=a.remoteLevel=b.level=b.remoteLevel=town;
        auto h=a.arrive(derby,p,identify(town,derby,"tcy_autotopia_visit1.visit2_derbyactive"));
        auto g=b.arrive(trial,p,identify(town,trial,"tcy_autotopia_visit1.visit2_trialactive"));
        CHECK(a.receive(&g,sizeof(g)) && b.receive(&h,sizeof(h)));
        CHECK(a.incompatible && b.incompatible && !a.together() && !b.together());
        a.resume(derby,p);b.resume(trial,p);
        h=a.hello();g=b.hello();
        CHECK(!a.receive(&g,sizeof(g)) && !b.receive(&h,sizeof(h)));
    }
    unsigned direct=0,native=0,retries=0;
    for (const auto& route:travel::routes) {
        const auto old=travel::key(route.from),dest=travel::destination(route),code=travel::id(route);
        CHECK(old!=dest && code && travel::identify(old,dest,route.entry)==code);
        CHECK(travel::lookup(code,dest)==&route && !travel::lookup(code,old));
        CHECK(!travel::identify(old,dest,"mainmenu.start"));
        travel::Landing landing{};
        // Loading, an unsampled interval and a transient state can never
        // authorize the next branch, even after wall time has elapsed.
        CHECK(!landing.observe(100,old,dest,0) && !landing.observe(300,old,dest,0));
        CHECK(!landing.observe(500,old,dest,0) && !landing.observe(700,old,dest,0));
        CHECK(!landing.observe(800,old,dest,code) && !landing.observe(900,old,dest,code));
        CHECK(!landing.observe(1400,old,dest,code) && !landing.observe(1600,old,dest,code));
        CHECK(!landing.observe(1749,old,dest,code) && landing.observe(1750,old,dest,code));
        CHECK(landing.entry==code && !landing.observe(1800,old,old,0) && !landing.entry);
        for (unsigned t=2000;t<=3000;t+=100)
            CHECK(landing.observe(t,old,dest,0)==(t==3000));
        travel::Entrance gate{old};
        CHECK(!gate.observe(1,old,dest,code,true)); // source keeps running
        CHECK(!gate.observe(2,dest,old,code,false));
        CHECK(!gate.observe(3,dest,old,0,true));
        CHECK(gate.observe(4,dest,old,code,true));
        CHECK(gate.pending(14999) && !gate.pending(15004));
        CHECK(!gate.observe(15005,dest,old,code,true)); // no rearming on timeout
        CHECK(!gate.observe(15006,dest,dest,code,true) && gate.shared==dest);
        CHECK(!gate.observe(15007,dest,old,code,true)); // partner left first
        Replication a=host,b=guest;
        a.level=b.level=a.remoteLevel=b.remoteLevel=old;
        auto first=a.arrive(dest,p,code),badRoute=first;
        badRoute.checkpoint=0;
        CHECK(!b.receive(&badRoute,sizeof(badRoute)));
        badRoute=first;badRoute.route=1;
        CHECK(!b.receive(&badRoute,sizeof(badRoute)));
        badRoute=first;badRoute.start={};
        CHECK(!b.receive(&badRoute,sizeof(badRoute)));
        badRoute=first;badRoute.h.level=old;
        CHECK(!b.receive(&badRoute,sizeof(badRoute)));
        CHECK(b.receive(&first,sizeof(first)) && b.remoteRoute==code && !b.together());
        CHECK(a.storyOpening(dest) && !a.storyOpening(old) && !b.storyOpening(old));
        auto standby=a.idle(a.storyOpening(dest));
        CHECK(b.receive(&standby,sizeof(standby)) && !b.remoteHold && b.remoteRoute==code && !b.together());
        {
            auto lead=a,late=b;
            lead.pairedCheckpoint=false;
            CHECK(!lead.storyOpening(dest));
            lead.pairedCheckpoint=true;
            auto arrival=late.arrive(dest,p,code);
            CHECK(lead.receive(&arrival,sizeof(arrival)) && lead.together());
            CHECK(!lead.storyOpening(dest) && !late.storyOpening(dest));
            auto hold=lead.idle(lead.storyOpening(dest));
            CHECK(late.receive(&hold,sizeof(hold)) && late.remoteHold);
            auto resume=lead.idle(true);
            CHECK(late.receive(&resume,sizeof(resume)) && !late.remoteHold);
        }
        travel::Follow f{};
        CHECK(!f.poll(1,dest,dest,code,true,1));
        CHECK(!f.poll(2,old,dest,code,true,2) && !f.poll(2000,old,dest,code,true,3));
        CHECK(!f.poll(2100,old,old,0,true,4));
        // A live incoming stream with a dead return path never issues a load.
        for (unsigned t=2200;t<20000;t+=100) CHECK(!f.poll(t,old,dest,code,true,5));
        CHECK(!f.poll(20000,old,dest,code,true,6));
        for (unsigned t=20100;t<=21100;t+=100) CHECK(!f.poll(t,old,dest,code,true,t));
        CHECK(!f.poll(21200,old,dest,code,false,21200));
        for (unsigned t=21300;t<=22300;t+=100) CHECK(!f.poll(t,old,dest,code,true,t));
        // A blocked game thread, followed by a connection loss just short
        // of the deadline. The new socket has its own sequence space.
        CHECK(!f.poll(26000,old,dest,code,true,26000));
        for (unsigned t=26100;t<=27000;t+=100) CHECK(!f.poll(t,old,dest,code,true,t));
        f.interrupt();
        const uint64_t due=27100+(code==travel::prescottExit?15000:1200);
        unsigned echo=UINT32_MAX-6;
        travel::RaceRequest local{};
        if (route.mode==travel::Exit::Race) {
            local={old,dest,code,27000};
            auto wrong=local;
            wrong.route^=1;
            for (unsigned t=24000;t<27000;t+=100) {
                CHECK(!f.poll(t,old,dest,code,true,t));
                CHECK(!f.poll(t,old,dest,code,true,t+1,wrong) && !f.pending);
            }
            auto expired=local;
            CHECK(!f.poll(87000,old,dest,code,true,1,expired) && !f.pending);
        }
        for (uint64_t t=27100;t<due;t+=100) CHECK(!f.poll(t,old,dest,code,true,echo++,local));
        CHECK(!f.poll(due,old,dest,code,true,echo-1,local));
        auto fired=f.poll(due,old,dest,code,true,echo++,local);
        if (route.mode==travel::Exit::Native) {
            ++native;
            CHECK(!fired && !f.pending && !f.issued);
        } else {
            if (route.mode==travel::Exit::Race) ++retries; else ++direct;
            CHECK(fired==&route && f.issued==code);
        }
        f.interrupt();
        for (unsigned t=0;t<16000;t+=100) CHECK(!f.poll(due+t,old,dest,code,true,echo++,local));
        a.resume(dest,p);b.resume(old,p);
        auto x=a.hello(),y=b.hello();
        auto missing=x;
        missing.checkpoint=0;
        CHECK(!b.receive(&missing,sizeof(missing)));
        CHECK(a.receive(&y,sizeof(y)) && b.receive(&x,sizeof(x)) && b.remoteRoute==code && b.pairedCheckpoint);
        CHECK(!f.poll(due+16500,old,dest,b.remoteRoute,true,echo++,local));
        auto hr=a.header(Kind::Ready),gr=b.header(Kind::Ready);
        CHECK(a.receive(&gr,sizeof(gr)) && b.receive(&hr,sizeof(hr)));
        auto lost=b;
        auto absent=lost.arrive(dest,p);
        auto waitingHost=a;
        CHECK(!lost.together() && waitingHost.receive(&absent,sizeof(absent)) && !waitingHost.together());
        lost.resume(dest,p);waitingHost.resume(dest,p);
        auto home=waitingHost.hello(),away=lost.hello();
        CHECK(!lost.receive(&home,sizeof(home)) && !waitingHost.receive(&away,sizeof(away)));
        auto second=b.arrive(dest,p,code);
        CHECK(a.receive(&second,sizeof(second)) && a.together() && b.together());
        CHECK(!f.poll(due+17000,dest,dest,code,true,echo++) && !f.issued);
        for (auto& other:travel::routes) if (route.from==other.from &&
            dest==travel::destination(other) && &route!=&other) {
            auto split=b;
            split.arrive(dest,p,travel::id(other));
            CHECK(split.incompatible && !split.together());
        }
    }
    CHECK(direct==37 && native==34 && retries==4);
    puts("Autotopia: separated town, trial and derby, four locally authorized retries, opposite branches refused.");
    printf("Campaign travel: %u automatic and %u native routes passed interrupt, echo loss, wrap and mismatched entry checks\n",direct,native);
    // Drive the production clock writes from the same gate used by
    // each role. Four seconds of remote loading must cost zero local
    // simulation ticks. Wall samples keep advancing, including on retry.
    for (unsigned rate:{30u,45u,60u,90u,120u}) for (bool hostFirst:{false,true}) {
        using em2dx::coop::CoopClock;
        const auto old=travel::key("ftl_gulch"),dest=travel::key("ftl_blotworxdragon");
        const auto route=travel::identify(old,dest,"FTL_BlotworxDragon.Main");
        auto a=hostFirst?host:guest,b=hostFirst?guest:host;
        a.level=b.level=a.remoteLevel=b.remoteLevel=old;
        travel::Entrance gate{old};
        RoundTrip links[2]{};
        a.localRate=b.remoteRate=b.localRate=a.remoteRate=a.rate=b.rate=rate;
        for(auto& t:links) {
            CHECK(t.poll(0,0,0)==RoundTrip::Play);
            t.requireFresh(0);
        }
        auto arrival=a.arrive(dest,p,route);
        CHECK(b.receive(&arrival,sizeof(arrival)));
        float app[40]{};
        app[0x88/4]=100.f;
        for (unsigned ms=0;ms<4000;ms+=10) {
            auto last=CoopClock::previous(app);
            const float wall=100.f+.001f*ms;
            app[0x54/4]=wall;
            app[0x58/4]=app[0x88/4]=last+.01f;
            app[0x5c/4]=.01f;
            float wait=0;
            for(auto& t:links) {
                t.requireFresh(ms);
                CHECK(!t.hold(ms) && t.deferred && !t.began);
            }
            const bool held=gate.observe(ms,a.level,a.remoteLevel,a.route,a.pairedCheckpoint);
            CHECK(held && !CoopClock::commit(app,last,0,held,&wait));
            CHECK(app[0x54/4]==wall && app[0x58/4]==100 && CoopClock::previous(app)==100);
            CHECK(app[0x5c/4]==0 && wait>0);
            if (ms%100==0) {
                auto beat=a.idle(true),loading=b.idle(false);
                CHECK(b.receive(&beat,sizeof(beat)) && a.receive(&loading,sizeof(loading)));
            }
        }
        auto landed=b.arrive(dest,p,route);
        CHECK(a.receive(&landed,sizeof(landed)) && a.together());
        CHECK(!gate.observe(4000,a.level,a.remoteLevel,a.route,a.pairedCheckpoint));
        auto& h=a.host?a:b;
        auto& g=a.host?b:a;
        auto poll=[](RoundTrip& trip,const Replication& peer,unsigned now) {
            return trip.poll(now,peer.echoed,peer.sent,peer.resumeReady());
        };
        // Even with both Arrival messages acknowledged, the host cannot
        // start from a pre-load input and the guest needs a fresh snapshot.
        CHECK(poll(links[0],h,4000)==RoundTrip::Probe);
        CHECK(poll(links[1],g,4000)==RoundTrip::Probe);
        CHECK(!CoopClock::commit(app,100,0,links[0].hold(4000),nullptr));
        h.probe(links[0].firstProbe);g.probe(links[1].firstProbe); // lose both initial probes
        CHECK(poll(links[0],h,4099)==RoundTrip::Wait && poll(links[1],g,4099)==RoundTrip::Wait);
        CHECK(poll(links[0],h,4100)==RoundTrip::Probe && poll(links[1],g,4100)==RoundTrip::Probe);
        auto hostProbe=h.probe(links[0].firstProbe);
        CHECK(g.receive(&hostProbe,sizeof(hostProbe)));
        auto guestProbe=g.probe(links[1].firstProbe);
        CHECK(h.receive(&guestProbe,sizeof(guestProbe)));
        CHECK(poll(links[0],h,4101)==RoundTrip::Play);
        auto empty=h.idle(true);
        CHECK(g.receive(&empty,sizeof(empty)) && poll(links[1],g,4102)==RoundTrip::Wait);
        CHECK(links[1].hold(4102) && !g.resumeReady());
        CHECK(h.sendFrame({},p,[&](auto data,int bytes){return g.receive(data,bytes);}));
        CHECK(poll(links[1],g,4103)==RoundTrip::Play && !links[1].hold(4103));
        CHECK(CoopClock::commit(app,100,rate,false,nullptr));
        CHECK(CoopClock::previous(app)==100+1.f/rate && app[0x5c/4]==1.f/rate);
        // Leaving the session returns control to the accepted retail time.
        CHECK(CoopClock::commit(app,100,0,false,nullptr) && app[0x5c/4]==1.f/rate);
    }
    auto wrong=early;wrong.input.h.sequence=100;
    CHECK(!host.receive(&wrong,sizeof(wrong))); // guest cannot correct host
    wrong.actors.player[0].z=std::numeric_limits<float>::infinity();
    CHECK(!guest.receive(&wrong,sizeof(wrong)));
    CHECK(newer(1,UINT32_MAX) && !newer(UINT32_MAX,1));
    // Both samples arrive in one game update. Only the second was sent
    // after receiving the neutral probe. Keep post-probe loss recovery.
    for (bool fromHost:{false,true}) for (bool dropFresh:{false,true}) {
        auto tx=fromHost?host:guest,rx=fromHost?guest:host;
        tx.clearMotion();rx.clearMotion();
        RoundTrip trip{};
        trip.lost(100);
        CHECK(trip.poll(200,rx.echoed,rx.sent,rx.resumeReady())==RoundTrip::Probe);
        auto probe=rx.probe(trip.firstProbe);
        auto deliver=[&](auto data,int n){return rx.receive(data,n);};
        tx.localAim={{},{1,0,0}};
        CHECK(tx.sendFrame(Pad{0x1000,0,225,1234},p,deliver));
        CHECK(tx.receive(&probe,sizeof(probe)));
        tx.localAim={{},{0,1,0}};
        if (dropFresh) CHECK(tx.sendFrame(Pad{0,180,0},p,[](auto,int){return true;}));
        CHECK(tx.sendFrame({},p,deliver));
        CHECK(trip.poll(210,rx.echoed,rx.sent,rx.resumeReady())==RoundTrip::Play);
        auto fresh=rx.consume(true);
        CHECK(!fresh.buttons && !fresh.right && !fresh.lx && fresh.left==(dropFresh?180:0));
        CHECK(!dropFresh || rx.activeAim().direction.y==1);
        CHECK(!Buttons::read(rx.consume(true)).held());
    }
    puts("Both directions discarded pre-probe actions and recovered a dropped post-probe trigger.");
    // The local game temporarily loses its actors or its pad without any
    // transport loss. The last packet from before the hold is in flight,
    // and the remote has not seen our Hold yet. Never drive a replacement
    // actor using those controls, even if timestamps still look fresh.
    for (unsigned hz=30;hz<=120;++hz) for (bool fromHost:{false,true})
    for (unsigned pause:{16u,200u,30000u}) {
        auto tx=fromHost?host:guest,rx=fromHost?guest:host;
        tx.localRate=rx.remoteRate=hz;
        tx.rate=rx.rate=(std::min)(hz,rx.frameHz());
        tx.clearMotion();rx.clearMotion();
        RoundTrip trip{};
        CHECK(trip.poll(1,rx.echoed,rx.sent)==RoundTrip::Play);
        trip.requireFresh(10);
        rx.idle(false); // lost outbound Hold
        CHECK(!trip.hold(10));
        auto old=p;
        old.player[1].x+=8;
        auto deliver=[&](auto data,int n){return rx.receive(data,n);};
        tx.localAim={{},{1,0,0}};
        CHECK(tx.sendFrame(Pad{0x1000,0,225,1234},old,deliver));
        auto poll=[&](unsigned t){return trip.poll(t,rx.echoed,rx.sent,rx.resumeReady());};
        const auto back=10+pause;
        CHECK(poll(back)==RoundTrip::Probe);
        rx.probe(trip.firstProbe); // first probe is also lost
        CHECK(!rx.correction && !rx.remote.lx && !rx.activeAim().present());
        CHECK(!Buttons::read(rx.consume(true)).held());
        CHECK(tx.sendFrame(Pad{0x1000,0,225,1234},old,deliver));
        CHECK(poll(back+99)==RoundTrip::Wait && !rx.correction && !rx.remote.lx);
        CHECK(poll(back+100)==RoundTrip::Probe);
        auto probe=rx.probe(trip.firstProbe);
        CHECK(tx.receive(&probe,sizeof(probe)));
        auto ack=tx.idle(true);
        CHECK(rx.receive(&ack,sizeof(ack)));
        CHECK(poll(back+101)==(fromHost?RoundTrip::Wait:RoundTrip::Play));
        tx.localAim={{},{0,1,0}};
        CHECK(tx.sendFrame(Pad{0,180,0,-1234},p,deliver));
        CHECK(poll(back+102)==RoundTrip::Play);
        auto fresh=rx.consume(true);
        CHECK(!fresh.buttons && !fresh.right && fresh.left==180 && fresh.lx==-1234);
        CHECK(rx.activeAim().direction.y==1);
        CHECK(!fromHost || (rx.correction && rx.authoritative.player[1].x==p.player[1].x));
    }
    puts("Same-room holds: 546 cases passed with lost Hold and probe, delayed shot, stale pose and fresh aim.");
    for (bool fromHost:{false,true}) for (bool question:{false,true}) {
        auto tx=fromHost?host:guest,rx=fromHost?guest:host;
        tx.clearMotion();rx.clearMotion();
        auto deliver=[&](auto data,int n){return rx.receive(data,n);};
        tx.localAim={{},{1,0,0}};
        CHECK(tx.sendFrame(Pad{0x1000,0,225,1234},p,[](auto,int){return true;}));
        tx.dialog.current.turn=question?1:0;
        Pad menu{0x1000,255,255,1200,1400,-1000,1000};
        tx.localAim={{},{1,0,0}};
        CHECK(!tx.gameplayInput(menu,question) && !tx.priorCount);
        auto here=p;
        here.player[0].x+=1;
        CHECK(tx.sendFrame(menu,here,deliver));
        auto neutral=rx.consume(true);
        CHECK(!Buttons::read(neutral).held() && !neutral.lx && !neutral.ly && !neutral.rx && !neutral.ry);
        CHECK(!rx.activeAim().present() && !rx.edges.count);
        CHECK(!fromHost || (rx.correction && rx.authoritative.player[0].x==here.player[0].x));
        tx.dialog.current.turn=0;
        Pad resumed{0,140,0,900};
        CHECK(tx.gameplayInput(resumed,true) && tx.sendFrame(resumed,here,deliver));
        CHECK(rx.consume(true).left==140 && rx.remote.lx==900);
    }
    puts("Both roles suppressed background and dialog inputs, preserved position and resumed fresh controls.");
    // Compare all pairs, including asymmetric pressure, with both Steam
    // button slots measured in tools/check_online_bindings.py.
    for(unsigned l=0;l<=255;++l) for(unsigned r=0;r<=255;++r) {
        Pad pad{0xffff,uint8_t(l),uint8_t(r)};
        const auto b=Buttons::read(pad);
        CHECK(b.left==l && b.right==r && b.held()==(0xf3cfu|(l>=32?65536u:0u)|(r>=32?131072u:0u)));
    }
    // The XInput listener sets the button at 32 and releases at 31.
    // With a resting finger, the packet just before a shot can be 31.
    // A batch must preserve the real rising edge and that sample's ray.
    for(bool fromHost:{true,false}) for(bool left:{false,true})
    for(unsigned missing=0;missing<=2;++missing) for(bool repeat:{false,true}) {
        auto tx=fromHost?host:guest,rx=fromHost?guest:host;
        tx.clearMotion();rx.clearMotion();
        auto send=[&](uint8_t value,Point direction,bool drop) {
            Pad pad{};
            (left?pad.left:pad.right)=value;
            tx.localAim={{},direction};
            return tx.sendFrame(pad,p,[&](auto data,int n) {
                return drop || (rx.receive(data,n) && rx.receive(data,n));
            });
        };
        auto read=[&] {
            auto pad=rx.consume(true);
            return left?pad.left:pad.right;
        };
        if(repeat) {
            CHECK(send(170,{0,1,0},false));
            CHECK(read()==170);
        }
        CHECK(send(31,{1,0,0},missing>=1));
        CHECK(send(32,{0,1,0},missing>=2));
        CHECK(send(0,{0,0,1},false));
        if(repeat) CHECK(read()==31);
        CHECK(read()==32 && rx.activeAim().direction.y==1);
        CHECK(read()==0 && rx.activeAim().direction.z==1 && !rx.edges.count);
    }
    puts("LT/RT partial releases, first and repeat shots, two packet gaps and original rays passed.");
    // A run of neutral updates used to push a whole tap out of history.
    // Exercise every negotiated rate, sequence wrap, the expiry boundary,
    // rapid opposite shots and a duplicate after the first good packet.
    for (bool fromHost:{false,true}) for (unsigned hz=30;hz<=120;++hz)
    for (unsigned lost=3;lost<=hz/10+1;++lost) {
        auto tx=fromHost?host:guest,rx=fromHost?guest:host;
        tx.clearMotion();rx.clearMotion();
        tx.localRate=rx.remoteRate=hz;
        tx.rate=rx.rate=(std::min)(hz,rx.frameHz());
        tx.sent=rx.received=0xfffffffd;
        auto step=[&](Pad pad,Point dir,bool drop) {
            tx.localAim={{},dir};
            return tx.sendFrame(pad,p,[&](auto data,int n) {
                return drop || (rx.receive(data,n) && rx.receive(data,n));
            });
        };
        CHECK(step({},{0,0,1},false));
        CHECK(!rx.consume(true).buttons);
        CHECK(step({0x1000,32,0},{1,0,0},true));
        for(unsigned i=1;i<lost;++i) {
            if(i==2 && lost<=hz/10) CHECK(step({0,0,180},{0,1,0},true));
            else CHECK(step({},{0,0,1},true));
        }
        CHECK(step({0,0,0,1365},{0,0,1},false));
        if(lost<=hz/10) {
            auto first=rx.consume(true);
            CHECK(first.buttons==0x1000 && first.left==32 && first.lx==1365);
            CHECK(rx.activeAim().direction.x==1);
            CHECK(!Buttons::read(rx.consume(true)).held());
            CHECK(rx.consume(true).right==180 && rx.activeAim().direction.y==1);
        }
        CHECK(!Buttons::read(rx.consume(true)).held() && !rx.edges.count);
        CHECK(step({},{0,0,1},false) && !rx.edges.count);
    }
    puts("Both directions at 30 through 120 Hz passed 100 ms tap recovery, expiry, sequence wrap and duplicates.");
    // Recover a burst in either direction. Simulate 0, 1 and 2 dropped
    // updates and a late duplicate. Keep the latest sticks throughout.
    for (bool fromHost:{false,true}) for (unsigned lost=0;lost<=2;lost++) {
        auto tx=fromHost?host:guest,rx=fromHost?guest:host;
        tx.clearMotion();rx.clearMotion();
        auto send=[&](Pad pad,Aim aim,bool drop=false) {
            tx.localAim=aim;
            return tx.sendFrame(pad,p,[&](auto data,int n) {
                return drop || (rx.receive(data,n) && rx.receive(data,n));
            });
        };
        const Aim x={{},{1,0,0}},y={{},{0,1,0}},z={{},{0,0,1}};
        Pad first{0x1000,0,125},second{0x1000,211,0,1536};
        CHECK(send(first,x,lost>=1) && send({},z,lost>=2) && send(second,y));
        auto start=rx.consume(true);
        CHECK(start.buttons==0x1000 && start.lx==1536 && start.right==125 && !start.left);
        CHECK(rx.activeAim().direction.x==1);
        auto release=rx.consume(true);
        CHECK(!release.buttons && !release.left && !release.right && release.lx==1536);
        CHECK(send({},z));
        auto again=rx.consume(true);
        CHECK(again.buttons==0x1000 && !again.right && again.left==211 && !again.lx);
        CHECK(rx.activeAim().direction.y==1);
        CHECK(!Buttons::read(rx.consume(true)).held() && rx.activeAim().direction.z==1);
        CHECK(send(first,x) && send({},z) && send(second,y));
        CHECK(!rx.consume(false).buttons && !Buttons::read(rx.consume(true)).held());
        CHECK(!rx.activeAim().present());
        CHECK(send(first,x,true) && send({},z));
        CHECK(!Buttons::read(rx.consume(true)).held() && rx.activeAim().direction.z==1);
        rx.suppress(fromHost?1u:2u);
        CHECK(send(second,y,true) && send({},z));
        CHECK(!Buttons::read(rx.consume(true)).held());
        CHECK(send(first,x,true) && send({},z));
        CHECK(rx.consume(true).right==125 && rx.activeAim().direction.x==1);
    }
    {
        Edges edges{};
        // A long hold followed by a single release must not create a
        // backlog. Saturation should drop the oldest transitions first.
        for (int i=0;i<100;i++) edges.push({0x1000,0,255});
        edges.push({});
        CHECK(edges.count==2 && edges.poll({},true).right==255 && !edges.poll({},true).right);
        for (int i=0;i<100;i++) {
            edges.push({0x1000,0,uint8_t(100+i)});
            edges.push({});
        }
        CHECK(edges.count==4 && edges.poll({},true).right==198 && !edges.poll({},true).right);
        CHECK(edges.poll({},true).right==199 && !edges.poll({},true).right && !edges.count);
    }
    {
        auto tx=host,rx=guest;
        tx.level=tx.remoteLevel=rx.level=rx.remoteLevel=cars::track;
        cars::Car car{2,{10,3,4},{1,0,0},{0,1,0},{12,0,3},{0,1,0}};
        tx.vehicles={{car,car}};
        tx.vehicles.slot[1].pos.x=22;
        tx.localRace={70,32.5f,2,3,4,1,15,10,5};
        TrackSnapshot packet{};
        auto capture=[&](const void* data,int n) {
            if (n!=sizeof(packet)) return false;
            memcpy(&packet,data,n);return true;
        };
        CHECK(tx.sendFrame({},p,capture,true));
        auto good=packet;
        auto accept=[&]{return rx.receive(&packet,sizeof(packet));};
        CHECK(!rx.receive(&packet,sizeof(Snapshot)));
        packet.progress.left=std::numeric_limits<float>::quiet_NaN(); CHECK(!accept());
        packet=good;packet.progress.duration=51;CHECK(!accept());
        packet=good;packet.progress.event=2;CHECK(!accept());
        packet=good;packet.progress.event=255;CHECK(!accept());
        packet=good;packet.hits.hit[0]=1;CHECK(!accept());
        packet=good;packet.hits.run=10;packet.hits.partner=5;CHECK(!accept());
        packet=good;packet.frame.input.h.version=25;CHECK(!accept());
        packet=good;packet.frame.input.h.version=22;CHECK(!accept());
        packet=good;packet.progress.run=0;CHECK(!accept());
        packet=good;packet.progress.partner=0;CHECK(!accept());
        packet=good;packet.progress.go=2;CHECK(!accept());
        packet=good;packet.progress.left=71;CHECK(!accept());
        packet=good;packet.progress.gate=4;CHECK(!accept());
        packet=good;packet.progress.phase=7;CHECK(!accept());
        packet=good;packet.progress.score=4097;CHECK(!accept());
        packet=good;packet.vehicles.slot[0]={1};CHECK(!accept());
        CHECK(!rx.remoteRace.phase);
        packet=good;packet.vehicles.slot[0].phase=3; CHECK(!accept());
        packet=good;packet.vehicles.slot[0].x=car.y; CHECK(!accept());
        packet=good;packet.vehicles.slot[1].spin.z=std::numeric_limits<float>::quiet_NaN(); CHECK(!accept());
        packet=good;packet.vehicles.slot[1].velocity.x=200; CHECK(!accept());
        packet=good;packet.frame.driving=0; CHECK(!accept());
        packet=good;packet.vehicles.slot[0].phase=1; CHECK(!accept());
        packet=good;CHECK(accept() && rx.vehicles.riders()==3 && rx.vehicles.slot[1].pos.x==22);
        CHECK(rx.remoteRace.score==15 && rx.remoteRace.left==32.5f);
        const auto previous=guest.received;
        CHECK(guest.receive(&packet,sizeof(packet)) && !guest.vehicles.riders() && guest.received==previous);
        packet.frame.input.h.level=guest.level;
        CHECK(!guest.receive(&packet,sizeof(packet)) && guest.received==previous);
        Pad previousBrake{};previousBrake.left=255;
        CHECK(tx.sendFrame(previousBrake,p,capture,true) && accept());
        CHECK(rx.edges.count);
        ++tx.localRace.run;
        CHECK(tx.sendFrame({},p,capture,true) && !packet.frame.input.previous[0].buttons.held());
        CHECK(tx.sendFrame({},p,capture,true) && !packet.frame.input.previous[1].buttons.held());
        packet.frame.input.previous[0].buttons.left=255;
        CHECK(accept() && !rx.edges.count);
        tx.localRace={};tx.vehicles={};
        CHECK(tx.sendFrame({},p,capture,false) && accept() && !rx.vehicles.riders());
        packet=good;CHECK(accept() && !rx.vehicles.riders() && !rx.remoteRace.phase);
        tx.vehicles.slot[1]={1};
        CHECK(tx.sendFrame({},p,capture,false) && accept() && rx.vehicles.riders()==2);
        TrackInput in{};
        auto padCapture=[&](auto data,int n){
            if (n!=sizeof(in)) return false;
            memcpy(&in,data,n);return true;
        };
        Pad gas{};gas.right=255;
        CHECK(rx.sendFrame(gas,p,padCapture,false,true));
        auto deliver=[&]{return tx.receive(&in,sizeof(in));};
        CHECK(in.oswaldDriving==1 && !in.frame.previous[0].buttons.held());
        in.progress={80,10,1,0,2,0,0,2,0};CHECK(!deliver());
        in.progress={80,10,1,1,2,1,0,2,10};CHECK(!deliver());
        in.progress={};
        in.oswaldDriving=2;CHECK(!deliver());
        in.oswaldDriving=1;in.reserved=1;CHECK(!deliver());
        in.reserved=0;CHECK(deliver() && tx.consume(true).right==255);
        CHECK(rx.sendFrame({},p,padCapture,false,false) && !in.frame.previous[0].buttons.held());
        CHECK(deliver() && !tx.consume(true).right);
        rx.idle(false);CHECK(!rx.vehicles.riders() && !rx.oswaldDriving);
        tx.arrive(123,p);CHECK(!tx.vehicles.riders());

        for (unsigned hz:{30u,45u,60u,90u,120u}) {
            for (uint8_t event=1;event<=8;++event) {
                float duration=float(cars::durations[event]);
                cars::Race there{duration,30,1,2,event,1,5,71,19};
                CHECK(there.valid(true,true) && !there.valid(false,true) && !there.valid(true,false));
                auto guestRace=there;
                guestRace.go=0;
                guestRace.run=19;guestRace.partner=71;
                CHECK(guestRace.valid(true,false) && guestRace.paired(there));
                for (float offset:{.5f,-.5f}) {
                    auto here=guestRace;
                    here.left=there.left;
                    here.left+=offset;
                    cars::RaceHistory clock{},monitor{};
                    const unsigned age=hz/10;
                    for (unsigned t=1;t<=3*hz;++t) {
                        here.left-=1.f/hz;
                        there.left-=1.f/hz;
                        if (t%9==0) continue;
                        auto report=there;
                        report.left+=.5f*age/hz;
                        const auto step=clock.observe(here,report,t,hz,true,age);
                        CHECK(std::abs(step)<=.25f/hz && (t>1 || step==0));
                        CHECK(!monitor.observe(there,here,t,hz,false,0));
                        here.left+=step;
                    }
                    CHECK(std::abs(here.left-there.left)<.041f && !clock.warning);
                }
                auto here=guestRace;
                here.left=there.left;
                cars::RaceHistory clock{};
                here.gate=1;
                here.left+=.5f;
                for (unsigned i=0;i<3*hz;++i) {
                    here.left-=1.f/hz;there.left-=1.f/hz;
                    CHECK(!clock.observe(here,there,i,hz,true,0));
                }
                CHECK(clock.warning);
                here=guestRace;
                here.left=there.left;
                CHECK(!clock.observe(here,there,3*hz,hz,true,0) && !clock.warning);
                for (unsigned i=0;i<=2*hz;++i) {
                    here.left-=1.f/hz;there.left-=1.f/hz;
                    here.score++;
                    CHECK(!clock.observe(here,there,i,hz,true,0));
                }
                CHECK(clock.warning);
                CHECK(!clock.observe(here,there,2*hz+1,hz,true,hz) && !clock.warning);
                for (unsigned i=1;i<4;++i) {
                    here.left=.25f-i*.01f;there.left=.15f-i*.01f;
                    CHECK(!clock.observe(here,there,i,hz,true,0));
                }
                CHECK(!clock.observe(here,{},4,hz,true,0) && !clock.previous.phase);
            }
            auto local=car;
            local.pos.x+=3;local.velocity.x=-4;local.spin.y=-2;
            local.x={-1,0,0};
            auto hit=cars::plan(local,car,car.pos,hz);
            CHECK(hit.pose && hit.linear && hit.angular && hit.next.valid());
            CHECK(!distance2(hit.next.pos,car.pos) && !distance2(hit.next.velocity,car.velocity));
            CHECK(!distance2(hit.next.x,car.x) && !distance2(hit.next.spin,car.spin));
            local=car;local.phase=1;
            CHECK(!cars::plan(local,car,car.pos,hz).pose);
            local=car;local.pos.x+=50;
            CHECK(!cars::plan(local,car,car.pos,hz).pose);
            local=car;local.pos.y+=1.6f;local.velocity.y=2;local.spin.z=-1;
            local.y={0,.8f,.6f};
            for (unsigned k=0;k<hz;++k) {
                auto change=cars::plan(local,car,car.pos,hz);
                CHECK(change.next.valid());
                if (change.pose) {
                    local.x=change.next.x;local.y=change.next.y;local.pos=change.next.pos;
                }
                if (change.linear) local.velocity=change.next.velocity;
                if (change.angular) local.spin=change.next.spin;
            }
            auto settled=cars::plan(local,car,car.pos,hz);
            CHECK(!settled.pose && !settled.linear && !settled.angular && distance2(local.pos,car.pos)<.015f);
            CHECK(cars::dot(local.y,car.y)>.997f);
            cars::History memory{};
            auto old=car;
            old.pos.x+=.8f;
            memory.remember(10,old);
            local=old;local.pos.x+=1.25f;
            auto target=memory.target(local,car,15,10,hz);
            CHECK(std::abs(target.x-11.25f)<.001f);
            memory.applied(10,cars::sub(target,local.pos));
            local.pos=target;
            CHECK(distance2(memory.target(local,car,16,10,hz),target)<.0001f);
            CHECK(!distance2(memory.target(local,car,75,10,hz),car.pos));
            local.velocity.x=-20;
            CHECK(!distance2(memory.target(local,car,15,10,hz),car.pos));
        }
        puts("Autotopia: paired cars, invalid poses, ignition, exit, collision and prediction at five rates passed");
    }
    {
        auto tx=host,rx=guest;
        Snapshot packet{};
        auto capture=[&](const void* data,int size) {
            if (size!=sizeof(packet)) return false;
            memcpy(&packet,data,size);return true;
        };
        auto accept=[&] {return rx.receive(&packet,sizeof(packet));};
        Pad gas{};gas.right=255;gas.lx=-20000;gas.buttons=0x8000;
        Pad spray{};spray.left=255;
        CHECK(tx.sendFrame(spray,p,capture) && accept());
        CHECK(tx.sendFrame(gas,p,capture,true) && packet.driving==1);
        CHECK(!packet.input.previous[0].buttons.held() && !packet.input.previous[1].buttons.held());
        auto old=packet;
        packet.driving=2;CHECK(!accept() && !rx.driving);
        packet.driving=1;packet.sketch=1;CHECK(!accept() && !rx.driving);
        packet=old;
        CHECK(accept() && rx.driving && !rx.consume(true,false).right);
        CHECK(!rx.consume(true,true).buttons);
        CHECK(tx.sendFrame(gas,p,capture,true) && accept());
        auto moving=rx.consume(true,true);
        CHECK(moving.lx==-20000 && moving.right==255 && !moving.left && moving.buttons==0x8000);
        CHECK(!rx.consume(true,false).right && !rx.consume(true,false).lx);
        CHECK(tx.sendFrame(gas,p,capture,true) && accept());
        CHECK(tx.sendFrame({},p,capture,false) && accept());
        CHECK(!packet.input.previous[0].buttons.held() && !rx.driving && !rx.consume(true).right);
        CHECK(rx.receive(&old,sizeof(old)) && !rx.driving && !rx.consume(true).right);
        // Miss the first two frames after entry, including a handbrake tap.
        CHECK(tx.sendFrame(gas,p,capture,true) && tx.sendFrame({},p,capture,true));
        CHECK(tx.sendFrame({},p,capture,true) && accept());
        CHECK(rx.consume(true,true).buttons==0x8000 && !rx.consume(true,true).buttons);
        CHECK(tx.sendFrame(spray,p,capture) && accept());
        CHECK(!rx.consume(true,true).left && !rx.consume(true,false).left);
        CHECK(tx.sendFrame(spray,p,capture) && accept() && rx.consume(true).left==255);
        CHECK(tx.sendFrame(gas,p,capture,true) && accept());
        rx.idle(false);CHECK(!rx.driving && !rx.consume(true).right);
        tx.arrive(123,p);CHECK(!tx.driving && !tx.prior[0].buttons.held());
        puts("Vehicle transitions, late pedals, packet loss, invalid modes, menu and arrival passed.");
    }
    {
        auto tx=host,rx=guest;
        Snapshot packet{};
        auto capture=[&](const void* data,int size) {
            if(size!=sizeof(packet)) return false;
            memcpy(&packet,data,size);return true;
        };
        auto accept=[&] {return rx.receive(&packet,sizeof(packet));};
        for(unsigned choice:{1u,4u,3u,2u,1u}) {
            tx.sketch=choice;
            CHECK(tx.sendFrame({},p,capture) && !tx.sketch);
            auto lost=packet;
            packet.sketch=5;CHECK(!accept());
            tx.sketch=choice;
            CHECK(tx.sendFrame({},p,capture) && accept());
            CHECK(rx.sketch==choice && !rx.canSelectSketch());
            tx.sketch=choice;
            CHECK(tx.sendFrame({},p,capture) && accept());
            CHECK(rx.canSelectSketch() && rx.receive(&lost,sizeof(lost)) && rx.sketch==choice);
            auto r=rx;r.consume(false);CHECK(!r.canSelectSketch() && !r.sketch);
            r=rx;r.suppress(1);CHECK(!r.canSelectSketch());
            r=rx;r.screening();CHECK(!r.sketch);
            r=rx;r.arrive(123,p);CHECK(!r.sketch);
            r=rx;r.resume(1,p);CHECK(!r.sketch);
        }
        Pad rb{};rb.buttons=0x200;
        tx.sketch=1;CHECK(tx.sendFrame(rb,p,capture) && accept() && !rx.canSelectSketch());
        CHECK(rx.consume(true).buttons==0x200 && !rx.canSelectSketch());
        tx.sketch=1;CHECK(tx.sendFrame({},p,capture) && accept() && !rx.canSelectSketch());
        CHECK(!rx.consume(true).buttons);
        tx.sketch=1;CHECK(tx.sendFrame({},p,capture,true) && accept() && !rx.sketch);
        puts("All sketches, stale, lost, invalid, queued RB, driving, travel and movie passed.");
    }
    puts("Bidirectional double taps, independent rays, newest sticks, duplicate, stale history and saturation passed.");
    for (unsigned role=0;role<2;++role) {
        Replication tx=role?guest:host,rx=role?host:guest;
        const unsigned actor=1u<<role;
        Pad move{};
        move.ly=26000;
        move.rx=-16000;
        tx.localHeading={-1,0};
        tx.localAim={{},{0,0,1}};
        Snapshot packet{};
        int bytes=0;
        CHECK(tx.sendFrame(move,p,[&](auto data,int n){
            bytes=n;
            memcpy(&packet,data,n);
            return true;
        }));
        CHECK(!tx.localHeading.present() && bytes==(role?sizeof(InputFrame):sizeof(Snapshot)));
        const auto seq=rx.received;
        auto old=packet;old.input.h.version=21;
        CHECK(!rx.receive(&old,bytes) && !rx.receive(&packet,bytes-8));
        for(auto bad: {Heading{0,2},Heading{.5f,0},Heading{1,1},
                       Heading{std::numeric_limits<float>::infinity(),0},
                       Heading{0,std::numeric_limits<float>::quiet_NaN()}}) {
            auto malformed=packet;
            malformed.input.heading=bad;
            CHECK(!rx.receive(&malformed,bytes) && rx.received==seq);
        }
        CHECK(rx.receive(&packet,bytes) && rx.remoteHeading.x==-1);
        CHECK(rx.remoteAim.direction.z==1 && rx.consume(true).ly==26000 && rx.remote.rx==-16000);
        auto held=rx;
        held.suppress(3^actor);
        CHECK(held.remoteHeading.x==-1);
        held.suppress(actor);
        CHECK(!held.remoteHeading.present());
        held=rx;held.consume(false);CHECK(!held.remoteHeading.present());
        held=rx;held.arrive(551,p);CHECK(!held.remoteHeading.present());
        held=rx;held.resume(23,p);CHECK(!held.remoteHeading.present());
        held=rx;held.screening();CHECK(!held.remoteHeading.present());
        held=rx;held.idle(false);CHECK(!held.remoteHeading.present());
        auto deliver=[&](auto data,int n){return rx.receive(data,n);};
        tx.localHeading={0,-1};
        CHECK(tx.sendFrame(move,p,deliver) && rx.remoteHeading.z==-1);
        CHECK(rx.receive(&packet,bytes) && rx.remoteHeading.z==-1);
        CHECK(tx.sendFrame(move,p,deliver) && !rx.remoteHeading.present());
        tx.localHeading={0,1};
        tx.suppress(actor);
        CHECK(!tx.localHeading.present());
    }
    for (uint8_t a=1;a<=8;++a) for (uint8_t b=1;b<=8;++b) {
        using namespace cars;
        const float at=float(durations[a]),bt=float(durations[b]);
        Race h{at,at,1,1,a,0,0,31},g{bt,bt,1,1,b,0,0,99};
        RaceStart hs{},gs{};
        gs.poll(g,{},false,100);
        hs.poll(h,g,true,170);
        CHECK(gs.holding && hs.holding && !h.go && !g.go);
        auto offer=h;
        gs.poll(g,h,false,240);
        hs.poll(h,g,true,310);
        if (a!=b) {
            CHECK(!g.partner && !h.partner && !g.paired(h));
            gs.poll(g,h,false,4099);
            CHECK(gs.holding);
            gs.poll(g,h,false,4100);
            hs.poll(h,g,true,4170);
            CHECK(!gs.holding && !hs.holding && gs.timedOut && hs.timedOut);
            continue;
        }
        CHECK(!hs.holding && h.go && gs.holding);
        auto expired=gs;
        auto late=g;
        expired.poll(late,{},false,4100);
        expired.poll(late,h,false,4110);
        CHECK(expired.timedOut && !late.partner && !late.paired(h));
        // The first release packet was lost. The host repeats it even
        // after driving beyond its first gate and reconnecting.
        gs.poll(g,offer,false,500);
        CHECK(gs.holding);
        h.left-=1.2f;h.gate=2;
        hs.poll(h,{},true,1510);
        gs.poll(g,h,false,1580);
        CHECK(!gs.holding && gs.released && h.paired(g));
        auto old=h;
        auto oldGuest=g;
        g={bt,bt,1,1,b,0,0,100};
        gs.poll(g,old,false,2000);
        CHECK(gs.holding && !g.partner && !g.paired(old));
        h={at,at,1,1,a,0,0,32};
        hs.poll(h,oldGuest,true,2100);
        CHECK(hs.holding && !h.go);
        gs.poll(g,h,false,2200);
        CHECK(g.partner==32 && !g.paired(old));
        hs.poll(h,g,true,2300);
        gs.poll(g,h,false,2400);
        CHECK(h.go && g.paired(h) && !gs.holding && !hs.holding);
        RaceHistory clock{};
        CHECK(!clock.observe(g,old,1,60,true,0) && !clock.previous.phase);
        h.left-=.5f;g.left-=.1f;
        CHECK(!clock.observe(g,h,2,60,true,0));
        h.left-=.01f;g.left-=.01f;
        CHECK(clock.observe(g,h,3,60,true,0)<0);
        CHECK(!clock.observe(g,old,4,60,true,0) && !clock.previous.phase);
    }
    puts("Race start: 64 event combinations, dropped release, four second timeout and delayed previous attempts passed.");
    puts("Race clocks: eight events, both offsets, packet gaps, gate and score drift, expiry guard and five rates passed.");
    puts("Both walking headings, stale samples, movie, suppression, travel, reconnect, invalid vectors and protocol 21 rejection passed.");
    {
        Replication a=host,b=guest;
        Point eye{},dir{};
        auto send=[&](auto data,int n){return a.receive(data,n);};
        b.localAim=Aim::from(p.player[1],{2,3,-2},{0,0,1});
        CHECK(b.sendFrame({},p,send) && !b.localAim.present());
        CHECK(a.remoteAim.resolve({10,10,10},eye,dir) && eye.x==11 && eye.y==12 && eye.z==7 && dir.z==1);
        CHECK(b.sendFrame({},p,send) && !a.remoteAim.present());
        for (int lost=1;lost<=2;lost++) {
            auto discard=[](auto,int){return true;};
            Pad tap{};tap.right=255;
            b.localAim={{1,0,0},{0,1,0}};
            CHECK(b.sendFrame(tap,p,discard));
            if (lost==2) CHECK(b.sendFrame({},p,discard));
            b.localAim={{0,1,0},{1,0,0}};
            CHECK(b.sendFrame({},p,send));
            CHECK(a.consume(true).right==255 && a.activeAim().direction.y==1);
            CHECK(!a.consume(true).right && a.activeAim().direction.x==1);
        }
        CHECK(!a.consume(false).right && !a.activeAim().present());
        a.jump=0x4a530012;
        a.ink=em2dx::guardian::encodeGuardians(3,0x31);
        a.localAim=Aim::from({}, {1,2,3},{0,1,0});
        Snapshot frame{};
        CHECK(a.sendFrame({},p,[&](auto data,int n){if(n!=sizeof frame)return false;memcpy(&frame,data,n);return true;}));
        auto seq=b.received;
        auto badFrame=frame;
        badFrame.input.aim.direction.x=std::numeric_limits<float>::quiet_NaN();
        CHECK(!b.receive(&badFrame,sizeof badFrame));
        badFrame=frame;badFrame.input.aim.offset.z=25;
        CHECK(!b.receive(&badFrame,sizeof badFrame));
        badFrame=frame;badFrame.input.aim.direction.y=.7f;
        CHECK(!b.receive(&badFrame,sizeof badFrame));
        badFrame=frame;badFrame.input.previous[1].aim.offset.z=100;
        CHECK(!b.receive(&badFrame,sizeof badFrame));
        badFrame=frame;badFrame.input.h.version=26;
        CHECK(!b.receive(&badFrame,sizeof badFrame));
        for(auto ages:{std::array<uint16_t,4>{1,2,2,4}, {1,0,3,0}, {2,1,0,0}, {1,2,3,13}}) {
            badFrame=frame;
            std::copy(ages.begin(),ages.end(),badFrame.input.age);
            CHECK(!b.receive(&badFrame,sizeof badFrame) && b.received==seq);
        }
        badFrame=frame;badFrame.jump=0x4a540099;
        CHECK(!b.receive(&badFrame,sizeof badFrame) && !b.jump);
        badFrame=frame;badFrame.ink++;
        CHECK(!b.receive(&badFrame,sizeof badFrame) && b.received==seq && !b.ink);
        CHECK(b.receive(&frame,sizeof frame) && b.ink==a.ink && b.jump==a.jump && b.remoteAim.direction.y==1);
        auto hold=a.idle(false);
        CHECK(b.receive(&hold,sizeof hold) && !b.jump && !b.ink && !b.remoteAim.present());
        CHECK(b.receive(&frame,sizeof frame) && !b.ink && !b.remoteAim.present());
        b.localAim=frame.input.aim;
        b.arrive(123,p);
        CHECK(!b.localAim.present());
    }
    {
        BossRolls a,b;
        CHECK(a.sample(Roll::Shock,511)==511);
        for (Fight fight:{Fight::Dragon,Fight::Prescott,Fight::Ride}) {
            a.enter(host.session,host.level,fight);
            b.enter(guest.session,guest.level,fight);
            for (unsigned i=0;i<rollCount;i++) {
                const auto site=Roll(i);
                if (rollFight(site)!=fight) {
                    CHECK(a.sample(site,532)==532 && a.positions.next[i]==0);
                    continue;
                }
                unsigned lo=32768,hi=0;
                for (unsigned j=0;j<5000;j++) {
                    auto x=a.sample(site,17);
                    CHECK(x==b.sample(site,2141) && x<32768);
                    lo=std::min(lo,x);hi=std::max(hi,x);
                }
                CHECK(lo<256 && hi>32512);
                auto c=b;
                // A guest one event behind catches up without the host
                // snapshot consuming that event a second time.
                auto x=a.sample(site,4);
                for (unsigned t=100;t<1100;t+=100) CHECK(!b.align(a.positions,t));
                CHECK(b.sample(site,43)==x && !b.align(a.positions,1100));
                // One missed event, a network stall, then clean traffic.
                for (unsigned t=100;t<=1300;t+=100) CHECK(!c.align(a.positions,t));
                for (unsigned t=2300;t<3800;t+=100) CHECK(!c.align(a.positions,t));
                CHECK(c.align(a.positions,3800)==(1u<<i));
                CHECK(c.sample(site,7)==a.sample(site,12));
                b=a;
                // Never snap a moving counter even if both sides continue
                // with a persistent one-event offset.
                c.sample(site,1);
                for (unsigned t=4000;t<6500;t+=100) {
                    a.sample(site,1);c.sample(site,1);
                    CHECK(!c.align(a.positions,t));
                }
                CHECK(!c.align(a.positions,6500));
                for (unsigned t=6600;t<7900;t+=100) CHECK(!c.align(a.positions,t));
                CHECK(c.align(a.positions,7900)==(1u<<i));
                b=a;
            }
            CHECK(a.positions.valid(fight));
            auto before=a.positions;
            a.enter(host.session,host.level,fight);
            CHECK(!memcmp(&before,&a.positions,sizeof(before)));
            a.enter(host.session,host.level+1,fight);
            CHECK(a.positions.valid(Fight::None));
        }
        // Extra calls in one path never consume a different attack.
        a.enter(host.session,host.level,Fight::Ride);
        b.enter(host.session,guest.level+1,Fight::None);
        b.enter(guest.session,guest.level,Fight::Ride);
        for (unsigned i=0;i<400;++i) {
            a.sample(Roll::Thinner,1);
            CHECK(a.sample(Roll::SpiderHigh,2)==b.sample(Roll::SpiderHigh,3));
        }
        auto aPeer=host,bPeer=guest;
        aPeer.world.fight=Fight::Ride;
        aPeer.world.rolls=a.positions;
        auto accept=[&](auto packet,int len){return bPeer.receive(packet,len);};
        CHECK(aPeer.sendFrame({},p,accept));
        CHECK(bPeer.world.rolls.next[unsigned(Roll::Thinner)]==400);
        auto watermark=bPeer.received;
        aPeer.world.rolls.next[unsigned(Roll::Shock)]=1;
        CHECK(!aPeer.sendFrame({},p,accept) && bPeer.received==watermark);
    }
    {
        Prediction trace{};
        Replication client{};
        client.rate=60;client.tick=20;client.ack=14;
        client.authoritative.player[1]={4,2,3};
        trace.remember(14,{4.25f,2,3});
        // Moved three units since sampling. Only the 0.25 lateral error
        // should be compensated for, preserving the eye and sightline.
        Point feet{4.25f,2,6},eye{4.25f,3,2},dir{0,0,1},origin{},direction{};
        auto aim=trace.guestRay(client,feet,eye,dir);
        CHECK(aim.resolve({4,2,6},origin,direction) && !distance2(origin,eye) && !distance2(direction,dir));
        client.authoritative.player[1].x=0;
        CHECK(!trace.guestRay(client,feet,eye,dir).offset.x);
        client.authoritative.player[1].x=4;
        client.tick=42;
        CHECK(!trace.guestRay(client,feet,eye,dir).offset.x);
        client.tick=20;
        trace.forget(2);
        CHECK(!trace.guestRay(client,feet,eye,dir).offset.x);
    }
    Prediction pred{};
    Snapshot ring[16]{};
    for (unsigned i=1;i<=3600;i++) {
        p.player[1].x=i*.01f;
        Pad pad{0xffff,7,9,5,-1,-21,0};
        CHECK(guest.sendFrame(pad,p,[&](auto data,int len){return i%5==0 || host.receive(data,len);}));
        CHECK(host.remote.buttons==0xf3cf && host.remote.rx==-21 && !host.correction);
        pred.remember(guest.tick,p.player[1]);
        CHECK(host.sendFrame({},p,[&](auto data,int len) {
            if (len!=sizeof(Snapshot)) return false;
            memcpy(&ring[i%16],data,len);return true;
        }));
        if (i<=8 || i%9==0) continue;
        auto& sample=ring[(i-5)%16];
        CHECK(guest.receive(&sample,sizeof(sample)));
        auto seq=guest.received;
        auto& delayed=ring[(i-7)%16];
        CHECK(guest.receive(&delayed,sizeof(delayed)) && guest.received==seq);
        CHECK(std::abs(pred.target(guest,1,p.player[1]).x-p.player[1].x)<.011f);
    }
    CHECK(host.lastInput==3599 && guest.ack>=3590);
    Pad held{0x1000,0,255,8192,0,0,0};
    auto deliver=[&](auto data,int len){return guest.receive(data,len);};
    CHECK(host.sendFrame(localControls(&held,{}),p,deliver));
    CHECK(guest.remote.buttons==held.buttons && guest.remote.right==255);
    p.player[0].x=2.5f;
    CHECK(host.sendFrame(localControls(nullptr,{}),p,deliver));
    CHECK(!guest.remote.buttons && !guest.remote.right && !guest.remote.lx);
    CHECK(guest.authoritative.player[0].x==2.5f);
    CHECK(host.sendFrame(localControls(nullptr,held),p,deliver));
    CHECK(guest.remote.lx==8192);
    Pad keys{0x4000,255,0,0,32767,0,0};
    auto both=localControls(&held,keys);
    CHECK(both.buttons==0x5000 && both.left==255 && both.right==255 && !both.lx && both.ly==32767);
    auto keyboard=localControls(nullptr,keys);
    CHECK(keyboard.buttons==0x4000 && keyboard.left==255 && !keyboard.right && keyboard.ly==32767);
    CHECK(!localControls(nullptr,{}).buttons);
    guest.begin(false,99,13,80,p);
    CHECK(!guest.ready && !guest.received && !guest.correction && !guest.remote.buttons);
    for (unsigned hz:{30u,60u,90u,120u}) {
        host.begin(true,23,13,hz,p);guest.begin(false,23,13,hz,p);
        auto a=host.hello(),b=guest.hello();
        auto legacy=a;legacy.h.version=1;
        CHECK(!guest.receive(&legacy,sizeof(legacy)));
        CHECK(guest.receive(&a,sizeof(a)) && host.receive(&b,sizeof(b)));
        auto r1=host.header(Kind::Ready),r2=guest.header(Kind::Ready);
        CHECK(guest.receive(&r1,sizeof(r1)) && host.receive(&r2,sizeof(r2)));
        Snapshot queue[32]{};
        InputFrame reverse[32]{};
        unsigned jumps=0,sprays=0;
        for (unsigned i=0;i<10016;i++) {
            Pad jump{},spray{};
            if (i<10000 && i%20==0) jump.buttons=0x1000;
            if (i<10000 && i%20==1) spray.right=255;
            p.player[0].x=float(std::min(i,9999u))*.01f;
            CHECK(guest.sendFrame(spray,p,[&](auto data,int len) {
                memcpy(&reverse[i%32],data,len);return len==sizeof(InputFrame);
            }));
            CHECK(host.sendFrame(jump,p,[&](auto data,int len) {
                memcpy(&queue[i%32],data,len);return len==sizeof(Snapshot);
            }));
            // Delay both directions. Lose two in ten and occasionally
            // deliver a burst followed by the older duplicate.
            if (i>=6 && i%10>=2) {
                auto& f=queue[(i-6)%32];
                auto& g=reverse[(i-6)%32];
                CHECK(guest.receive(&f,sizeof(f)) && host.receive(&g,sizeof(g)));
                if (i>=9 && i%10==2) {
                    auto& stale=queue[(i-9)%32];
                    CHECK(guest.receive(&stale,sizeof(stale)) && guest.received==f.input.h.sequence);
                    CHECK(host.receive(&g,sizeof(g)));
                }
            }
            if (i%7!=1) {
                jumps+=!!guest.consume(true).buttons;
                sprays+=!!host.consume(true).right;
            }
        }
        CHECK(jumps==500 && sprays==500);
        CHECK(guest.authoritative.player[0].x==p.player[0].x);
        CHECK(std::abs(std::pow(1-correction_weight(hz,1),hz/10)-std::pow(.76,6))<.00001);
        auto late=reverse[10009%32];late.h.sequence=host.received+1;
        CHECK(!host.receive(&late,sizeof(late)));
        host.edges.push({0x1000,0,255});
        CHECK(!host.consume(false).buttons && !host.consume(true).right);
        host.edges.push({0x1000,0,255});
        CHECK(host.consume(true).buttons==0x1000);
        host.edges.push({});host.edges.push({0x1000,0,255});
        CHECK(!host.consume(true).buttons && host.consume(true).buttons==0x1000);
        host.world.players[0]={2,5};
        host.world.fight=Fight::Dragon;
        host.world.present=1;
        host.world.values[0]=2;
        CHECK(host.sendFrame({},p,[&](auto data,int len){return guest.receive(data,len);}));
        auto hp=guest.world.players[0];
        CHECK(hp.reconcile({3,5}) && !hp.reconcile({0,5}) && !hp.reconcile({2,5}) && !hp.reconcile({2,6}));
        auto localFight=guest.world;
        localFight.values[0]=1;
        CHECK(guest.world.difference(localFight)==1);
        localFight.present=1u<<5;
        CHECK(!localFight.valid());
        localFight=guest.world;
        localFight.players[0]={999,5};
        CHECK(!localFight.valid());
        host.world.values[0]=std::numeric_limits<float>::infinity();
        CHECK(!host.sendFrame({},p,[&](auto data,int len){return guest.receive(data,len);}));
        CHECK(guest.world.values[0]==2);
        auto hold=guest.idle(false);
        CHECK(host.receive(&hold,sizeof(hold)) && host.remoteHold);
        CHECK(!host.consume(true).buttons && !host.remote.right);
        auto standby=guest.idle(true);
        CHECK(host.receive(&standby,sizeof(standby)) && !host.remoteHold);
        for (unsigned area=100;area<125;area++) {
            auto lastMap=host.level;
            auto last=host.header(Kind::Snapshot);
            p.player[0].x+=110;
            auto first=host.arrive(area,p);
            CHECK(!host.together() && !host.correction);
            auto second=guest.arrive(area,p);
            CHECK(host.receive(&second,sizeof(second)) && host.together());
            CHECK(guest.level==area && guest.remoteLevel==lastMap && !guest.together());
            Snapshot overtaking{};
            CHECK(host.sendFrame({},p,[&](auto data,int n) {
                std::memcpy(&overtaking,data,n);return guest.receive(data,n);
            }));
            CHECK(!guest.correction && guest.receive(&first,sizeof(first)) && guest.together());
            CHECK(guest.receive(&last,sizeof(last)) && !guest.correction);
            CHECK(guest.receive(&overtaking,sizeof(overtaking)) && guest.correction);
            CHECK(guest.authoritative.player[0].x==p.player[0].x);
            auto rejoin=host.idle(false);
            CHECK(guest.receive(&rejoin,sizeof(rejoin)) && !guest.correction);
            auto resume=host.idle(true);
            CHECK(guest.receive(&resume,sizeof(resume)) && !guest.remoteHold);
        }
        auto wrongRoom=guest.arrive(700,p);
        p.player[1].z+=20;
        host.arrive(700,p);
        CHECK(host.receive(&wrongRoom,sizeof(wrongRoom)) && host.incompatible && !host.together());
        p.player[1].z-=20;
        Prediction corrected;
        corrected.remember(10,{1,0,0});corrected.remember(11,{2,0,0});
        corrected.applied(10,{2,0,0},{3,0,0});
        CHECK(corrected.history[10].pos.x==2 && corrected.history[11].pos.x==3);
    }
    // Both games run smoothly. Upstream inputs arrive in batches while
    // the host keeps walking on the last stick value and sending positions.
    for (unsigned hz:{30u,60u,90u,120u}) {
        Replication r{};
        Prediction pred{};
        Positions here{{{1,1,1},{1,1,1}}},next{};
        r.begin(false,23,13,hz,here);
        r.authoritative=here;
        const unsigned lag=hz/10,batch=hz/6;
        const float stride=5.f/hz;
        unsigned backwards=0;
        float peak=0;
        for (unsigned i=1;i<=10*hz;++i) {
            const float last=here.player[1].x;
            here.player[1].x+=stride;
            if (i>lag) {
                ++r.received;
                r.ack=i-lag-(i-lag-1)%batch;
                r.authoritative.player[1].x=1+(i-lag)*stride;
                CHECK(pred.plan(r,here,next));
                pred.applied(r.ack,here.player[1],next.player[1]);
                here=next;
                backwards+=here.player[1].x<last;
                peak=(std::max)(peak,std::abs(here.player[1].x-(1+i*stride)));
            }
            pred.remember(++r.tick,here.player[1]);
        }
        printf("Walk %u Hz: %u reversed frames, peak error %.4f\n",hz,backwards,peak);
        CHECK(!backwards && peak<.01f);
        // A ledge creates a large height error. It must not increase
        // the horizontal correction budget on the way down.
        r.ack=r.tick;
        r.authoritative=here;
        r.authoritative.player[1].x-=.45f;
        r.authoritative.player[1].y+=1.1f;
        const float edge=here.player[1].x;
        here.player[1].x+=.02f;
        ++r.received;
        CHECK(pred.plan(r,here,next) && next.player[1].x>edge && next.player[1].y>here.player[1].y);
        r.authoritative=here;
        // If input delivery stops entirely, a wall on the host must
        // still win. A teleport must take effect immediately.
        r.authoritative.player[1].x=here.player[1].x-1;
        r.ack=r.tick;
        for (unsigned j=0;j<hz;++j) {
            ++r.received;
            CHECK(pred.plan(r,here,next));
            pred.applied(r.ack,here.player[1],next.player[1]);
            here=next;
            pred.remember(++r.tick,here.player[1]);
        }
        CHECK(distance2(here.player[1],r.authoritative.player[1])<.06f);
        r.authoritative.player[1].x+=10;
        CHECK(pred.plan(r,here,next) && distance2(next.player[1],r.authoritative.player[1])<.06f);
        // Simulate a collider undoing partial moves. Require fresh input
        // confirmations and exactly one settlement per stationary contact.
        pred={};
        r.authoritative=here;
        r.authoritative.player[1].x-=.65f;
        unsigned settles=0;
        for (unsigned j=0;j<hz;++j) {
            pred.remember(++r.tick,here.player[1]);
            r.ack=r.tick;
            ++r.received;
            CHECK(pred.plan(r,here,next));
            if (distance2(next.player[1],r.authoritative.player[1])<.0001f) {
                CHECK(j>=hz/3);
                ++settles;
            }
        }
        CHECK(settles==1);
        // Jitter can report an earlier point on a jump. Any SetPosition,
        // even for XZ only, interrupts the native controller's velocity.
        pred={};
        r.authoritative=here;
        for (unsigned j=0;j<hz/3;++j) {
            pred.remember(++r.tick,here.player[1]);
            here.player[1].y+=6.f/hz;
            if (j<hz/10) continue;
            r.ack=r.tick-hz/10;
            ++r.received;
            r.authoritative.player[1]=pred.history[r.ack%64].pos;
            if (j>hz/10) {
                r.authoritative.player[1].x+=.3f;
                r.authoritative.player[1].y+=.55f;
            }
            CHECK(pred.plan(r,here,next) && !distance2(here.player[1],next.player[1]));
        }
    }
    for (unsigned rate:{30u,45u,60u,90u,120u}) {
        Replication r{};
        Prediction pred{};
        Positions here{{{1,12,0},{3,13,0}}},next{};
        r.begin(false,23,13,rate,here);
        r.jump=0x4a530000;
        r.authoritative=here;
        CHECK(pred.plan(r,here,next));
        ++r.tick;
        ++r.jump;
        for (unsigned i=0;i<2;++i) {
            r.authoritative.player[i].y+=8.f/rate;
            here.player[i].y=r.authoritative.player[i].y+8.f/rate;
        }
        CHECK(pred.plan(r,here,next));
        CHECK(next.player[0].y==here.player[0].y && next.player[1].y==here.player[1].y);
        ++r.tick;
        CHECK(pred.plan(r,here,next));
        if (rate<=90) CHECK(next.player[0].y<here.player[0].y);
        ++r.tick;
        r.authoritative.player[0].y+=1;
        CHECK(pred.plan(r,here,next) && next.player[0].y>here.player[0].y);
        ++r.tick;
        r.authoritative.player[1].z=41;
        CHECK(!pred.plan(r,here,next) && pred.motion[0].tick!=r.tick);
        r.authoritative.player[1].z=std::numeric_limits<float>::quiet_NaN();
        CHECK(!pred.plan(r,here,next));
    }
    {
        Replication client{};
        CHECK(!client.resumeReady());
        client.correction=true;
        CHECK(!client.resumeReady());
        client.authoritative.player[1]={1,1,1};
        CHECK(client.resumeReady());
        client.clearMotion();
        CHECK(!client.resumeReady());
    }
    DrainBarrier barrier;
    CHECK(!barrier.discard(1000,false));
    CHECK(!barrier.discard(1220,false));
    CHECK(barrier.discard(1441,false)); // short queue after a long stall
    CHECK(!barrier.discard(1458,false));
    CHECK(barrier.discard(1475,true)); // 32 updates
    CHECK(barrier.discard(1492,true)); // 32 more
    CHECK(barrier.discard(1509,false)); // last partial batch
    CHECK(!barrier.discard(1526,false));
    // Active frames arriving in only one direction cannot prove delivery.
    // A late echo for a pre-stall input must not restart the simulation.
    {
        RoundTrip link;
        CHECK(link.poll(0,9,10)==RoundTrip::Play);
        CHECK(link.poll(449,9,37)==RoundTrip::Play);
        CHECK(link.poll(450,10,38)==RoundTrip::Probe && link.firstProbe==39);
        CHECK(link.poll(451,38,39)==RoundTrip::Wait && link.hold(451));
        CHECK(link.poll(550,38,39)==RoundTrip::Probe); // first probe dropped
        CHECK(link.poll(560,40,40,false)==RoundTrip::Wait && link.hold(560));
        CHECK(link.poll(565,40,40,true)==RoundTrip::Play && !link.hold(565));
        CHECK(link.poll(1015,40,60)==RoundTrip::Probe);
        CHECK(link.poll(9015,40,140)==RoundTrip::Reconnect);
        link.lost(9015);
        CHECK(link.hold(9015) && link.poll(10200,1,2)==RoundTrip::Probe);
        CHECK(link.poll(10210,2,3)==RoundTrip::Wait); // Ready is not a probe echo
        link.lost(11300);
        CHECK(link.hold(16014) && !link.hold(16015));
        CHECK(link.poll(16300,1,2)==RoundTrip::Probe);
        CHECK(link.poll(16350,3,3)==RoundTrip::Play);
        link.lost(17000);
        CHECK(link.hold(17000) && link.poll(18000,2,2)==RoundTrip::Probe);
        CHECK(link.poll(18010,3,3)==RoundTrip::Play && !link.stalled);
        link={};
        CHECK(link.poll(0,UINT32_MAX-1,UINT32_MAX)==RoundTrip::Play);
        CHECK(link.poll(500,UINT32_MAX-1,UINT32_MAX)==RoundTrip::Probe && !link.firstProbe);
        CHECK(link.poll(525,UINT32_MAX,0)==RoundTrip::Wait);
        CHECK(link.poll(530,0,0)==RoundTrip::Play);
    }
    {
        // A reconnect can start during loading, with no armed timer.
        // A hold during probing invalidates the probe but must neither
        // drop the required reply nor extend the 15 second hold limit.
        for(bool armed:{false,true}) for(unsigned delay:{2000u,14999u,15000u,75000u}) {
            RoundTrip gate{};
            if(armed) CHECK(gate.poll(50,7,9)==RoundTrip::Play);
            gate.lost(100);
            gate.requireFresh(101);
            CHECK(!gate.hold(101) && gate.deferred);
            gate.lost(600);
            gate.requireFresh(601);
            CHECK(gate.began==100 && !gate.hold(601));
            unsigned t=100+delay;
            CHECK(gate.poll(t,1,2,true)==RoundTrip::Probe && gate.firstProbe==3);
            CHECK(gate.hold(t)==(delay<15000));
            gate.requireFresh(t+1); // decoder claims the actors again
            CHECK(!gate.hold(t+1) && gate.deferred);
            CHECK(gate.poll(t+100,3,7,true)==RoundTrip::Probe && gate.firstProbe==8);
            CHECK(gate.poll(t+101,7,8,true)==RoundTrip::Wait);
            CHECK(gate.poll(t+102,8,8,false)==RoundTrip::Wait);
            CHECK(gate.poll(t+103,8,8,true)==RoundTrip::Play && !gate.deferred);
            gate.requireFresh(t+104);
            CHECK(gate.poll(t+105,9,9)==RoundTrip::Probe);
            CHECK(!gate.reconnecting(t+554) && gate.reconnecting(t+555));
        }
        puts("Fresh actor barrier passed both arrival orders at five rates, dropped probes, interrupted probes, and long loads.");
    }
    {
        Recovery hold;
        hold.lost(100,true);
        hold.sentStandby(2); // socket still closed
        CHECK(!hold.confirmStandby(10));
        hold.opened();
        CHECK(!hold.confirmStandby(2));
        hold.sentStandby(3);
        hold.sentStandby(5);
        CHECK(!hold.confirmStandby(2) && hold.active());
        hold.lost(5000,true);
        hold.opened();
        CHECK(!hold.confirmStandby(5) && hold.until==60100);
        hold.sentStandby(9);
        CHECK(!hold.confirmStandby(8) && hold.expired(60100));
        hold.done();
        hold.lost(70000,false);hold.opened();
        hold.sentStandby(UINT32_MAX);
        CHECK(!hold.confirmStandby(UINT32_MAX-1));
        CHECK(hold.confirmStandby(1) && !hold.expired(140000) && !hold.active());
        CHECK(!hold.confirmStandby(1));
        puts("Standby requires a new socket round trip, including across sequence wrap.");
    }
    for (unsigned budget:{0u,30u,60u,90u,120u,180u,181u,UINT32_MAX}) {
        const auto expiry=100ull+1000u*((!budget || budget>180)?60:budget);
        for (bool host:{true,false}) {
            Recovery outage;
            outage.lost(100,host,budget);
            CHECK(!outage.expired(expiry-1) && outage.expired(expiry));
            outage.opened();
            outage.lost(1100,host,180);
            CHECK(outage.until==expiry);
            outage.done();
            outage.lost(expiry,host,30);
            CHECK(outage.until==expiry+30000);
        }
    }
    {
        Recovery opening{};
        CHECK(opening.waitingForHello(60499,500) && !opening.waitingForHello(60500,500));
        CHECK(opening.waitingForReady(8499,500) && !opening.waitingForReady(8500,500));
        for (bool isHost:{false,true}) for (unsigned seconds:{180u,120u,90u,60u,30u}) {
            Recovery load{};
            constexpr uint64_t start=12345678900ull;
            const auto deadline=start+1000*seconds;
            load.lost(start,isHost,seconds);
            const auto opened=load.next;
            load.opened();
            // Either PC can still be loading after Steam has reconnected.
            // Test both directions of the handshake on the same clock.
            CHECK(load.waitingForHello(deadline-1,opened));
            CHECK(load.waitingForReady(deadline-1,opened+300));
            CHECK(!load.waitingForHello(deadline,opened));
            CHECK(!load.waitingForReady(deadline,opened+300));
            load.lost(deadline-3000,isHost,180);
            const auto again=load.next;
            CHECK(load.due(again) && again<deadline);
            load.opened();
            CHECK(load.waitingForHello(deadline-1,again));
            CHECK(!load.waitingForReady(deadline,again) && load.until==deadline);
        }
        puts("Connected loader and Ready waits honored five retry budgets for both roles across socket replacements.");
    }
    {
        TravelWait movie{};
        movie.begin(100);
        for (unsigned t=100;t<=245100;t+=50) movie.movie(t,true);
        CHECK(!movie.expired(245100) && movie.credited==245000);
        // No credit for a long local stall, a one-sided movie or a retry.
        movie.movie(260100,true);
        movie.movie(260150,false);
        movie.movie(260200,true);
        CHECK(movie.credited==245000 && movie.expired(425100));
        movie={};
        movie.begin(100);
        for(unsigned t=100;t<=800100;t+=100) movie.movie(t,true);
        CHECK(movie.credited==600000 && movie.expired(780100));
    }
    {
        // An acknowledged Hold restores the socket, not the actors. Losing
        // it again just before the travel limit cannot restart that clock.
        for (bool isHost:{false,true}) for (auto seconds:Recovery::budgets) {
            TravelWait wait{};
            Recovery retry{};
            wait.begin(0);
            for (unsigned ms=10000;ms<180000;ms+=10000) {
                retry.lost(ms,isHost,seconds);
                retry.opened();
                wait.begin(ms);
                retry.sentStandby(4);
                CHECK(!retry.confirmStandby(3) && retry.confirmStandby(4));
                CHECK(!wait.expired(ms) && !retry.active());
            }
            retry.lost(179999,isHost,seconds);
            CHECK(!wait.expired(179999) && wait.expired(180000));
            CHECK(!retry.expired(180000) && !retry.due(180000));
            wait={};
            wait.begin(190000);
            CHECK(!wait.expired(369999) && wait.expired(370000));
        }
        puts("Travel standby limit survived 17 confirmed reconnects and a final interrupted handshake.");
    }
    Recovery retry;
    CHECK(!retry.active());
    retry.lost(100,true);
    CHECK(!retry.due(349) && retry.due(350));
    retry.opened();
    CHECK(retry.active() && !retry.due(351));
    retry.lost(400,false);
    CHECK(!retry.due(1399) && retry.due(1400) && retry.expired(60100));
    retry.done();
    CHECK(!retry.active() && !retry.expired(90000));
    puts("40000 paired updates with loss, jitter, duplicates and 4000 recovered button/trigger samples passed.");
    puts("Handshake, authority, 3600 delayed ticks, losses, reorder and reconnect passed.");
}
