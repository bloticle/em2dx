#pragma once
#include "coop_players.hpp"
#include "../render64/guardian_ink.hpp"
#include "../render64/scene_palette.hpp"
#include <atomic>

namespace em2dx::art {
// Only the game thread reads the manager. The render thread never holds
// a pointer into a zone that may have unloaded during the handoff.
inline std::atomic<uint32_t> currentTag{};
inline std::atomic<uint32_t> currentInk{};
inline std::atomic<uint32_t> localJump{},hostJump{};
inline uint32_t mickeyInk() {
    using namespace coop::players;
    const auto& g=game();
    // Follow AddPaintGuardian / AddThinnerGuardian's component lookup.
    // +50 is the live count (F00F50), +64 the group style reset to
    // balanced when the last guardian leaves (F01901).
    static const bool valid=g.base &&
        g.match(0xf2424a,"\x0f\xb6\x15") && g.get<uintptr_t>(0xf2424d)==g.at(0x143b6f8) &&
        g.match(0xf24251,"\x8a\x0c\x0a\x80\xf9\xff\x74\x2e\x8b\x50\x20") &&
        g.match(0xf00f50,"\x8b\x41\x50\xc3") &&
        g.match(0xf01901,"\x39\x5d\x50\x75\x07\xc7\x45\x64\x32\0\0\0");
    if (!valid) return 0;
    auto actor=entity(0);
    if (!actor) return 0;
    auto table=field<Object>(actor,0x4c);
    auto components=field<Object*>(actor,0x20);
    const auto key=g.get<uint8_t>(0x143b6f8);
    if (!table || !components || key==0xff || table[key]==0xff) return 0;
    auto entry=components[table[key]];
    if (!entry || field<uintptr_t>(entry,0)!=g.at(0x13061c8)) return 0;
    auto group=entry-8;
    return guardian::encodeGuardians(field<uint32_t>(group,0x50),field<uint32_t>(group,0x64));
}
inline void updateLocation() {
    hostJump.store(0,std::memory_order_relaxed);
    currentInk.store(mickeyInk(),std::memory_order_relaxed);
    using namespace coop::players;
    const auto& g=game();
    static const bool valid=g.base && g.match(0x998050,"\x8b\x41\x70\x85\xc0\x75\x06\x8d\x81\x98\0\0\0\xc3");
    if (!valid) return;
    auto app=g.get<Object>(0x1431ef0);
    auto mgr=app?field<Object>(app,0xe0):nullptr;
    using Get=const char**(__thiscall*)(Object);
    auto name=mgr?reinterpret_cast<Get>(g.at(0x998050))(mgr):nullptr;
    auto n=name && *name ? strnlen(*name,128) : 0;
    currentTag.store(n && n<128 ? locationTag({*name,n}) : 0,std::memory_order_relaxed);
}
}
