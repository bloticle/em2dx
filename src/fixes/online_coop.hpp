#pragma once
#include "../core/twin_test.hpp"
#include "coop_encounter.hpp"
#include "online_dialog.hpp"
#include "online_heading.hpp"
#include "online_sketch.hpp"
#include "online_vehicles.hpp"
#include "online_race.hpp"
#include "coop_rolls.hpp"
#include "coop_backup.hpp"
#include "guest_camera.hpp"
#include "host_actions.hpp"
#include "scene_location.hpp"
#include "../core/live_hooks.hpp"
#include "../net/recovery.hpp"
#include "../ui/multiplayer.hpp"
#include "../net/steam_friends.hpp"
#include "../core/settings.hpp"
#include <chrono>
#include "arcade_runtime.hpp"
#include "pin_runtime.hpp"
#include "online_story.hpp"
#include "online_scene.hpp"
#include "online_castle.hpp"
#include "online_scripts.hpp"

namespace em2dx::coop::online {
bool storyCamera();
class Controller {
    SteamLink link;
    Room room;
    bool hosting{},invited{},sketchSupported{},carsSupported{},racesSupported{},gatesSupported{};
    racing::Reader raceReader{};
    bool raceWarning{};
    uint64_t nextSample{};
    Replication peer{};
    GuestClock guestClock{};
    float worldScale{1.f};
    static WorldTime worldSample() {
        const auto& g=players::game();
        static const bool verified=g.match(0xed59e5,"\xe8\x76\x78\xea\xff") &&
            g.match(0xd7d500,"\x89\x15") && g.get<uintptr_t>(0xd7d502)==g.at(0x1439438) &&
            g.match(0xd7d3bb,"\x89\x35") && g.get<uintptr_t>(0xd7d3bd)==g.at(0x1439448);
        if (!verified) return {};
        static const auto frequency=[](){LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return f.QuadPart;}();
        if (!frequency) return {};
        auto micros=[&](uintptr_t address) {
            const auto q=g.get<uint64_t>(address);
            return uint32_t((q/frequency)*1000000+(q%frequency)*1000000/frequency);
        };
        return {micros(0x1439438),micros(0x1439448)};
    }
    ScriptClock scriptClock{};
    castle::Sync castleSync{};
    mechanisms::Sync movers{};
    bool awaitingStep{},guestLobby{};
    StorySync storySync{};
    uint64_t sceneAt{},sceneNext{},sceneTrace{},handoffSince{};
    bool sceneJoin{};
    travel::OpeningStream openingStream{};
    void observeOpening() {
        const auto app=travelApp();
        const auto map=app && !app[0x106c4] && verified()?level():0;
        if (!map) {openingStream={};return;}
        if (openingStream.map==map && openingStream.expired) return;
        auto state=openingStream.map==map && openingStream.initial?0:campaignEntry(app,map);
        openingStream.observe(GetTickCount64(),map,state,scene::current().time.film);
    }
    static bool cinematicHost() {
        auto app=travelApp();
        auto pm=players::manager();
        if (!app || app[0x106c4] || app[0x209e4] || !pm || !storyCamera() ||
            cabinet::run.active || !scene::current().player) return false;
        const auto s=players::read(pm);
        return s.present() && s.ai() && !s.switching && unsigned(s.first)<8 &&
            s.second==-1 && campaignEntry(app,level());
    }
    bool sceneStep(uint64_t now,bool loading,Object app) {
        if (!peer.hosted || !peer.session || !peer.together() || loading || !app ||
            cabinet::run.active || peer.movie.watching() || peer.dialog.current.turn ||
            level()!=peer.level) return true;
        const bool camera=storyCamera();
        const auto local=camera?scene::current():scene::Sample{};
        if (!peer.host && storySync.replay.room && storySync.replay.active(now,peer.level,
            local.time.film,camera,cabinet::visiting && storySync.phasePending &&
            peer.story.phaseStarted && !app[0x209e4] && now-heard<=220 &&
            (peer.party.pending?peer.party.remoteReady:!peer.remoteHold))) {
            scene::correction={local,{},now,true};
        }
        if (!local.player) return true;
        if (peer.host) {
            if (now>=sceneNext) {
                sceneNext=now+33;
                const auto packet=peer.scenePacket(local.time);
                if (!link.send(&packet,sizeof(packet),false)) return false;
            }
        } else if (!app[0x209e4] && sceneAt && now-sceneAt<=250 && local.time.film==peer.scene.film) {
            scene::correction={local,peer.scene,sceneAt};
            if (loadIssued && peer.hosted && peer.introduced && !loading &&
                guest_loading::filmReady(local.time.film,peer.scene.film,local.time.shot,
                    peer.scene.shot,local.time.ms,peer.scene.ms,now-sceneAt))
                guest_loading::end();
        }
#ifdef EM2DX_NET_TEST
        if (twinTest() && now>=sceneTrace) {
            sceneTrace=now+100;
            log_line("TWIN_SCENE: film=%llx shot=%u ms=%u remote=%u/%u age=%llu",
                local.time.film,local.time.shot,local.time.ms,peer.scene.shot,peer.scene.ms,now-sceneAt);
        }
#endif
        return true;
    }
    Recovery recovery{};
    RoundTrip roundTrip{};
    bool atDisconnect{};
    DrainBarrier barrier{};
    SessionCopies backups{};
    EncounterMonitor encounter{};
    BossRolls combat{};
    MechHits mechHits{};
    DragonPending dragonPending{};
    uint64_t victoryPoll{};
    RideRepair rideRepair{};
    LifeSync life{};
    uint64_t partnerId{},drainingSince{};
    TravelWait travelWait{};
    travel::Landing landing{};
    Alignment alignment{};
    bool catchUp{},guestWipe{},loadIssued{};
    uint64_t liveEntry{},stableSince{};
    uint64_t nextEntry{},actionSince{},retryAction{};
    uint64_t repairRoom{},repairEntry{},repairAt{};
    uint32_t repairGeneration{},repairAction{};
    bool repairing{};
    bool repairWorld(uint64_t now,Object app,uint32_t action) {
        auto& world=peer.scripts;
        if (peer.host || !cabinet::visiting || !world.entry || !peer.story.present ||
            peer.remoteHold || peer.movie.watching() || peer.dialog.current.turn ||
            guestWipe || loadIssued || puddle::wiping() || !puddle::gameplay() ||
            app[0x106c4] || app[0x209e4] || now-heard>220 || storyCamera()) return true;
        // Keep the session, sequence numbers and unacknowledged actions.
        // A bad target must never cause an endless reload loop.
        if (repairEntry==world.entry && repairAt && now-repairAt<60000) {
            if (action && repairAction==action && now-actionSince>=20000) return false;
            return true;
        }
        if (!storySync.load(peer,app,world.entry)) return false;
        repairEntry=world.entry;repairAt=now;repairAction=action;
        guestWipe=loadIssued=catchUp=repairing=waiting=true;
        alignment={};stableSince=actionSince=retryAction=0;
        movers={};peer.mechanisms.count=0;
        resetAttempt();
        roundTrip.requireFresh(now);
        log_line("ONLINE: reloading visitor from host stream=%llx pending=%u",repairEntry,action);
        return true;
    }
    bool newAttempt{};
    bool syncWorld(uint64_t now,Object app,uint64_t map,bool loading) {
        scripts::active=nullptr;
        if (!peer.ready || !peer.hosted || !peer.together() || !joined ||
            !scripts::supported || recovery.active() || cabinet::run.active ||
            peer.party.pending || !app || loading || map!=peer.level) return true;
#ifdef EM2DX_NET_TEST
        if (testing) return true;
#endif
        auto& world=peer.scripts;
        if (peer.host && (newAttempt || now>=nextEntry || world.room!=map)) {
            nextEntry=now+100;
            auto checkpoint=campaignEntry(app,map);
            if (checkpoint) {
                if (newAttempt || checkpoint!=world.entry)
                    log_line("ONLINE: authoritative stream=%llx",checkpoint);
                world.publish(map,checkpoint,newAttempt);
                peer.entry=checkpoint;
                newAttempt=false;
            }
        }
        if (world.room!=map || !world.generation) return true;
        if (repairRoom!=map || repairGeneration!=world.generation) {
            repairRoom=map;repairGeneration=world.generation;
            actionSince=retryAction=repairEntry=repairAt=0;
            movers={};
        }
        if (!peer.host && liveEntry!=world.entry) {
            liveEntry=peer.entry=world.entry;
            log_line("ONLINE: received host stream=%llx",liveEntry);
        }
        scripts::active=&peer;
        scripts::select(true);
#ifdef EM2DX_NET_TEST
        if (twinTest() && scripts::bound && takeTestFlag(L"em2dx-qa-steps.flag")) {
            constexpr char trace[]=R"(
                local fire, wait, spline = FireUser1, Wait, SplineFollower_StopAtPosition
                function FireUser1(name,...)
                    if type(name)=='string' then __EM2DXStep(name) end
                    return fire(name,...)
                end
                function Wait(t,...)
                    if t and t>0.399 and t<0.401 then
                        __EM2DXStep('before wait')
                        wait(t,...)
                        __EM2DXStep('after wait')
                    else return wait(t,...) end
                end
                function SplineFollower_StopAtPosition(name,a,b,v,...)
                    if v==1 then __EM2DXStep('end knot') end
                    return spline(name,a,b,v,...)
                end
                __EM2DXStep('watching')
            )";
            if (scripts::compile(scripts::bound,trace,sizeof(trace)-1))
                reinterpret_cast<scripts::Call>(players::game().at(0x9299c0))(scripts::bound,0,0);
        }
        if (twinTest() && scripts::bound && takeTestFlag(L"em2dx-qa-barrier.flag")) {
            constexpr char gate[]="local ok=LevelManager_WaitingForStreamingSync() return ok";
            auto vm=scripts::bound;
            if (scripts::compile(vm,gate,sizeof(gate)-1)) {
                reinterpret_cast<scripts::Call>(players::game().at(0x9299c0))(vm,0,1);
                auto t=scripts::top(vm);
                log_line("TWIN: streaming ready=%u kind=%u",t[-1].bits,t[-1].kind);
                scripts::setTop(vm,t-1);
            }
        }
        if (twinTest() && scripts::overlay && takeTestFlag(L"em2dx-qa-lua.flag")) {
            constexpr char probe[]="return IsNetworkClient() and GetNetworkPlayer()==GetPlayer2OrAI() or IsNetworkServer() and GetNetworkPlayer()==GetPlayer()";
            auto vm=scripts::bound;
            if (vm && scripts::compile(vm,probe,sizeof(probe)-1)) {
                reinterpret_cast<scripts::Call>(players::game().at(0x9299c0))(vm,0,1);
                auto t=scripts::top(vm);
                log_line("TWIN: network role result=%u kind=%u",t[-1].bits,t[-1].kind);
                scripts::setTop(vm,t-1);
            }
        }
        if (twinTest() && scripts::bound && peer.host && map==CastleState::room && takeTestFlag(L"em2dx-qa-rotate.flag")) {
            constexpr char event[]=R"(
                InstantRotateToPosition('DBC_ElectricRoomDoor',-65)
                NetworkSyncRotateToPosition('DBC_ElectricRoomDoor')
                return true)";
            if (scripts::compile(scripts::bound,event,sizeof(event)-1))
                reinterpret_cast<scripts::Call>(players::game().at(0x9299c0))(scripts::bound,0,0);
        }
        if (twinTest() && scripts::bound && takeTestFlag(L"em2dx-qa-event.flag")) {
            constexpr char event[]="if IsNetworkServer() then SyncScriptCall('AddPaintGuardian()') end return true";
            if (scripts::compile(scripts::bound,event,sizeof(event)-1))
                reinterpret_cast<scripts::Call>(players::game().at(0x9299c0))(scripts::bound,0,0);
        }
#endif
        if (scripts::broken || world.failed) {
            log_line("ONLINE: script synchronization failure room=%llx ticket=%u",map,world.gate.ticket);
            return false;
        }
        if (!peer.host && !guestWipe && !loadIssued && !app[0x209e4] && now>=retryAction) {
            while (auto action=world.pending()) {
                if (!scripts::overlay || !scripts::deliver(*action)) {
                    if (!actionSince) actionSince=now;
                    retryAction=now+100;
                    if (now-actionSince>=8000 && !repairWorld(now,app,world.applied+1)) return false;
                    if (repairing) return true;
                    break;
                }
                actionSince=retryAction=0;
                ++world.applied;
                log_line("ONLINE: applied action=%u number=%u",action->id,world.applied);
                if (app[0x106c4]) break;
            }
        }
        if (!world.flush(peer.host,[&](WorldSignal s) {
            auto packet=peer.worldPacket(s);
            return link.send(&packet,sizeof(packet),true);
        })) return retry(now);
        if (guestWipe || loadIssued || app[0x106c4] || app[0x209e4] || now-heard>220) {
            peer.mechanisms.count=0;
            return true;
        }
        if (!movers.tick(peer,now,[&](const void* bytes,unsigned size) {
            return link.send(bytes,size,false);
        })) return retry(now);
        return !movers.needsReload || world.pending() || now-movers.drift.last>1500 ||
            repairWorld(now,app,0);
    }
    bool sentReady{},mismatch{};
    Prediction history{};
    WalkBasis walkBasis{};
    travel::Follow follow{};
    travel::Entrance entrance{};
    bool atEntrance{},arcadeReturn{};
    Positions anchors{};
    bool sentHello{},running{},joined{},closing{},waiting{};
    uint64_t nextSignal{},movieFrame{};
    uint64_t started{},heard{},published{},openingSince{};
    Pad localPad{};
    GuestCamera joinView{};
    bool guestFrame{};
    uint64_t viewCheck{};
    uint32_t reports{};

