#pragma once

#include "../core/flight_recorder.hpp"
#include "../core/verified_addrs.hpp"
#include <cstdint>
#include <cstring>
#include <windows.h>

// Steam x86 only. Invoke on the game thread between simulation updates.
// A handoff removes and creates entities synchronously, and sends event 0xce.
// Never hold an entity pointer across a call, or run in the input poll detour.
namespace em2dx::coop {
namespace players {
struct State {
    uint32_t mickey,oswald,mode;
    int first,second;
    bool enabled,switching;

    bool ai() const { return mode==1 || mode==2; }
    bool assigned() const {
        return !switching && unsigned(first)<8 && unsigned(second)<8 && first!=second;
    }
    bool present() const { return enabled && mickey && oswald && mickey!=oswald; }
    bool playable() const { return present() && assigned() && mode==0; }
};

#if defined(_M_IX86)
struct Game {
    uintptr_t base;
    uintptr_t at(uintptr_t va) const { return base+(va-addrs::kImageBase); }
    template<class T> T get(uintptr_t va) const {
        return *reinterpret_cast<const T*>(at(va));
    }
    template<size_t N> bool match(uintptr_t va,const char (&bytes)[N]) const {
        return !std::memcmp(reinterpret_cast<const void*>(at(va)),bytes,N-1);
    }
    bool valid() const {
        if (!base) return false;
        auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic!=IMAGE_DOS_SIGNATURE) return false;
        auto pe=reinterpret_cast<const IMAGE_NT_HEADERS32*>(base+dos->e_lfanew);
        if (pe->Signature!=IMAGE_NT_SIGNATURE || pe->FileHeader.Machine!=IMAGE_FILE_MACHINE_I386 ||
            pe->OptionalHeader.SizeOfImage<0x0143B8E0-addrs::kImageBase) return false;
        return match(0x97AFA0,"\x56\x6A\x00\x8B\xF1\x8B\x0D") &&
               get<uintptr_t>(0x97AFA7)==at(0x1424510) &&
               match(0x97AFAB,"\x6A\x01\xE8\xBE\x72\x0A\x00\x83\xBE\x30\x01\x00\x00\x00") &&
               match(0x97B060,"\x8B\x81\x30\x01\x00\x00\x83\xEC\x10\x85\xC0\x74\x05\x83\xF8\x03") &&
               match(0x97A200,"\x83\xEC\x14\x8B\x44\x24\x18\x69\xC0\x10\x01\x00\x00") &&
               match(0x979970,"\x55\x8B\xEC\x83\xE4\xF0\x81\xEC\xA4\x00\x00\x00") &&
               match(0x90DFA0,"\x83\xEC\x0C\x8B\x44\x24\x10\x56\x8B\xF1\x8B\x08") &&
               match(0xA20290,"\x32\xC0\x33\xD2\x83\xC1\x0C") &&
               match(0xA22850,"\x8B\x41\x60\x8B\x88\xD0\x00\x00\x00") &&
               get<uintptr_t>(0x12FDB78+0x4c)==at(0x977E10) &&
               get<uintptr_t>(0x12FDB78+0x50)==at(0xF27AD0) &&
               match(0xF27AD0,"\xE9\x9B\x1E\xA5\xFF") &&
               get<uintptr_t>(0x977E60)==at(0x1287360) && match(0x1287360,"PlayerTwo\0");
    }
};
inline const Game& game() {
    static const Game checked=[]{
        const Game g{reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))};
        if (g.valid()) return g;
        log_line("COOP_PLAYER: incompatible PlayerManager code or vtable");
        return Game{};
    }();
    return checked;
}

