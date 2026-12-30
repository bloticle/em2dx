#include "../src/net/train.hpp"
#define EM2DX_STEAM_SELF_TEST
#include "../src/net/steam_link.hpp"
#include "../src/net/pin_account.hpp"
#include "../src/net/steam_invite.hpp"
#include <cstdio>
#include <cstring>
#include "../src/net/replication.hpp"
#include "../src/net/race_gates.hpp"
#include "../src/net/paint_strokes.hpp"
#include "../src/net/prescott.hpp"
#include "../src/net/recovery.hpp"
#include "../src/net/save_recovery.hpp"
#include "checkpoint_sample.hpp"
#include <fstream>
#include "../src/fixes/coop_clock.hpp"
#include "../src/fixes/gamepad_samples.hpp"
using namespace em2dx::net;
static int cabinets(void(__cdecl* run)()) {
    namespace ac=em2dx::arcade;
    constexpr Positions spawn{{{1,2,3},{4,5,6}}};
    Replication host{},guest{};
    host.begin(true,ac::north,9,60,spawn);
    guest.begin(false,ac::north,9,60,spawn);
    host.session=456;host.checkpoint=guest.checkpoint=87;
    SteamLink a,b;
    if(!SteamLink::loopback(a,b)) return 241;
    auto pump=[&](auto done) {
        for(unsigned n=0;n<500;++n) {
            run();
            if(a.status()==SteamLink::Connected && b.status()==SteamLink::Connected) {
                if(!a.drain([&](auto p,int len){return host.receive(p,len);}) ||
                   !b.drain([&](auto p,int len){return guest.receive(p,len);})) return false;
                if(done()) return true;
            }
            Sleep(3);
        }
        return false;
    };
    auto share=[&](auto x,auto y,auto done) {
        return a.send(&x,sizeof(x),true) && b.send(&y,sizeof(y),true) && pump(done);
    };
    if(!share(host.hello(),guest.hello(),[&]{return host.introduced && guest.introduced;}) ||
       !share(host.header(Kind::Ready),guest.header(Kind::Ready),[&]{return host.ready && guest.ready;})) return 242;
    {
        namespace pt=em2dx::pins;
        pt::Desk h{},g{};
        h.w.owner=1;g.w.owner=2;h.connect(2);g.connect(1);
        auto save=[](const pt::Wallet&){return true;};
        h.w.issued=g.w.issued=h.w.copies[0]=g.w.copies[5]=2;h.w.day=g.w.day=100;
        auto pass=[&](bool sender,pt::Signal s) {
            auto packet=(sender?host:guest).pinPacket(s);
            auto& other=sender?guest:host;
            if(!s.valid() || !(sender?a:b).send(&packet,sizeof(packet),true) ||
               !pump([&]{return other.pinCount==1;})) return pt::Signal{};
            return (sender?g:h).receive(other.pinInbox[--other.pinCount],save);
        };
        pass(true,h.propose(0,5,save));
        auto commit=pass(false,g.accept(g.in,save));
        auto receipt=pass(true,commit);
        pass(true,pass(false,receipt));
        if(h.w.trades!=1 || g.w.trades!=1 || !h.w.copies[5] || !g.w.copies[0] ||
           h.w.partner || g.w.partner) return 249;
        puts("Pin trade over paired Steam sockets passed");
    }
    auto transfer=[&](bool fromHost,ac::Signal signal) {
        auto packet=(fromHost?host:guest).cabinet(signal);
        auto& other=fromHost?guest:host;
        if(!(fromHost?a:b).send(&packet,sizeof(packet),true) ||
           !pump([&]{return other.arcadeCount==1;})) return ac::Signal{};
        return other.arcadeInbox[--other.arcadeCount];
    };
    auto travelBoth=[&](uint64_t level) {
        return share(host.arrive(level,spawn),guest.arrive(level,spawn),[&]{return host.together() && guest.together();});
    };
    ac::Pair h{},g{};
    for(unsigned i=0;i<3;++i) {
        auto offer=transfer(true,h.offer(i,100));
        auto ready=transfer(false,g.receive(offer,false,true,110));
        auto go=transfer(true,h.receive(ready,true,true,120));
        g.receive(go,false,true,130);
        if(g.phase!=ac::Pair::Started || h.phase!=ac::Pair::Started || g.game!=i) return 243;
        if(!travelBoth(ac::games[i].level)) return 244;
        auto result=transfer(true,h.send(ac::Op::Finish,55001+i));
        g.receive(result,false,true,55131);
        if(g.phase!=ac::Pair::Idle || result.ms!=55001+i) return 245;
        h.reset();
        if(!travelBoth(ac::north)) return 246;
    }
    auto offer=transfer(true,h.offer(2,56000));
    auto cancel=transfer(false,g.receive(offer,false,false,56001));
    h.receive(cancel,true,true,56002);
    if(h.phase!=ac::Pair::Idle || cancel.op!=ac::Op::Cancel) return 247;
    puts("Arcade sockets passed all three offers, paired arrivals, finishes, returns and rejected start");
    return 0;
}
static int racing(void(__cdecl* run)()) {
    constexpr Positions spawn{{{1,2,3},{4,5,6}}};
    Replication host,guest;
    host.begin(true,cars::track,9,90,spawn);
    guest.begin(false,cars::track,9,60,spawn);
    host.session=456;host.checkpoint=guest.checkpoint=87;
    cars::RaceStart hs{},gs{};
    cars::DerbyRun hits{},receipt{};
    unsigned smashed=0;
    for (int round=0;round<2;++round) {
        SteamLink a,b;
        if (!SteamLink::loopback(a,b)) return 210;
        if (round) {
            host.resume(travel::derby,spawn);guest.resume(travel::derby,spawn);
            if (host.vehicles.riders() || guest.vehicles.riders() || host.remoteRace.phase ||
                guest.remoteRace.phase || host.localRace.phase || guest.localRace.phase) return 211;
        }
        auto pump=[&](auto done) {
            for (int n=0;n<500;n++) {
                run();
                if (a.status()==SteamLink::Connected && b.status()==SteamLink::Connected) {
                    if (!a.drain([&](auto p,int len){return host.receive(p,len);}) ||
                        !b.drain([&](auto p,int len){return guest.receive(p,len);})) return false;
                    if (done()) return true;
                }
                Sleep(3);
            }
            return false;
        };
        auto x=host.hello(),y=guest.hello();
        if (!a.send(&x,sizeof(x),true) || !b.send(&y,sizeof(y),true) ||
            !pump([&]{return host.introduced && guest.introduced;})) return 212;
        auto h=host.header(Kind::Ready),g=guest.header(Kind::Ready);
        if (!a.send(&h,sizeof(h),true) || !b.send(&g,sizeof(g),true) ||
            !pump([&]{return host.ready && guest.ready;})) return 213;
        if (!round) {
            auto id=travel::identify(cars::track,travel::derby,"TCY_autotopia_visit1.Visit2_DerbyActive");
            auto arrival=host.arrive(travel::derby,spawn,id);
            if (!id || !a.send(&arrival,sizeof(arrival),true) ||
                !pump([&]{return guest.remoteLevel==travel::derby;}) || guest.together()) return 228;
            arrival=guest.arrive(travel::derby,spawn,id);
            if (!b.send(&arrival,sizeof(arrival),true) || !pump([&]{return host.together() && guest.together();})) return 229;
        }
        auto send=[&](auto data,int n){return n==sizeof(TrackSnapshot) && a.send(data,n,false);};
        auto drive=[&](bool active) {
            guest.correction=false;
            return host.sendFrame({},spawn,send,active) && pump([&]{return guest.correction;});
        };
        host.vehicles={{cars::Car{1},cars::Car{1}}};
        if (!drive(true) || guest.vehicles.riders()!=3) return 214;
        auto pedal=[&](bool riding) {
            Pad input{};input.right=255;
            return guest.sendFrame(input,spawn,[&](auto p,int n) {
                return n==sizeof(TrackInput) && b.send(p,n,false);
            },false,riding) && pump([&]{return host.lastInput==guest.tick;});
        };
        if (!pedal(false) || host.consume(true).right || !pedal(true) || host.consume(true).right!=255) return 219;
        host.vehicles.slot[0]={2,{0,1,1},{1,0,0},{0,1,0},{3,0,0},{}};
        host.vehicles.slot[1]={2,{7,4,1},{0,0,1},{0,1,0},{0,0,12},{0,1,0}};
        host.localRace={80,80,1,1,2,0,0,12};
        guest.localRace={80,80,1,1,7,0,0,41};
        if (!round) {
            hs.poll(host.localRace,{},true,10);
            if (!drive(true)) return 221;
            gs.poll(guest.localRace,guest.remoteRace,false,20);
            if (!pedal(true) || host.consume(true).right || !gs.holding) return 222;
            hs.poll(host.localRace,host.remoteRace,true,30);
            if (!hs.holding || host.localRace.go) return 223;
        }
        guest.localRace.event=2;
        guest.localRace.run=42;
        auto home=[](unsigned n){return 200u+n;};
        auto away=[](unsigned n){return 700u+n;};
        if (!round) {
            auto missing=[](unsigned n){return n==60?0u:700u+n;};
            auto duplicate=[](unsigned n){return n==59?201u:200u+n;};
            hs.poll(host.localRace,host.remoteRace,true,40,hits.prepare(host.localRace,true,40,duplicate));
            if (!drive(true) || hits.ready) return 224;
            gs.poll(guest.localRace,guest.remoteRace,false,50,receipt.prepare(guest.localRace,false,50,missing));
            if (!pedal(true) || receipt.ready || host.remoteRace.partner || !gs.holding) return 247;
            gs.poll(guest.localRace,guest.remoteRace,false,350,receipt.prepare(guest.localRace,false,350,away));
            if (!pedal(true) || !host.remoteRace.partner) return 248;
            hs.poll(host.localRace,host.remoteRace,true,360,hits.prepare(host.localRace,true,360,duplicate));
            if (!hs.holding || host.localRace.go || !drive(true)) return 249;
        }
        gs.poll(guest.localRace,guest.remoteRace,false,620,receipt.prepare(guest.localRace,false,620,away));
        if (!pedal(true)) return 225;
        hs.poll(host.localRace,host.remoteRace,true,630,hits.prepare(host.localRace,true,630,home));
        if (hs.holding || !drive(true)) return 226;
        gs.poll(guest.localRace,guest.remoteRace,false,640,receipt.prepare(guest.localRace,false,640,away));
        if (gs.holding || !guest.raceReady() || !host.raceReady()) return 227;
        // The first hit is delivered before disconnect. Disconnect while its
        // native score update is pending. The next report includes both hits.
        auto sync=[&] {
            hits.sync(host,1000,home,[](unsigned,unsigned,unsigned){return false;});
        };
        auto apply=[&]{
            const auto before=smashed;
            receipt.sync(guest,1000,away,[&](unsigned target,unsigned driver,unsigned identity) {
                if (target!=(round?14:9) || driver!=(round?1:2) || identity!=away(target)) return false;
                ++smashed;
                return true;
            });
            return before!=smashed;
        };
        host.localRace.score=round;
        if (!round && (guest.derbyHits.run || apply() || !receipt.armed ||
                       receipt.passThrough(20,away(9),away))) return 250;
        sync();
        if (!hits.armed || !drive(true) || apply() || !receipt.armed) return 240;
        if (receipt.passThrough(19,away(12),away) || !receipt.passThrough(21,away(12),away) ||
            !receipt.passThrough(20,12345,away) || !receipt.passThrough(19,away(12),home)) return 243;
        if (!hits.passThrough(round?19:20,home(round?14:9),home)) return 244;
        sync();
        if (host.derbyHits.run) return 245; // collectible has not registered yet
        ++host.localRace.score;
        sync();
        if (!drive(true) || !guest.derbyHits.run) return 246;
        if (round && (apply() || smashed!=1)) return 241;
        guest.localRace.score=round;
        if (!apply() || apply() || smashed!=unsigned(round+1)) return 242;
        host.derbyHits={};
        host.localRace.left=65;
        guest.localRace.left=64.75f;
        guest.localRace.score=round;
        if (!drive(true) || guest.remoteRace.left!=65 || !pedal(true) ||
            host.remoteRace.left!=64.75f || host.remoteRace.score!=unsigned(round)) return 220;
        cars::GateRecovery gates{};
        unsigned touches=0;
        host.vehicles.slot[0].pos={7,-2,-61};
        host.localRace.gate=3;
        auto sim=guest.vehicles;
        sim.slot[0].pos={7,-2,-60};
        for (unsigned i=0;i<24;++i) {
            host.localRace.left-=1.f/guest.rate;
            guest.localRace.left-=1.f/guest.rate;
            if (!pedal(true)) return 230;
            if (i==4) continue; // missed snapshot
            if (!drive(true)) return 231;
            const bool queued=gates.observe(guest.level,guest.localRace,guest.remoteRace,sim,
                guest.vehicles,i==5?2:1,guest.tick-guest.ack,guest.rate,[&](unsigned area,unsigned car) {
                    ++touches;
                    return area==3 && car==1;
                });
            if (queued && i<9) return 232;
        }
        if (touches!=1) return 233;
        guest.localRace.gate=3;
        if (!pedal(true) || host.remoteRace.gate!=3) return 234;
        TrackSnapshot delayed{};
        if (!host.sendFrame({},spawn,[&](auto p,int n) {
                if (n!=sizeof(delayed)) return false;
                memcpy(&delayed,p,n);return true;
            },true)) return 215;
        host.localRace.left=63;host.localRace.gate=2;host.localRace.score=2;
        host.vehicles.slot[1].velocity.z=-6;
        if (!drive(true) || guest.vehicles.slot[1].velocity.z!=-6 ||
            guest.vehicles.slot[0].velocity.x!=3) return 216;
        if (!send(&delayed,sizeof(delayed)) || !drive(true) || guest.vehicles.slot[1].velocity.z!=-6 ||
            guest.remoteRace.gate!=2 || guest.remoteRace.score!=2) return 217;
        guest.localRace.gate=2;
        guest.localRace.left=host.localRace.left;
        guest.localRace.phase=host.localRace.phase=uint8_t(round+1);
        sim.slot[round].pos=host.vehicles.slot[round].pos={26,4,37};
        unsigned laps=0;
        for (unsigned i=0;i<24;++i) {
            host.localRace.left-=1.f/guest.rate;
            guest.localRace.left-=1.f/guest.rate;
            if (!pedal(true)) return 235;
            if (i==1) {
                host.localRace.phase=2;
                host.localRace.gate=1;
                continue; // first report lost
            }
            if (!drive(true)) return 236;
            if (gates.observe(guest.level,guest.localRace,guest.remoteRace,sim,guest.vehicles,
                              i==2?2:1,guest.tick-guest.ack,guest.rate,[&](unsigned area,unsigned car) {
                    ++laps;
                    return area==1 && car==unsigned(round+1);
                }) && i<10) return 237;
        }
        if (laps!=1 || !gates.sent) return 238;
        guest.localRace.gate=1;
        guest.localRace.phase=2;
        if (!pedal(true) || host.remoteRace.gate!=1 || host.remoteRace.phase!=2) return 239;
        if (round) {
            // Withhold snapshots for two full windows while the second
            // callback is pending. The first guest report still says 1.
            for (unsigned i=0;i<137;++i) {
                if (!hits.passThrough(19+i%2,home(1+(i*13)%60),home)) return 251;
                ++host.localRace.score;
            }
            sync();
            if (!drive(true) || guest.derbyHits.first!=1 || apply()) return 252;
            ++guest.localRace.score;
            unsigned replayed=0;
            while (replayed<137) {
                if (!pedal(true)) return 253;
                sync();
                if (!drive(true) || guest.derbyHits.first!=guest.localRace.score) return 254;
                auto applyNext=[&] {
                    receipt.sync(guest,2000,away,[&](unsigned n,unsigned driver,unsigned id) {
                        if (n!=1+(replayed*13)%60 || driver!=1+replayed%2 || id!=away(n)) return false;
                        ++replayed;
                        return true;
                    });
                };
                const auto end=(std::min)(137u,replayed+cars::DerbyHits::capacity);
                while (replayed<end) {
                    const auto before=replayed;
                    applyNext();
                    applyNext(); // Deferred acknowledgement.
                    if (replayed!=before+1) return 255;
                    ++guest.localRace.score;
                }
                applyNext();
                if (replayed!=end) return 256;
            }
            if (guest.localRace.score!=host.localRace.score) return 257;
            host.localRace=guest.localRace={};
            host.vehicles={};
            if (!drive(false) || guest.vehicles.riders() || !pedal(true) || host.consume(true).right ||
                !pedal(false) || host.consume(true).right!=255) return 218;
        }
        a.close(!round);b.close(!round);
    }
    puts("Steam Autotopia: equal-duration rejection, missing guest and duplicate host targets, delayed grant, empty hit log, clocks, gate and first/repeating lap recovery after loss, derby hit replay across reconnect, 137-hit loss and three-window catch-up, scores, two active chassis, Oswald pedal isolation, delayed pre-impact frame, reconnect and exit passed");
    return 0;
}
static int arenaExit(void(__cdecl* run)(),MechExit::Result kind) {
    constexpr auto source=travel::prescottRoom,dest=travel::key("MeanStreet_South");
    constexpr Positions spawn{{{1,2,3},{4,5,6}}};
    Replication host,guest;
    host.begin(true,source,9,60,spawn);
    guest.begin(false,source,9,60,spawn);
    host.session=456;host.checkpoint=guest.checkpoint=87;
    MechHits hits{456,source};
    const MechExit result{kind,1};
    Encounter local{};
    local.fight=Fight::Prescott;
    local.present=(7u<<mechPath)|(31u<<mechDead);
    local.values[mechPath]=local.values[cogIntro]=1;
    for (auto i:{zap2,zap5,zap6}) local.values[i]=1;
    local.values[damage]=2;local.values[thinned]=5;
    local.mech={255,192};
    auto won=local;
    won.mech={};won.values[mechDead]=1;
    if (kind==MechExit::Thinner) won.values[damage]=-50;
    unsigned issued=0;
    for (int phase=0;phase<3;++phase) {
        SteamLink a,b;
        if (!SteamLink::loopback(a,b)) return 151;
        auto pump=[&](auto done) {
            for (int n=0;n<500;n++) {
                run();
                if (a.status()==SteamLink::Connected && b.status()==SteamLink::Connected) {
                    if (!a.drain([&](auto p,int len){return host.receive(p,len);}) ||
                        !b.drain([&](auto p,int len){return guest.receive(p,len);})) return false;
                    if (done()) return true;
                }
                Sleep(3);
            }
            return false;
        };
        if (!pump([]{return true;})) return 152;
        if (phase && (!host.reopen(dest,spawn) || !guest.reopen(source,spawn))) return 153;
        auto x=host.hello(),y=guest.hello();
        if (!a.send(&x,sizeof(x),true) || !b.send(&y,sizeof(y),true) ||
            !pump([&]{return host.introduced && guest.introduced;})) return 154;
        auto h=host.header(Kind::Ready),g=guest.header(Kind::Ready);
        if (!a.send(&h,sizeof(h),true) || !b.send(&g,sizeof(g),true) ||
            !pump([&]{return host.ready && guest.ready;})) return 155;
        if (!phase) {
            // Drop the only snapshot that contained the ending.
            host.world=won;host.noteMech(won);
            if (!host.sendFrame({},spawn,[](auto,int){return true;})) return 156;
            auto crossed=host.arrive(dest,spawn,travel::prescottExit);
            if (!a.send(&crossed,sizeof(crossed),true) ||
                !pump([&]{return guest.remoteLevel==dest;})) return 157;
        }
        if (guest.remoteExit!=result || guest.together() || guest.world.victory().result || guest.matchedMechExit()) return 158;
        if (phase) {
            MechRepair repair;
            for (unsigned i=1;i<=30;i++) {
                auto status=host.idle(true);
                if (!a.send(&status,sizeof(status),false) ||
                    !pump([&]{return guest.received==status.sequence;})) return 159;
                auto cmd=repair.poll(hits,100*i,guest.received,guest.world,local,guest.remoteExit);
                if (!cmd.finish) continue;
                if (phase!=1 || ++issued!=1 || cmd.finish!=kind ||
                    (kind==MechExit::Paint ? cmd.bit!=32 || !cmd.paint : cmd.hit!=3)) return 160;
            }
        }
        if (phase==2) {
            guest.noteMech(won);
            if (!guest.matchedMechExit()) return 162;
            auto crossed=guest.arrive(dest,spawn,travel::prescottExit);
            if (!b.send(&crossed,sizeof(crossed),true) || !pump([&]{return host.together();}) ||
                !guest.together() || issued!=1 || host.remoteExit!=result) return 161;
        }
        a.close(phase<2);b.close(phase<2);
    }
    puts(kind==MechExit::Paint?"Prescott paint exit: missed snapshot, two reconnects, one final gear, reunited":
                               "Prescott thinner exit: missed snapshot, two reconnects, one final contact, reunited");
    return 0;
}
// Exercise the retail transport with a simulated loader. The host crosses
// first. Interrupt the grace interval, drop one direction after a new
// handshake, then try to resume after the guest has requested its load.
static int travelChecks(void(__cdecl* run)(),const travel::Route& route,bool missing,bool slow=false) {
    const auto source=travel::key(route.from),target=travel::destination(route),id=travel::id(route);
    // This fixture has no local Prescott victory. arenaExit covers both
    // matching outcomes, including a missed last snapshot.
    const bool automatic=route.mode!=travel::Exit::Native && id!=travel::prescottExit;
    const travel::RaceRequest local{source,target,id,1};
    constexpr Positions spawn{{{2,3,4},{5,6,7}}};
    Replication host,guest;
    host.begin(true,source,99,120,spawn);
    guest.begin(false,source,99,60,spawn);
    host.session=1234;
    host.checkpoint=guest.checkpoint=456;
    travel::Entrance gate{source};
    travel::Follow follow{};
    follow.confirmed=source;
    unsigned loads=0;
    for (unsigned pass=0;pass<3;++pass) {
        SteamLink a,b;
        if (!SteamLink::loopback(a,b)) return 170;
        auto pump=[&](auto done) {
            for (unsigned i=0;i<500;i++) {
                run();
                if (a.status()==SteamLink::Connected && b.status()==SteamLink::Connected) {
                    if (!a.drain([&](auto p,int n){return host.receive(p,n);}) ||
                        !b.drain([&](auto p,int n){return guest.receive(p,n);})) return false;
                    if (done()) return true;
                }
                Sleep(5);
            }
            return false;
        };
        if (!pump([]{return true;})) return 171;
        if (pass) {
            follow.interrupt();
            host.resume(target,spawn);
            guest.resume(source,spawn);
        }
        auto h=host.hello();
        if (!a.send(&h,sizeof(h),true)) return 172;
        if (slow && pass==2) {
            // Host sent Hello while the guest loader still owns the game
            // thread. Leave the packet queued on the actual Steam socket.
            Recovery reconnect{};
            const auto opened=GetTickCount64();
            reconnect.lost(opened-1000,false,90);
            reconnect.opened();
            puts("Holding the guest loader for 65 seconds on a replacement Steam socket");fflush(stdout);
            while (GetTickCount64()-opened<65000) {
                run();
                if (!reconnect.waitingForHello(GetTickCount64(),opened) ||
                    a.status()!=SteamLink::Connected || b.status()!=SteamLink::Connected ||
                    host.together() || guest.together() || guest.resumeReady()) return 267;
                Sleep(20);
            }
            printf("Loader released after %llu ms\n",GetTickCount64()-opened);
        }
        auto g=guest.hello();
        if (!b.send(&g,sizeof(g),true) || !pump([&]{return host.introduced && guest.introduced;})) return 172;
        auto hr=host.header(Kind::Ready),gr=guest.header(Kind::Ready);
        if (!a.send(&hr,sizeof(hr),true) || !b.send(&gr,sizeof(gr),true) ||
            !pump([&]{return host.ready && guest.ready;})) return 173;
        if (!pass) {
            auto arrival=host.arrive(target,spawn,id);
            if (!a.send(&arrival,sizeof(arrival),true) ||
                !pump([&]{return guest.remoteLevel==target;})) return 174;
        }
        if (guest.remoteRoute!=id || guest.together() || host.together()) return 175;
        for (unsigned i=0;i<(pass==0?12u:pass==1?36u:16u);++i) {
            auto now=100+pass*5000+i*100+(slow && pass==2?65000:0);
            bool drop=pass==1 && i<20;
            auto standby=host.idle(true),ack=guest.idle(true);
            if (!a.send(&standby,sizeof(standby),false) || (!drop && !b.send(&ack,sizeof(ack),false)) ||
                !pump([&]{return guest.received==standby.sequence && (drop || host.received==ack.sequence);}))
                return 176;
            if (gate.observe(now,host.level,host.remoteLevel,host.route,host.pairedCheckpoint)!=(now-100<15000) ||
                gate.began!=100 || guest.sendFrame({},spawn,[](auto,int){return true;})) return 177;
            auto pick=follow.poll(now,guest.level,guest.remoteLevel,guest.remoteRoute,
                                  guest.pairedCheckpoint && !guest.remoteHold &&
                                  (id!=travel::prescottExit || guest.matchedMechExit()),guest.echoed,local);
            if (pick && (!automatic || pass!=1 || i<33 || pick!=&route || ++loads!=1)) return 178;
        }
        if (pass==2) {
            auto landing=guest.arrive(target,spawn,missing?0:id);
            if (!b.send(&landing,sizeof(landing),true) ||
                !pump([&]{return host.remoteLevel==target;})) return 179;
            if (loads!=unsigned(automatic) || guest.together()==missing || host.together()==missing ||
                guest.incompatible!=missing || host.incompatible!=missing) return 180;
            if (!missing && (!host.sendFrame({},spawn,[&](auto p,int n){return a.send(p,n,false);}) ||
                !pump([&]{return guest.correction;}))) return 181;
        }
        a.close(pass!=2);b.close(pass!=2);
    }
    printf("Travel %s: two reconnects, one-way loss, %u dispatch, %s\n",route.entry.data(),loads,
           missing?"missing branch rejected":"reunited");
    return 0;
}