#ifdef EM2DX_NET_TEST
    unsigned testFalls{};
    uint64_t testFallUntil{};
    SteamLink loop;
    Replication other{};
    bool testing{},loopReady{},dropped{},observeJump{},flight{};
#ifdef EM2DX_TRAVEL_TEST
    bool testExit{},requested{};
    uint64_t guestLoad{};
    bool routeFrame(uint64_t ms,Positions actors) {
        if (ms>=90000) return false;
        constexpr auto source=travel::key("ftl_gulch");
        constexpr auto target=travel::key("ftl_blotworxdragon");
        if (!requested && ms>=1600 && other.level==source && peer.level==source) {
            requested=true;
            auto code=travel::identify(source,target,"ftl_blotworxdragon.main");
            if (other.host) {
                Positions spawn{{{23.249f,1.568f,24.014f},{23.249f,1.568f,24.014f}}};
                auto arrival=other.arrive(target,spawn,code);
                log_line("TRAVEL_TEST: simulated host arrival %llx",code);
                return loop.send(&arrival,sizeof(arrival),true);
            }
            auto route=travel::lookup(code,target);
            return route && travelTo(*route);
        }
        if (other.host && other.remoteLevel!=other.level) {
            auto state=other.idle(true);
            return loop.send(&state,sizeof(state),false);
        }
        if (!other.host && other.remoteLevel!=other.level) {
            // Simulate a slow guest loading the same arena.
            if (!guestLoad) guestLoad=ms;
            if (ms-guestLoad<3500) {
                auto state=other.idle(false);
                return loop.send(&state,sizeof(state),false);
            }
            if (!other.remoteRoute) { log_line("TRAVEL_TEST: missing host route");return false; }
            auto arrival=other.arrive(other.remoteLevel,actors,other.remoteRoute);
            return loop.send(&arrival,sizeof(arrival),true);
        }
        if (other.remoteHold) {
            auto state=other.idle(true);
            return loop.send(&state,sizeof(state),false);
        }
        return other.sendFrame({},actors,[&](auto p,int n){return loop.send(p,n,false);});
    }
#endif
    // In-memory record of one real host flight. Never replay outside the
    // test session or in another room. Only Mickey's inputs and trajectory
    // are replayed. Oswald, HUD, collisions and camera run normally.
    struct Sample {Pad pad; Point pos; Aim aim; uint32_t ink,jump;};
    Sample tape[180]{};
    unsigned samples{},playhead{};
    uint64_t tapeLevel{};
    bool impulse{},injected{},legacy{};
    bool flightFrame(Positions actors) {
        Pad pad{};
        if (other.host && samples) {
            if (other.level!=tapeLevel) return false;
            const auto& frame=tape[(std::min)(playhead,samples-1)];
            if (playhead<samples) pad=frame.pad;
            other.localAim=frame.aim;
            other.ink=frame.ink;
            other.jump=frame.jump;
            actors.player[0]=frame.pos;
            if (impulse && !injected && frame.pos.y>tape[0].pos.y+.18f) {
                actors.player[0].y+=.11f;
                injected=true;
                log_line("FLIGHT: injected 0.11 at sample=%u",playhead+1);
            }
        }
        ++playhead;
        return other.sendFrame(pad,actors,[&](auto data,int len){return loop.send(data,len,false);});
    }
    bool openFixture(bool host,uint64_t id) {
        auto& server=host?link:loop;
        auto& client=host?loop:link;
        loopReady=false;
        if (server.open(true,id) && client.open(false,id)) return true;
        server.close(true);
        client.close(true);
        return false;
    }
    bool fixture(Positions actors,uint64_t now) {
        if (!testing) return true;
        if (loop.status()!=SteamLink::Connected) return true;
        if (!loop.drain([&](void* b,int n){return other.receive(b,n);})) return false;
        if (!other.introduced) return true;
        if (!loopReady) {
            auto hello=other.hello();
            auto ready=other.header(Kind::Ready);
            if (!loop.send(&hello,sizeof(hello),true) || !loop.send(&ready,sizeof(ready),true)) return false;
            loopReady=true;
        }
        if (other.ready) {
            if (other.party.pending && other.together()) {
                if (other.party.localBehind()) other.party.begin();
                other.party.checkpoint=other.party.remoteCheckpoint;
                other.party.observe(now,other.party.remoteReady,actors);
                if (other.party.finish(other.echoed)) return true;
                auto packet=other.resetting();
                return loop.send(&packet,sizeof(packet),false);
            }
            auto ms=now-started;
#ifdef EM2DX_TRAVEL_TEST
            if (testExit) return routeFrame(ms,actors);
#endif
            // Never hold the guest at the final recorded position if a
            // test driver exits early or the game starts a level load.
            if (flight && (ms>=8000 || other.remoteLevel!=tapeLevel)) return false;
            if (other.remoteLevel!=other.level) {
                auto arrival=other.arrive(other.remoteLevel,actors,other.remoteRoute);
                return loop.send(&arrival,sizeof(arrival),true);
            }
            if (flight && !other.remoteHold) return flightFrame(actors);
            if (!dropped && ms>=8000) {
                dropped=true;
                log_line("ONLINE: fixture cutting Steam connection");
                loop.close(true);
                return true;
            }
            bool hold=ms>=5600 && ms<6300;
            if (hold || other.remoteHold) {
                auto state=other.idle(!hold);
                return loop.send(&state,sizeof(state),false);
            }
            Pad p{};
            if (ms>1100 && ms<1350) p.buttons=XINPUT_GAMEPAD_A;
            if (ms>2100 && ms<2700) p.ly=21000;
            if (ms>3100 && ms<3700) p.rx=18000;
            if (ms>4100 && ms<5100) p.right=255;
            if (observeJump && other.host) {
                // Reflect actual positions to isolate action playback from
                // SetPosition and inspect a second jump during ascent.
                if (ms>1480 && ms<1630) p.buttons=XINPUT_GAMEPAD_A;
                if (ms>3100) p={};
            }
            if (!observeJump && other.host && ms>900 && ms<2200) actors.player[0].x=other.start.player[0].x+.65f;
            other.localAim={{.125f,1.625f,-3.f},{0,0,1}};
            if (other.host) {
                other.ink=guardian::encodeGuardians(3,0x31);
                other.jump=0x4a530000u+unsigned(ms>1100)+unsigned(observeJump && ms>1480);
            }
            if (!other.sendFrame(p,actors,[&](const void* b,int n){return loop.send(b,n,false);})) return false;
        }
        return true;
    }