using Object=uint8_t*;
template<class T> inline T field(Object obj,unsigned off) {
    return *reinterpret_cast<const T*>(obj+off);
}
inline Object manager() {
    const auto& g=game();
    const auto pm=g.base?g.get<Object>(0x1415AA8):nullptr;
    return pm && field<uintptr_t>(pm,0)==g.at(0x12FDB78)?pm:nullptr;
}
inline Object entity(unsigned i) {
    auto pm=manager();
    const auto& g=game();
    if (!pm || i>1) return nullptr;
    auto mgr=g.get<Object>(0x1415928);
    if (!mgr) return nullptr;
    auto id=field<uint32_t>(pm,0x14+0x110*i);
    using Resolve=Object(__thiscall*)(Object,const uint32_t*);
    auto actor=id?reinterpret_cast<Resolve>(g.at(0x90dfa0))(mgr,&id):nullptr;
    return actor && field<Object>(actor,0x48)?actor:nullptr;
}
inline State read(Object pm) {
    const auto users=game().get<Object>(0x1424510);
    // Slots start at +0x10, stride 0x110. +0x128 is the separate AI
    // override used to restore AI_Oswald_2D. Never overwrite it.
    return {field<uint32_t>(pm,0x14),field<uint32_t>(pm,0x124),field<uint32_t>(pm,0x130),
            users?field<int>(users,4):-1,users?field<int>(users,8):-1,
            pm[0x25]!=0 && pm[0x135]!=0,users && users[0x1c]!=0};
}
inline bool ready(const State& s) {
    const auto& g=game();
    const auto entities=g.get<Object>(0x1415928),igc=g.get<Object>(0x1424404),movie=g.get<Object>(0x142471C);
    if (!s.present() || !entities || !igc || !movie || !field<Object>(movie,0x60) ||
        !g.get<Object>(0x14159DC) || !g.get<Object>(0x1424400) || !g.get<Object>(0x143B8DC)) return false;
    // Match TestToggleSecondPlayer (978640) without the denied HUD event.
    using Cutscene=bool(__thiscall*)(void*,unsigned);
    using Playing=bool(__thiscall*)(void*);
    if (g.get<uint8_t>(0x14242A9) || reinterpret_cast<Cutscene>(g.at(0xA20290))(igc,6) ||
        reinterpret_cast<Playing>(g.at(0xA22850))(movie)) return false;
    using Resolve=void*(__thiscall*)(void*,const uint32_t*);
    const auto resolve=reinterpret_cast<Resolve>(g.at(0x90DFA0));
    return resolve(entities,&s.mickey) && resolve(entities,&s.oswald);
}
inline bool handoff(bool joining) {
    static bool swapping=false;
    const auto pm=manager();
    if (!pm || swapping) return false;
    const auto before=read(pm);
    if (!before.assigned() || !(joining?before.ai():before.mode==0) || !ready(before)) {
        log_line("COOP_PLAYER: denied join=%d state=%u enabled=%d users=%d,%d entities=%x,%x",
            joining,before.mode,before.enabled,before.first,before.second,before.mickey,before.oswald);
        return false;
    }
    swapping=true;
    // 97AFA0 attempts Assign(1,0), which A22290 rejects when P2 is
    // already mapped. Require the independent assignment above before
    // entering. Both paths preserve health and initialize the new actor.
    // 97B060 selects state 1/2, updates the HUD and releases user slot 1.
    using Action=void(__thiscall*)(void*);
    const auto call=[&](uintptr_t va){reinterpret_cast<Action>(game().at(va))(pm);};
    log_line("COOP_PLAYER: begin join=%d state=%u users=%d,%d oswald=%x",
        joining,before.mode,before.first,before.second,before.oswald);
    call(joining?0x97AFA0:0x97B060);
    auto after=manager()==pm?read(pm):State{};
    const bool ok=after.mickey==before.mickey && after.first==before.first &&
        (joining?(after.playable() && after.second==before.second):
                 (after.ai() && after.present() && after.second==-1));
    if (joining && !ok && after.mode==0 && after.mickey==before.mickey && after.enabled) {
        // SwapPlayer clears the old handle if PlayerTwo could not be created.
        // Let the engine restore the AI from its saved spawn transform.
        call(0x97B060);
        after=manager()==pm?read(pm):State{};
    }
    swapping=false;
    log_line("COOP_PLAYER: end join=%d ok=%d state=%u users=%d,%d oswald=%x",
        joining,ok,after.mode,after.first,after.second,after.oswald);
    return ok;
}
#endif
} // namespace players

#if defined(_M_IX86)
inline bool can_join() {
    if (auto pm=players::manager()) {
        const auto s=players::read(pm);
        return s.ai() && !s.switching && unsigned(s.first)<8 && s.second==-1 && players::ready(s);
    }
    return false;
}
inline bool join() { return players::handoff(true); }
inline bool leave() { return players::handoff(false); }
inline bool active() {
    auto pm=players::manager();
    return pm && players::read(pm).playable();
}
inline uint32_t oswald_handle() {
    auto pm=players::manager();
    return pm?players::field<uint32_t>(pm,0x124):0;
}
#else
inline bool can_join() { return false; }
inline bool join() { return false; }
inline bool leave() { return false; }
inline bool active() { return false; }
inline uint32_t oswald_handle() { return 0; }
#endif
} // namespace em2dx::coop
