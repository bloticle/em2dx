#pragma once
#include <cmath>

namespace em2dx::net {
// The horizontal camera basis used for walking. Zero means that the
// controller didn't sample a free camera during this simulation tick.
struct Heading {
    float x{},z{};
    bool present() const {
        const float squared=x*x+z*z;
        return squared>=.999f && squared<=1.001f;
    }
    bool valid() const {return (!x && !z) || present();}
    static Heading project(float x,float z) {
        float length=std::sqrt(x*x+z*z);
        if (!(length>1e-6f && length<=1.001f)) return {};
        return {x/length,z/length};
    }
};

// A single missing free-camera sample during a continuous walk must
// not rotate the remote stick into the other machine's camera basis.
struct WalkBasis {
    Heading last{};
    unsigned missing{};
    Heading sample(Heading current,bool walking,unsigned hz) {
        if (!walking) { *this={}; return current; }
        if (current.present()) { last=current;missing=0;return current; }
        if (last.present() && ++missing*20<=hz) return last;
        *this={};
        return {};
    }
};
}
