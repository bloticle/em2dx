#pragma once
#include "coop_players.hpp"
#include "../net/movement_heading.hpp"
#include "../core/hook.hpp"
#include <mutex>

namespace em2dx::coop::online::walking {
#if defined(_M_IX86)
using net::Heading;
using players::Object;

// Frame-scoped identities only. Tasks compare addresses, never read entities
// or access the network thread's state. The game thread resolves both afresh.
class Samples {
    std::mutex guard;
    Object local{},remote{};
    Heading outgoing{},incoming{};
public:
    void begin(Object mine,Object partner,Heading received) {
        std::lock_guard lock(guard);
        local=mine;
        remote=partner;
        outgoing={};
        incoming=received;
    }
    Heading finish() {
        std::lock_guard lock(guard);
        local=remote=nullptr;
        auto h=outgoing;
        outgoing=incoming={};
        return h;
    }
    void sample(Object motion,float* direction) {
        if (!motion) return;
        std::lock_guard lock(guard);
        if (motion==local) outgoing=Heading::project(direction[0],direction[2]);
        else if (motion==remote && incoming.present()) {
            direction[0]=incoming.x;
            direction[2]=incoming.z;
        }
    }
};
inline Samples frame;
inline InlineHook hook;
inline void* resume;
inline void __fastcall sample(Object motion,float* direction) {
    frame.sample(motion,direction);
}

// BasicPlayerControllerComponent::Update, only the free camera branch.
// EBX is the motion component. Copy X/Z from the camera rotation exactly
// as the game does, then substitute the remote basis in the stack temporary.
// Steam zeros Y and normalizes at AAe9. Held directions and 2D constraints
// jump past this block. The original camera matrix stays untouched.
__declspec(naked) inline void project() {
    __asm {
        fld dword ptr [esp+30h]
        fstp dword ptr [esp+1ch]
        fld dword ptr [esp+48h]
        fstp dword ptr [esp+24h]
        mov ecx,ebx
        lea edx,[esp+1ch]
        call sample
        jmp dword ptr [resume]
    }
}
inline bool verified(const players::Game& g) {
    return g.base && g.match(0x98a904,"\x0f\xb6\x15") && g.get<uintptr_t>(0x98a907)==g.at(0x1415c24) &&
        g.match(0x95c820,"\x8b\x4c\x24\x04\x85\xc9\x74\x26\x8b\x41\x4c\x85\xc0\x74\x1f\x0f\xb6\x15") &&
        g.get<uintptr_t>(0x95c832)==g.at(0x1415c24) &&
        g.match(0x95c836,"\x8a\x04\x02\x3c\xff\x74\x11\x8b\x49\x20\x0f\xb6\xc0\x8b\x04\x81\x85\xc0\x74\x04\x83\xc0\xf8\xc3\x33\xc0\xc3") &&
        g.match(0x98aa57,"\x8d\x95\xd4\x00\x00\x00\x52\xe9\x9c\x00\x00\x00") &&
        g.match(0x98aabf,"\xeb\x2e\x8b\x06\x8b\x90\xac\x00\x00\x00\x6a\x00") &&
        g.match(0x98aad9,"\xd9\x44\x24\x30\xd9\x5c\x24\x1c\xd9\x44\x24\x48\xd9\x5c\x24\x24\xd9\xee\xd9\x5c\x24\x20") &&
        g.match(0x98aaef,"\x8d\x4c\x24\x1c\xe8\x48\x7a\xa7\xff\xdd\xd8\x8d\x44\x24\x1c\x50") &&
        g.match(0x98ab0c,"\x8b\xcb\xd9\x85\xbc\x00\x00\x00\xd9\x1c\x24\xe8\xb4\x34\x00\x00");
}
inline bool install() {
    const auto& g=players::game();
    if (!verified(g)) return false;
    resume=reinterpret_cast<void*>(g.at(0x98aae9));
    return hook.install(reinterpret_cast<void*>(g.at(0x98aad9)),project,16);
}
inline void bind(bool host,unsigned blocked,Heading received) {
    using Lookup=Object(__cdecl*)(Object);
    const auto motion=reinterpret_cast<Lookup>(players::game().at(0x95c820));
    auto mickey=(blocked&1)?nullptr:motion(players::entity(0));
    auto oswald=(blocked&2)?nullptr:motion(players::entity(1));
    if (mickey!=oswald) frame.begin(host?mickey:oswald,host?oswald:mickey,received);
}
#endif
}