#endif
    bool start(bool host,bool test,uint64_t selected) {
        if (!driverSupported(players::game())) {
            log_line("ONLINE: unrecognized vehicle input code");
            return false;
        }
        if (!walking::hook.is_installed()) {
            log_line("ONLINE: unrecognized player movement code");
            return false;
        }
        if (!Ports::scanHook.is_installed()) {
            log_line("ONLINE: unrecognized input scan, cannot separate controls");
            return false;
        }
        Positions here{};
        if (!verified() || (!can_join() && !(host && cinematicHost())) || !readPositions(here) || !validSpawn(here)) {
            log_line("ONLINE: start denied. Requires normal gameplay");
            return false;
        }
        auto map=level();
        uint64_t mods=0;
        try {mods=manifest();} catch (...) {return false;}
        if (!map || !mods) return false;
        if (scripts::broken || !scripts::supported || !scripts::overlay || !mechanisms::supported()) {
            log_line("ONLINE: unsupported HKS build or mismatched script files");
            return false;
        }
        mods=fingerprint(scripts::overlay?"vita-hks":"pc-hooks",8,mods);
        mods=fingerprint(mechanisms::supported()?"moving-1":"moving-0",8,mods);
        movers={};
        if (scripts::overlay)
            for (auto& asset:scripts::catalog)
                mods=fingerprint(reinterpret_cast<const char*>(&asset.overlay),8,mods);
        mods=fingerprint("travel-3",8,mods);
        mods=fingerprint(cabinet::supported?"arcade-4":"arcade-0",8,mods);
        mods=fingerprint(trader::supported?"pins-3":"pins-0",6,mods);
        mods=fingerprint("dialog-2",8,mods);
        mods=fingerprint("ports-2",7,mods);
        carsSupported=vehicles::verified(players::game());
        if (carsSupported) mods=fingerprint("cars-2",6,mods);
        racesSupported=carsSupported && racing::timerHook.is_installed();
        if (racing::transitionHook.is_installed()) mods=fingerprint("race-load-1",11,mods);
        gatesSupported=racesSupported && racing::touchSupported(players::game());
        if (racesSupported) mods=fingerprint("race-3",6,mods);
        if (racesSupported && derby::original) mods=fingerprint("targets-3",9,mods);
        if (gatesSupported) mods=fingerprint("gates-2",7,mods);
        log_line("ONLINE: Autotopia gate recovery supported=%u",unsigned(gatesSupported));
        log_line("ONLINE: Autotopia countdown supported=%u",unsigned(racesSupported));
        log_line("ONLINE: Autotopia chassis supported=%u",unsigned(carsSupported));
        if (rolls::original) mods=fingerprint("boss-rolls-1",12,mods);
        const bool armorSupported=armor::verified(players::game());
        log_line("ONLINE: Dragon armor supported=%u",unsigned(armorSupported));
        if (armorSupported) mods=fingerprint("dragon-armor-2",14,mods);
        const bool mechSupported=mech::verified(players::game());
        log_line("ONLINE: Prescott supported=%u",unsigned(mechSupported));
        if (mechSupported) mods=fingerprint("prescott-3",10,mods);
        const bool surfacesSupported=surfaces::verified(players::game());
        log_line("ONLINE: static paint supported=%u",unsigned(surfacesSupported));
        const bool counters=strokes::verified(players::game());
        log_line("ONLINE: stroke supported=%u",unsigned(counters));
        if (counters) mods=fingerprint("stroke-1",8,mods);
        if (surfacesSupported) mods=surfaceManifest(fingerprint("surface-1",9,mods));
        const bool rideSupported=ride::verified(players::game());
        log_line("ONLINE: Ride masks supported=%u",unsigned(rideSupported));
        if (rideSupported) mods=fingerprint("ride-1",6,mods);
        const bool lifeSupported=puddle::verified(players::game());
        log_line("ONLINE: life supported=%u",unsigned(lifeSupported));
        sketchSupported=lifeSupported && sketches::verified(players::game());
        if (sketchSupported) mods=fingerprint("sketch-1",8,mods);
        log_line("ONLINE: sketch selection supported=%u",unsigned(sketchSupported));
        if (lifeSupported) mods=fingerprint("puddle-2",8,mods);
        wchar_t text[40]{};
        GetPrivateProfileStringW(L"Online",L"PeerSteamID",L"",text,40,L".\\em2dx_online.ini");
        wchar_t* end=nullptr;
        uint64_t id=wcstoull(text,&end,10);
        if (selected) {id=selected;end=text+wcslen(text);}
        auto preferred=onlineHz();
#if defined(EM2DX_NET_TEST) && defined(EM2DX_TRAVEL_TEST)
        if (twinTest() && host && GetEnvironmentVariableW(L"EM2DX_QA_SLOW_HOST",nullptr,0)) preferred=30;
#endif
        peer.begin(host,map,mods,preferred,here);
        guestClock={};awaitingStep=false;
#ifdef EM2DX_NET_TEST
        if (test && twinTest()) {
            // Use a real Steam peer in a second process. No fixture responder.
            auto api=sockets();
            SteamNetworkingIdentity me{};
            if (!api || !api->GetIdentity(&me)) return false;
            id=me.GetSteamID64();
            end=text+wcslen(text);
            test=false;
            log_line("TWIN: opening real %s pid=%lu",host?"host":"guest",GetCurrentProcessId());
        }
        testing=test;
        if (test) {
            auto* api=sockets();
            SteamNetworkingIdentity myself{};
            if (!api || !api->GetIdentity(&myself)) return false;
            id=myself.GetSteamID64();
            dropped=false;
#ifdef EM2DX_TRAVEL_TEST
            testExit=takeTestFlag(L"em2dx-qa-travel.flag")!=FALSE;
            requested=false;guestLoad=0;
#endif
            flight=takeTestFlag(L"em2dx-qa-flight.flag")!=FALSE;
            if (flight) {
                if (host) {samples=0;tapeLevel=map;}
                else if (!samples || tapeLevel!=map || distance2(tape[0].pos,here.player[0])>1.f) return false;
                playhead=0;
                injected=false;
                impulse=takeTestFlag(L"em2dx-qa-impulse.flag")!=FALSE;
                legacy=takeTestFlag(L"em2dx-qa-legacy.flag")!=FALSE;
            }
            observeJump=takeTestFlag(L"em2dx-qa-jump.flag")!=FALSE;
            if (!openFixture(host,id)) return false;
            other.begin(!host,map,mods,45,here);
            loopReady=false;
        } else
#endif
        if (test || *end || !individual(id) || !link.open(host,id)) {
            log_line("ONLINE: check Steam login and PeerSteamID in em2dx_online.ini");
            return false;
        }
        log_line("ONLINE: %s level=%llx Mickey=%.2f %.2f %.2f Oswald=%.2f %.2f %.2f",
                 host?"host":"guest",map,here.player[0].x,here.player[0].y,here.player[0].z,
                 here.player[1].x,here.player[1].y,here.player[1].z);
        sceneNext=sceneAt=sceneTrace=handoffSince=0;
        sceneJoin=host && cinematicHost();
        openingSince=started=heard=published=GetTickCount64();
        catchUp=guestWipe=loadIssued=false;
        scriptClock={};
        liveEntry=stableSince=0;
        scripts::active=nullptr;
        nextEntry=actionSince=retryAction=0;
        repairRoom=repairEntry=repairAt=0;
        repairGeneration=repairAction=0;
        repairing=false;
        newAttempt=false;
        alignment={};
        localPad={};
        sentHello=closing=joined=waiting=false;
        partnerId=id;
        backups.start(started);
        const auto serial=(started<<16)^GetCurrentProcessId();
        if (host) peer.session=serial;
#ifdef EM2DX_NET_TEST
        if (testing) {
            if (!host) other.session=serial;
        }
#endif
        raceWarning=false;
        raceReader={};
        derby::current={};
        racing::localLoad={};
        sentReady=mismatch=false;
        recovery.done();
        drainingSince=nextSignal=0;
        travelWait={};
        landing={};
        reports=0; history={}; encounter={}; barrier={}; follow={};follow.confirmed=map;
        roundTrip={};atDisconnect=false;
        combat={};dragonPending={};mechHits={};rideRepair={};life={};
        arcadeReturn=false;
        entrance={map};
        atEntrance=false;
        running=true;
        return true;
    }
    bool retry(uint64_t now) {
        scripts::active=nullptr;
        if (!partnerId || recovery.expired(now)) return false;
        Ports::apply({});
        life.interrupt();
        peer.party.interrupt();
        follow.interrupt();
        landing={};
        peer.clearMotion();
        peer.movie.clear();
        history={};
        link.close(true);
        barrier={};
        drainingSince=0;
        roundTrip.lost(now);
        alignment={};
        recovery.lost(now,peer.host,runtimeOptions.retrySeconds.load());
        // An interruption must not grant a new three-minute travel budget.
        waiting=true;
        log_line("ONLINE: connection interrupted, retry %u stage=%s",recovery.retries,
                 !sentHello?"connect":!peer.introduced?"hello":!peer.ready?"assignment":"play");
        return true;
    }
    void observeWipe() {
        if(cabinet::run.active) return;
        if (!joined || !puddle::wiping()) return;
        if (!peer.host && !peer.party.pending) {
            if (guestWipe) return;
            guestWipe=true;catchUp=peer.hosted;alignment={};stableSince=0;
            log_line("ONLINE: guest-only defeat, recovering from host");
        } else if (!peer.party.beginLocal(peer.host,cabinet::visiting)) return;
        resetAttempt();
    }
    void resetAttempt() {
        scripts::active=nullptr;
        if (peer.host) newAttempt=true;
        // Clear the previous attempt immediately, including state keyed only
        // by room name. A socket retry must preserve this new attempt.
        if (peer.dialog.current.turn) QuestionHud{}.release();
        peer.dialog.cancel();
        peer.clearMotion();
        peer.movie.clear();
        life={}; history={}; encounter={}; dragonPending={}; mechHits={}; rideRepair={}; combat={};
        peer.mechExit=peer.remoteExit={};
        rolls::active=nullptr;
        Ports::apply({});
        roundTrip={};atDisconnect=atEntrance=false;
        nextSignal=0;
        if (!guestWipe) log_line("ONLINE: party wipe run=%u",peer.party.run);
    }
    template<class Packet>
    bool sendStandby(uint64_t now,const Packet& packet) {
        if (!link.send(&packet,sizeof(packet),false)) return retry(now);
        recovery.sentStandby(peer.sent);
        return true;
    }
    bool partyStep(uint64_t now,bool available,bool foreground,Fight fight) {
        auto& party=peer.party;
        Ports::apply({});
        peer.clearMotion();
        roundTrip={}; history={}; encounter={};
        waiting=true; travelWait={};
        // The launch checkpoint can be several levels old. Sample a stable
        // recovery copy again for this attempt before following the host.
        if (!party.began && !cabinet::visiting) backups.recheck(now);
        if (!party.checkpoint && !cabinet::visiting) party.checkpoint=backups.verifiedCheckpoint;
        // The host may have reached another checkpoint since joining.
        // Never follow a host defeat by loading a different local save.
        if (peer.hosted && !peer.host && party.localBehind() && party.remoteCheckpoint &&
            !party.sameCheckpoint() && liveEntry && cabinet::supported) {
            cabinet::visiting=peer.borrowed=true;
            party.checkpoint=0;
        }
        auto app=travelApp();
        const bool playing=available && app && !app[0x106c4] && !app[0x209e4] &&
            puddle::gameplay() && notifyHud(false,0,true);
        const bool eligible=playing && foreground && peer.pairedCheckpoint && level()==peer.level && now-heard<=220;
        if (cabinet::visiting) {
            if (party.followVisit(now,peer.host,eligible && liveEntry && !storyCamera())) {
                // followVisit adopts the advertised checkpoint. That alone
                // says nothing about the visitor's actual on-disk save.
                if (party.nativeVisit(backups.recheck(now),campaignEntry(app,peer.level),liveEntry)) {
                    if (puddle::followParty(party.requested)) {
                        log_line("ONLINE: visitor mirroring native respawn mask=%u",party.requested);
                        observeWipe();
                    }
                    if (!party.localBehind() || party.nativePending(now) || puddle::wiping()) return true;
                    if (party.requested)
                        log_line("ONLINE: partial native respawn mask=%u, recovering host stream",party.requested);
                }
                if ((!loadIssued && !storySync.load(peer,app,liveEntry)) || !party.begin()) return false;
                loadIssued=true;
                resetAttempt();
                stableSince=0;
                log_line("ONLINE: visitor re-entering host room run=%u",party.run);
                return true;
            }
        } else if (party.follow(now,peer.host,eligible)) {
            if (party.confirmFollow(backups.recheck(now)) && puddle::followParty(party.requested)) {
                log_line("ONLINE: following party wipe run=%u requested=%u",party.other,party.requested);
                observeWipe();
            }
        }
        // No saved actor, health or position may cross a native transition.
        Positions spawn{};
        bool ready=playing && !party.localBehind() && (!peer.pairedCheckpoint || party.checkpoint) &&
            puddle::twoPlayers(0) &&
            puddle::inspect(0).phase==LifePhase::Up && puddle::inspect(1).phase==LifePhase::Up &&
            syncHealth(0,{}).current && syncHealth(1,{}).current && readPositions(spawn);
        if (cabinet::visiting && !party.settled) {
            ready=ready && party.remoteReady && party.sameCheckpoint() && now-heard<=220 &&
                  !storyCamera() && campaignEntry(app,peer.level)==liveEntry &&
                  storySync.introReady(now,fight);
            if (!ready) stableSince=0;
            else if (!stableSince) stableSince=now;
            ready=ready && now-stableSince>=350;
            if (ready && !party.stable) {
                if (!storySync.apply(peer,app,true)) return false;
                peer.authoritative=party.there;
                peer.correction=true;
                if (!reconcile(peer,history,spawn,0,true)) return false;
            }
        }
        // A wipe may undo progress that was never saved. Send the settled
        // checkpoint values with the spawn before the visitor re-enters.
        const bool wasSettled=party.settled;
        party.observe(now,ready,spawn);
        if (!wasSettled && party.settled && peer.host && peer.hosted)
            peer.story=StorySync::capture(fight);
#ifdef EM2DX_NET_TEST
        if (twinTest()) {
            static uint64_t reportAt{};
            if (now>=reportAt) {
                reportAt=now+2000;
                log_line("TWIN: restart flow=%x playing=%d ready=%d settled=%d partner=%d run=%u/%u checkpoint=%d",
                    puddle::flow(),playing,ready,party.settled,party.remoteReady,party.run,party.other,party.sameCheckpoint());
            }
        }
#endif
        if (party.mismatch() || now-party.began>180000) {
            log_line("ONLINE: party restart mismatch local=%u remote=%u",party.run,party.other);
            mismatch=true;return false;
        }
        if (ready && (!peer.pairedCheckpoint || party.sameCheckpoint()) && party.finish(peer.echoed)) {
            peer.start=party.here;peer.remoteStart=party.there;
            peer.remoteHold=false;
            // The clock hook checks hz() again on this very frame. Release at
            // the agreed timestep with neutral controls and the new actors.
            waiting=false;
            loadIssued=false;
            stableSince=0;
            catchUp=peer.hosted && !peer.host;
            alignment={};
            localPad={};
            anchors=spawn;
            notifyHud(true,peer.host?1:2);
            recovery.done();
            nextSignal=0;
            log_line("ONLINE: party reunited run=%u",party.run);
            return true;
        }
        if (now<nextSignal) return true;
        nextSignal=now+80;
        if (party.localBehind()) {
            return sendStandby(now,peer.idle(true));
        }
        return sendStandby(now,peer.resetting());
    }
    bool dialogStep(uint64_t now,bool inspect) {
        auto& sync=peer.dialog;
        if (inspect && !peer.party.pending && !peer.movie.watching()) {
            QuestionHud hud;
            Train train(peer.level);
            auto ticket=train.source?hud.read("_level0.dxt"):-2;
            const bool station=ticket>=0 && ticket<=4 && ticket==int(ticket) && hud.tickets(train);
            double pressed=station?train.pick(unsigned(ticket)):hud.answer();
            if (station || pressed==0 || pressed==1 || pressed==2) {
                const auto key=station?train.key():hud.identity();
                if (sync.reselect && sync.current.question==key) {
                    if (!hud.resetChoice(station)) return false;
                    pressed=0;
                }
                if (key && !sync.current.turn && peer.together()) {
                    if (!(station?hud.trainLock(true,peer.host):hud.lock(true))) return false;
                    log_line("ONLINE: conversation turn=%u prompt=%llx",sync.turn,key);
                }
                if (sync.current.turn || (key && peer.together())) {
                    if (!sync.observe(peer.host,now,peer.level,key,unsigned(pressed))) {
                        log_line("ONLINE: conversation mismatch or timeout at turn=%u",sync.turn);
                        return false;
                    }
                    if (auto answer=sync.dispatch(peer.host)) {
                        if (!(station?hud.depart(train,answer,peer.host):hud.apply(answer))) return false;
                        log_line("ONLINE: conversation applied turn=%u answer=%u",sync.turn,answer);
                        sync.finish(peer.host);
                    }
                }
            } else if (sync.current.turn && (sync.station(sync.current.question) ?
                       ticket==-1 : pressed==-1)) {
                // A native cancel or timeout must not leak an answer into a
                // later exchange of the very same question.
                hud.release();
                // The guest can still discard an undelivered answer. Once
                // the host has offered it, the guest may already have run it.
                if (peer.host && sync.offered) return false;
                sync.cancel();
            } else if (!sync.absent(now)) {
                log_line("ONLINE: conversation UI was removed at turn=%u",sync.turn);
                return false;
            }
        }
        auto report=sync.poll(peer.host,now);
        if (!report.turn) return true;
        auto packet=peer.question(report);
        return link.send(&packet,sizeof(packet),false) || retry(now);
    }
    bool advance(Input& input,uint64_t now,bool foreground) {
        observeWipe();
        backups.poll(now,!sentHello && !peer.sent);
        // The ending script can grant the reward during a movie or while
        // Steam is offline. Observe only, even without player transforms.
        if (joined && peer.pairedCheckpoint && peer.level==travel::prescottRoom &&
            !peer.mechExit.result && !peer.party.pending && now>=victoryPoll &&
            (waiting || recovery.active() || peer.movie.watching() || !peer.together())) {
            victoryPoll=now+100;
            auto current=travelApp();
            if (current && !current[0x106c4] && level()==peer.level) {
                Encounter result{};
                result.fight=Fight::Prescott;
                bool enabled=false;
                ride::Gate gate{};
                readFight(result,enabled,gate);
                peer.noteMech(result);
            }
        }
        // A socket retry must not unfreeze a previously confirmed entrance.
        // Never stop a native loader or a pending player handoff.
        if (atEntrance) {
            const auto current=travelApp();
            if (!entrance.pending(now) || !current || current[0x106c4] ||
                !input.active() || !active() || level()!=entrance.ahead) {
                log_line("ONLINE: stopped entrance wait after %llu ms",now-entrance.began);
                atEntrance=false;
            }
        }
        if (roundTrip.stalled) {
            // A movie or pending travel needs normal engine frames. Do not
            // let a stopped clock prevent those transitions or a rejoin.
            auto current=travelApp();
            auto manager=players::manager();
            if (!current || current[0x106c4] || !input.active() || !manager ||
                !players::ready(players::read(manager)) || !active() || level()!=peer.level)
                roundTrip.requireFresh(now);
        }
        // Check before any socket backoff or handshake early return.
        // Repeated interruptions cannot buy another full travel interval.
        travelWait.movie(now, peer.ready && !recovery.active() && peer.together() &&
            peer.movie.watching() && peer.movie.same() && peer.movie.paired &&
            peer.movie.remote.partner==peer.movie.local.run && now-movieFrame<=250 && now-heard<=250);
        if (travelWait.expired(now)) {
            mismatch=!peer.together() && peer.introduced;
            log_line("ONLINE: travel or gameplay standby expired");
            return false;
        }
        if (recovery.expired(now)) return false;
        if (recovery.next) {
            if (!recovery.due(now)) return true;
#ifdef EM2DX_NET_TEST
            if (testing) {
                loop.close(true);
                if (!openFixture(peer.host,partnerId)) return retry(now);
            } else
#endif
            if (!link.open(peer.host,partnerId)) return retry(now);
            recovery.opened();
            sentHello=sentReady=false;
            started=heard=published=now;
        }
#ifdef EM2DX_NET_TEST
        static uint64_t dropCheck{};
        if (twinTest() && joined && !recovery.active() && now>=dropCheck) {
            dropCheck=now+150;
            if (peer.host && takeTestFlag(L"em2dx-qa-long-drop.flag")) {
                log_line("TWIN: requested network interruption on host for five seconds");
                if (!retry(now)) return false;
                recovery.next=now+5000;
                return true;
            }
            if (takeTestFlag(L"em2dx-qa-drop.flag")) {
                log_line("TWIN: requested network interruption");
                return retry(now);
            }
            if (peer.ready && peer.together() && !peer.party.pending &&
                takeTestFlag(L"em2dx-qa-wipe.flag")) {
                testFalls=0;
                testFallUntil=now+5000;
            }
            if(now<testFallUntil && peer.together() && !peer.party.pending &&
               peer.ready && puddle::verified(players::game()) && puddle::followParty(testFalls)) {
                log_line("TWIN: %s fall mask=%u",peer.host?"host":"guest",testFalls);
                if(testFalls==3) testFallUntil=0;
            }
        }
#endif
        auto status=link.status();
        if (status==SteamLink::Ended) return false;
        if (status==SteamLink::Lost) return retry(now);
        if (status!=SteamLink::Connected) {
            if (now-heard>220) Ports::apply({});
            if (now-heard>(joined || recovery.active()?8000u:60000u)) return retry(now);
            return true;
        }
        auto pm=players::manager();
        std::string_view label;
        const bool openingScene=peer.host && !joined && cinematicHost();
        auto map=pm && (openingScene || players::ready(players::read(pm)))?level(&label):0;
        auto fight=fightFor(label);
        const auto app=travelApp();
        const bool loading=app && app[0x106c4];
        // The native movie state can still own input on a decoder handoff
        // frame, even when both player transforms are already valid.
        if (loading || (peer.movie.watching() && (now-movieFrame>500 || level()!=peer.level)))
            peer.movie.clear();
        // Keep exchanging Hold packets through the complete arcade return.
        // Wait for the actual cabinet before sampling the arrival or a
        // reconnect Hello. In particular, don't follow a story boss exit.
        const bool staging=cabinet::run.staging();
        if (staging) {
            arcadeReturn=true;
            atEntrance=atDisconnect=false;
        }
        bool playable=map!=0 && !loading && !peer.movie.watching() && !staging;
        if (playable && map==peer.level) arcadeReturn=false;
        Positions positions{};
        if (playable) playable=readPositions(positions);
        // During streaming the level name can change before the two spawn
        // transforms exist. Never advertise a pair at the origin as a spawn.
        if (playable && !validSpawn(positions)) playable=false;
        if (playable && joined && map!=peer.level) {
            auto entry=(cabinet::run.active || arcadeReturn)?0:arrivalRoute(peer.level,map,landing);
            auto stream=peer.hosted && (!landing.initial || (!entry && landing.entry))?campaignEntry(app,map):0;
            playable=landing.observe(now,peer.level,map,entry,stream);
        } else landing={};
        if (playable && map!=peer.level) rolls::active=nullptr;
        // Never advertise the visitor's temporary respawn at their own
        // checkpoint as a campaign transition, even on a replacement socket.
        if (!peer.host && peer.scripts.room==peer.level && peer.scripts.entry)
            liveEntry=peer.scripts.entry;
        // The visitor's wipe can finish before the host's. Keep the local
        // respawn private until the host settles or advertises a new room.
        if (!peer.host && peer.hosted && peer.party.pending && peer.party.localBehind() &&
            !peer.party.remoteReady && map!=peer.level) playable=false;
        if (peer.respawnEntry && !peer.host && peer.hosted) {
            // Always prefer a native landing at the advertised checkpoint.
            // The only fallback is a validated campaign entry from the host.
            if (map!=peer.remoteLevel || campaignEntry(app,map)!=peer.respawnEntry) {
                if (!loadIssued && app && !loading && !app[0x209e4] && map && !puddle::wiping()) {
                    if (!cabinet::visiting) return false;
                    // Re-enter through the checkpoint when both games have
                    // the same verified state. A raw stream load omits the
                    // checkpoint transform and the native camera handoff.
                    const bool native=peer.matchingRespawn(backups.recheck(now)) &&
                        cabinet::checkpoint(app) && cabinet::reload(app,nullptr);
                    const auto initial=peer.loadEntrance?peer.loadEntrance:peer.respawnEntry;
                    if (!native && (!storySync.apply(peer,app,true,true) ||
                        !loadGuest(app,peer.remoteLevel,initial))) return false;
                    log_line("ONLINE: following host stream entry=%llx initial=%llx native=%u",peer.respawnEntry,initial,unsigned(native));
                    loadIssued=true;
                }
                playable=false;
            } else if (playable) {
                log_line("ONLINE: landed at host stream entry=%llx",peer.respawnEntry);
                guestWipe=loadIssued=false;stableSince=0;
                liveEntry=peer.respawnEntry;
                follow={};storySync.afterLoad=true;catchUp=true;
            }
        } else if (peer.redirectRespawn(cabinet::visiting,guestWipe,playable,map,liveEntry) ||
            (peer.hosted && !peer.host && guestWipe && cabinet::visiting && playable &&
             map==peer.level && liveEntry && !loadIssued && !puddle::wiping() &&
             campaignEntry(app,map) && campaignEntry(app,map)!=liveEntry)) {
            if (!loadIssued && app && !app[0x209e4]) {
                if (!storySync.load(peer,app,liveEntry)) return false;
                log_line("ONLINE: redirected visitor checkpoint to host entry %llx",liveEntry);
                loadIssued=true;
            }
            playable=false;
        }
        if (!sentHello) {
            if (!playable) return recovery.waitingForHello(now,started);
            // A drop before the first Hello still needs stable checkpoint
            // reads. Once advertised, keep that identity through all retries.
            if (!peer.sent) {
                if (map!=peer.level) return false;
                using Opening=net::backup::Opening;
                // Retry sockets have their own timeouts. The original save
                // check keeps its deadline even if we lose several sockets.
                auto decision=Opening::decide(backups.copies,backups.status,now-openingSince);
                if (decision==Opening::Wait) return true;
                if (decision==Opening::Unstable) {
                    mismatch=true;
                    log_line("ONLINE: initial checkpoint did not stabilize");
                    return false;
                }
                peer.checkpoint=backups.copies.stableSource;
                log_line("ONLINE: initial checkpoint matched reads=%u backed up=%u",
                         unsigned(peer.checkpoint!=0),unsigned(backups.verifiedCheckpoint!=0));
#ifdef EM2DX_NET_TEST
                if (testing) {
                    other.checkpoint=peer.checkpoint;
                    log_line("ONLINE: fixture checkpoint=%llx",peer.checkpoint);
                }
#endif
            }
            if (recovery.active()) {
                auto entry=landing.entry;
                if (map!=peer.level) racing::localLoad={};
                if ((map!=peer.level && follow.issued && entry!=follow.issued) ||
                    !peer.reopen(map,positions,entry)) {
                    mismatch=true;
                    return false;
                }
#ifdef EM2DX_NET_TEST
                if (testing && !other.reopen(map,positions)) return false;
#endif
            }
            peer.start=positions;
            peer.entry=0;
            if (cabinet::supported && !staging && !cabinet::run.active &&
                (peer.host || cabinet::checkpoint(app))) peer.entry=campaignEntry(app,map);
            storySync={};
            if (peer.host && peer.entry) peer.story=StorySync::capture(fight);
            auto hello=peer.hello();
            if (openingScene && peer.entry && !peer.resuming) {
                hello.introFilm=scene::current().time.film;
                hello.entrance=openingStream.entrance(map,peer.entry,hello.introFilm);
            }
            if (!link.send(&hello,sizeof(hello),true)) return retry(now);
            sentHello=true;
        }
#ifdef EM2DX_NET_TEST
        if (playable && !fixture(positions,now)) return false;
#endif
        bool rejected=false,backlog=false;
        if (!link.drain([&](void* p,int count) {
            auto old=peer.received,priorScene=peer.sceneReceived;
            if (!peer.receive(p,count)) {
                if (count>=int(sizeof(Header))) {
                    Header h{};memcpy(&h,p,sizeof h);
                    log_line("ONLINE: rejected kind=%u bytes=%d version=%u/%u map=%llx/%llx",
                        unsigned(h.kind),count,unsigned(h.version),unsigned(kProtocolVersion),h.level,peer.level);
                    if (h.kind==Kind::Hello && count==sizeof(Introduction)) {
                        Introduction hello{};memcpy(&hello,p,sizeof hello);
                        log_line("ONLINE: hello manifestMatch=%d entries=%llx/%llx checkpoints=%d/%d role=%u/%u",
                            hello.manifest==peer.manifest,hello.entry,peer.entry,!!hello.checkpoint,!!peer.checkpoint,hello.host,unsigned(peer.host));
                    }
                }
                rejected=true;return false;
            }
            if (priorScene!=peer.sceneReceived) {
                sceneAt=heard=now;
                storySync.replay={};
            }
            if (old!=peer.received) {
                heard=now;
                // Hold and Standby can arrive in the same drain. Preserve
                // that boundary even when the last packet looks playable.
                if (peer.remoteHold) roundTrip.requireFresh(now);
            }
            return true;
        },&backlog)) {
            if (!rejected) return retry(now);
            mismatch=true;
            log_line("ONLINE: incompatible protocol, map, checkpoint or invalid packet");
            return false;
        }
        if (!peer.ready && !recovery.waitingForHello(now,started) &&
            !(peer.hosted && now-started<180000 && (openingScene || sceneJoin || (sceneAt && now-sceneAt<500)))) return retry(now);
        if (!peer.introduced) return true;
        // Guard writes before waiting through a cutscene or a player handoff.
        // The two saves may have been identical when Hello was sent.
        if (!peer.host && peer.hosted && peer.borrowed) cabinet::visiting=true;
        if (room.active() && room.isPublic() && !peer.hosted) {mismatch=true;return false;}
        if (joined && barrier.discard(now,backlog)) {
            follow.interrupt();
            roundTrip.requireFresh(now);
            // Resume only after a full drain. During a load Steam may have
            // queued seconds of inputs for actors which no longer exist.
            peer.clearMotion();
            history={};
            Ports::apply({});
            if (!drainingSince) drainingSince=now;
            if (now-drainingSince>8000) return retry(now);
            waiting=true;
            return true;
        }
        drainingSince=0;
        if (!sceneStep(now,loading,app)) return retry(now);
        // Exchange the room and clock as soon as possible. Defer the
        // actual AI handoff until the engine releases both actors.
        if (!joined && peer.hosted && (peer.host || !peer.joinTarget || loadIssued)) {
            if (openingScene || (sceneAt && now-sceneAt<=250)) sceneJoin=true;
            if (sceneJoin) {
                if (now-started>180000) return false;
                if (loading || !playable || map!=peer.level || storyCamera() ||
                    !can_join() || !notifyHud(false,0,true) || (sceneAt && now-sceneAt<=150)) {
                    handoffSince=0;
                    return true;
                }
                if (!handoffSince) handoffSince=now;
                if (now-handoffSince<150) return true;
                if (fight!=Fight::None) storySync.setupUntil=now+6000;
                log_line("ONLINE: cinematic handoff ready");
                sceneJoin=false;
            }
        }
        if (!peer.host && peer.hosted && !sentReady) {
            if (peer.joinTarget) {
                if (now-started>=60000 && (!handoffSince || now-handoffSince>5000)) return false;
                if (!loadIssued) {
                    if (!playable || !notifyHud(false,0,true)) return true;
                    const auto initial=peer.joinEntrance?peer.joinEntrance:peer.joinTarget;
                    log_line("ONLINE: loading host entry %llx initial=%llx",peer.joinTarget,initial);
                    if (!storySync.load(peer,app,initial)) return false;
                    loadIssued=true;
                    return true;
                }
                if (!playable || map!=peer.level || campaignEntry(app,map)!=peer.joinTarget ||
                    !can_join() || !notifyHud(false,0,true)) {stableSince=0;return true;}
                if (!stableSince) stableSince=now;
                if (now-stableSince<350) return true;
                peer.joinTarget=peer.joinEntrance=0;
                loadIssued=false;stableSince=0;
                follow={};follow.confirmed=map;entrance={map};
                peer.start=positions;
                log_line("ONLINE: host room loaded");
            }
            if (playable && map==peer.level) {
                if (!storySync.apply(peer,app,true)) return false;
                storySync.phasePending=peer.story.phaseStarted!=0 && fight!=Fight::None;
            }
            if (!peer.resuming) catchUp=true;
        }
        if (!Ports::physical) {
            if (!can_join() || !Ports::start(peer.host)) {log_line("ONLINE: could not start input ports");return false;}
            published=now;
            return true; // let NiInput poll the new port before assigning it
        }
        if (!joined) {
            if (!input.connected(1)) return now-published<2000;
            if (!can_join() || !input.join(1)) {log_line("ONLINE: input assignment failed");return false;}
            if (!coop::join()) { log_line("ONLINE: native assignment failed");input.leave();return false; }
            joined=true;
            if (!peer.host && foreground && playable && !recovery.active() && runtimeOptions.joinCamera) {
                // The join replaced the AI actor. Resolve its new handle.
                if (auto manager=players::manager())
                    joinView.arm(now,players::read(manager).oswald,positions.player[1]);
            }
            notifyHud(true,peer.host?1:2);
        }
        if (!sentReady) {
            if (!playable || !input.active() || !active()) {
                Ports::apply({});
                if (!recovery.active()) return false;
                if (playable && can_join() && input.connected(1)) {
                    input.leave();
                    if (!input.join(1) || !coop::join()) return false;
                }
                return true;
            }
            anchors=positions;
            // Keep the first clear camera sample even if Ready arrived
            // before this machine completed its own player assignment.
            guestFrame=watchingCamera() && foreground;
            auto ready=peer.header(Kind::Ready);
            sentReady=true;
            published=now;
            log_line("ONLINE: assigned %s rate=%u localHz=%u remoteHz=%u",peer.host?"Mickey":"Oswald",peer.rate,peer.frameHz(),peer.remoteRate);
            return link.send(&ready,sizeof(ready),true) || retry(now);
        }
        if (!peer.ready) return (peer.hosted && !recovery.active() && now-published<60000) ||
            recovery.waitingForReady(now,published) || retry(now);
        // A loading screen may block tick dispatch. Drain queued traffic
        // before declaring a timeout and never drive a replaced player.
        if (now-heard>(waiting || !playable?60000u:8000u)) return retry(now);
        if (recovery.confirmStandby(peer.echoed))
            log_line("ONLINE: standby round trip restored, waiting for gameplay");
        if (playable && (!input.active() || !active())) {
            if (can_join() && input.connected(1)) {
                input.leave();
                if (!input.join(1) || !coop::join()) return false;
                notifyHud(true,peer.host?1:2);
                playable=readPositions(positions);
            } else playable=false;
        }
        if (guestWipe && !peer.party.pending && !peer.respawnEntry) {
            if (!playable || map!=peer.level || puddle::wiping() || !puddle::gameplay() ||
                !puddle::twoPlayers(0) || !notifyHud(false,0,true)) stableSince=0;
            else if (!stableSince) stableSince=now;
            if (!stableSince || now-stableSince<350) {
                waiting=true;travelWait.begin(now);
                Ports::apply({});roundTrip.requireFresh(now);
                if (now<nextSignal) return true;
                nextSignal=now+100;
                return sendStandby(now,peer.idle(false));
            }
            guestWipe=loadIssued=false;stableSince=0;
            storySync.afterLoad=true;
            roundTrip.requireFresh(now);
            log_line("ONLINE: guest respawned, awaiting host snapshot");
        }
        if (playable && map!=peer.level) {
            liveEntry=0;alignment={};
            roundTrip.requireFresh(now);
            Ports::apply({});
            history={};
            encounter={};
            auto entry=landing.entry;
            if (follow.issued && entry!=follow.issued) {
                log_line("ONLINE: destination did not match the requested transition");
                mismatch=true;return false;
            }
            life={};
            racing::localLoad={};
            derby::current={};
            storySync={};
            const auto before=peer.story;
            const bool crossing=peer.host && peer.hosted && !peer.party.pending &&
                !cabinet::run.active && !arcadeReturn;
            if (peer.host && peer.hosted) peer.story=StorySync::capture(fight);
            if (!peer.host && peer.hosted) storySync.afterLoad=true;
            auto checkpoint=(!cabinet::run.active && !arcadeReturn && !entry &&
                (peer.host?peer.hosted:peer.respawnEntry!=0))?
                campaignEntry(app,map):0;
            auto arrival=peer.arrive(map,positions,entry,checkpoint);
            if (crossing) {
                arrival.story.scenes=peer.story.scenes.atEntrance(before.scenes);
                if ((arrival.entry || entry) && landing.initial) {
                    if (arrival.entry) arrival.entrance=landing.initial;
                    // A direct load runs the full setup. The new room may
                    // already have advanced episode or quest counters.
                    if (before.present) {
                        arrival.story=before;
                        arrival.story.phaseStarted=0;
                    }
                }
            }
            if (!peer.host && peer.respawnEntry) {mismatch=true;return false;}
            if (!link.send(&arrival,sizeof(arrival),true)) return retry(now);
            log_line("ONLINE: arrived level=%llx entry=%llx stream=%llx",map,entry,arrival.entry);
#ifdef EM2DX_TRAVEL_TEST
            for (auto& v:positions.player) log_line("TRAVEL_TEST: spawn %.3f %.3f %.3f",v.x,v.y,v.z);
#endif
        }
        if (peer.incompatible) {mismatch=true;return false;}
        if (!syncWorld(now,app,map,loading)) return false;
        if (repairing) {
            repairing=false;
            return sendStandby(now,peer.idle(false));
        }
        if (recovery.next) return true;
        // A blocking conversation can suspend the actors while its HUD
        // continues to run. Inspect the actual room even without a pose.
        const auto turn=peer.dialog.turn;
        if (!dialogStep(now,!loading && (map?map:level())==peer.level && now-heard<=500 && foreground)) {
            mismatch=true;
            return false;
        }
        if (recovery.next) return true;
        if (turn!=peer.dialog.turn) {
            roundTrip.requireFresh(now);
            // The local callback can synchronously begin loading. Do not
            // reconcile, send a held button or reuse the old actor sample.
            peer.clearMotion();
            Ports::apply({});
            history={};
            return true;
        }
        if (peer.party.pending && peer.together()) {
            guestWipe=false;
            return partyStep(now,playable,foreground,fight);
        }
        if (playable && rolls::original) {
            combat.enter(peer.session,map,fight);
            rolls::active=fight==Fight::None?nullptr:&combat;
        }
        const bool wasHeld=atEntrance;
        // The actors can exist a few frames before the scripted entrance
        // takes control. Never freeze a loading fade or the story camera.
        atEntrance=playable && entrance.observe(now,peer.level,peer.remoteLevel,
                                                peer.route,peer.pairedCheckpoint) && arenaGameplay();
        if (atEntrance && !wasHeld)
            log_line("ONLINE: waiting at entrance %llx",peer.route);
        if (wasHeld && !atEntrance)
            log_line("ONLINE: released entrance %llx",peer.route);
        XINPUT_STATE x{};
        const bool connected=Ports::local(x);
        // A scripted entrance may move both actors far from the recorded
        // spawn. Neither side may correct live actors against the other
        // side's cutscene. Keep running the native timeline on both PCs.
        const bool story=!loading && joined && storyCamera();
        // Some in-engine sequences (including wheel -> tutorial) start
        // with RestrictCutSceneInput and a Lua Wait, with no movie object.
        // Pair their simulation clocks until the native film takes over.
        const auto& engine=players::game();
        const bool timed=story && peer.hosted && peer.together() && !peer.party.pending &&
            !staging && !peer.dialog.current.turn && !peer.movie.watching() &&
            !guestWipe && !loadIssued && !scene::current().player &&
            engine.match(0x95591b,"\xd9\x05") && engine.get<uintptr_t>(0x95591d)==engine.at(0x1439430);
        const auto storyTime=scriptClock.sample(timed?map:0,timed?engine.get<float>(0x1439430):0.f);
        const bool available=playable && !story &&
            storySync.introReady(now,fight) && storySync.setupReady(now,fight);
        // A guest that has finished its scene can already touch rewards.
        // Keep the engine stopped through the handshake for the first
        // post-scene snapshot. Standby/probes still run on the wall clock.
        const bool paceGuest=peer.hosted && !peer.host && available && peer.together() &&
            !peer.party.pending && !peer.dialog.current.turn && !staging && app && !app[0x209e4] &&
            !loading && !guestWipe && !loadIssued && active() && puddle::gameplay();
        const bool paceScene=!peer.host && storyTime && peer.remoteHold && peer.remoteScriptTime &&
            now-heard<=220;
        if (paceScene) {
            guestClock.observe(peer.received,peer.worldTime,worldSample());
            worldScale=guestClock.sceneScale(storyTime,peer.remoteScriptTime,now-heard);
        } else if (!paceGuest || waiting || peer.remoteHold) guestClock={};
        awaitingStep=paceGuest && (peer.remoteHold || waiting);
        if (!peer.host && peer.remoteHold && ScriptClock::ahead(storyTime,peer.remoteScriptTime,now-heard))
            awaitingStep=true;
        if (peer.host && peer.hosted && available && peer.together() && peer.remoteHold) {
            if (!storySync.hostWait) storySync.hostWait=now;
        } else storySync.hostWait=0;
        if (available && peer.hosted && peer.together() && !peer.party.pending &&
            !peer.dialog.current.turn && (storySync.afterLoad || now>=storySync.next) && !cabinet::run.active) {
            storySync.next=now+500;
            if (peer.host) peer.story=StorySync::capture(fight);
            else if (now-heard<=220 && !peer.remoteHold) {
                if (!storySync.apply(peer,app,storySync.afterLoad)) {
                    log_line("ONLINE: unable to verify story correction");
                    return false;
                }
                storySync.afterLoad=false;
            }
        }
        if (available && peer.hosted && !peer.host && !liveEntry && !guestWipe &&
            !travel::joinEntry(map,peer.entry).empty()) liveEntry=peer.entry;
        if (!peer.together()) peer.movie.clear();
        const bool wasWaiting=peer.movie.holding;
        if (peer.movie.wait(now,available) && !wasWaiting)
            log_line("ONLINE: waiting for movie partner");
        else if (wasWaiting && !peer.movie.holding)
            log_line("ONLINE: movie clock released");
        if (!peer.together() || !available || peer.remoteHold) roundTrip.requireFresh(now);
        // A normal projector can finish independently on the guest. Only
        // use the host's confirmed destination if the guest is still playing
        // in the matching source room after a grace period.
        if (!peer.host) {
            bool eligible=available && peer.remoteRoute && map==peer.level &&
                !peer.remoteHold && peer.pairedCheckpoint && now-heard<=500 &&
                !peer.party.pending && foreground && !peer.together() && arenaGameplay();
            if (peer.level==travel::prescottRoom && peer.remoteRoute==travel::prescottExit &&
                follow.confirmed==peer.level && !peer.together()) {
                if (eligible) encounter.finishArena(peer,now,mechHits);
                else encounter.prescott={};
                // Never jump to Mean Street past a missing reward script.
                if (peer.remoteExit.result && peer.mechExit.result && peer.remoteExit!=peer.mechExit) {
                    mismatch=true;return false;
                }
                eligible=eligible && peer.matchedMechExit();
            }
            // A local race choice may still be waiting for Stuffus or a
            // payment callback. Never use a host load to skip those steps.
            if (travel::inAutotopia(peer.level) && travel::inAutotopia(peer.remoteLevel))
                eligible=eligible && !peer.dialog.current.turn && !peer.movie.watching();
            if (auto route=follow.poll(now,peer.level,peer.remoteLevel,peer.remoteRoute,eligible,peer.echoed,
                                       racing::localLoad)) {
                racing::localLoad={};
                Ports::apply({});
                peer.clearMotion();
                history={}; encounter={}; waiting=true;
                travelWait.begin(now);
                log_line("ONLINE: following host via %s",route->entry.data());
                // Arrival carries the destination's latest persistent markers.
                // Apply before the loading scripts choose their puzzle branches.
                if (peer.hosted && !storySync.apply(peer,app,true,true)) return false;
                if (!travelTo(*route)) {mismatch=true;return false;}
                return true;
            }
        }
        if (!available || peer.remoteHold || !peer.together()) {
            // CutScene maps A exclusively to PlayerOne. On Oswald's PC
            // only relay local A to the virtual port during playback.
            Pad moviePad{};
            if (peer.movie.watching() && !peer.host && foreground && connected)
                moviePad.buttons=x.Gamepad.wButtons & XINPUT_GAMEPAD_A;
            Ports::apply(moviePad);
            peer.clearMotion();
            if (!waiting) {
                history={};
                waiting=true;
                log_line("ONLINE: holding remote input until gameplay is ready");
            }
            travelWait.begin(now);
            if (now<nextSignal) return true;
            if (peer.movie.watching()) {
                nextSignal=now+50;
                return sendStandby(now,peer.screening());
            }
            nextSignal=now+(peer.host && storyTime?33:100);
            if (peer.host && storyTime)
                return sendStandby(now,ScriptHold{peer.idle(false),storyTime,0,worldSample()});
            // The guest still in the source room needs a live destination
            // signal to start its own intro. Once it arrives, send Hold.
            // players::ready deliberately rejects actors in sequences,
            // so consult the level manager directly during this window.
            const bool opening=story && !staging && peer.host && peer.storyOpening(level());
#ifdef EM2DX_NET_TEST
            if (twinTest()) {
                static uint64_t traceAt{};
                if (now>=traceAt) {
                    traceAt=now+3000;
                    log_line("TWIN: waiting playable=%d story=%d opening=%d otherHeld=%d together=%d held=%d dt=%.4f y=%.2f",
                             playable,story,opening,peer.remoteHold,peer.together(),holdSimulation(),
                             app?field<float>(app,0x5c):0.f,positions.player[0].y);
                }
            }
#endif
            if (available && peer.host && peer.hosted && peer.together() &&
                !cabinet::run.active && !peer.dialog.current.turn && peer.story.present)
                return sendStandby(now,StoryStandby{peer.idle(true),peer.story});
            return sendStandby(now,peer.idle(available || opening));
        }
        const bool wasStalled=roundTrip.stalled;
        auto action=roundTrip.poll(now,peer.echoed,peer.sent,peer.resumeReady());
        if (action!=RoundTrip::Play) {
            if (!wasStalled)
                log_line("ONLINE: waiting for round trip sent=%u acknowledged=%u",peer.sent,peer.echoed);
            // Discard both held controls and any shots or position fixes
            // queued before this PC knows its partner can hear it again.
            peer.clearMotion();
            history={};
            Ports::apply({});
            waiting=true;
            if (action==RoundTrip::Reconnect) return retry(now);
            if (action==RoundTrip::Wait) return true;
            auto probe=peer.probe(roundTrip.firstProbe);
            return link.send(&probe,sizeof(probe),false) || retry(now);
        }
        if (wasStalled) log_line("ONLINE: round trip restored after %llu ms",now-roundTrip.began);
        recovery.done();
        // Keep the local camera, prediction and input poll running between
        // snapshots. Only the world's time budget follows a slow host.
        if (peer.host) peer.worldTime=worldSample();
        if (paceGuest) {
            awaitingStep=false;
            if (now-heard<=220 && peer.correction) {
                guestClock.observe(peer.received,peer.worldTime,worldSample());
            }
            if (now-heard<=220) worldScale=guestClock.scale();
            else guestClock={};
        }
        if (waiting) {
            life.interrupt();
            encounter={};
            localPad={};
            waiting=false;
            travelWait={};
            notifyHud(true,peer.host?1:2);
            log_line("ONLINE: both sides back in gameplay");
        }
        Pad pad{};
        static_assert(sizeof(pad)==sizeof(x.Gamepad));
        if (connected) std::memcpy(&pad,&x.Gamepad,sizeof(pad));
        const bool controls=peer.gameplayInput(pad,foreground);
        if (peer.level!=travel::derby) derby::current={};
        const bool driving=mickeyDriving();
        auto blocked=syncLives(peer,life,now,now-heard<=220);
        if (blocked || now-heard>220) {
            peer.surfaces={};
            encounter.scenery.tracking=encounter.strokesPending.tracking=false;
        }
        peer.suppress(blocked);
        history.forget(blocked);
        const bool fresh=!peer.dialog.current.turn && now-heard<=220;
        if (fresh && !blocked && app && !app[0x209e4])
            castleSync.tick(peer,app,positions,now);
        if (sketchSupported) sketches::sync(peer,fresh && !driving && !(blocked&1) &&
            foreground && app && !app[0x209e4]);
        bool localOswald=false;
        const unsigned riding=carsSupported?vehicles::sync(peer,history.carHistory,driving,blocked,fresh,localOswald,
            [&](const cars::Pair& here,const armor::Engine& game) {
                if (racesSupported) raceReader.sync(peer,history.race,here.slot[0].phase==2 && driving && !blocked &&
                    fresh && foreground && app && !app[0x209e4],now,here,game,gatesSupported);
            }):0;
        // A pause clears prediction history. Keep the last warning visible
        // through that pause, then retire it on the next gameplay sample.
        raceWarning=travel::inAutotopia(peer.level) && history.race.warning;
        if (raceReader.start.holding) {
            // Keep exchanging the current grant and vehicle samples without
            // advancing actors or buffering taps from before the start.
            Ports::apply({});
            peer.consume(false,driving);
            peer.localAim={};peer.localHeading={};
            peer.correction=false;
            if (!peer.sendFrame({},positions,[&](const void* p,int n){return link.send(p,n,false);},driving,localOswald))
                return retry(now);
            return true;
        }
        Pad desktop{};
        const bool alive=!(blocked&(peer.host?1u:2u));
        if (controls && alive && app && !app[0x209e4] && notifyHud(false,0,true)) {
            auto keyDown=[&](int vk) {
#ifdef EM2DX_NET_TEST
                // Hidden QA games must never consume desktop input.
                if (twinTest()) {
                    static const bool manual=GetEnvironmentVariableW(L"EM2DX_QA_MANUAL",nullptr,0)!=0;
                    if (manual) {
                        DWORD pid{};
                        GetWindowThreadProcessId(GetForegroundWindow(),&pid);
                        return peer.host && pid==GetCurrentProcessId() && (GetAsyncKeyState(vk)&0x8000);
                    }
                    static uint64_t check{},until{};
                    if (!peer.host && now>=check) {
                        check=now+100;
                        if (takeTestFlag(L"em2dx-qa-keys.flag")) {
                            until=now+1300;
                            log_line("TWIN: guest keyboard trial physical=%u",unsigned(connected));
                        }
                    }
                    return now<until && (vk=='W' || (vk==VK_SPACE && until-now>1000) ||
                                          (vk==VK_LBUTTON && until-now<650));
                }
#endif
                return (GetAsyncKeyState(vk)&0x8000)!=0;
            };
            mapping::hostActions.merge(desktop,keyDown,peer.host?driving:localOswald,
                                       !peer.host && Ports::tuningPoll.exchange(false));
        }
        localPad=alive?localControls(connected?&pad:nullptr,desktop):Pad{};
        Ports::apply(peer.consume(fresh,driving),true,driving,peer.host?Pad{}:desktop);
#ifdef EM2DX_NET_TEST
        const auto before=positions.player[0];
        const auto walkBefore=positions.player[1];
        static const bool burstWalk=twinTest() && GetEnvironmentVariableW(L"EM2DX_QA_WALK_BURST",nullptr,0);
        static const bool wan=twinTest() && GetEnvironmentVariableW(L"EM2DX_QA_WAN",nullptr,0);
        if (testing && flight && !peer.host) {
            const float xyz[]={before.x,before.y,before.z};
            ink_launch(xyz);
            if (legacy) history.motion[0]={};
        }
#endif
        if (riding) history.forget(riding);
        bool align=false;
        const unsigned skip=blocked|riding;
        if (peer.correction && peer.hosted && !peer.host) {
            // Confirm teleports outside the prediction radius across fresh
            // samples. A single outlier should neither move us nor disconnect.
            const bool distant=(!(skip&1) && distance2(positions.player[0],peer.authoritative.player[0])>1600) ||
                (!(skip&2) && distance2(positions.player[1],peer.authoritative.player[1])>1600);
            if (catchUp || distant) {
                if (!fresh || blocked || riding || !app || app[0x209e4] || story ||
                    !puddle::gameplay() || !peer.together()) alignment={};
                else align=alignment.observe(now,peer.level,peer.received,peer.authoritative);
                if (!align) peer.correction=false;
            } else alignment={};
        }
        if (!reconcile(peer,history,positions,skip,align)) {
            log_line("ONLINE: rejected position correction level=%llx separation2=%.2f,%.2f",
                peer.level,distance2(positions.player[0],peer.authoritative.player[0]),
                distance2(positions.player[1],peer.authoritative.player[1]));
            if (peer.hosted && !peer.host && peer.together()) {
                // Recover via confirmed alignment instead of kicking the guest back to their own save.
                catchUp=true;alignment={};history={};
            } else {
                mismatch=true;return false;
            }
        }
        if (align) {
            catchUp=false;history={};alignment={};
            guest_loading::end();
            log_line("ONLINE: guest aligned to live host run=%u",peer.party.run);
        }
        if (!peer.host && !peer.hosted && peer.ready && fresh && !waiting)
            guest_loading::end();
#ifdef EM2DX_NET_TEST
        if (testing && flight && !peer.host && playhead<=samples+1)
            log_line("FLIGHT: guest seq=%u pad=%x source=%.5f sim=%.5f corrected=%.5f jump=%x",
                peer.received,Ports::network.Gamepad.wButtons,peer.authoritative.player[0].y,
                before.y,positions.player[0].y,peer.jump);
        if (wan && !peer.host)
            log_line("WAN: %u %u %d %d %.5f %.5f %.5f %.5f %.5f %.5f",peer.tick,peer.ack,
                localPad.lx,localPad.ly,walkBefore.x,walkBefore.y,walkBefore.z,
                positions.player[1].x,positions.player[1].y,positions.player[1].z);
        if ((burstWalk || wan) && !peer.host && (localPad.lx || localPad.ly))
            log_line("WALK: tick=%u ack=%u before=%.5f %.5f after=%.5f %.5f y=%.3f",
                peer.tick,peer.ack,walkBefore.x,walkBefore.z,positions.player[1].x,
                positions.player[1].z,positions.player[1].y);
        if (testing && !flight && !peer.host && now-started<3600) {
            auto p=positions.player[0];
            log_line("ONLINE_QA: ms=%u buttons=%x axis=%d poll=%u sample=%x before=%.4f after=%.4f x=%.4f z=%.4f",
                unsigned(now-started),Ports::network.Gamepad.wButtons,Ports::network.Gamepad.sThumbLY,
                Ports::qaReads,Ports::qaButtons,before.y,p.y,p.x,p.z);
        }
#endif
        anchors=positions;
        guestFrame=!peer.host && foreground && !blocked && now-heard<=220 &&
            app && !app[0x209e4] && !peer.movie.watching();
        if (peer.host) {
            peer.ink=art::currentInk.load(std::memory_order_relaxed);
            // A camera can cull Mickey for an entire double jump. Consume
            // physics launches at the simulation tick as well as the draw.
            // ink_launch consumes each event only once and returns the same
            // serial on subsequent calls from either path.
            const auto& m=positions.player[0];
            const float xyz[]={m.x,m.y,m.z};
            peer.jump=ink_launch(xyz);
        }
        if (now-heard<=220) {
            if (!peer.host) {
                if (peer.ink) art::currentInk.store(peer.ink,std::memory_order_relaxed);
                // A different source tag prevents a spurious burst when a
                // hold, disconnect or role swap changes the serial baseline.
                if (peer.jump) art::hostJump.store(0x4a540000u|(peer.jump&65535u),std::memory_order_relaxed);
            }
            if (mechHits.session!=peer.session || mechHits.room!=peer.level) {
                rideRepair={};dragonPending={};
            }
            if (!encounter.next) rideRepair.interrupt();
            encounter.step(peer,fight,now,mechHits,rideRepair,dragonPending,blocked);
            if (fight!=Fight::None && rolls::active && peer.world.fight==fight) {
                if (peer.host) peer.world.rolls=combat.positions;
                else if (auto mask=combat.align(peer.world.rolls,now))
                    log_line("ONLINE: aligned boss rolls fight=%u sites=%x",unsigned(fight),mask);
            }
        }
        { // One update for each accepted simulation tick.
#ifdef EM2DX_NET_TEST
            if (testing && flight && peer.host && samples<180) {
                tape[samples++]={localPad,positions.player[0],peer.localAim,peer.ink,peer.jump};
                log_line("FLIGHT: host sample=%u pad=%x y=%.5f jump=%x",samples,localPad.buttons,
                         positions.player[0].y,peer.jump);
            }
#endif
            if (!foreground || now-heard>220) peer.localHeading={};
            const bool walkingNow=foreground && fresh && alive && !driving && !localOswald &&
                (std::abs(int(localPad.lx))>6000 || std::abs(int(localPad.ly))>6000);
            peer.localHeading=walkBasis.sample(peer.localHeading,walkingNow,peer.frameHz());
#ifdef EM2DX_NET_TEST
            if (wan) {
                const auto& aim=peer.host?peer.activeAim():peer.localAim;
                const auto& pad=peer.host?peer.remote:localPad;
                auto head=peer.host?peer.remoteHeading:peer.localHeading;
                log_line("SIGHT: %u %d %d %d %d %u %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f",
                    peer.host?peer.lastInput:peer.tick+1,pad.lx,pad.ly,pad.rx,pad.ry,pad.right,
                    head.x,head.z,aim.offset.x,aim.offset.y,aim.offset.z,
                    aim.direction.x,aim.direction.y,aim.direction.z);
            }
#endif
            if (!peer.sendFrame(localPad,positions,[&](const void* p,int n){
#ifdef EM2DX_NET_TEST
                if (burstWalk && !peer.host && (localPad.lx || localPad.ly) && peer.tick%10) return true;
#endif
                return link.send(p,n,false);
            },driving,localOswald)) return retry(now);
            if (!peer.dialog.current.turn && foreground && now-heard<=220 && app && !app[0x209e4])
                walking::bind(peer.host,blocked,peer.remoteHeading);
            if (!peer.host && !((blocked|riding)&2)) history.remember(peer.tick,positions.player[1]);
            if (reports++%peer.frameHz()==0) log_line("ONLINE: rx=%u tx=%u ack=%u buttons=%x Mickey=%.2f %.2f %.2f Oswald=%.2f %.2f %.2f",
                peer.received,peer.sent,peer.host?peer.lastInput:peer.ack,peer.remote.buttons,
                positions.player[0].x,positions.player[0].y,positions.player[0].z,
                positions.player[1].x,positions.player[1].y,positions.player[1].z);
        }
        return true;
    }
    void stop(Input& input) {
        scripts::active=nullptr;
        scripts::select(false);
        castle::wheel={};castleSync={};
        derby::current={};
        rolls::active=nullptr;
        if (!closing) {
            if (peer.dialog.current.turn) QuestionHud{}.release();
            ui::multiplayer::inviteRoom=0;
            room.leave();
            link.close();
#ifdef EM2DX_NET_TEST
            loop.close();
#endif
            Ports::apply({});
            closing=true;
            log_line("ONLINE: closed rx=%u tx=%u",peer.received,peer.sent);
        }
        if (joined && input.active() && active() && !coop::leave()) return;
        if (joined) {input.leave();notifyHud(false);joined=false;stableSince=0;}
        Ports::stop();
        if (cabinet::visiting) {
            auto app=travelApp();
            const auto now=GetTickCount64();
            if (!app || app[0x106c4] || now<stableSince) return;
            stableSince=now+500;
            if (!cabinet::checkpoint(app) || !cabinet::reload(app,nullptr)) return;
            cabinet::visiting=false;
            log_line("ONLINE: restoring local guest checkpoint");
        }
        running=joined=closing=false;
        joinView={};
        viewCheck=0;
    }
