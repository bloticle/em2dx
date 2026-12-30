#pragma once

namespace em2dx::coop::online::scene {
inline InlineHook hook;
using Update=void(__thiscall*)(Object,float);
// The in-engine player updates scripted shots on the game thread. Limit
// adjustment to one matched update, never to the whole simulation clock.
struct Sample {Object player{}; SceneTime time{};};
struct Correction {
    Sample local{};
    SceneTime remote{};
    uint64_t received{};
    bool completed{};
};
inline thread_local Correction correction{};
inline void __fastcall update(Object player,void*,float dt) {
    if (player==correction.local.player) {
        auto c=correction;
        correction={};
        if (field<unsigned>(player,0x90)==1 && field<unsigned>(player,0x94)==c.local.time.shot)
            dt=c.completed && dt>0 && dt<.2f && GetTickCount64()-c.received<100
                ? .2f : c.remote.step(c.local.time,dt,GetTickCount64()-c.received);
    }
    hook.original<Update>()(player,dt);
}
inline bool install() {
    const auto& g=players::game();
    return g.base && g.match(0xa2081d,"\x8b\x40\x08\x8b\x70\x08\x85\xf6") &&
        g.match(0xaf53ef,"\x3b\x41\x1c\x7d\x0c\x8b\x4c\x81\x3c") &&
        g.match(0xaf53fc,"\xd9\x41\x6c\xc3") &&
        g.match(0xaf58b0,"\xd9\x44\x24\x04\x56\x8b\xf1\xd9\xc0\xd8\x86\x8c\x00\x00\x00") &&
        hook.install(reinterpret_cast<void*>(g.at(0xaf58b0)),update,7);
}
inline Sample current() {
    if (!hook.is_installed()) return {};
    const auto& g=players::game();
    const auto mgr=g.get<Object>(0x1424404);
    if (!mgr) return {};
    Sample found{};
    // A20800 reads the active slot's first sequence, then AF53E0
    // returns time within the current shot. Slot four is dialogue.
    for (unsigned i=0;i<4;++i) {
        if (!field<unsigned>(mgr,12+i*12)) continue;
        auto slot=field<Object>(mgr,8+i*12);
        auto player=slot?field<Object>(slot,8):nullptr;
        if (!player || field<uintptr_t>(player,0)!=g.at(0x12ba8d8) ||
            field<unsigned>(player,0x90)!=1) continue;
        auto index=field<unsigned>(player,0x94);
        if (index>=20 || index>=field<unsigned>(player,0x1c)) continue;
        auto shot=field<Object>(player,0x3c+index*4);
        if (!shot || field<uintptr_t>(shot,0)!=g.at(0x12ba888)) continue;
        auto name=field<const char*>(player,8);
        auto n=name?strnlen(name,256):0;
        auto elapsed=field<float>(shot,0x6c);
        if (!n || n==256 || !(elapsed>=0 && elapsed<=3600)) continue;
        if (found.player) return {}; // ambiguous concurrent sequences
        found={player,{fingerprint(name,n),index,uint32_t(elapsed*1000.f+.5f)}};
    }
    return found;
}
}
