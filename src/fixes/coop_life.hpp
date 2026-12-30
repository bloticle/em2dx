#pragma once
#include "online_game.hpp"

namespace em2dx::coop::online::puddle {
inline bool verified(const players::Game& g) {
    return g.base &&
        g.match(0x97e70a,"\xe8\x91\x75\x0c\x00") &&
        g.match(0x97c560,"\x8b\x41\x0c\x8b\x50\x14\x83\xc1\x0c\xff\xe2") &&
        g.match(0xf35360,"\x83\xf8\x07\x74\x07\x8b\xce\xe8\xe4\xeb\xff\xff") &&
        g.match(0xf353db,"\x75\x28\x8b\x0d") &&
        g.match(0xf353e3,"\xe8\x18\x1d\xa4\xff\x8b\x0d") &&
        g.match(0xf353ee,"\x6a\x07\xe8\xbb\x7e\xa4\xff") &&
        g.match(0x977100,"\x8d\x41\x27\xb9\x02\x00\x00\x00") &&
        g.match(0x97d2b0,"\x8b\x54\x24\x04\x56\x57\x8b\xf9\x8b\x47\x0c\x8b\x40\x10\x8d\x77\x0c") &&
        g.get<uintptr_t>(0xf353df)==g.at(0x1415aa8) &&
        g.get<uintptr_t>(0xf353ea)==g.at(0x1415aac) &&
        g.get<uintptr_t>(0x97e700)==g.at(0x12879e0) &&
        g.get<uintptr_t>(0xa45cb4)==g.at(0x12a3e50) &&
        g.get<uintptr_t>(0x12a3e64)==g.at(0xa61700) &&
        g.get<uintptr_t>(0x12a3e60)==g.at(0xa45f40) &&
        g.match(0xa65f30,"\x8b\x4c\x24\x04\x85\xc9\x74\x26\x8b\x41\x4c\x85\xc0\x74\x1f\x0f\xb6\x15") &&
        g.match(0xa65f46,"\x8a\x04\x02\x3c\xff\x74\x11\x8b\x49\x20\x0f\xb6\xc0\x8b\x04\x81\x85\xc0\x74\x04\x83\xc0\xe8\xc3\x33\xc0\xc3") &&
        g.match(0xee1d5d,"\x6a\x01\x8d\x4e\x4c\xe8\xa9\xfb\xb7\xff") &&
        g.match(0xa61700,"\x8b\x41\x04\xc3") &&
        g.match(0xa617a0,"\x83\xec\x0c\x83\x7c\x24\x10\x00\x7c\x36\x56\x8d\x71\x0c\x8d\x44\x24\x14\x50\x8d\x4c\x24\x08\x51\x8b\xce\xe8\x91\x41\xf2\xff") &&
        g.match(0xa617d7,"\x8b\x41\x04\x83\xc4\x0c\xc2\x04\x00") &&
        g.match(0xed9360,"\x8b\x16\x50\x8b\x42\x04\x6a\x15\x8b\xce\xff\xd0") &&
        g.match(0xf3489e,"\x89\x46\x04\xc7\x46\x08\x15\x00\x00\x00") &&
        g.match(0xf35200,"\x83\xec\x08\x56\x8b\xf1\x80\x7e\x0c\x00\x0f\x84\x5c\x01\x00\x00") &&
        g.match(0xf3521b,"\x8b\x46\x10\x48\x83\xf8\x06\x0f\x87\x44\x01\x00\x00") &&
        g.match(0xf2c5dc,"\x83\x7c\x24\x04\x00\x7f\x14\x56\xe8\x47\x99\xb3\xff\x83\xc4\x04\x85\xc0\x74\x07\x8b\xc8\xe8\x89\xe4\xfa\xff") &&
        g.match(0xedaa80,"\x56\x8b\xf1\x8b\x46\x5c\x8b\x50\x14\x8d\x4e\x5c\x57\x8b\x7e\x34\xff\xd2\x83\xf8\x15\x74\x50") &&
        g.match(0xedaacc,"\x8d\x86\x48\x02\x00\x00\x50\xe8\xf8\x11\x01\x00\x8b\x56\x5c\x8b\x42\x10\x8d\x4e\x5c\x6a\x00\x6a\x15\xff\xd0\x5f\x5e\xc3") &&
        g.match(0x976ce0,"\xb8\x02\x00\x00\x00\xc3") &&
        g.match(0xf353a6,"\xc6\x43\x0c\x01\x89\x73\x10\xe8\x8e\x85\xe4\xff") &&
        g.match(0xf34b90,"\x51\x57\x8b\xf9\x8b\x47\x04\xc6\x47\x0d\x00\x85\xc0\x74\x31") &&
        g.match(0xf351f0,"\xe9\x9b\xf9\xff\xff") &&
        g.match(0xf34c99,"\xc7\x47\x10\x05\x00\x00\x00") &&
        g.match(0xf34cc1,"\xc7\x47\x10\x06\x00\x00\x00") &&
        g.match(0xf35010,"\x56\x8b\xf1\x8b\x0d") &&
        g.match(0xf35047,"\x8b\xce\x5e\xe9\x11\xfd\xff\xff") &&
        g.match(0xf34d60,"\x51\x56\x8b\xf1\x8b\x46\x04\x57\xc7\x46\x10\x03\x00\x00\x00") &&
        g.match(0xf34790,"\x56\x8b\xf1\x8b\x46\x04\xc7\x46\x10\x04\x00\x00\x00") &&
        g.match(0xf344f6,"\x8b\x46\x04\x88\x5e\x0c\x89\x5e\x10\x88\x5e\x20") &&
        g.match(0xf344d9,"\xc6\x46\x0c\x00\xc7\x46\x10\x00\x00\x00\x00") &&
        g.match(0xf353f5,"\xc7\x43\x10\x07\x00\x00\x00") &&
        g.match(0x977920,"\x8b\x0d") &&
        g.match(0x977926,"\xe9\x55\xa3\x0a\x00") &&
        g.match(0xf34903,"\x8d\x4e\x28\x57\x89\x01\xe8\x62\x16\xb3\xff") &&
        g.match(0xf34dc0,"\x8d\x4e\x28\x51\x52\xe8\xa6\xcc\xb9\xff") &&
        g.match(0xad1a70,"\x8b\x4c\x24\x04\x85\xc9\x74\x39\x8b\x41\x4c\x85\xc0\x74\x32") &&
        g.match(0xa21c80,"\x8b\x41\x18\xc3") &&
        g.match(0xf34463,"\x8d\x47\x3c\x50\xe8\x74\x02\xa9\xff") &&
        g.get<uintptr_t>(0x977922)==g.at(0x1424510) &&
        g.get<uintptr_t>(0xee1e8a)==g.at(0x12fe250) &&
        g.get<uintptr_t>(0xfd743a)==g.at(0x12fe250) &&
        g.get<uintptr_t>(0xad1a82)==g.at(0x1426c6c) &&
        g.get<uintptr_t>(0xad10a1)==g.at(0x141749c) &&
        g.get<uintptr_t>(0xf348f5)==g.at(0x11fce7c) &&
        g.get<uintptr_t>(0xf35015)==g.at(0x1415aa8) &&
        g.get<uintptr_t>(0xa65f42)==g.at(0x143ad64) &&
        g.get<uintptr_t>(0xedaaac)==g.at(0x143af64) &&
        g.get<uintptr_t>(0xa6191f)==g.at(0x12a4fbc) &&
        g.get<uintptr_t>(0x12a4fd0)==g.at(0xa61700) &&
        g.get<uintptr_t>(0x12a4fd8)==g.at(0xa617a0) &&
        g.get<uintptr_t>(0x12a4fcc)==g.at(0xa61a10) &&
        g.get<uintptr_t>(0xf348aa)==g.at(0x130a064) &&
        g.get<uintptr_t>(0x130a068)==g.at(0xf35390) &&
        g.get<uintptr_t>(0x130a070)==g.at(0xf35200) &&
        g.get<uintptr_t>(0xf353c9)==g.at(0x143bb18) &&
        g.get<uintptr_t>(0xf3433b)==g.at(0x143bb18) &&
        g.get<uintptr_t>(0x12fe47c)==g.at(0xed9280);
}

// A65F30 returns the human controller from the entity component array.
// Its state machine lives at +5C. A617A0 looks up an existing state without
// inserting a new one. Never retain these objects over a handoff or callback.
struct View {
    Object controller{},puddle{};
    unsigned id{};
    LifePhase phase{};
};

inline Object component(Object actor,uintptr_t index) {
    auto tags=field<Object>(actor,0x4c);
    auto list=field<Object*>(actor,0x20);
    auto kind=players::game().get<uint8_t>(index);
    return tags && list && kind!=255 && tags[kind]!=255 ? list[tags[kind]] : nullptr;
}
inline View inspect(unsigned i) {
    const auto& g=players::game();
    auto actor=entity(i);
    if (!actor) return {};
    auto part=component(actor,0x143ad64);
    if (!part || field<uintptr_t>(part,0)!=g.at(0x12fe250)) return {};
    auto controller=part-0x18;
    auto machine=controller+0x5c;
    if (field<Object>(controller,0x34)!=actor-8 || field<uintptr_t>(machine,0)!=g.at(0x12a4fbc))
        return {};
    unsigned id=field<unsigned>(machine,4);
    if (id!=21) return {controller,nullptr,id,puddlePhase(id,false,0)};
    using Lookup=Object(__thiscall*)(Object,unsigned);
    auto state=reinterpret_cast<Lookup>(g.at(0xa617a0))(machine,21);
    if (!state || field<uintptr_t>(state,0)!=g.at(0x130a064) ||
        field<Object>(state,4)!=actor || field<unsigned>(state,8)!=21) return {};
    return {controller,state,id,puddlePhase(id,state[0xc]!=0,field<unsigned>(state,0x10))};
}

inline bool twoPlayers(unsigned count) {
    const auto& g=players::game();
    auto users=g.get<Object>(0x1424510);
    auto pm=players::manager();
    return users && pm && players::read(pm).playable() && field<unsigned>(users,0x18)==2 &&
        g.get<unsigned>(0x143bb18)==count;
}

// The timeout path calls through the warp effect immediately after creation.
// Reject an unconfigured effect name or an incomplete local effects component.
inline bool warpConfigured(Object state,Object actor) {
    auto key=field<uint32_t>(state,0x28);
    if (!key || key==players::game().get<uint32_t>(0x11fce7c)) return false;
    auto fx=component(actor,0x1426c6c);
    return fx && field<Object>(fx-8,0x24)==actor-8 && component(actor,0x141749c);
}

// State 7 belongs to the global game controller. The last player's native
// entry clears both player flags and pushes this state through 97D2B0.
inline int flow() {
    const auto& g=players::game();
    static const bool supported=verified(g);
    if (!supported) return -1;
    auto game=g.get<Object>(0x1415aac);
    if (!game || field<uintptr_t>(game,0)!=g.at(0x12879e0) ||
        field<uintptr_t>(game,0xc)!=g.at(0x12a3e50)) return -1;
    return field<int>(game,0x10);
}
// flow() is the native state ID. 97D210 maps 0xA017 to gameplay
// mode zero, while a raw zero maps to mode two. Do not compare the
// native ID directly with the mapped mode after a party restart.
inline bool gameplay() {
    static const bool known=players::game().base && players::game().match(0x97d23e,"\x3d\x17\xa0\x00\x00\x75\x02\x33\xf6");
    return known && flow()==0xa017;
}
inline bool wiping() {
    return flow()==7 && players::game().get<unsigned>(0x143bb18)==2;
}
inline Object fallController(unsigned i) {
    const auto& g=players::game();
    auto local=inspect(i);
    if (local.phase!=LifePhase::Up || local.id>1) return nullptr;
    auto actor=entity(i);
    auto physics=actor?component(actor,0x143af64):nullptr;
    if (!physics || !field<Object>(physics-8,0x178)) return nullptr;
    using Lookup=Object(__thiscall*)(Object,unsigned);
    auto state=reinterpret_cast<Lookup>(g.at(0xa617a0))(local.controller+0x5c,21);
    if (!state || field<uintptr_t>(state,0)!=g.at(0x130a064) || field<Object>(state,4)!=actor ||
        field<unsigned>(state,8)!=21 || state[0xc] || !field<Object>(state,0x8c) ||
        !warpConfigured(state,actor)) return nullptr;
    return local.controller;
}

// Enter at most one controller per fresh report. Both native controllers
// must be ready before starting from two living players. Recheck all
// objects after the first entry and let the game own the final transition.
inline bool followParty(unsigned& requested) {
    if (!gameplay()) return false;
    unsigned i=0;
    if (twoPlayers(0)) {
        if (requested || !fallController(1)) return false;
    } else if (twoPlayers(1)) {
        i=inspect(0).phase==LifePhase::Down?1:0;
        if (inspect(1-i).phase!=LifePhase::Down || (requested&(1u<<i))) return false;
    } else return false;
    auto controller=fallController(i);
    if (!controller) return false;
    requested|=1u<<i;
    using Transition=void(__thiscall*)(Object);
    reinterpret_cast<Transition>(players::game().at(0xedaa80))(controller);
    return true;
}

inline bool dispatch(unsigned i,LifeAction action) {
    const auto& g=players::game();
    using Transition=void(__thiscall*)(Object);
    if (inspect(1-i).phase!=LifePhase::Up) return false;
    auto local=inspect(i);
    if (action==LifeAction::Fall) {
        // F2C5DC tests for zero health, resolves the controller, then
        // EDAA80 drives the normal state change and its entry handlers.
        if (!twoPlayers(0)) return false;
        auto controller=fallController(i);
        if (!controller) return false;
        reinterpret_cast<Transition>(g.at(0xedaa80))(controller);
        return inspect(i).phase==LifePhase::Down;
    }
    if (local.phase!=LifePhase::Down || !twoPlayers(1) || !field<Object>(local.puddle,0x8c)) return false;
    // Local effects, timers, callbacks and health restoration stay in the
    // game's state machine. Individual recovery requires one living partner.
    if (action==LifeAction::Help) reinterpret_cast<Transition>(g.at(0xf34b90))(local.puddle);
    else if (action==LifeAction::Return) {
        if (!warpConfigured(local.puddle,field<Object>(local.puddle,4))) return false;
        reinterpret_cast<Transition>(g.at(0xf35010))(local.puddle);
    }
    else return false;
    return true;
}
}
