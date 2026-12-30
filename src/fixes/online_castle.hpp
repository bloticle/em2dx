#pragma once
#include "online_story.hpp"

namespace em2dx::coop::online::castle {
using C=CastleState;
inline InlineHook rotationHook;
struct Wheel {
    bool enabled{},host{},started{};
    float origin{};
    int16_t delta{};
    uint64_t sampled{};
    C authority{};
#if defined(EM2DX_NET_TEST) && defined(EM2DX_TRAVEL_TEST)
    float testStart{};
#endif
};
inline Wheel wheel;
// Only the two GetTotalRotation calls in DBC_TurnStileStart or its
// networked counterpart DBC_TurnStileStartSync. The script
// subtracts its initial reading and drives the spline and completion itself.
inline int __cdecl rotation(void* vm) {
    using namespace ui::quake;
    const int count=rotationHook.original<cabinet::Script>()(vm);
    if (!wheel.enabled || count!=1) return count;
    __try {
        unsigned pc{};
        auto frame=racing::framesFor(vm);
        auto k=frame?racing::caller(frame,pc,0x40204,1):nullptr;
        bool first=false;
        if (k) {
            if ((pc!=10 && pc!=26) || !literal(k,6,"GetTotalRotation") ||
                !literal(k,9,"DBC_GrabTurnstile") || !literal(k,13,"DBC_ElevatorPlatform") ||
                !literal(k,22,"DBC_Turnstile_Finish_WIP")) return count;
            first=pc==10;
        } else {
            // Vita calls GetTotalRotation(_self()). Words 7 and 25
            // produce the handle. The next calls consume it in R3.
            k=frame?racing::caller(frame,pc,0x203,1):nullptr;
            if (!k || (pc!=8 && pc!=26) || !literal(k,2,"GetTotalRotation") ||
                !literal(k,8,"DBC_GrabTurnstile") || !literal(k,12,"DBC_ElevatorPlatform") ||
                !literal(k,21,"SyncScriptCall")) return count;
            first=pc==8;
        }
        auto top=pointer(vm,0x24);
        if (!top || word(top,-8)!=3) return count;
        float reading{};
        memcpy(&reading,top-4,4);
        if (!std::isfinite(reading)) return count;
        if (first) {
            wheel.origin=reading;
            wheel.started=true;
#if defined(EM2DX_NET_TEST) && defined(EM2DX_TRAVEL_TEST)
            // Exercise the actual script and its terminal event in a
            // checkpoint-suppressed pair. Only the host gets a test sample.
            wheel.testStart=wheel.host && twinTest() && DeleteFileW(L"em2dx-qa-wheel.flag")?
                players::game().get<float>(0x1439430):0.f;
            if (wheel.testStart) log_line("TWIN: simulated host angle started");
#endif
            log_line("ONLINE: castle wheel engaged host=%u",unsigned(wheel.host));
        }
        if (!wheel.started) return count;
        wheel.sampled=GetTickCount64();
        if (wheel.host) {
#if defined(EM2DX_NET_TEST) && defined(EM2DX_TRAVEL_TEST)
            if (wheel.testStart) {
                const float elapsed=players::game().get<float>(0x1439430)-wheel.testStart;
                reading=wheel.origin+std::clamp(elapsed/.680f,0.f,8.f);
                memcpy(const_cast<uint8_t*>(top)-4,&reading,4);
            }
#endif
            wheel.delta=int16_t(std::clamp((reading-wheel.origin)*1000.f,-32000.f,32000.f));
        } else {
            reading=wheel.origin+wheel.authority.rotation*.001f;
            memcpy(const_cast<uint8_t*>(top)-4,&reading,4);
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {}
    return count;
}
inline bool install() {
    const auto& g=players::game();
    return g.base && g.match(0x100bff0,"\x83\xec\x60\x8b\x44\x24\x64") &&
        g.match(0x100c048,"\xd9\x40\x68") && g.get<uintptr_t>(0x100fd49)==g.at(0x100bff0) &&
        rotationHook.install(reinterpret_cast<void*>(g.at(0x100bff0)),rotation,7);
}
struct Sync {
    uint64_t lastAttempt{},wheelRequest{},trace{},session{};
    uint32_t run{};
    bool seenHidden{},obtained{},attempted{};
    static bool event(const armor::Engine& engine,uint32_t id,uint16_t type,uint32_t actor) {
        if (!id || !actor || !engine.resolve(id) || !engine.resolve(actor)) return false;
        const derby::Event e{engine.g.at(0x1284b64),type,0,id,actor};
        using Queue=bool(__thiscall*)(Object,const derby::Event*,unsigned);
        return reinterpret_cast<Queue>(engine.g.at(0x9689a0))(engine.groups,&e,0);
    }
    void tick(Replication& peer,Object app,const Positions& positions,uint64_t now) {
        if (!cabinet::supported || !peer.hosted || peer.level!=C::room || !app || app[0x106c4] ||
            peer.party.pending || !peer.together() || !players::manager()) {
            if (wheel.enabled) {wheel={};*this={};}
            return;
        }
        if (session!=peer.session || run!=peer.party.run) {
            *this={};session=peer.session;run=peer.party.run;wheel={};
        }
        const auto& g=players::game();
        armor::Engine engine{g,g.get<Object>(0x14159dc),g.get<Object>(0x1415928),nullptr,nullptr};
        if (!engine.groups || !engine.entities) return;
        const auto entry=campaignEntry(app,peer.level);
        const unsigned stage=entry==travel::key("darkbeautycastle_v1.stream_2")?2:
            entry==travel::key("darkbeautycastle_v1.stream_3")?3:0;
        auto pm=players::manager();
        const auto oswald=field<uint32_t>(pm,0x124);
        const auto remote=peer.remoteCastle;
        const bool hidden=pm[0x13a]!=0;
        seenHidden|=hidden;
        const bool open=peer.story.present.has(5) && peer.story.value[5]==1;
        if (!hidden && (seenHidden || stage==3)) obtained=true;
        if (hidden) obtained=false;
        C out{};
        if (peer.host) out.stage=uint8_t(stage);
        if (obtained && (peer.host || !(remote.flags&C::Tool))) out.flags=C::Tool;
        // The stand switch only enables a pickup. Never grant the tool
        // from that switch, nor copy the visitor's inventory. The host
        // must put Oswald at the enabled stand before honoring a contact.
        const bool requested=(remote.flags&C::Tool) && hidden && open && stage==2;
        if ((requested && !attempted && now>=lastAttempt) || now>=trace) {
            auto id=mech::Engine{engine}.named("OswaldRemote");
            auto model=id?engine.resolve(id):nullptr;
            Vector v{};
            if (model) reinterpret_cast<void(__cdecl*)(Object,Vector*)>(g.at(0x96c480))(model,&v);
            float d=model?distance2(v.point,positions.player[1]):1e9f;
#ifdef EM2DX_NET_TEST
            if (twinTest() && now>=trace)
                log_line("TWIN_CASTLE: stage=%u hidden=%u open=%u pickup=%u xyz=%.2f %.2f %.2f wheel=%u step=%u input=%u",
                    stage,unsigned(hidden),unsigned(open),id,v.point.x,v.point.y,v.point.z,
                    mech::Engine{engine}.named("ElectricRoomTurnstile"),peer.simulationStep,peer.tick);
#endif
            trace=now+3000;
            if (requested && !attempted) {
                lastAttempt=now+100;
                if (model && sane(v.point) && (!peer.host || d<=4.f)) {
                    // OnPlayerPickup -> DBC_Oswald_GrabbedRemote.bsq ->
                    // DBC_Underhall_CollectRemote and LabStreamCheck.
                    attempted=event(engine,id,0x24,oswald);
                    log_line("ONLINE: castle pickup host=%u queued=%u d2=%.2f",unsigned(peer.host),unsigned(attempted),d);
                }
            }
        }
        if (stage==2 && rotationHook.is_installed()) {
            wheel.enabled=true;wheel.host=peer.host;wheel.authority=remote;
            const bool engaged=wheel.started && now-wheel.sampled<450;
            if (peer.host) {
                if (engaged) {out.flags|=C::Turning;out.rotation=wheel.delta;}
                else if (wheel.started) out.flags|=C::Released;
            } else if (now>=wheelRequest && ((remote.flags&C::Turning && !engaged) ||
                        (remote.flags&C::Released && engaged))) {
                const auto id=mech::Engine{engine}.named("ElectricRoomTurnstile");
                if (event(engine,id,engaged?0x808a:0x808f,oswald)) wheelRequest=now+1000;
            }
        } else wheel={};
        peer.localCastle=out;
    }
};
}
