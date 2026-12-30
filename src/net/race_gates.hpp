#pragma once
#include "vehicle_sync.hpp"
#include "race_sync.hpp"

namespace em2dx::net::cars {
// AUT_PlayerHitsArea02/03 only update LastRaceTag. The shared lap
// line has additional side effects and needs its own proof below.
inline unsigned nextArea(const Race& r) {
    const unsigned first=r.event<=4?3:2;
    return r.gate==1?first:r.gate==first?5-first:0;
}

// AUT_PlayerHitsLap returns to gate 1 even on a backwards crossing.
// Only accept an ordered, non-finishing lap. A trial crossing that
// would call AUT_TimeTrialFinish must always come from actual gameplay.
inline unsigned lapPhase(const Race& r) {
    if (r.gate!=(r.event<=4?2:3)) return 0;
    switch (r.event) {
    case 2: return 2; // First derby opens more obstacles on lap one.
    case 3: case 5: case 7: return r.phase==1?2:0;
    case 4: case 6: case 8: return r.phase==1?1:0;
    default: return 0;
    }
}

struct GateRecovery {
    uint32_t run{},partner{};
    unsigned area{},driver{},ticks{},event{},approach{};
    float localLeft{},hostLeft{};
    bool sent{};

    void interrupt() {ticks=driver=approach=0;localLeft=hostLeft=0;}

    // Require the same car on both PCs near the authored trigger. Allow
    // for a car's footprint and a few frames of travel past the volume.
    static unsigned witness(unsigned gate,const Pair& here,const Pair& there) {
        const Point center=gate==1?Point{26.2f,3.8f,37.1f}:gate==2?Point{-102.8f,.4f,-42}:Point{6.9f,-2.5f,-61};
        const Point reach=gate==1?Point{10,6,7}:gate==2?Point{11,6,7}:Point{7,6,13};
        auto inside=[&](Point p) {
            auto d=sub(p,center);
            return std::abs(d.x)<=reach.x && std::abs(d.y)<=reach.y && std::abs(d.z)<=reach.z;
        };
        for (unsigned i=0;i<2;++i) {
            const auto& a=here.slot[i];
            const auto& b=there.slot[i];
            if (a.phase==2 && b.phase==2 && inside(a.pos) && inside(b.pos) &&
                distance2(a.pos,b.pos)<=36) return i+1;
        }
        return 0;
    }

    template<class Touch>
    bool observe(uint64_t level,const Race& local,const Race& host,const Pair& here,const Pair& there,
                 unsigned elapsed,unsigned age,unsigned rate,Touch touch) {
        if (!local.valid(true,false) || !host.valid(true,true) || !local.paired(host) ||
            level!=(host.event%2?travel::trial:travel::derby) ||
            rate<30 || rate>120 || age>rate/5 || !elapsed || elapsed>rate/5 ||
            here.slot[0].phase!=2 || there.slot[0].phase!=2 ||
            local.left<=.5f || host.left<=.5f || std::abs(local.left-host.left)>1.f) {
            interrupt();
            return false;
        }
        if (local.run!=run || host.run!=partner || local.event!=event) {
            *this={};
            run=local.run;
            partner=host.run;
            event=local.event;
        }
        if (local.gate==host.gate && local.phase==host.phase) {
            interrupt();
            sent=false;
            if (lapPhase(local)) approach=local.phase;
            return false;
        }
        const bool lap=host.gate==1;
        if (lap) {
            // A transition to phase 2 proves a completed lap even if a
            // reconnect hid the last gate. Same-phase derby laps have no
            // counter, so require both PCs at the final gate beforehand.
            if (lapPhase(local)!=host.phase ||
                (host.phase==local.phase && approach!=local.phase)) {
                interrupt();
                return false;
            }
        } else {
            approach=0;
            if (local.phase!=host.phase || nextArea(local)!=host.gate) {
                interrupt();
                return false;
            }
        }
        if (sent) {interrupt();return false;}
        const unsigned car=witness(host.gate,here,there);
        if (!car) {interrupt();return false;}
        const bool advancing=car==driver && area==host.gate && local.left<localLeft && host.left<hostLeft &&
            localLeft-local.left<.4f && hostLeft-host.left<.4f;
        ticks=advancing?ticks+elapsed:0;
        area=host.gate;
        driver=car;
        localLeft=local.left;
        hostLeft=host.left;
        if (ticks*1000<150*rate) return false;
        sent=touch(area,driver);
        interrupt();
        return sent;
    }
};
}
