#pragma once
#include "online_vehicles.hpp"
#include "../net/derby_hits.hpp"
#include <cstdio>

namespace em2dx::coop::online::derby {
struct Event {
    uintptr_t table;
    uint16_t type,pad;
    uint32_t source,activator;
};
static_assert(sizeof(Event)==16);
using Dispatch=void(__thiscall*)(Object,const Event*,unsigned);
inline Dispatch original{};

// Full scene names distinguish the 60 race targets from the separate
// Stuffus repair prop, which also has the label 19 and the same script.
inline Object find(const armor::Engine& game,unsigned number,uint32_t& id) {
    if (!game.entities || !number || number>60) return nullptr;
    char name[112]{};
    std::snprintf(name,sizeof(name),
        "tcy_autotopia_02a_derby.raceway_derbybreakable_ver01 %02u.TCY_madDocBreakable_01a_inert 02",number);
    return surfaces::Engine{game}.lookup({name,0,0},&id);
}

inline uint32_t identity(const armor::Engine& game,unsigned n) {
    uint32_t id{};
    return find(game,n,id)?id:0;
}

inline thread_local cars::DerbyRun current{};
inline bool prepared(Replication& peer,const armor::Engine& game,uint64_t now) {
    if (!original || !cars::DerbyHits::derby(peer.level,peer.localRace)) return true;
    if (!game.groups || !game.entities) return false;
    const auto before=current.run;
    const bool ready=current.ready;
    const bool ok=current.prepare(peer.localRace,peer.host,now,[&](unsigned n){return identity(game,n);});
    if (current.run!=before || ready!=current.ready)
        log_line("ONLINE: derby roster run=%u ready=%u",current.run,unsigned(current.ready));
    return ok;
}
inline void sync(Replication& peer,const armor::Engine& game,uint64_t now) {
    if (!original || !game.groups || !game.entities) return;
    current.sync(peer,now,[&](unsigned n){return identity(game,n);},
        [&](unsigned target,unsigned driver,uint32_t expected) {
            // Query IsHidden as the original script does. A later lap can
            // unhide a previously broken target.
            uint32_t id{};
            auto actor=find(game,target,id);
            if (!actor || id!=expected) return false;
            using IsHidden=bool(__thiscall*)(Object);
            if (field<IsHidden>(field<Object>(actor,0),0x160)(actor)) return false;
            const Event event{game.g.at(0x1284b64),uint16_t(18+driver),0,id,id};
            original(game.groups,&event,0);
            log_line("ONLINE: derby target=%u driver=%u run=%u",target,driver,current.run);
            return true;
        });
}

// Only the two calls in FireUser1 and FireUser2 pass here. Leave every
// other input, puzzle, AI event and the general event dispatcher alone.
inline void __fastcall dispatch(Object groups,void*,const Event* event,unsigned delay) {
    if (current.armed && !delay && event && event->source==event->activator) {
        const auto& g=players::game();
        armor::Engine game{g,g.get<Object>(0x14159dc),g.get<Object>(0x1415928),nullptr,nullptr};
        if (groups==game.groups && event->table==g.at(0x1284b64) &&
            !current.passThrough(event->type,event->source,[&](unsigned n){return identity(game,n);})) return;
    }
    original(groups,event,delay);
}

inline bool install() {
    const auto& g=players::game();
    if (!vehicles::verified(g) || !g.match(0x9680f0,"\x83\xec\x20\x53\x55\x8b\xd9") ||
        !g.match(0x96842b,"\x5f\x5e\x5d\x5b\x83\xc4\x20\xc2\x08\x00") ||
        !g.match(0x100abd4,"\x8b\x11\x8b\x82\x60\x01\x00\x00\xff\xd0\x84\xc0") ||
        g.get<uintptr_t>(0x95b535)!=g.at(0x9581c0) || g.get<uintptr_t>(0x95b54b)!=g.at(0x958240) ||
        !g.match(0x95820c,"\xba\x13\x00\x00\x00") || !g.match(0x95828c,"\xba\x14\x00\x00\x00")) return false;
    for (unsigned offset:{0u,0x80u}) {
        auto at=0x9581f8+offset;
        if (!g.match(at,"\x8b\x0d") || g.get<uintptr_t>(at+2)!=g.at(0x14159dc) ||
            !g.match(at+6,"\x89\x44\x24\x0c\x89\x44\x24\x10\x6a\x00\x8d\x44\x24\x08") ||
            !g.match(at+25,"\x50\xc7\x44\x24\x0c") || g.get<uintptr_t>(at+30)!=g.at(0x1284b64) ||
            !g.match(at+34,"\x66\x89\x54\x24\x10\xe8") ||
            g.at(at+44)+g.get<uint32_t>(at+40)!=g.at(0x9680f0)) return false;
    }
    constexpr unsigned span=0x80+4;
    auto first=reinterpret_cast<uint8_t*>(g.at(0x958220));
    DWORD saved{},unused{};
    if (!VirtualProtect(first,span,PAGE_EXECUTE_READWRITE,&saved)) return false;
    original=reinterpret_cast<Dispatch>(g.at(0x9680f0));
    for (unsigned offset:{0u,0x80u}) {
        auto dest=first+offset;
        const uintptr_t relative=uintptr_t(&dispatch)-uintptr_t(dest+4);
        std::memcpy(dest,&relative,4);
    }
    VirtualProtect(first,span,saved,&unused);
    FlushInstructionCache(GetCurrentProcess(),first,span);
    return true;
}
} // namespace em2dx::coop::online::derby
