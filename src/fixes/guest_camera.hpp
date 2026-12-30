#pragma once
#include "coop_players.hpp"
#include "../net/replication.hpp"

namespace em2dx::coop {
// A new guest can inherit a clear third-person view which then contracts
// into Oswald's ears as camera collision settles. Never recenter an
// existing session, a deliberate close-up or an actively controlled view.
struct GuestCamera {
    uint64_t started{},last{},nearSince{};
    uint32_t actor{};
    net::Point origin{};
    bool clear{};

    void arm(uint64_t now,uint32_t oswald,net::Point position) {
        *this={now,now,0,oswald,position,false};
    }
    bool sample(uint64_t now,uint32_t oswald,net::Point feet,net::Point eye,
                const net::Pad& pad) {
        if (!actor) return false;
        auto moved=[](int v){return v < -6000 || v > 6000;};
        if (now<last || now-started>3500 || now-last>180 || actor!=oswald ||
            !net::sane(feet) || !net::sane(eye) || !net::sane(origin) ||
            net::distance2(origin,feet)>.15f*.15f || pad.buttons || pad.left>20 ||
            pad.right>20 || moved(pad.lx) || moved(pad.ly) || moved(pad.rx) || moved(pad.ry)) {
            actor=0;
            return false;
        }
        last=now;
        const float x=eye.x-feet.x,z=eye.z-feet.z,height=eye.y-feet.y;
        const float radius2=x*x+z*z;
        if (radius2>1.5f*1.5f && radius2<64 && height>0 && height<4) clear=true;
        if (!clear || radius2>.40f*.40f || height<.8f || height>1.5f) {
            nearSince=0;
            return false;
        }
        if (!nearSince) nearSince=now;
        if (now-nearSince<320) return false;
        actor=0;
        return true;
    }
};

#if defined(_M_IX86)
// Steam's SnapCameraNow action at B24777 dispatches slot 4C on the
// gameplay pass. Use that pass only, never CameraReset (which would
// also clear level overrides) or a synthetic controller event.
namespace guest_view {
inline bool verified(const players::Game& g) {
    return g.base &&
        g.match(0x976de0,"\x8b\x44\x24\x04\x69\xc0\x10\x01\0\0\x8b\x44\x08\x1c\xc2\x04\0") &&
        g.get<uintptr_t>(0xf185fe)==g.at(0x1308250) &&
        g.match(0xf18602,"\xc7\x86\x60\x01\0\0") &&
        g.get<uintptr_t>(0xf18608)==g.at(0x12fd1c0) &&
        g.match(0xa39620,"\x8b\x41\x18\xc3") &&
        g.match(0xa39700,"\x8b\x41\x24\xc3") &&
        g.match(0xf44b0f,"\xe8\xec\x04\xfd\xff\x84\xc0\x75\xd7") &&
        g.match(0xf15000,"\xe8\xfb\x46\xb2\xff") &&
        g.match(0xafecc0,"\x8b\x44\x24\x04\x89\x41\x14\xc2\x04\0") &&
        g.get<uintptr_t>(0xf3d6ce)==g.at(0x130bd00) &&
        g.match(0xf1b84f,"\xe8\xcc\xdd\xb1\xff\x3b\x86\x88\x01\0\0") &&
        g.match(0xafe1a0,"\x8a\x41\x10\xc3") &&
        g.match(0xb24777,"\x3b\x8e\x90\x01\0\0\x74\xc6") &&
        g.get<uintptr_t>(0xb24747)==g.at(0x11fac18) && g.get<float>(0x11fac18)==-1.f &&
        g.match(0xb2474b,"\x8b\x06\x8b\x50\x4c\x6a\x01\x6a\0\x83\xec\x08\xd9\x5c\x24\x04\x8b\xce\xd9\xee\xd9\x1c\x24\xff\xd2") &&
        g.get<uintptr_t>(0x130bd4c)==g.at(0xf414d0) &&
        g.match(0xf414d0,"\xd9\xee\x83\xec\x24\xd8\x54\x24\x2c\x56\x8b\xf1\xdf\xe0") &&
        g.match(0xf415d9,"\x83\x7e\x40\0\x8d\x46\x40") &&
        g.match(0xf4168e,"\xc6\x86\x36\x01\0\0\x01") &&
        g.match(0xf416d1,"\x5b\x5e\x83\xc4\x24\xc2\x10\0");
}
inline players::Object followPass(const players::Game& g,players::Object pm,uint32_t actor) {
    using players::field;
    using players::Object;
    if (!pm || !actor || field<uint32_t>(pm,0x124)!=actor) return nullptr;
    auto controller=field<Object>(pm,0x12c);
    if (!controller || controller==field<Object>(pm,0x1c) ||
        field<uintptr_t>(controller,0)!=g.at(0x1308250) ||
        field<uintptr_t>(controller,0x160)!=g.at(0x12fd1c0) ||
        field<unsigned>(controller,0x10)!=1 || controller[0x180] ||
        field<Object>(controller,0x24)) return nullptr; // scripted override, F44B0F
    auto pass=field<Object>(controller,0x188);
    if (!pass || pass!=field<Object>(controller,0x18) ||
        field<uintptr_t>(pass,0)!=g.at(0x130bd00) || !pass[0x10] ||
        field<Object>(pass,0x14)!=controller || field<uint32_t>(pass,0x40)!=actor ||
        pass[0x136]) return nullptr;
    return pass;
}
inline bool recenter(uint32_t actor) {
    const auto& g=players::game();
    auto pm=players::manager();
    if (!pm || !players::read(pm).playable() || !verified(g)) return false;
    auto pass=followPass(g,pm,actor);
    if (!pass) return false;
    using Snap=void(__thiscall*)(players::Object,float,float,bool,bool);
    reinterpret_cast<Snap>(g.at(0xf414d0))(pass,0.f,-1.f,false,true);
    return true;
}
} // namespace guest_view
#endif
}
