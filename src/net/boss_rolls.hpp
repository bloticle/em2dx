#pragma once
#include <cstdint>

namespace em2dx::net {
enum class Fight:uint32_t { None, Dragon, Prescott, Ride };

// Independent positions for each verified script instruction. An impulse
// in a loop must never consume the next attack or target selection.
enum class Roll:unsigned {
    Shock, Patrol, SuctionPower, SuctionDirection, Thinner, Target,
    SpiderLow, SpiderHigh, TurretPatrol, Count
};
constexpr unsigned rollCount=unsigned(Roll::Count);
constexpr Fight rollFight(Roll site) {
    return site<=Roll::Patrol ? Fight::Dragon :
           (site<=Roll::SuctionDirection || site==Roll::TurretPatrol) ? Fight::Prescott :
           site<Roll::Count ? Fight::Ride : Fight::None;
}
struct RollPositions {
    uint32_t next[rollCount]{};
    bool valid(Fight fight) const {
        for (unsigned i=0;i<rollCount;++i)
            if (next[i] && rollFight(Roll(i))!=fight) return false;
        return true;
    }
};

struct BossRolls {
    uint64_t session{},level{};
    Fight fight{};
    RollPositions positions{};
    struct Drift {uint64_t since{}; uint32_t local{},host{};};
    Drift drift[rollCount]{};
    uint64_t lastSample{};

    void enter(uint64_t id,uint64_t room,Fight which) {
        if (session==id && level==room && fight==which) return;
        *this={};
        session=id;level=room;fight=which;
    }
    unsigned sample(Roll site,unsigned original) {
        if (!session || !level || site>=Roll::Count || rollFight(site)!=fight) return original;
        const uint32_t index=positions.next[unsigned(site)]++;
        // Counter-based SplitMix64 finalizer. Feed the original 15-bit
        // range into the game's existing modulo and Lua argument handling.
        uint64_t x=session+0x9e3779b97f4a7c15ull*level;
        x^=(uint64_t(unsigned(site)+1)<<32)|index;
        x=(x^(x>>30))*0xbf58476d1ce4e5b9ull;
        x=(x^(x>>27))*0x94d049bb133111ebull;
        return unsigned((x^(x>>31))>>49);
    }
    // A delayed player can still be about to make the same decision. Only
    // repair a mismatch after BOTH counters stayed still for 1.5 seconds
    // of fresh samples. Never replay an action or invoke a script here.
    unsigned align(const RollPositions& host,uint64_t now) {
        unsigned adjusted=0;
        for (unsigned i=0;i<rollCount;i++) {
            auto& d=drift[i];
            auto& local=positions.next[i];
            auto remote=host.next[i];
            if (rollFight(Roll(i))!=fight || local==remote) d={};
            else if (!d.since || now-lastSample>350 || d.local!=local || d.host!=remote)
                d={now,local,remote};
            else if (now-d.since>=1500) {
                local=remote;
                d={};
                adjusted|=1u<<i;
            }
        }
        lastSample=now;
        return adjusted;
    }
};
}
