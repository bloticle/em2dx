#pragma once
#include "coop_encounter.hpp"
#include "race_script.hpp"
#include "online_vehicles.hpp"
#include "online_derby.hpp"
#include "../net/race_gates.hpp"

namespace em2dx::coop::online::racing {
inline bool verified(const players::Game& g) {
    // Steam timer constructor, start, pause, add/get time and update.
    return g.base && g.get<uintptr_t>(0xff9806)==g.at(0x131dafc) &&
        g.get<uintptr_t>(0x131dafc)==g.at(0xff96c0) &&
        g.get<uintptr_t>(0xff93ea)==g.at(0x143d020) &&
        g.get<uintptr_t>(0xff947e)==g.at(0x143d020) &&
        g.match(0xff93ee,"\xd9\x40\x14\x8d\x0c\x24\xd8\x44\x24\x64\xd9\x58\x14") &&
        g.match(0xff9482,"\xd9\x41\x14") &&
        g.match(0xff9538,"\xc6\x40\x20\x00") &&
        g.match(0xff9afe,"\xd9\x56\x14\x88\x46\x21\xd9\x56\x24") &&
        g.match(0xff9bdf,"\xc6\x46\x22\x01\xc6\x46\x20\x01") &&
        g.match(0xff997e,"\x80\x7e\x20\x00") &&
        g.match(0xff999b,"\xd8\x6e\x14\xd9\x5c\x24\x04\xd9\x44\x24\x04\xd9\x56\x14");
}

inline InlineHook transitionHook;
inline thread_local travel::RaceRequest localLoad{};
inline bool (*arcadeTransition)(void*){};
inline int __cdecl transition(void* vm) {
    if(arcadeTransition && arcadeTransition(vm)) return 0;
    using Load=int(__cdecl*)(void*);
    localLoad=loadFor(vm,GetTickCount64());
    return transitionHook.original<Load>()(vm);
}
inline bool installTransition() {
    const auto& g=players::game();
    if (!g.base || g.get<uintptr_t>(0xf2b217)!=g.at(0xec9080) ||
        g.get<uintptr_t>(0xf2b21c)!=g.at(0x1309594) ||
        !g.match(0x1309594,"TransitionToLevel\0") ||
        !g.match(0xec9080,"\x83\xec\x60\x8b\x44\x24\x64") ||
        !g.match(0xec90ce,"\xe8\xcd\xea\xff\xff") ||
        !g.match(0x998080,"\x8b\x41\x70\x85\xc0\x74\x04\x83\xc0\x08\xc3")) return false;
    return transitionHook.install(reinterpret_cast<void*>(g.at(0xec9080)),transition,7);
}
inline InlineHook timerHook;
inline thread_local uint8_t currentEvent{};
inline thread_local uint32_t serial{};
inline int __cdecl startTimer(void* vm) {
    using Start=int(__cdecl*)(void*);
    derby::current={};
    currentEvent=eventFor(vm);
    if (currentEvent && !++serial) ++serial;
    return timerHook.original<Start>()(vm);
}
inline bool install() {
    const auto& g=players::game();
    if (!verified(g) || g.get<uintptr_t>(0xff9d49)!=g.at(0xff9c00) ||
        g.get<uintptr_t>(0xff9d4e)!=g.at(0x131db30) || !g.match(0x131db30,"TimerStart\0") ||
        !g.match(0xff9c00,"\x83\xec\x6c\x8b\x44\x24\x70\x56") ||
        !g.match(0xff9cd0,"\xe8\x1b\xfe\xff\xff") ||
        !g.match(0x11ce5dc,"\xe8\x4f\x01\x78\xff") || !g.match(0x11ce50d,"\xe8\xce\x03\x78\xff") ||
        !g.match(0x94e754,"\x89\x43\x08\x8b\x4e\x28\x89\x08") ||
        !g.match(0x94e76c,"\x8b\x4c\x24\x2c\x89\x50\x0c\x89\x48\x04") ||
        !g.match(0x94e8ff,"\x89\x47\x08\x8b\x4e\x28\x89\x08") ||
        !g.match(0x94e91b,"\x89\x50\x0c\x89\x48\x04")) return false;
    return timerHook.install(reinterpret_cast<void*>(g.at(0xff9c00)),startTimer,7);
}

// Steam queues a copy of this 16-byte OnStartTouch at 9D8A85.
// Resolve both endpoints locally on the game thread, in the loaded race.
inline bool touchSupported(const players::Game& g) {
    return g.base && g.match(0x95687b,"\x6a\x03\xe8\x0e\x76\xfb\xff") &&
        g.get<uintptr_t>(0x95688c)==g.at(0x1285808) && g.match(0x1285808,"OnStartTouch\0") &&
        g.get<uintptr_t>(0x9d8a87)==g.at(0x14159dc) &&
        g.match(0x9d8a95,"\xba\x03\x00\x00\x00\x50\xc7\x44\x24\x14") &&
        g.get<uintptr_t>(0x9d8a9f)==g.at(0x1284b64) &&
        g.match(0x9d8aa3,"\x66\x89\x54\x24\x18\x89\x7c\x24\x1c\xe8\xef\xfe\xf8\xff") &&
        g.get<uintptr_t>(0x1284b64)==g.at(0x95c920) &&
        g.match(0x9689a0,"\x83\xec\x08\x53\x55\x56\x8b\xf1\x57") &&
        g.match(0x968a92,"\x8b\xcd\x03\xfb\xff\xd0") &&
        g.match(0x95c952,"\x66\x89\x48\x04\x8b\x4e\x08\x89\x48\x08\x8b\x56\x0c\x89\x50\x0c");
}
inline bool touchGate(const armor::Engine& game,unsigned area,unsigned driver) {
    // The line routes FireUser3 to the activating car, which supplies
    // its own player argument to the local AUT_PlayerHitsLap handler.
    static constexpr const char* triggers[]={"RaceFinishLineTriggerBase 01",
        "RaceArea02LineTriggerBase 01","RaceArea03LineTriggerBase 01"};
    if (area<1 || area>3 || (driver!=1 && driver!=2)) return false;
    const auto trigger=vehicles::uniqueMember(game,triggers[area-1]);
    const auto car=vehicles::uniqueMember(game,vehicles::motor(driver-1));
    if (!trigger || !car || trigger==car || !game.resolve(trigger) || !game.resolve(car)) return false;
    struct Event {uintptr_t table; uint16_t type,pad; uint32_t source,activator;};
    static_assert(sizeof(Event)==16);
    const Event event{game.g.at(0x1284b64),3,0,trigger,car};
    using Queue=bool(__thiscall*)(Object,const Event*,unsigned);
    return reinterpret_cast<Queue>(game.g.at(0x9689a0))(game.groups,&event,0);
}

// Cache indices only. A level reload or table resize can move every key.
struct Reader {
    unsigned indices[3]{};
    cars::RaceStart start{};
    cars::GateRecovery gate{};
    cars::Race read(Object timer) {
        if (!currentEvent || !timer || field<uintptr_t>(timer,0)!=players::game().at(0x131dafc) ||
            field<uint8_t>(timer,0x20)!=1 || field<uint8_t>(timer,0x22)!=1) return {};
        const auto [slots,n]=scriptSlots();
        constexpr std::string_view keys[]{"AUT_RaceActive","AUT_LastRaceTag","AUT_Derby_TotalScore"};
        unsigned values[3]{};
        for (unsigned i=0;i<3;++i) {
            auto matches=[&](unsigned j) {
                auto s=slots+16*j;
                if (field<unsigned>(s,0)!=4 || field<unsigned>(s,8)!=3) return false;
                auto key=field<Object>(s,4);
                return key && (field<unsigned>(key,4)&0x3fffffff)==keys[i].size() &&
                    !memcmp(key+12,keys[i].data(),keys[i].size());
            };
            auto& j=indices[i];
            if (j>=n || !matches(j)) {
                for (j=0;j<n && !matches(j);++j) {}
                if (j==n) return {};
            }
            float value=field<float>(slots+16*j,12);
            if (!(value>=0 && value<=cars::Race::scoreLimit) || value!=unsigned(value)) return {};
            values[i]=unsigned(value);
        }
        if (values[0]>2 || values[1]>3) return {};
        cars::Race race{field<float>(timer,0x24),field<float>(timer,0x14),
                        uint8_t(values[0]),uint8_t(values[1]),currentEvent,0,values[2],serial};
        return race.valid(true,false)?race:cars::Race{};
    }

