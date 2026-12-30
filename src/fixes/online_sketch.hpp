#pragma once
#include "coop_life.hpp"

namespace em2dx::coop::online::sketches {
// The Steam controller's wheel actions and pad taps both cycle the same
// four abilities. Send the result, never a wheel delta or an inventory.
inline bool verified(const players::Game& g) {
    return g.base && g.match(0xee10b0,"\x51\x53\x56\x57\x8b\xf9\x33\xf6\x39\xb7\xa0\x02\x00\x00") &&
        g.match(0xee10f0,"\x8b\x87\x9c\x02\x00\x00\x8b\x0c\x98\x8a\x51\x08") &&
        g.match(0xee1103,"\x8b\x01\x8b\x50\x50\x56\xff\xd2\x50\xe8\xdf\x79\x59\xff") &&
        g.match(0xee11da,"\x89\x9f\xa8\x02\x00\x00") &&
        g.match(0xee1278,"\x6a\x01\x8b\xcf\xe8\x4f\xfa\xff\xff") &&
        g.match(0xee12ae,"\x80\xbd\x68\x02\x00\x00\x00") &&
        g.match(0xee16ad,"\xf6\x41\x08\x10") &&
        g.match(0xf59b30,"\x8b\x41\x5c\xc3") &&
        g.get<uintptr_t>(0x130cce8)==g.at(0xf59b30) &&
        g.get<uintptr_t>(0xee1e7d)==g.at(0x12fe488) &&
        g.get<uintptr_t>(0xee1e8a)==g.at(0x12fe250);
}

inline constexpr const char* names[]={nullptr,"TV","Anvil","Watch","Fairy"};

inline void sync(Replication& peer,bool gameplay) {
    if (peer.host) peer.sketch=0;
    if (!gameplay || (!peer.host && !peer.canSelectSketch())) return;
    const auto& g=players::game();
    const auto view=puddle::inspect(0);
    auto c=view.controller;
    if (!c || view.phase!=LifePhase::Up || field<uintptr_t>(c,0)!=g.at(0x12fe488) ||
        c[0x2ac] || field<unsigned>(c,0x2a0)!=4) return;
    auto list=field<Object*>(c,0x29c);
    const unsigned current=field<unsigned>(c,0x2a8);
    if (!list || current>=4) return;
    unsigned available=0,selected=0,seen=0;
    for (unsigned i=0;i<4;++i) {
        auto ability=list[i];
        if (!ability || field<uintptr_t>(ability,0)!=g.at(0x130cc98)) return;
        const auto flags=ability[8];
        if (flags&0x10) return; // do not interrupt a sketch in use
        auto name=field<const char*>(ability,0x5c);
        if (!name) return;
        unsigned id=1;
        while (id<=4 && std::strcmp(name,names[id])) ++id;
        if (id>4 || (seen&(1u<<id))) return;
        seen|=1u<<id;
        if (!(flags&1)) {
            available|=1u<<id;
            if (i==current) selected=id;
        }
    }
    if (peer.host) peer.sketch=selected;
    else if (selected && peer.sketch!=selected && (available&(1u<<peer.sketch))) {
        // SelectSketch adjusts both disable counts and raises the native
        // change notification. Do not retain any component across this call.
        using Select=bool(__thiscall*)(Object,const char*);
        if (reinterpret_cast<Select>(g.at(0xee10b0))(c,names[peer.sketch]))
            log_line("ONLINE: matched host sketch %s",names[peer.sketch]);
    }
}
}
