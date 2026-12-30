#pragma once
#include "../net/boss_rolls.hpp"
#include "../ui/quake_options.hpp"
#include <intrin.h>

namespace em2dx::coop::rolls {
using namespace net;
#if defined(_M_IX86)
// Only the simulation thread opts in. Never change the process-wide RNG
// state or let another script's random calls advance a boss stream.
inline thread_local BossRolls* active{};
using NativeRandom=int(__cdecl*)();
inline NativeRandom original{};
using PushNumber=void(__thiscall*)(void*,int);
inline PushNumber pushNumber{};

inline Roll identify(void* vm,Fight fight,bool turret=false) {
    using namespace ui::quake;
    if (!vm || fight==Fight::None) return Roll::Count;
    __try {
        auto frame=pointer(vm,0x14);
        if (!frame || word(frame,12)!=1) return Roll::Count;
        auto base=pointer(frame,0);
        if (!base || (word(base,-8)&15)!=9) return Roll::Count;
        auto closure=pointer(base,-4);
        if (!closure) return Roll::Count;
        auto code=word(closure,0x15),next=word(frame,4);
        auto k=pointer(closure,0x11);
        if (!k || !code || next<=code || next-code>57*4 || (next-code)%4) return Roll::Count;
        auto index=(next-code)/4-1;
        auto call=word(reinterpret_cast<const void*>(next-4));
        unsigned op=call>>25, operands=call&0x1ffffff;
        // CALL_I and CALL are specialized in place by the retail dispatcher.
        if (op!=69 && op!=2 && op!=3) return Roll::Count;
        if (turret) {
            if (fight==Fight::Prescott && index==18 && operands==0x80201 &&
                literal(k,0,"MechTurret_CurrentAnimState") && literal(k,7,"OswaldHackAction") &&
                literal(k,10,"MT_GetTurretRandom") && literal(k,13,"MechTurret_name") &&
                word(reinterpret_cast<const void*>(next-12))==0x32001003 &&
                word(reinterpret_cast<const void*>(next-8))==0x32001104 &&
                word(k,16*8)==3 && word(k,16*8+4)==0x3f800000 &&
                word(k,17*8)==3 && word(k,17*8+4)==0x40e00000)
                return Roll::TurretPatrol;
            return Roll::Count;
        }
        if (fight==Fight::Dragon) {
            if (index!=31 && index!=43) return Roll::Count;
            if (!literal(k,0,"blotworxDragonStageNum") ||
                !literal(k,16,"blotworxDragonOswaldReachedNextNode") ||
                !literal(k,19,"math") || !literal(k,22,"random")) return Roll::Count;
            if (index==31 && operands==0x20200) return Roll::Shock;
            if (index==43 && operands==0x60201) return Roll::Patrol;
        } else if (fight==Fight::Prescott) {
            if (index!=18 && index!=27) return Roll::Count;
            if (!literal(k,2,"MechCurrentlySucking") || !literal(k,6,"ApplyImpulse") ||
                !literal(k,10,"math") || !literal(k,13,"random")) return Roll::Count;
            if (index==18 && operands==0x20208) return Roll::SuctionPower;
            if (index==27 && operands==0x60209) return Roll::SuctionDirection;
        } else if (fight==Fight::Ride) {
            if (index==13 && operands==0x60202 && literal(k,1,"GetNumPlayers") &&
                literal(k,5,"math") && literal(k,8,"random") &&
                literal(k,12,"Index To Spawn") && literal(k,13,"ForceSpawn")) return Roll::Thinner;
            if (index==11 && operands==0x60203 && literal(k,0,"AnimEvent_Type") &&
                literal(k,3,"OswaldTarget") && literal(k,4,"math") && literal(k,7,"random") &&
                literal(k,10,"NewRideFinished")) return Roll::Target;
            if ((index==47 || index==56) && operands==0x40200 &&
                literal(k,0,"spiderBoss_IgnoreHit") && literal(k,32,"spiderBoss_HasReachedTopPlatform") &&
                literal(k,36,"spiderBoss_RandomAttack") && literal(k,37,"math") && literal(k,40,"random"))
                return index==47?Roll::SpiderLow:Roll::SpiderHigh;
        }
    } __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return Roll::Count;
    }
    return Roll::Count;
}

// MT_GetTurretRandom has already checked its component and advanced
// its own generator. Zero signals failure on the 1..6 patrol path. Keep
// that result and the unrelated 0..1 taunt selection intact.
inline void __fastcall turretResult(void* binding,void*,int value) {
    if (active && active->fight==Fight::Prescott && value>=1 && value<=6 &&
        identify(*reinterpret_cast<void**>(static_cast<uint8_t*>(binding)+4),active->fight,true)==Roll::TurretPatrol)
        value=1+int(active->sample(Roll::TurretPatrol,0)%6);
    pushNumber(binding,value);
}

// At the single E8 inside HKS math.random, the VM argument is above
// two local words, saved ESI, and the two return addresses. Always consume
// the retail draw once. The game still validates arguments and scales it.
__declspec(noinline) inline int __cdecl sample() {
    int retail=original();
    if (!active) return retail;
    auto stack=static_cast<void**>(_AddressOfReturnAddress());
    auto site=identify(stack[5],active->fight);
    return int(active->sample(site,unsigned(retail)));
}
#endif
}