    void sync(Replication& peer,cars::RaceHistory& history,bool active,uint64_t now,
              const cars::Pair& here,const armor::Engine& game,bool gatesSupported) {
        peer.localRace={};
        if (peer.host) peer.derbyHits={};
        if (!travel::inAutotopia(peer.level) || !active || !peer.pairedCheckpoint) {
            history={};
            return;
        }
        const auto timer=players::game().get<Object>(0x143d020);
        peer.localRace=read(timer);
        if (!peer.localRace.phase) {
            if (!timer || !currentEvent || !field<uint8_t>(timer,0x22) || field<float>(timer,0x14)<=0)
                derby::current={};
            history={};
            return;
        }
        const auto prior=start;
        start.poll(peer.localRace,peer.remoteRace,peer.host,now,derby::prepared(peer,game,now));
        if (start.run!=prior.run || start.released!=prior.released || start.timedOut!=prior.timedOut)
            log_line("ONLINE: race event=%u run=%u partner=%u released=%u timeout=%u",
                     unsigned(currentEvent),start.run,start.partner,unsigned(start.released),unsigned(start.timedOut));
        if (!peer.raceReady()) {
            history={};
            history.warning=start.timedOut || (start.released && peer.remoteRace.run);
            return;
        }
        derby::sync(peer,game,now);
        if (peer.host ? peer.lastInput==history.tick : !peer.correction || !peer.ack) return;
        const bool warned=history.warning;
        const auto& local=peer.localRace;
        const auto& remote=peer.remoteRace;
        const auto elapsed=history.previous.paired(local)?peer.tick-history.tick:0;
        // Prediction history is discarded on holds, arrival and reconnect.
        // Drop evidence from before the break but retain a queued touch.
        if (!elapsed) gate.interrupt();
        const auto step=history.observe(local,remote,peer.host?peer.lastInput:peer.tick,
                                       peer.frameHz(),!peer.host,peer.tick-peer.ack);
        if (history.warning!=warned)
            log_line("ONLINE: race divergence=%u phase=%u/%u gate=%u/%u targets=%u/%u time=%.2f/%.2f",
                     unsigned(history.warning),unsigned(local.phase),unsigned(remote.phase),
                     unsigned(local.gate),unsigned(remote.gate),local.score,remote.score,local.left,remote.left);
        // TimerAddTime changes only the live countdown. TimerSetTime would
        // also replace the original duration and restart HUD progress.
        if (!peer.host && step) *reinterpret_cast<float*>(timer+0x14)+=step;
        if (!peer.host && gatesSupported && peer.driving &&
            gate.observe(peer.level,local,remote,here,peer.vehicles,elapsed,peer.tick-peer.ack,peer.frameHz(),
                         [&](unsigned area,unsigned car){return touchGate(game,area,car);}))
            log_line("ONLINE: queued missed race gate=%u event=%u run=%u",unsigned(remote.gate),
                     unsigned(local.event),local.run);
    }
};
} // namespace em2dx::coop::online::racing