public:
    bool movieOnline() const {
        if (!playing() || !peer.ready || !peer.together() || peer.party.pending || recovery.active()) return false;
        auto app=travelApp();
        return app && !app[0x106c4] && level()==peer.level;
    }
    bool movieUpdate(const char* name,bool request,bool ended,unsigned state) {
        auto& movie=peer.movie;
        if (ended) {
            if (movie.watching()) movie.finish();
            return true; // natural end always wins
        }
        const auto n=name?strnlen(name,256):0;
        if (!n || n==256) {
            movie.clear();
            return state==6 && request;
        }
        movieFrame=GetTickCount64();
        auto film=fingerprint(name,n,state);
        const bool fresh=!movie.watching() || movie.local.film!=film;
        const bool changed=request && !movie.local.vote;
        const bool grant=movie.local.grant!=0;
        bool skip=movie.observe(film,request,peer.host,peer.echoed);
        if (fresh || changed || grant!=bool(movie.local.grant) || skip) {
            nextSignal=0;
            log_line("ONLINE: movie %llx run=%u vote=%u grant=%u skip=%u",film,
                     movie.local.run,movie.local.vote,movie.local.grant,unsigned(skip));
        }
        if (skip) movie.finish();
        return skip;
    }
    bool dialogueActive() const {return peer.movie.watching() || peer.dialog.current.turn;}
    void arcadeTick(bool split) {
        cabinet::tick(peer,link,onlineSession(),playing() && !recovery.active(),split);
        trader::tick(playing() && !peer.host);
    }
    bool holdSimulation() const {
        // Never expose a playable local checkpoint between Continue and
        // the host entry. Release immediately for native travel, input
        // handoff, menus, cancellation or a failed connection.
        if (!closing && !joined && (guestLobby || (running && !peer.host &&
            !loadIssued && !Ports::physical && !sceneJoin && !recovery.active()))) {
            auto app=travelApp();
            if (app && !app[0x106c4] && !app[0x209e4] && !storyCamera() &&
                level() && can_join() && puddle::gameplay() && notifyHud(false,0,true)) return true;
        }
        if (!playing()) return false;
        // A held entrance or a stale probe must never stop the native
        // checkpoint reload, movie decoder or arcade door transition.
        if (cabinet::run.staging() || peer.movie.watching()) return false;
        if (awaitingStep && !peer.host && !recovery.active()) return true;
        if (peer.host && peer.hosted && peer.together() &&
            !closing && !recovery.active() && !storyCamera()) {
            const auto now=GetTickCount64();
            const auto since=peer.party.pending ? (peer.party.settled?peer.party.stable:0u) :
                (peer.remoteHold?storySync.hostWait:0u);
            if (since && now-since<60000 && now-heard<=500) {
                auto app=travelApp();
                if (app && !app[0x106c4] && level()==peer.level && puddle::gameplay() && active()) return true;
            }
        }
        if (cabinet::holding || atEntrance || atDisconnect || peer.movie.holding || raceReader.start.holding) return true;
        if (!peer.party.holding(GetTickCount64())) return false;
        auto app=travelApp();
        return app && !app[0x106c4] && level()==peer.level && puddle::gameplay() && active();
    }
    // Keep native elapsed time in holds and cinematics. Only limit how
    // often we sample the clock while player replication is suspended.
    unsigned pacingHz() const {
#if defined(EM2DX_NET_TEST) && defined(EM2DX_TRAVEL_TEST)
        if (twinTest() && playing() && peer.host && peer.ready &&
            GetEnvironmentVariableW(L"EM2DX_QA_SLOW_HOST",nullptr,0)) return 10;
#endif
        return playing() && waiting && peer.ready ? peer.frameHz() : hz();
    }
    unsigned hz() const {return joined && peer.ready && !closing && !recovery.active() && !waiting ? peer.frameHz() : 0;}
    bool cursor(unsigned actor,Point& eye,Point& dir) {
        if (!hz() || actor>=2 || (life.blocked&(1u<<actor)) || !peer.together() || peer.remoteHold) return false;
        const bool local=actor==unsigned(!peer.host);
        if (local) peer.localAim=actor && guestFrame && !peer.oswaldDriving && GetTickCount64()-heard<=220
            ?history.guestRay(peer,anchors.player[actor],eye,dir)
            :Aim::from(anchors.player[actor],eye,dir);
        else if (GetTickCount64()-heard>220 || !peer.activeAim().resolve(anchors.player[actor],eye,dir))
            return false;
#ifdef EM2DX_NET_TEST
        if (actor && twinTest() && GetEnvironmentVariableW(L"EM2DX_QA_WAN",nullptr,0))
            log_line("RAY: %u %.5f %.5f %.5f %.5f %.5f %.5f",local?peer.tick+1:peer.lastInput,
                eye.x,eye.y,eye.z,dir.x,dir.y,dir.z);
        static uint64_t last[2]{};
        if (testing && GetTickCount64()-last[actor]>=1000) {
            last[actor]=GetTickCount64();
            log_line("ONLINE: cursor actor=%u local=%u valid=%u loop=%u dir=%.3f %.3f %.3f ink=%d launch=%x",
                actor,unsigned(local),unsigned(!local || peer.localAim.present()),unsigned(other.remoteAim.present()),
                dir.x,dir.y,dir.z,guardian::guardianLevel(art::currentInk.load()),art::hostJump.load());
        }
#endif
        return !local;
    }
    bool guest() const {return joined && !closing && !peer.host;}
    float guestSpeed() const {return guest() && peer.ready && !recovery.active()?worldScale:1.f;}
    bool watchingCamera() const {return joinView.actor!=0 || viewCheck!=0;}
    void observeCamera(Object camera,bool shared) {
        auto pm=players::manager();
        const auto now=GetTickCount64();
        // The first accepted clock tick can precede NiCamera creation.
        if (!camera && !shared && joinView.actor && !joinView.clear &&
            now-joinView.started<180) return;
        if (!guest() || !pm || !camera || shared || holdSimulation() || waiting ||
            (peer.ready && !guestFrame)) {
            joinView={};
            viewCheck=0;
            return;
        }
        const auto actor=players::read(pm).oswald;
        Point eye{};
        std::memcpy(&eye,camera+0xa0,sizeof(eye));
        const auto feet=anchors.player[1];
        if (viewCheck) {
            // One measurement after the native transition. No repeated
            // correction if collision or an override keeps the view close.
            if (now<viewCheck) return;
            viewCheck=0;
            log_line("ONLINE: guest camera follow-up actor=%x radius=%.3f height=%.3f",
                     actor,std::hypot(eye.x-feet.x,eye.z-feet.z),eye.y-feet.y);
            return;
        }
        if (!joinView.sample(now,actor,feet,eye,localPad)) return;
        auto bindings=players::game().get<Object>(0x1424360);
        auto gameplay=players::game().get<Object>(0x1424370);
        if (!guestFrame || !hz() || !bindings || !gameplay || field<Object>(bindings,0x10)!=gameplay ||
            !notifyHud(false,0,true)) return;
        const bool sent=guest_view::recenter(actor);
        log_line("ONLINE: guest camera obstruction actor=%x requested=%u radius=%.3f height=%.3f",
                 actor,unsigned(sent),std::hypot(eye.x-feet.x,eye.z-feet.z),eye.y-feet.y);
        if (sent) viewCheck=now+1000;
    }
    bool playing() const {return joined && !closing;}
    bool onlineSession() {return running || room.active();}
    bool tick(Input& input,bool foreground,bool local,unsigned command,uint64_t selected) {
        namespace mp=ui::multiplayer;
        guestLobby=false;
#if defined(EM2DX_NET_TEST) && defined(EM2DX_TRAVEL_TEST)
        if (twinTest() && takeTestFlag(L"em2dx-qa-cover.flag"))
            guest_loading::begin(GetTickCount64());
#endif
        scene::correction={};
        static unsigned last{};
        auto key=[&](int k){return foreground && (GetAsyncKeyState(k)&0x8000);};
        unsigned held=unsigned(key(VK_F6)) | (key(VK_F7)<<1) | (key(VK_F8)<<2);
#ifdef EM2DX_NET_TEST
        held|=(key(VK_F9)<<3)|(key(VK_F10)<<4);
#endif
        auto press=held&~last;
        last=held;
        if (!local && !cabinet::run.active && (!running || (peer.host && !sentHello))) observeOpening();
        else openingStream={};
        if (local || (cabinet::run.active && !running && !room.active())) return false;
#ifdef EM2DX_NET_TEST
        static uint64_t checkAt{};
        if (GetTickCount64()>=checkAt) {
            checkAt=GetTickCount64()+250;
            if (running && (testing || twinTest()) && takeTestFlag(L"em2dx-qa-leave.flag")) press=4;
            if (!running && !room.active() && ((can_join() && notifyHud(false,0,true)) || cinematicHost())) {
                if (takeTestFlag(L"em2dx-qa-host.flag")) press=8;
                if (takeTestFlag(L"em2dx-qa-guest.flag")) press=16;
            }
        }
#endif
        if (!running && !room.active() && (command==mp::Host || command==mp::Join)) {
            hosting=command==mp::Host;
            invited=false;
            mp::overlay=false;
            mp::overlayAvailable=false;
            room.publicGame(mp::publicRoom.exchange(false));
            const auto result=openRoom(room,hosting,mp::roomId.load(),selected,!room.isPublic() && runtimeOptions.inviteOnly);
            if (result!=OpenResult::Requested) {
                mp::state=result==OpenResult::NeedOverlay?mp::NeedOverlay:mp::Failed;
                return true;
            }
            log_line("ONLINE: requesting %s lobby",hosting?"host":"guest");
            if (!hosting) guest_loading::begin(GetTickCount64());
            press=0;
        }
        if (command==mp::Leave) press=4;
        if (command==mp::Split) press=0;
        if (!running && room.active()) {
            if (press&4) room.leave();
            uint64_t partner=0;
            if (!room.poll(partner)) {
                guest_loading::end();
                mp::inviteRoom=0;
                room.leave();
                mp::state=(press&4)?mp::Offline:mp::Failed;
                return true;
            }
            mp::state=hosting?mp::Listening:mp::Connecting;
            guestLobby=!hosting;
            if (hosting && room.ready()) {
                const bool manual=mp::overlay.exchange(false);
                if (!invited || manual) {
                    mp::inviteHost=room.leader();
                    mp::inviteRoom=room.id();
                    const bool automatic=!room.isPublic() && runtimeOptions.autoInvite;
                    mp::overlayAvailable=prepareInvites(room,automatic,manual);
                    invited=true;
                    log_line("ONLINE: waiting for %s, Steam invite dialog=%u",room.isPublic()?"public guest":"friend",(automatic || manual) && mp::overlayAvailable.load());
                }
            }
            // The partner may arrive during an intro, respawn or projector.
            // Hold lobby membership until native control can actually change.
            if (!partner || (!hosting && !room.canConnect()) || cabinet::run.active ||
                ((!can_join() || !notifyHud(false,0,true) || storyCamera()) &&
                 !(hosting && cinematicHost()))) return true;
            mp::inviteRoom=0;
            guestLobby=false;
            if (!start(hosting,false,partner)) {
                guest_loading::end();
                room.leave();mp::state=mp::Failed;return true;
            }
            if(hosting)room.listening();
        }
        if (!running && (press==1 || press==2 || press==8 || press==16)) {
            const bool host=press==1 || press==8;
            if (!start(host,press>=8,command?selected:0)) {
                mp::state=mp::Failed;
            }
        }
        if (!running) return false;
        const auto now=GetTickCount64();
        guestFrame=false;
        worldScale=1.f;
        // End the preceding simulation sample before any early return.
        // Only an accepted gameplay send enables the next camera capture.
        raceReader.start.holding=false;
        if (!awaitingStep) peer.localHeading=walking::frame.finish();
        if (!hz() || awaitingStep) walkBasis={};
        awaitingStep=false;
        if (closing || (press&4) || !advance(input,now,foreground || twinTest())) {
            guest_loading::end();
            mp::networkSample=0;
            nextSample=0;
            stop(input);
            if (!running) mp::state=(press&4)?mp::Offline:mismatch?mp::Mismatch:mp::Lost;
        } else {
            atDisconnect=roundTrip.hold(now);
            mp::state=(recovery.active() || roundTrip.reconnecting(now))?mp::Recovering:
                raceWarning && travel::inAutotopia(peer.level) && peer.ready && !peer.party.pending?mp::RaceDrift:
                (waiting || raceReader.start.holding)?mp::Waiting:encounter.warning?mp::Diverged:
                peer.host?(hz()?mp::Mickey:mp::Listening):(hz()?mp::Oswald:mp::Connecting);
            if (!runtimeOptions.pauseStats || !joined || !peer.ready || recovery.active() || atDisconnect) {
                if (nextSample) {mp::networkSample=0;nextSample=0;}
            } else if (now>=nextSample) {
                int ping=-1;
                float quality=-1;
                link.metrics(ping,quality);
                mp::networkSample=mp::sample(peer.rate,ping,quality);
                nextSample=now+500;
            }
        }
        return true;
    }
};
} // namespace em2dx::coop::online
