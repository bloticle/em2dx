#pragma once
#include <cstring>

namespace em2dx::coop {
// CE71D0 advances the wall timer at +54 even when a frame is refused.
// On accept it computes dt at +5c and commits +58 to +88 (CE7332).
// Keep wall sampling intact while the simulation waits for a partner.
struct CoopClock {
    static float previous(const void* app) {
        float value;
        std::memcpy(&value,static_cast<const unsigned char*>(app)+0x88,sizeof value);
        return value;
    }
    static bool commit(void* app,float previousTime,unsigned hz,bool waiting,float* interval) {
        if (!waiting && !hz) return true;
        auto data=static_cast<unsigned char*>(app);
        const float dt=waiting?0.f:1.f/hz;
        const float elapsed=previousTime+dt;
        std::memcpy(data+0x58,&elapsed,sizeof elapsed);
        std::memcpy(data+0x88,&elapsed,sizeof elapsed);
        std::memcpy(data+0x5c,&dt,sizeof dt);
        if (waiting && interval) *interval=.010f;
        return !waiting;
    }
};
}
