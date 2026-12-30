#pragma once
#include "paint_surfaces.hpp"
#include <algorithm>
#include <cmath>

namespace em2dx::net {
inline uint8_t strokeSample(float value,float limit) {
    if (!(limit>=0.01f && limit<=1024.f && value>=0 && value<limit)) return 0;
    if (!value) return 1;
    return uint8_t(1+std::clamp(int(value/limit*254.f+0.5f),1,253));
}

// The native accumulator changes collision through its caller on reaching
// the limit. Reserve the terminal state for the separate endpoint repair.
inline float strokeAdjustment(float value,float limit,uint8_t target) {
    if (!target || target==255 || !strokeSample(value,limit)) return 0;
    float goal=limit*((target-1)/254.f);
    float step=(std::min)(limit*.2f,.9f);
    return std::clamp(goal-value,-step,step);
}

struct StrokeRepair {
    static constexpr unsigned none=Surfaces::capacity;
    uint64_t since[Surfaces::maxStrokes]{},last{};
    int8_t pending[Surfaces::maxStrokes]{};
    uint32_t sequence{};
    unsigned cursor{};
    bool tracking{};

    unsigned poll(uint64_t now,uint32_t seq,SurfaceRoom room,const Surfaces& host,const Surfaces& local) {
        if (!room.strokes || !host.valid(room) || !local.valid(room)) {
            tracking=false;
            return none;
        }
        if (tracking && int32_t(seq-sequence)<=0) return none;
        unsigned selected=none;
        for (unsigned j=0;j<room.count;++j) {
            unsigned i=(cursor+j)%room.count;
            unsigned k=surfaceRefs[room.first+i].stroke;
            if (k>=room.strokes) continue;
            int want=host.stroke[k],have=local.stroke[k];
            int solid=host.get(i);
            // Ignore small differences during ordinary local decay. Finish
            // clearing a residue, but never restart a nearly faded stroke.
            if (!want || !have || solid!=local.get(i) || want==have ||
                (want!=1 && std::abs(want-have)<=10)) {
                pending[k]=0;
                continue;
            }
            int8_t request=int8_t((1+solid)*(want>have?1:-1));
            if (!tracking || now-last>250 || pending[k]!=request) {
                since[k]=now;
                pending[k]=request;
            } else if (selected==none && now-since[k]>=200) {
                selected=i;
            }
        }
        if (selected!=none) cursor=(selected+1)%room.count;
        tracking=true;
        sequence=seq;
        last=now;
        return selected;
    }
};
}