// A train selection may start the guest loader before its response reaches
// the host. Lose that response and replace the socket twice during travel.
static int conversationChecks(void(__cdecl* run)(),unsigned answer,bool station=false,
                              const travel::Route* race=nullptr) {
    const auto source=race?travel::key(race->from):travel::key("meanstreet_south");
    const auto target=race?travel::destination(*race):travel::key("ost_center");
    const auto route=race?travel::id(*race):travel::identify(source,target,"OST_Center.Main_Visit2");
    constexpr Positions spawn{{{2,3,4},{5,6,7}}};
    Replication host,guest;
    host.begin(true,source,99,120,spawn);
    guest.begin(false,source,99,60,spawn);
    host.session=1234;
    host.checkpoint=guest.checkpoint=456;
    Train local(source),remote(source);
    if (station && (!local.add(0,"Train_OST_Name",true) || !remote.add(2,"Train_OST_Name",true))) return 202;
    const auto prompt=station?local.key():221ull;
    if (station && answer!=local.pick(1)) return 204;
    for (unsigned pass=0;pass<3;++pass) {
        SteamLink a,b;
        if (!SteamLink::loopback(a,b)) return 190;
        auto pump=[&](auto done) {
            for (unsigned i=0;i<500;i++) {
                run();
                if (a.status()==SteamLink::Connected && b.status()==SteamLink::Connected) {
                    if (!a.drain([&](auto p,int n){return host.receive(p,n);}) ||
                        !b.drain([&](auto p,int n){return guest.receive(p,n);})) return false;
                    if (done()) return true;
                }
                Sleep(5);
            }
            return false;
        };
        if (!pump([]{return true;})) return 191;
        if (pass && (!host.reopen(host.level,spawn) || !guest.reopen(guest.level,spawn))) return 192;
        auto h=host.hello(),g=guest.hello();
        if (!a.send(&h,sizeof(h),true) || !b.send(&g,sizeof(g),true) ||
            !pump([&]{return host.introduced && guest.introduced;})) return 193;
        auto hr=host.header(Kind::Ready),gr=guest.header(Kind::Ready);
        if (!a.send(&hr,sizeof(hr),true) || !b.send(&gr,sizeof(gr),true) ||
            !pump([&]{return host.ready && guest.ready;})) return 194;
        if (!pass) {
            auto canceled=station?Train::back:3-answer;
            if (!host.dialog.observe(true,100,source,prompt,canceled) ||
                !guest.dialog.observe(false,100,source,prompt,prompt==local.key()?Train::back:3-answer)) return 195;
            auto ready=guest.question(guest.dialog.poll(false,100));
            if (!b.send(&ready,sizeof(ready),false) || !pump([&]{return host.dialog.partnerReady;})) return 196;
            auto pick=host.question(host.dialog.poll(true,100));
            guest.dialog.cancel();
            if (!guest.dialog.observe(false,150,source,prompt,0)) return 205;
            auto again=guest.question(guest.dialog.poll(false,150));
            if (!b.send(&again,sizeof(again),false) || !pump([&]{return host.dialog.reselect;}) ||
                !a.send(&pick,sizeof(pick),false) || !pump([&]{return guest.dialogReceived==pick.h.sequence;}) ||
                guest.dialog.dispatch(false)) return 206;
            if (!host.dialog.observe(true,200,source,prompt,0) ||
                !host.dialog.observe(true,250,source,prompt,answer)) return 207;
            pick=host.question(host.dialog.poll(true,250));
            if (!a.send(&pick,sizeof(pick),false) || !pump([&]{return guest.dialog.dispatch(false)==answer;})) return 197;
            if (prompt==local.key() && remote.index(answer)!=2) return 203;
            guest.dialog.finish(false);
            guest.arrive(target,spawn,route);
        } else {
            if (host.together() || guest.together() || guest.dialog.dispatch(false) ||
                host.dialog.dispatch(true) || guest.dialog.poll(false,500).answer!=answer+8) return 198;
            // Drop the guest's first receipt even on the new link.
            auto resend=host.question(host.dialog.poll(true,600));
            if (!a.send(&resend,sizeof(resend),false) || !pump([&]{return guest.dialog.repeat;})) return 199;
            if (pass==2) {
                auto done=guest.question(guest.dialog.poll(false,700));
                if (!b.send(&done,sizeof(done),false) || !pump([&]{return host.dialog.dispatch(true)==answer;})) return 200;
                host.dialog.finish(true);
                auto arrive=host.arrive(target,spawn,route);
                if (!a.send(&arrive,sizeof(arrive),true) || !pump([&]{return guest.together();}) ||
                    !host.together() || host.dialog.turn!=2 || guest.dialog.turn!=2) return 201;
            }
        }
        a.close(pass!=2);b.close(pass!=2);
    }
    printf("%s %u: canceled prompt, delayed answer, new selection, lost receipt, two reconnects, one selection each\n",race?race->entry.data():station?"Train":"Conversation",answer);
    return 0;
}

// Explicit opt-in only. Never invite, connect, or send gameplay during this
// test. A second user arriving causes an immediate exit and lobby teardown.
static int publicListing(void(__cdecl* run)(),uint64_t self) {
    Room room;
    struct Release {Room& room; ~Release(){room.leave();}} release{room};
    room.publicGame(true);
    if (!room.start()) return 211;
    uint64_t guest{};
    const auto until=GetTickCount64()+20000;
    auto pump=[&] {
        Sleep(20);run();
        return GetTickCount64()<until && room.poll(guest) && !guest;
    };
    while (!room.ready()) if (!pump()) return 212;
    if (room.leader()!=self || !room.isPublic() || room.canConnect()) return 213;
    Room::Browser results;
    auto check=[&](bool visible) {
        for(unsigned i=0;i<8;i++) {
            for(unsigned j=0;j<20;j++) if(!pump()) return false;
            if(!results.search()) return false;
            while(!results.collect()) if(!results.query || !pump()) return false;
            for(const auto& game:results.games) if(game.id==self || game.room==room.id()) return false;
            if ((results.observedSelf==room.id())==visible) return true;
        }
        return false;
    };
    if (!check(true)) return 214;
    puts("Public lobby: exact lobby ID, protocol and owner discovered, excluded from own join list");
    room.listening();
    if (!room.canConnect() || !check(false)) return 215;
    puts("Public lobby: ready set, closed to new players, removed from Steam search");
    return 0;
}
int wmain(int argc,wchar_t** argv) {
    const bool listing=argc==3 && !_wcsicmp(argv[2],L"--public-listing");
    const bool campaign=argc==3 && !_wcsicmp(argv[2],L"--travel-all");
    const bool local=campaign || (argc==3 && !_wcsicmp(argv[2],L"--pair-only"));
    if (!local && !listing && argc!=2) return 1;
    auto api=LoadLibraryW(argv[1]);
    if (!api) return 2;
    auto init=reinterpret_cast<bool(__cdecl*)()>(GetProcAddress(api,"SteamAPI_Init"));
    auto shutdown=reinterpret_cast<void(__cdecl*)()>(GetProcAddress(api,"SteamAPI_Shutdown"));
    auto run=reinterpret_cast<void(__cdecl*)()>(GetProcAddress(api,"SteamAPI_RunCallbacks"));
    if (!init || !shutdown || !run || !init()) return 3;
    puts("Steam API initialized");fflush(stdout);
    auto s=sockets();
    SteamNetworkingIdentity id{};
    if (!s || !s->GetIdentity(&id) || !individual(id.GetSteamID64())) return 4;
    puts("Steam identity verified");fflush(stdout);
    if (listing) {
        int rc=publicListing(run,id.GetSteamID64());
        shutdown();
        return rc;
    }
    if (Room::advertisedHost(std::to_string(id.GetSteamID64()))!=id.GetSteamID64() ||
        Room::advertisedHost("7656119801234567x") || Room::advertisedHost("00000000000000000")) return 210;
    if (campaign) {
        unsigned cases=0,slow=0;
        for (auto& route:travel::routes) for (bool missing:{false,true}) {
            const bool delayed=!missing && route.from=="ftl_gulch" && route.entry=="FTL_BlotworxDragon.Main";
            if (int rc=travelChecks(run,route,missing,delayed)) {
                printf("Travel failed: %s -> %s, missing=%d, check=%d\n",route.from.data(),route.entry.data(),missing,rc);
                return rc;
            }
            ++cases;
            slow+=delayed;
            fflush(stdout);
        }
        shutdown();
        printf("Steam campaign: %u crossings in both branch conditions, %u long load\n",cases/2,slow);
        return cases==150 && slow==1?0:268;
    }
    if (local) {
        if(em2dx::pins::account()!=id.GetSteamID64()) return 250;
        puts("Pin board Steam login matched the local socket identity");
        struct FakeRoom {
            bool overlay{},accept=true,hidden{};
            uint64_t room{};
            unsigned starts{},dialogs{};
            bool overlayEnabled()const{return overlay;}
            bool start(uint64_t id,uint64_t,bool priv) {
                ++starts;room=id;hidden=priv;return accept;
            }
            bool canInvite()const{return overlay;}
            bool invite(){++dialogs;return overlay;}
        } fake;
        constexpr uint64_t friendId=0x0110000100000001ull;
        if (openRoom(fake,true,44,0,true)!=OpenResult::NeedOverlay || fake.starts ||
            openRoom(fake,false,0,friendId,true)!=OpenResult::Failed || fake.starts ||
            openRoom(fake,false,44,friendId,true)!=OpenResult::Requested || fake.room!=44 || fake.hidden ||
            openRoom(fake,true,44,0,false)!=OpenResult::Requested || fake.room || fake.hidden) return 201;
        fake.overlay=true;
        if (openRoom(fake,true,44,0,true)!=OpenResult::Requested || !fake.hidden || fake.room ||
            !prepareInvites(fake,false,false) || fake.dialogs ||
            !prepareInvites(fake,false,true) || fake.dialogs!=1 ||
            !prepareInvites(fake,true,false) || fake.dialogs!=2) return 202;
        fake.accept=false;
        if (openRoom(fake,true,0,0,true)!=OpenResult::Failed || !fake.hidden || fake.starts!=4) return 203;
        puts("Lobby policy: invite only, missing overlay, manual invites, guest and no privacy fallback passed");
        if (auto rc=cabinets(run)) return rc;
        if (auto rc=racing(run)) return rc;
        for (unsigned answer:{1u,2u}) if (auto rc=conversationChecks(run,answer)) return rc;
        if (auto rc=conversationChecks(run,2,true)) return rc;
        unsigned crossings=0;
        for (auto& route:travel::routes) {
            if (route.mode==travel::Exit::Race) {
                // The local Yes callback starts the guest load before the
                // host receives its receipt. Do not pay a second time.
                if (auto rc=conversationChecks(run,1,false,&route)) return rc;
            }
            if (route.mode==travel::Exit::Race || (route.from=="lmr_maddoctorattic" && route.entry=="TCY_autotopia_visit1.SectionG_first") ||
                (route.from=="meanstreet_south" && route.entry=="OST_Center.Main_Visit2")) {
                for (bool missing:{false,true}) {
                    if (auto rc=travelChecks(run,route,missing)) return rc;
                    ++crossings;
                }
            }
        }
        if (crossings!=12) return 182;
        for (auto route:{MechExit::Paint,MechExit::Thinner})
            if (auto rc=arenaExit(run,route)) return rc;
        // Replace the actual sockets before either introduction, after just
        // one Hello and after just one Ready. No lobby or external peer.
        for (bool guestFirst:{false,true}) {
            Replication host,guest;
            const Positions spawn{{{1,2,3},{4,5,6}}};
            host.begin(true,42,9,120,spawn);
            guest.begin(false,42,9,45,spawn);
            host.session=4546;
            host.checkpoint=guest.checkpoint=17;
            Recovery recovery[2]{};
            const auto start=GetTickCount64();
            for (unsigned step=0;step<4;++step) {
                SteamLink a,b;
                int ping=-1;
                float quality=-1;
                if (a.metrics(ping,quality) || !SteamLink::loopback(a,b)) return 131;
                if (!a.metrics(ping,quality) || !b.metrics(ping,quality)) return 132;
                printf("Pair %u Steam metrics ping=%d quality=%.3f\n",step,ping,quality);
                auto pump=[&](auto done) {
                    for (unsigned i=0;i<500;++i) {
                        run();
                        if (a.status()==SteamLink::Lost || b.status()==SteamLink::Lost) return false;
                        if (a.status()==SteamLink::Connected && b.status()==SteamLink::Connected) {
                            if (!a.drain([&](auto p,int n){return host.receive(p,n);}) ||
                                !b.drain([&](auto p,int n){return guest.receive(p,n);})) return false;
                            if (done()) return true;
                        }
                        Sleep(5);
                    }
                    return false;
                };
                if (step) {
                    if (!host.reopen(42,spawn) || !guest.reopen(42,spawn)) return 132;
                    for (auto& r:recovery) r.opened();
                }
                if (!pump([]{return true;})) return 133;
                auto& first=guestFirst?b:a;
                auto& second=guestFirst?a:b;
                auto& sender=guestFirst?guest:host;
                auto& receiver=guestFirst?host:guest;
                if (step>=1) {
                    auto h=sender.hello(),g=receiver.hello();
                    if (!first.send(&h,sizeof(h),true) ||
                        !pump([&]{return receiver.introduced;}) || sender.introduced) return 134;
                    if (step>=2) {
                        if (!second.send(&g,sizeof(g),true) ||
                            !pump([&]{return sender.introduced;})) return 135;
                        auto ready=sender.header(Kind::Ready);
                        if (!first.send(&ready,sizeof(ready),true) ||
                            !pump([&]{return receiver.ready;}) || sender.ready) return 136;
                    }
                }
                if (step==3) {
                    auto ready=receiver.header(Kind::Ready);
                    if (!second.send(&ready,sizeof(ready),true) ||
                        !pump([&]{return sender.ready;})) return 137;
                    if (!host.pairedCheckpoint || !guest.pairedCheckpoint ||
                        host.rate!=45 || guest.rate!=45 || guest.session!=4546) return 138;
                    Pad p{};p.lx=9650;
                    if (!guest.sendFrame(p,spawn,[&](auto data,int n){return b.send(data,n,false);}) ||
                        !pump([&]{return host.remote.lx==9650;})) return 139;
                    if (!host.sendFrame({},spawn,[&](auto data,int n){return a.send(data,n,false);}) ||
                        !pump([&]{return guest.resumeReady() && guest.ack==1;})) return 140;
                    for (auto& r:recovery) r.done();
                    // Interrupt an otherwise healthy session. Preserve a
                    // pre-hold shot until the first instant of re-entry.
                    RoundTrip sync{};
                    auto poll=[&] {
                        return sync.poll(GetTickCount64(),receiver.echoed,receiver.sent,receiver.resumeReady());
                    };
                    if (poll()!=RoundTrip::Play) return 260;
                    sync.requireFresh(GetTickCount64());
                    receiver.idle(false); // lost
                    auto send=[&](auto bytes,int n){return first.send(bytes,n,false);};
                    auto received=[&]{return receiver.received==sender.sent;};
                    auto stale=spawn;
                    stale.player[1].x+=6;
                    if (!sender.sendFrame(Pad{0x1000,0,245,8100},stale,send) ||
                        !pump(received) || poll()!=RoundTrip::Probe) return 261;
                    auto probe=receiver.probe(sync.firstProbe);
                    if (receiver.correction || receiver.remote.lx || Buttons::read(receiver.consume(true)).held())
                        return 262;
                    if (!sender.sendFrame(Pad{0x1000,0,245,8100},stale,send) ||
                        !pump(received) || receiver.correction || receiver.remote.lx ||
                        !second.send(&probe,sizeof(probe),false) ||
                        !pump([&]{return sender.received==probe.sequence;})) return 263;
                    auto ack=sender.idle(true);
                    if (!first.send(&ack,sizeof(ack),false) || !pump(received) ||
                        (poll()==RoundTrip::Play)!=receiver.host) return 264;
                    if (!sender.sendFrame(Pad{0,190,0,-7200},spawn,send) ||
                        !pump(received) || poll()!=RoundTrip::Play) return 265;
                    auto next=receiver.consume(true);
                    if (next.buttons || next.right || next.left!=190 || next.lx!=-7200 ||
                        (!receiver.host && (!receiver.correction ||
                         receiver.authoritative.player[1].x!=spawn.player[1].x))) return 266;
                    printf("Same-room hold on %s: late shot discarded, fresh input and position resumed\n",
                           receiver.host?"host":"guest");
                }
                first.close(step<3);
                for (unsigned i=0;i<400 && second.status()==SteamLink::Connected;i++) {run();Sleep(5);}
                if (second.status()!=(step<3?SteamLink::Lost:SteamLink::Ended)) return 141;
                second.close();
                if (step<3) for (unsigned i=0;i<2;++i) {
                    auto& r=recovery[i];
                    r.lost(start+step*4000,i==0);
                    if (r.until!=start+60000 || r.retries!=step+1 || !r.due(start+(step+1)*4000)) return 142;
                }
            }
            puts(guestFirst?"Guest first: three opening disconnects, input and fresh host snapshot passed":
                            "Host first: three opening disconnects, input and fresh host snapshot passed");
        }
        Replication host,guest;
        namespace fs=std::filesystem;
        using backup::Copies;
        using backup::Opening;
        auto root=fs::temp_directory_path()/(L"em2-link-"+std::to_wstring(GetCurrentProcessId())+
                                            L"-"+std::to_wstring(GetTickCount64()));
        if (!fs::create_directory(root)) return 118;
        Copies stores[2];
        auto write=[&](unsigned slot,const char* marker) {
            std::ofstream(root/std::to_wstring(slot)/L"SAVEGAME",std::ios::binary)<<sample(marker,20+slot);
        };
        // The guest's normal destination cannot be opened. The first
        // checkpoint observed during connection changes on both machines.
        std::ofstream(root/L"blocked")<<"unavailable";
        for (unsigned k:{0u,1u}) {
            auto dir=root/std::to_wstring(k);
            if (!fs::create_directory(dir)) return 119;
            for (auto name:backup::names) std::ofstream(dir/name)<<"sample";
            auto& copy=stores[k];
            copy.begin(dir,root/(k?L"blocked":L"profile"),123+k,root/L"game");
            write(k,k?"left":"right");
            if (copy.poll()!=Copies::Pending || copy.identity) return 120;
            write(k,"shared");
            auto status=copy.poll();
            if (Opening::decide(copy,status,300)!=Opening::Wait || copy.stableSource) return 121;
            status=copy.poll();
            if (Opening::decide(copy,status,600)!=Opening::Ready || !copy.identity ||
                copy.fallback()!=bool(k)) return 122;
        }
        constexpr auto gulch=travel::key("ftl_gulch");
        constexpr auto dragon=travel::key("ftl_blotworxdragon");
        const auto route=travel::identify(gulch,dragon,"ftl_blotworxdragon.main");
        if (!route) return 34;
        travel::Entrance entrance{gulch};
        uint64_t crossed=0;
        RoundTrip hostLink,guestLink;
        BossRolls combat[2];
        MechHits prescottHits{};
        LifeSync falling{};
        for (unsigned trial=0;trial<4;trial++) {
            SteamLink a,b;
            if (!SteamLink::loopback(a,b)) return 20;
            Positions p{{{1,2,3},{4,5,6}}};
            auto respawn=p;
            respawn.player[0].x+=68;
            if (!trial) {
                host.begin(true,42,9,120,p);
                guest.begin(false,42,9,60,p);
                host.session=4546;
                host.checkpoint=stores[0].stableSource;guest.checkpoint=stores[1].stableSource;
            } else if (trial==3) {
                host.resume(host.level,respawn);
                guest.resume(guest.level,p);
            } else {
                host.resume(trial==1?42:dragon,p);
                guest.resume(trial==1?64:gulch,p);
            }
            uint32_t delayedSequence=0;
            bool delivered=false;
            auto pump=[&](auto done) {
                for (int step=0;step<600;step++) {
                    run();
                    if (a.status()==SteamLink::Lost || b.status()==SteamLink::Lost) return false;
                    if (!a.drain([&](auto data,int n){return host.receive(data,n);}) ||
                        !b.drain([&](auto data,int n){
                            if (delayedSequence && n==sizeof(Snapshot)) {
                                Header header{};
                                memcpy(&header,data,sizeof(header));
                                if (header.sequence==delayedSequence) delivered=true;
                            }
                            return guest.receive(data,n);
                        })) return false;
                    if (done()) return true;
                    Sleep(5);
                }
                return false;
            };
            if (!pump([&]{return a.status()==SteamLink::Connected && b.status()==SteamLink::Connected;})) return 21;
            auto hi=host.hello(),reply=guest.hello();
            if (!a.send(&hi,sizeof(hi),true) || !b.send(&reply,sizeof(reply),true) ||
                !pump([&]{return host.introduced && guest.introduced;})) return 22;
            auto hr=host.header(Kind::Ready),gr=guest.header(Kind::Ready);
            if (!a.send(&hr,sizeof(hr),true) || !b.send(&gr,sizeof(gr),true) ||
                !pump([&]{return host.ready && guest.ready;})) return 23;
            if (host.session!=4546 || guest.session!=4546 || guest.rate!=60 || host.rate!=60) return 31;
            if (trial==1) {
                if (host.together() || guest.together()) return 32;
                auto back=guest.arrive(42,p);
                if (!b.send(&back,sizeof(back),true) ||
                    !pump([&]{return host.together() && guest.together();})) return 33;
            }
            if (trial==2) {
                // The previous connection dropped after the host crossed the exit.
                if (guest.together() || !guest.pairedCheckpoint || guest.remoteRoute!=route ||
                    guest.remoteLevel!=dragon || guest.level!=gulch) return 35;
                using em2dx::coop::CoopClock;
                travel::Follow follow{};
                follow.confirmed=gulch;
                RoundTrip arrivals[2]{};
                for(auto& t:arrivals) t.lost(GetTickCount64());
                Recovery standbyLinks[2]{};
                for (auto& retry:standbyLinks) {retry.lost(100,true);retry.opened();}
                uint64_t loading=0;
                unsigned polls=0,dispatches=0;
                float app[40]{};
                app[0x88/4]=12.f;
                do {
                    // The host is waiting, but can still send its Standby.
                    // The guest must see a continuous window before dispatch
                    // and report Hold while its simulated loader is busy.
                    auto standby=host.idle(true),status=guest.idle(!loading);
                    if (!a.send(&standby,sizeof(standby),false) || !b.send(&status,sizeof(status),false) ||
                        !pump([&]{return guest.received==standby.sequence && host.received==status.sequence;})) return 42;
                    auto now=GetTickCount64();
                    for(auto& t:arrivals) {
                        t.requireFresh(now);
                        if(!t.deferred || t.hold(now)) return 181;
                    }
                    standbyLinks[0].sentStandby(standby.sequence);
                    standbyLinks[1].sentStandby(status.sequence);
                    const bool proven=standbyLinks[0].confirmStandby(host.echoed);
                    if (proven!=(polls==1) || standbyLinks[1].confirmStandby(guest.echoed)!=proven) return 143;
                    if (polls==1) {
                        if (standbyLinks[0].expired(75000) || standbyLinks[1].expired(75000) ||
                            guest.together() || host.together() || guest.resumeReady() ||
                            host.sendFrame({},p,[](auto,int){return true;}) ||
                            guest.sendFrame({},p,[](auto,int){return true;})) return 144;
                        puts("Dragon load: confirmed both standby echoes, simulated 75 s passed without movement");
                    }
                    if (!entrance.observe(now,host.level,host.remoteLevel,host.route,host.pairedCheckpoint) ||
                        entrance.began!=crossed || host.remoteHold!=bool(loading)) return 39;
                    if (auto choice=follow.poll(now,guest.level,guest.remoteLevel,guest.remoteRoute,
                                                 guest.pairedCheckpoint && !guest.remoteHold,guest.echoed)) {
                        if (travel::id(*choice)!=route || ++dispatches!=1) return 43;
                        loading=now;
                    }
                    ++polls;
                    const float last=CoopClock::previous(app);
                    app[0x88/4]+=.1f;
                    if (CoopClock::commit(app,last,0,true,nullptr) || CoopClock::previous(app)!=12) return 44;
                    Sleep(100);
                } while (!loading || GetTickCount64()-loading<2300);
                if (dispatches!=1 || !host.remoteHold) return 45;
                auto arrived=guest.arrive(dragon,p,route);
                if (!b.send(&arrived,sizeof(arrived),true) ||
                    !pump([&]{return host.together() && guest.together();})) return 36;
                if (entrance.observe(GetTickCount64(),host.level,host.remoteLevel,host.route,host.pairedCheckpoint)) return 40;
                const auto landed=GetTickCount64();
                auto poll=[&](unsigned i) {
                    auto& side=i?guest:host;
                    return arrivals[i].poll(GetTickCount64(),side.echoed,side.sent,side.resumeReady());
                };
                if (poll(0)!=RoundTrip::Probe || poll(1)!=RoundTrip::Probe ||
                    !arrivals[0].hold(landed) || !arrivals[1].hold(landed) ||
                    CoopClock::commit(app,12,0,true,nullptr)) return 182;
                auto ping=host.probe(arrivals[0].firstProbe);
                if (!a.send(&ping,sizeof(ping),false) || !pump([&]{return guest.received==ping.sequence;})) return 183;
                auto pong=guest.probe(arrivals[1].firstProbe);
                if (!b.send(&pong,sizeof(pong),false) || !pump([&]{return host.received==pong.sequence;}) ||
                    poll(0)!=RoundTrip::Play) return 184;
                auto echo=host.idle(true);
                if (!a.send(&echo,sizeof(echo),false) || !pump([&]{return guest.echoed==pong.sequence;}) ||
                    poll(1)==RoundTrip::Play || guest.resumeReady()) return 185;
                auto moved=p;
                moved.player[1].z+=.75f;
                if (!host.sendFrame({},moved,[&](auto d,int n){return a.send(d,n,false);}) ||
                    !pump([&]{return guest.received==host.sent;}) || poll(1)!=RoundTrip::Play ||
                    guest.authoritative.player[1].z!=moved.player[1].z ||
                    !CoopClock::commit(app,12,host.rate,false,nullptr) || app[0x88/4]!=12.f+1.f/host.rate) return 186;
                puts("Dragon reconnect: delayed loader, post-arrival echo and fresh host actors before guest release");
                // Delay delivery of the probe. Both host frames are drained
                // before the next simulation step, one on each side of it.
                RoundTrip fence{};
                fence.lost(GetTickCount64());
                if (fence.poll(GetTickCount64(),guest.echoed,guest.sent,guest.resumeReady())!=RoundTrip::Probe) return 187;
                auto probe=guest.probe(fence.firstProbe);
                auto transmit=[&](auto d,int n){return a.send(d,n,false);};
                if (!host.sendFrame(Pad{0x1000,0,225,1234},p,transmit) ||
                    !pump([&]{return guest.received==host.sent;}) || guest.resumeReady()) return 188;
                if (!b.send(&probe,sizeof(probe),false) || !pump([&]{return host.received==probe.sequence;}) ||
                    !host.sendFrame({},moved,transmit) || !pump([&]{return guest.received==host.sent;}) ||
                    fence.poll(GetTickCount64(),guest.echoed,guest.sent,guest.resumeReady())!=RoundTrip::Play ||
                    Buttons::read(guest.consume(true)).held() || guest.authoritative.player[1].z!=moved.player[1].z) return 189;
                puts("Dragon reconnect: stale jump and shot discarded alongside fresh positions");
                guest.clearMotion();
                printf("Dragon transition across reconnect: %llu ms, %u standby exchanges, %u dispatch, first step %.6f s\n",
                       GetTickCount64()-crossed,polls,dispatches,app[0x5c/4]);
            }
            if (trial==3) {
                if (!host.party.pending || !guest.party.localBehind() || guest.correction ||
                    guest.party.follow(10,false,true)) return 89;
                // The guest did not see the original wipe packet. A hello
                // alone must never issue a fall. Fresh reports must agree.
                write(1,"dragon");
                if (stores[1].poll()!=Copies::Pending || stores[1].poll()!=Copies::Saved) return 124;
                auto guestCopy=root/L"game"/L"124"/L"checkpoint-0.em2bak";
                guest.party.checkpoint=stores[1].identity;
                if (!guest.party.checkpoint || guest.party.checkpoint!=host.party.checkpoint ||
                    guest.checkpoint==guest.party.checkpoint || guest.checkpoint!=host.checkpoint) return 127;
                for (unsigned t=100;t<=1200;t+=100) {
                    if (t==800) {
                        if (stores[1].poll()!=Copies::Saved || !fs::exists(guestCopy)) return 126;
                        guest.party.checkpoint=stores[1].identity;
                    }
                    auto report=host.resetting();
                    if (!a.send(&report,sizeof(report),false) ||
                        !pump([&]{return guest.received==report.h.sequence;})) return 90;
                    bool follow=guest.party.follow(t,false,true);
                    if (follow!=(t==500 || t==1200)) return 91;
                    if (t==500) {
                        if (!fs::remove(guestCopy) || stores[1].poll()!=Copies::Pending ||
                            guest.party.confirmFollow(stores[1].identity) || guest.party.checkpoint) return 125;
                    }
                    if (t==1200 && (stores[1].poll()!=Copies::Unchanged ||
                        !guest.party.confirmFollow(stores[1].identity))) return 131;
                }
                if (!guest.party.begin() || guest.party.begin()) return 92;
                for (unsigned t=1300;t<=1700;t+=100) guest.party.observe(t,true,respawn);
                auto missing=guest.resetting();
                if (!missing.state.arrived || guest.party.finish(guest.echoed)) return 93;
                auto arrived=guest.resetting();
                if (!b.send(&arrived,sizeof(arrived),false) ||
                    !pump([&]{return host.received==arrived.h.sequence;}) ||
                    !host.party.finish(host.echoed)) return 94;
                // First normal packet carries the final acknowledgement.
                if (!host.sendFrame({},respawn,[&](auto d,int n){return a.send(d,n,false);}) ||
                    !pump([&]{return guest.received==host.sent;}) || guest.correction ||
                    !guest.party.finish(guest.echoed)) return 95;
                if (!b.send(&missing,sizeof(missing),false) ||
                    !guest.sendFrame({},respawn,[&](auto d,int n){return b.send(d,n,false);}) ||
                    !pump([&]{return host.received==guest.sent;}) || host.party.pending ||
                    host.consume(true).buttons || guest.consume(true).right) return 96;
                puts("Party: lost wipe notice, 68-unit staggered reconnect, repeated spawn, both confirmed");
                const auto now=GetTickCount64();
                if (!hostLink.hold(now) || !guestLink.hold(now) ||
                    hostLink.poll(now,host.echoed,host.sent,host.resumeReady())!=RoundTrip::Probe ||
                    guestLink.poll(now,guest.echoed,guest.sent,guest.resumeReady())!=RoundTrip::Probe) return 55;
                auto first=host.idle(true);
                if (!a.send(&first,sizeof(first),false) ||
                    !pump([&]{return guest.received==first.sequence;})) return 56;
                auto response=guest.idle(true);
                if (!b.send(&response,sizeof(response),false) ||
                    !pump([&]{return host.received==response.sequence;}) ||
                    hostLink.poll(GetTickCount64(),host.echoed,host.sent,host.resumeReady())!=RoundTrip::Play) return 57;
                // A fresh acknowledgement proves the socket, but Oswald must
                // not move before the new host state reaches this connection.
                auto empty=host.idle(true);
                if (!a.send(&empty,sizeof(empty),false) ||
                    !pump([&]{return guest.echoed==response.sequence;}) ||
                    guestLink.poll(GetTickCount64(),guest.echoed,guest.sent,guest.resumeReady())==RoundTrip::Play) return 58;
                // Trial two dropped the socket after the host had selected
                // another attack. Recover the guest stream from the first
                // authoritative post-reconnect snapshot.
                combat[0].enter(host.session,host.level,Fight::Ride);
                combat[1].enter(guest.session,guest.level,Fight::Ride);
                if (combat[0].positions.next[unsigned(Roll::SpiderLow)]!=2 ||
                    combat[1].positions.next[unsigned(Roll::SpiderLow)]!=1) return 67;
                host.world.rolls=combat[0].positions;
                host.world.players[0]={4,5};
                host.world.fight=Fight::Ride;
                host.world.present=1u<<15;
                host.world.values[15]=41;
                if (!host.sendFrame({},p,[&](auto data,int n){return a.send(data,n,false);}) ||
                    !pump([&]{return guest.correction;}) ||
                    guestLink.poll(GetTickCount64(),guest.echoed,guest.sent,guest.resumeReady())!=RoundTrip::Play ||
                    guest.world.players[0].current!=4 || guest.world.values[15]!=41 ||
                    guest.consume(true).right || host.consume(true).buttons) return 59;
                for (unsigned t=100;t<=1600;t+=100) {
                    if (!host.sendFrame({},p,[&](auto data,int n){return a.send(data,n,false);}) ||
                        !pump([&]{return guest.received==host.sent;})) return 68;
                    auto repaired=combat[1].align(guest.world.rolls,t);
                    if (repaired!=(t==1600?(1u<<unsigned(Roll::SpiderLow)):0u)) return 69;
                }
                for (unsigned n=0;n<100;++n)
                    if (combat[0].sample(Roll::SpiderLow,1)!=combat[1].sample(Roll::SpiderLow,9)) return 70;
                puts("Recovered missed spider roll across reconnect, next 100 decisions matched");
                host.clearMotion();
                guest.clearMotion();
                puts("Same-room reconnect held guest through Ready and Standby until fresh host snapshot");
            }
            if (trial==2) {
                // The two games show the same total but opposite painted tail
                // pieces. Withhold one reversal, then deliver it out of order.
                host.world.fight=Fight::Dragon;
                host.world.present=13;
                host.world.values[0]=2;
                host.world.values[2]=1;
                host.world.armor={DragonArmor::bellyAndTail,1u<<8};
                Encounter local=host.world;
                Snapshot stale{};
                if (!host.sendFrame({},p,[&](auto data,int n){memcpy(&stale,data,n);return true;})) return 71;
                host.world.armor.painted=1u<<9;
                DragonRepair repair;
                DragonPending pending{};
                for (unsigned t=100;t<=2400;t+=100) {
                    if (t==700) {
                        if (pending.bit!=(1u<<8)) return 165;
                        a.close(true);b.close(true);
                        delayedSequence=0;
                        host.resume(dragon,p);
                        guest.resume(dragon,p);
                        repair={};
                        if (!SteamLink::loopback(a,b) ||
                            !pump([&]{return a.status()==SteamLink::Connected && b.status()==SteamLink::Connected;}))
                            return 166;
                        auto x=host.hello(),y=guest.hello();
                        if (!a.send(&x,sizeof(x),true) || !b.send(&y,sizeof(y),true) ||
                            !pump([&]{return host.introduced && guest.introduced;})) return 167;
                        auto h=host.header(Kind::Ready),g=guest.header(Kind::Ready);
                        if (!a.send(&h,sizeof(h),true) || !b.send(&g,sizeof(g),true) ||
                            !pump([&]{return host.ready && guest.ready;})) return 168;
                        host.world=local;
                        host.world.armor.painted=1u<<9;
                    }
                    if (t==1300) local.armor.painted=0; // delayed model
                    if (t==1700) local.values[3]=-1;    // later script callback
                    if (!host.sendFrame({},p,[&](auto data,int n){return a.send(data,n,false);}) ||
                        !pump([&]{return guest.received==host.sent;})) return 72;
                    if (t==400) {
                        delayedSequence=stale.input.h.sequence;
                        if (!a.send(&stale,sizeof(stale),true) || !pump([&]{return delivered;}) ||
                            guest.received!=host.sent) return 73;
                    }
                    auto& state=guest.world;
                    if (state.armor.painted!=host.world.armor.painted) return 74;
                    auto bit=repair.poll(pending,t,guest.received,state.armorContext(local),
                                         state.armor,local.armor,state.values[3],local.values[3]);
                    if (bit!=(t==500?1u<<8:t==2100?1u<<9:0)) return 75;
                    if (t==2100) {
                        local.armor.painted^=bit;
                        local.values[3]+=local.armor.painted&bit?1.f:-1.f;
                    }
                }
                if (local.difference(host.world) || pending.bit) return 76;
                puts("Dragon tail swap: stale packet, socket replacement, delayed model and script, two dispatches");
                host.clearMotion();guest.clearMotion();
            }
            auto testLife=[&]() -> int {
                falling.bind(guest.session,guest.level);
                auto& down=falling.guest[1];
                host.lives.player[0]={0,LifePhase::Up};
                host.lives.player[1]={7,trial==2?LifePhase::Down:LifePhase::Revived};
                host.world.players[1]={uint16_t(trial==2?0:5),5};
                for (unsigned t=100;t<=700;t+=100) {
                    if (!host.sendFrame({},p,[&](auto data,int n){return a.send(data,n,false);}) ||
                        !pump([&]{return guest.received==host.sent;})) return 83;
                    auto local=trial==2 && t<600?LifePhase::Up:LifePhase::Down;
                    auto action=down.poll(t+(trial==2?0:900),guest.received,guest.lives.player[1],local,true);
                    if (action!=(trial==2 && t==500?LifeAction::Fall:
                                trial==3 && t==200?LifeAction::Help:LifeAction::None)) return 84;
                    if (action!=LifeAction::None) down.dispatched(action);
                }
                if (trial==2) {
                    host.lives.player[1].phase=LifePhase::Helping;
                    if (!host.sendFrame({},p,[](auto,int){return true;})) return 85;
                    falling.interrupt();
                } else puts("Life: one missed fall request, lost revive packet, one help request after reconnect");
                host.clearMotion();guest.clearMotion();
                return 0;
            };
            auto testMech=[&]() -> int {
                // The guest missed one plate, two hits and the intervening
                // repaint. Reconnect before the first contact completes.
                prescottHits.enter(guest.session,guest.level);
                host.world.fight=Fight::Prescott;
                host.world.present=(7u<<mechPath)|(31u<<mechDead);
                host.world.values[mechPath]=1;
                host.world.values[damage]=2;
                host.world.values[thinned]=2;
                host.world.mech={255,13};
                auto local=host.world;
                local.mech.painted=trial==2?2:0;
                local.values[damage]=0;local.values[thinned]=trial==2?4.f:5.f;
                MechRepair mech;
                unsigned contacts=0,sketches=0;
                for (unsigned t=100;t<=(trial==2?2400u:6000u);t+=100) {
                    if (trial==3 && t==1000) {
                        local.values[damage]=1;
                        local.values[thinned]=0;
                        local.mech.painted=31;
                    }
                    if (t==500) {
                        if (!host.sendFrame({},p,[](auto,int){return true;})) return 145;
                        continue;
                    }
                    if (!host.sendFrame({},p,[&](auto data,int n){return a.send(data,n,false);}) ||
                        !pump([&]{return guest.received==host.sent;})) return 77;
                    auto action=mech.poll(prescottHits,t,guest.received,guest.world,local);
                    if (action.bit) {
                        if (action.paint || !(local.mech.painted&action.bit)) return 146;
                        if (action.beforeHit) {
                            if (action.beforeHit!=trial-1 || (trial==3 && t<1800)) return 147;
                            ++sketches;
                        } else if (local.values[damage]!=2) return 148;
                        local.mech.painted^=uint16_t(action.bit);
                        local.values[thinned]+=1;
                    }
                    if (action.hit) {
                        if (action.hit!=trial-1 || local.mech.painted || local.values[thinned]!=5 ||
                            (trial==2 && t!=1800) || ++contacts!=1) return 78;
                        if (trial==3) {
                            local.values[damage]=2;
                            local.values[thinned]=0;
                            local.mech.painted=31;
                        }
                    }
                }
                if (contacts!=1 || sketches!=(trial==2?1u:5u)) return 149;
                if (trial==3) {
                    if (guest.world.difference(local) || prescottHits.issued!=6) return 150;
                    puts("Prescott: six missed sketches, two contacts, no duplicate across reconnect, final plate state matched");
                }
                host.clearMotion();guest.clearMotion();
                return 0;
            };
            if (trial==3) {
                if (auto result=testMech()) return result;
                if (auto result=testLife()) return result;
                // Drop two packets. The third must reconstruct two distinct
                // actions with their own aims even on the replacement socket.
                for (bool calibrated:{false,true}) for (bool fromHost:{true,false}) {
                    auto& tx=fromHost?host:guest;
                    auto& rx=fromHost?guest:host;
                    auto& link=fromHost?a:b;
                    tx.clearMotion();rx.clearMotion();
                    auto discard=[](auto,int){return true;};
                    Pad press{4096,0,177},release{},opposite{4096,205,0,7000};
                    if (calibrated) {
                        // Physical LT rests at 20% even on release. Swap it
                        // with RT after calibration, exactly once at source.
                        em2dx::StickProfile profile{};
                        profile.triggers={{20,80},{0,80},true};
                        em2dx::stickProfiles[0]=profile.pack();
                        auto physical=[](XINPUT_GAMEPAD raw) {
                            XINPUT_STATE state{1,raw};
                            em2dx::coop::GamepadSamples::tune(0,ERROR_SUCCESS,&state,true);
                            Pad pad{};
                            static_assert(sizeof(pad)==sizeof(raw));
                            memcpy(&pad,&state.Gamepad,sizeof(pad));
                            return pad;
                        };
                        press=physical({4096,157,0});
                        release=physical({0,51,0});
                        opposite=physical({4096,51,164,7000});
                        em2dx::stickProfiles[0]=0;
                    }
                    tx.localAim={{},{1,0,0}};
                    if (!tx.sendFrame(press,p,discard) ||
                        !tx.sendFrame(release,p,discard)) return 191;
                    tx.localAim={{},{0,0,1}};
                    if (!tx.sendFrame(opposite,p,[&](auto data,int n){return link.send(data,n,false);}) ||
                        !pump([&]{return rx.received==tx.sent;})) return 192;
                    auto first=rx.consume(true);
                    if (first.buttons!=4096 || first.left || first.right!=177 || first.lx!=7000 ||
                        rx.activeAim().direction.x!=1 || Buttons::read(rx.consume(true)).held()) return 193;
                    auto second=rx.consume(true);
                    if (second.buttons!=4096 || second.left!=205 || second.right || second.lx!=7000 ||
                        rx.activeAim().direction.z!=1) return 194;
                }
                for(bool fromHost:{true,false}) for(bool left:{true,false}) {
                    auto& tx=fromHost?host:guest;
                    auto& rx=fromHost?guest:host;
                    auto& link=fromHost?a:b;
                    tx.clearMotion();rx.clearMotion();
                    auto step=[&](uint8_t value,Point direction,bool drop) {
                        Pad pad{};
                        (left?pad.left:pad.right)=value;
                        tx.localAim={{},direction};
                        return tx.sendFrame(pad,p,[&](auto data,int n) {
                            return drop || link.send(data,n,false);
                        }) && (drop || pump([&]{return rx.received==tx.sent;}));
                    };
                    auto read=[&] {
                        auto pad=rx.consume(true);
                        return left?pad.left:pad.right;
                    };
                    if (!step(31,{1,0,0},true) || !step(32,{0,1,0},true) ||
                        !step(31,{0,0,1},false) || read()!=32 || rx.activeAim().direction.y!=1 ||
                        read()!=31 || rx.activeAim().direction.z!=1 || rx.edges.count) return 195;
                    if (!step(42,{1,0,0},true) || !step(0,{0,0,1},true) ||
                        !step(232,{0,1,0},true)) return 196;
                    for (unsigned i=3;i<tx.rate/10;++i)
                        if (!step(0,{0,0,1},true)) return 196;
                    if (!step(0,{0,0,1},false) || read()!=42 || rx.activeAim().direction.x!=1 ||
                        read() || read()!=232 || rx.activeAim().direction.y!=1 || read() || rx.edges.count) return 197;
                }
                printf("Post-reconnect double taps across %u dropped updates at %u Hz passed for both players and triggers\n",host.rate/10,host.rate);
                puts("Post-reconnect 31/32/31 trigger taps with two dropped packets and original aim passed for both players and triggers");
                host.clearMotion();guest.clearMotion();
                puts("Both directions after reconnect: two dropped frames, double tap, stock and calibrated swapped triggers, rest offset and independent rays passed");
            }
            host.world.players[1]={3,5};
            host.world.fight=Fight::Prescott;
            host.world.present=1u<<5;
            host.world.values[5]=2;
            guest.localHeading={-1,0};
            host.localHeading={1,0};
            guest.localAim={{.5f,1,-3},{0,0,1}};
            host.localAim={{1,2,-2},{1,0,0}};
            host.jump=0x4a530016;
            host.ink=em2dx::guardian::encodeGuardians(2,0x33);
            const auto jumpTick=guest.tick+1;
            Pad jump{};jump.buttons=4096;
            if (!guest.sendFrame(jump,p,[&](auto data,int n){return b.send(data,n,false);}) ||
                !pump([&]{return host.lastInput==jumpTick;}) || host.consume(true).buttons!=4096 ||
                host.remoteHeading.x!=-1 || host.remoteAim.direction.z!=1 || host.remoteAim.offset.x!=.5f) return 24;
            if (!host.sendFrame({},p,[&](auto data,int n){return a.send(data,n,false);}) ||
                !pump([&]{return guest.correction;}) || guest.world.players[1].current!=3 ||
                guest.world.values[5]!=2 || guest.ack!=jumpTick || guest.ink!=host.ink || guest.jump!=host.jump ||
                guest.remoteHeading.x!=1 || guest.remoteAim.direction.x!=1 || guest.remoteAim.offset.z!=-2) return 25;
            Pad gas{};gas.right=255;gas.buttons=0x8000;gas.lx=-20000;
            auto drive=[&](bool inCar,Pad input) {
                guest.correction=false;
                return host.sendFrame(input,p,[&](auto data,int n){return a.send(data,n,false);},inCar) &&
                       pump([&]{return guest.correction;}) && guest.driving==inCar;
            };
            if (!drive(true,gas) || guest.consume(true,false).right || !drive(true,gas)) return 80;
            auto car=guest.consume(true,true);
            if (car.right!=255 || car.lx!=-20000 || car.buttons!=0x8000 ||
                !drive(false,{}) || guest.consume(true).right) return 81;
            for(unsigned selected:{1u,3u,4u,2u}) {
                for(int repeat=0;repeat<2;++repeat) {
                    host.sketch=selected;
                    if (!drive(false,{}) || guest.sketch!=selected || guest.canSelectSketch()!=bool(repeat)) return 82;
                }
            }
            puts("Steam driver disagreement, handbrake, steering, pedal, exit and all four sketches passed");
            if (trial<2) {
                // Suppress one direction only. Deliver a delayed trigger
                // after both sides stop and restore the link later.
                RoundTrip trips[2]{};
                Replication* sides[]={&host,&guest};
                SteamLink* links[]={&a,&b};
                uint64_t start=GetTickCount64(),stops[2]{},resumed[2]{};
                Snapshot delayed{};
                int size=0;
                bool injected=false;
                unsigned moving[2]{};
                for (;;) {
                    run();
                    auto now=GetTickCount64(),elapsed=now-start;
                    if (elapsed>4500) return 46;
                    if (!a.drain([&](auto data,int n){return host.receive(data,n);}) ||
                        !b.drain([&](auto data,int n){return guest.receive(data,n);})) return 47;
                    if (!injected && elapsed>=680) {
                        if (!size || !links[trial]->send(&delayed,size,false)) return 48;
                        injected=true;
                    }
                    for (unsigned i=0;i<2;i++) {
                        auto& side=*sides[i];
                        auto& health=trips[i];
                        auto action=health.poll(now,side.echoed,side.sent,side.resumeReady());
                        auto send=[&](auto data,int n) {
                            if (i==trial && elapsed<930) {
                                if (!size && elapsed>150 && n>int(sizeof(Header))) {
                                    size=n;
                                    std::memcpy(&delayed,data,n);
                                }
                                return true;
                            }
                            return links[i]->send(data,n,false);
                        };
                        if (action!=RoundTrip::Play) {
                            if (!stops[i]) stops[i]=elapsed;
                            if (!health.hold(now) || action==RoundTrip::Reconnect) return 49;
                            side.clearMotion();
                            if (action==RoundTrip::Probe) {
                                auto probe=side.probe(health.firstProbe);
                                if (!send(&probe,sizeof(probe))) return 50;
                            }
                            continue;
                        }
                        if (stops[i]) {
                            if (!resumed[i]) {
                                if (!side.host && (!side.correction || side.world.players[1].current!=2 ||
                                    side.world.fight!=Fight::Prescott || side.world.values[5]!=3 ||
                                    side.authoritative.player[0].x!=8)) return 54;
                                resumed[i]=elapsed;
                            }
                            auto pad=side.consume(true);
                            if (elapsed<930 || pad.right || pad.buttons || pad.ly) return 51;
                            moving[i]++;
                        }
                        Pad input{};
                        if (i==trial && elapsed>150 && elapsed<400) {
                            input.right=255;
                            input.buttons=4096;
                            input.ly=21000;
                        }
                        Positions here=p;
                        if (side.host && resumed[i]) {
                            here.player[0].x=8;
                            side.world.players[1]={2,5};
                            side.world.fight=Fight::Prescott;
                            side.world.present=1u<<5;
                            side.world.values[5]=3;
                        }
                        if (!side.sendFrame(input,here,send)) return 52;
                    }
                    if (moving[0]>=8 && moving[1]>=8) break;
                    Sleep(15);
                }
                if (!injected || stops[0]>650 || stops[1]>650 ||
                    !delayed.input.pad.right || delayed.input.pad.ly!=21000) return 53;
                printf("Dropped %s: held at %llu/%llu ms, resumed at %llu/%llu ms, stale jump, shot and stick cleared, host snapshot verified\n",
                       trial?"guest to host":"host to guest",stops[0],stops[1],resumed[0],resumed[1]);
            }
            if (trial==3) {
                // Hold two snapshots in the test sender while the guest
                // descends, lands and stays on the floor. Deliver the stale
                // height after the new one, then a genuine ground mismatch.
                {
                    Prediction prediction;
                    Positions local=p,next{};
                    Snapshot saved[2]{};
                    for (unsigned i=0;i<8;++i) {
                        local.player[1].y=5.f+.16f*float(6-(std::min)(6u,i));
                        if (!guest.sendFrame({},local,[&](auto data,int n){return b.send(data,n,false);}) ||
                            !pump([&]{return host.lastInput==guest.tick;})) return 79;
                        prediction.remember(guest.tick,local.player[1]);
                        if (i==2 || i==3) {
                            auto authoritative=local;
                            authoritative.player[1].y-=.48f;
                            if (!host.sendFrame({},authoritative,[&](auto data,int n) {
                                if (n!=sizeof(Snapshot)) return false;
                                memcpy(&saved[i-2],data,n);return true;
                            })) return 80;
                        }
                    }
                    auto oldAck=saved[1].input.tick;
                    delayedSequence=saved[0].input.h.sequence;
                    delivered=false;
                    if (!a.send(&saved[1],sizeof(Snapshot),false) ||
                        !pump([&]{return guest.ack==oldAck;}) ||
                        !a.send(&saved[0],sizeof(Snapshot),false) ||
                        !pump([&]{return delivered;}) || guest.ack!=oldAck ||
                        !prediction.plan(guest,local,next) || next.player[1].y!=5.f) return 81;
                    delayedSequence=0;
                    auto floor=local;floor.player[1].y-=.48f;
                    if (!host.sendFrame({},floor,[&](auto data,int n){return a.send(data,n,false);}) ||
                        !pump([&]{return guest.ack==guest.tick;}) ||
                        !prediction.plan(guest,local,next) || next.player[1].y>=5.f) return 82;
                    puts("Landing: held Oswald on the floor through reordered air samples, accepted fresh ground correction");
                }
                auto screen=[&](Replication& sender,SteamLink& link,Replication& receiver) {
                    auto packet=sender.screening();
                    return link.send(&packet,sizeof(packet),false) &&
                        pump([&]{return receiver.received==packet.h.sequence;});
                };
                auto watch=[](Replication& side,bool vote=false) {
                    return side.movie.observe(702,vote,side.host,side.echoed);
                };
                if (watch(host,true) || watch(guest)) return 60;
                for (int i=0;i<5;i++)
                    if (!screen(host,a,guest) || watch(guest) || !screen(guest,b,host) ||
                        watch(host) || host.movie.local.grant) return 61;
                if (watch(guest,true) || !screen(guest,b,host) || watch(host) ||
                    !host.movie.local.grant || !host.remoteHold || !guest.remoteHold) return 62;
                host.screening(); // first grant deliberately lost
                if (!screen(guest,b,host) || watch(host) || !screen(host,a,guest) || !watch(guest)) return 63;
                guest.movie.finish();
                if (!guest.movie.wait(200,true)) return 64;
                auto done=guest.idle(true);
                if (!b.send(&done,sizeof(done),false) || !pump([&]{return host.received==done.sequence;}) ||
                    !watch(host)) return 65;
                host.movie.finish();
                done=host.idle(true);
                if (!a.send(&done,sizeof(done),false) || !pump([&]{return guest.received==done.sequence;}) ||
                    guest.movie.wait(300,true) || host.movie.wait(300,true)) return 66;
                printf("Movie: one vote held, second vote accepted, lost grant retried, both clocks released\n");
                host.clearMotion();
                guest.clearMotion();
                host.world.fight=Fight::Ride;
                host.world.present=1u<<17;
                host.world.values[17]=1;
                host.world.masks={63,4,RidePhase::Active,1};
                Snapshot late{};
                if (!host.sendFrame({},p,[&](auto data,int n) {
                    if (n!=sizeof(late)) return false;
                    memcpy(&late,data,n);return true;
                })) return 97;
                RideRepair repair;
                RideMasks local{63,2,RidePhase::Active,1};
                unsigned requests=0;
                for (unsigned t=0;t<=2400;t+=100) {
                    host.world.masks=t<1200?RideMasks{63,1,RidePhase::Active,1}:RideMasks{63,0,RidePhase::Stunned,1};
                    if (!host.sendFrame({},p,[&](auto data,int n){return a.send(data,n,false);}) ||
                        !pump([&]{return guest.received==host.sent;})) return 98;
                    if (t==1500) {
                        delayedSequence=late.input.h.sequence;
                        delivered=false;
                        if (!a.send(&late,sizeof(late),false) || !pump([&]{return delivered;})) return 99;
                        delayedSequence=0;
                    }
                    if (guest.world.masks!=host.world.masks) return 100;
                    auto bit=repair.poll(t,guest.received,guest.world.masks,local);
                    if (bit) {
                        if (t!=(requests==0?600:requests==1?900:1800) ||
                            bit!=(requests==1?2u:1u)) return 101;
                        repair.dispatched(t,bit);
                        ++requests;
                        local.painted^=uint8_t(bit);
                        if (local.terminal()) local.phase=RidePhase::Stunned;
                    }
                }
                if (requests!=3 || local!=host.world.masks) return 102;
                puts("Ride masks: equal-count swap, late pattern ignored, final thinner requested once");
                host.clearMotion();
                guest.clearMotion();
            }
            constexpr auto prescott=travel::key("ftl_prescottsarena_02a_main");
            auto destination=trial==2?prescott:trial==3?42:64;
            auto location=host.arrive(destination,p);
            if (!a.send(&location,sizeof(location),true) ||
                !pump([&]{return !guest.together();})) return 26;
            auto other=guest.arrive(destination,p);
            if (!b.send(&other,sizeof(other),true) ||
                !pump([&]{return host.together() && guest.together();})) return 27;
            auto hold=guest.idle(false);
            if (!b.send(&hold,sizeof(hold),true) || !pump([&]{return host.remoteHold;}) ||
                host.consume(true).buttons || host.correction) return 28;
            auto standby=guest.idle(true);
            if (!b.send(&standby,sizeof(standby),true) || !pump([&]{return !host.remoteHold;})) return 29;
            if (trial==1) {
                auto first=host.arrive(gulch,p),second=guest.arrive(gulch,p);
                if (!a.send(&first,sizeof(first),true) || !b.send(&second,sizeof(second),true) ||
                    !pump([&]{return host.together() && guest.together();})) return 37;
                auto room=surfacesFor(gulch);
                unsigned bridge=0;
                while (bridge<room.count && !strstr(surfaceRefs[room.first+bridge].name,"woodenBridge_toon_01b"))
                    ++bridge;
                if (bridge>=room.count) return 103;
                SurfaceRepair repair;
                Surfaces local;
                local.record(bridge,1);
                Snapshot late{};
                unsigned actions=0;
                for (unsigned t=0;t<=2200;t+=100) {
                    if (t==900) local.record(bridge,-1); // sector unload
                    if (t==1300) local.record(bridge,0);
                    host.surfaces.record(bridge,t>=800);
                    if (!host.sendFrame({},p,[&](auto data,int n) {
                        if (t!=700) return a.send(data,n,false);
                        if (n!=sizeof(late)) return false;
                        memcpy(&late,data,n);
                        return true;
                    })) return 104;
                    if (t==700) continue;
                    if (!pump([&]{return guest.received==host.sent;})) return 105;
                    if (t==1600) {
                        delayedSequence=late.input.h.sequence;delivered=false;
                        if (!a.send(&late,sizeof(late),false) || !pump([&]{return delivered;})) return 106;
                        delayedSequence=0;
                    }
                    if (guest.surfaces!=host.surfaces) return 107;
                    auto i=repair.poll(t,guest.received,room.count,guest.surfaces,local);
                    if (i==SurfaceRepair::none) continue;
                    if (i!=bridge || t!=(actions?1900u:600u)) return 108;
                    local.record(i,guest.surfaces.get(i));
                    ++actions;
                }
                if (actions!=2 || local.get(bridge)!=1) return 109;
                unsigned k=surfaceRefs[room.first+bridge].stroke;
                if (k>=room.strokes) return 111;
                local.stroke[k]=1;
                StrokeRepair brush;
                unsigned edits=0;
                for (unsigned t=0;t<=900;t+=100) {
                    host.surfaces.stroke[k]=t<400?120:1;
                    if (!host.sendFrame({},p,[&](auto data,int n){
                        if (t!=300) return a.send(data,n,false);
                        if (n!=sizeof(late)) return false;
                        memcpy(&late,data,n);
                        return true;
                    })) return 112;
                    if (t==300) continue;
                    if (!pump([&]{return guest.received==host.sent;})) return 113;
                    if (t==500) {
                        delayedSequence=late.input.h.sequence;delivered=false;
                        if (!a.send(&late,sizeof(late),false) || !pump([&]{return delivered;})) return 114;
                        delayedSequence=0;
                    }
                    if (guest.surfaces!=host.surfaces) return 115;
                    auto i=brush.poll(t,guest.received,room,guest.surfaces,local);
                    if (i==StrokeRepair::none) continue;
                    if (i!=bridge || t!=(edits?600u:200u)) return 116;
                    local.stroke[k]=guest.surfaces.stroke[k];
                    ++edits;
                }
                if (edits!=2 || local.stroke[k]!=1) return 117;
                puts("Gulch partial thinner: missed stroke, reversal and delayed pre-reversal packet passed");
                auto next=host.arrive(dragon,p,route);
                if (host.surfaces.size() || host.surfaces.stroke[k]) return 110;
                puts("Gulch bridge: thinner, sector unload, delayed old snapshot, paint and map exit passed");
                crossed=GetTickCount64();
                if (!entrance.observe(crossed,host.level,host.remoteLevel,host.route,host.pairedCheckpoint)) return 41;
                if (!a.send(&next,sizeof(next),true) ||
                    !pump([&]{return guest.remoteRoute==route && !guest.together();})) return 38;
            }
            if (trial==2) {
                if (auto result=testMech()) return result;
                if (auto result=testLife()) return result;
                auto now=GetTickCount64();
                hostLink.poll(now,host.echoed,host.sent);
                guestLink.poll(now,guest.echoed,guest.sent);
                combat[0].enter(host.session,host.level,Fight::Ride);
                combat[1].enter(guest.session,guest.level,Fight::Ride);
                if (combat[0].sample(Roll::SpiderLow,125)!=combat[1].sample(Roll::SpiderLow,751)) return 71;
                combat[0].sample(Roll::SpiderLow,543);
                hostLink.lost(now);
                guestLink.lost(now);
                if (!host.party.begin()) return 86;
                write(0,"Dragon");
                if (stores[0].poll()!=Copies::Pending || stores[0].identity ||
                    stores[0].poll()!=Copies::Saved || stores[0].identity==host.checkpoint) return 123;
                host.party.checkpoint=stores[0].identity;
                auto dropped=host.resetting();
                if (dropped.state.arrived || !dropped.state.run) return 87;
                for (unsigned t=100;t<=500;t+=100) host.party.observe(t,true,respawn);
                if (!host.party.settled || !host.party.holding(500)) return 88;
            }
            int ping=-1;
            float quality=-1;
            if (!a.metrics(ping,quality)) return 204;
            printf("Pair %u after traffic ping=%d quality=%.3f\n",trial,ping,quality);
            a.close(trial<3);
            if (a.metrics(ping,quality)) return 205;
            // Steam must distinguish an interruption from a deliberate leave.
            for (unsigned i=0;i<400 && b.status()==SteamLink::Connected;i++) {run();Sleep(5);}
            if (b.status()!=(trial<3?SteamLink::Lost:SteamLink::Ended)) return 30;
            b.close();
        }
        for (unsigned k:{0u,1u}) {
            auto source=root/std::to_wstring(k);
            auto folder=root/(k?L"game":L"profile");
            auto dir=folder/std::to_wstring(123+k);
            for (auto name:backup::names) if (!fs::remove(source/name)) return 128;
            if (!fs::remove(source) || !fs::remove(dir/L"before-session.em2bak") ||
                !fs::remove(dir/L"checkpoint-0.em2bak") || !fs::remove(dir) || !fs::remove(folder)) return 129;
        }
        if (!fs::remove(root/L"blocked") || !fs::remove(root)) return 130;
        puts("Changing initial saves, guest storage failover and missing Dragon restart archive recovered across Steam reconnect");
        puts("Four local Steam socket pairs passed handshake, three reconnects, action, opposite movement headings, aim in both directions, jump serial, guardian balance, health, boss field, staggered map arrival, Dragon entry across reconnect, hold, resume and close reason");
        shutdown();
        return 0;
    }
    Room::Browser browser;
    if (!browser.search()) return 211;
    bool listed=false;
    for (unsigned i=0;i<2200 && !listed;++i) {
        run();Sleep(10);listed=browser.collect();
    }
    if (!listed) return 212;
    printf("Public lobby search completed, %zu compatible rooms\n",browser.games.size());
    auto friends=friendsList();
    for(auto& f:friends) if (!individual(f.id) || !*f.caption) return 12;
    printf("Friend picker query returned %zu entries\n",friends.size());fflush(stdout);
    Room room;
    if(!room.start(0,0,true))return 13;
    uint64_t peer=0;
    for(unsigned i=0;i<1000 && !room.ready();++i) {
        run();Sleep(10);
        if(!room.poll(peer))return 14;
    }
    if(!room.ready() || room.leader()!=id.GetSteamID64() || peer)return 15;
    char uri[96];
    sprintf_s(uri,"steam://joinlobby/245300/%llu/%llu",room.id(),room.leader());
    auto invite=Invite::parse(uri);
    if (!invite || invite.room!=room.id() || invite.host!=room.leader() ||
        Invite::parse("steam://joinlobby/245300/123/456") ||
        Invite::parse("steam://joinlobby/123456/123/456"))return 17;
    room.listening();
    if(!room.canConnect())return 16;
    room.leave();
    puts("Private lobby create, owner, ready and leave OK");fflush(stdout);
    SteamLink a,b;
    if (!SteamLink::loopback(a,b)) return 5;
    unsigned received=0;
    for (unsigned j=0;j<300 && !received;++j) {
        run();
        if (a.status()!=SteamLink::Connected || b.status()!=SteamLink::Connected) {Sleep(5);continue;}
        if (!a.send("ping",4,true) || !b.drain([&](void* p,int n) {
            if (n==4 && !memcmp(p,"ping",4)) ++received;
            return true;
        })) return 6;
        Sleep(5);
    }
    a.close();b.close();
    if (!received) return 7;
    puts("Steam socket pair OK");fflush(stdout);
    if (!a.open(true,id.GetSteamID64())) return 8;
    if (!b.open(false,id.GetSteamID64())) return 9;
    puts("P2P listen and connect created");fflush(stdout);
    received=0;
    for (unsigned j=0;j<1200 && !received;++j) {
        run();
        if (a.status()==SteamLink::Lost || b.status()==SteamLink::Lost) return 10;
        if (a.status()==SteamLink::Connected && b.status()==SteamLink::Connected) {
            if (!b.send("move",4,false) || !a.drain([&](void* p,int n) {
                if (n==4 && !memcmp(p,"move",4)) ++received;
                return true;
            })) return 11;
        }
        Sleep(5);
    }
    a.close();b.close();shutdown();
    if (received) puts("P2P self test passed");
    return received?0:12;
}
