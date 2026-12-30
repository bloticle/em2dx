#pragma once
#include "party_sync.hpp"
#include "campaign_travel.hpp"
#include <algorithm>

namespace em2dx::net::cars {
inline constexpr uint64_t track=travel::town;
inline Point add(Point a,Point b) {return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline Point sub(Point a,Point b) {return {a.x-b.x,a.y-b.y,a.z-b.z};}
inline Point scale(Point a,float k) {return {a.x*k,a.y*k,a.z*k};}
inline float dot(Point a,Point b) {return a.x*b.x+a.y*b.y+a.z*b.z;}
inline Point cross(Point a,Point b) {
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
inline Point unit(Point v) {return scale(v,1.f/std::sqrt(dot(v,v)));}
inline Point mix(Point a,Point b,float t) {return add(a,scale(sub(b,a),t));}

// Two fixed slots in script order. A starting vehicle owns its passenger
// but the ignition sequence still owns the transform. Never send a handle.
struct Car {
    uint32_t phase{};
    Point pos{},x{},y{},velocity{},spin{};
    bool valid() const {
        if (phase<2) return distance2(pos,{})==0 && distance2(x,{})==0 && distance2(y,{})==0 &&
            distance2(velocity,{})==0 && distance2(spin,{})==0;
        return phase==2 && sane(pos) && std::abs(dot(x,x)-1)<.005f && std::abs(dot(y,y)-1)<.005f &&
            std::abs(dot(x,y))<.005f && dot(velocity,velocity)<150*150 && dot(spin,spin)<100*100;
    }
};
struct Pair {
    Car slot[2]{};
    unsigned riders() const {return unsigned(slot[0].phase!=0) | (unsigned(slot[1].phase!=0)<<1);}
    bool valid(bool driving) const {
        return (!slot[0].phase || driving) && slot[0].valid() && slot[1].valid();
    }
};
static_assert(sizeof(Pair)==128);

struct History {
    // Replay only the short local displacement since Oswald's acknowledged
    // input. Discard that lead on a respawn, reversal or a second collision.
    struct Sample {uint32_t tick;Point pos,velocity;};
    Sample samples[64]{};
    void remember(uint32_t tick,const Car& c) {
        samples[tick%64]={tick,c.pos,c.velocity};
    }
    Point target(const Car& local,const Car& host,uint32_t tick,uint32_t ack,unsigned hz) const {
        const auto& s=samples[ack%64];
        if (!ack || s.tick!=ack || tick-ack>hz/5 || tick-ack>=64 ||
            distance2(host.velocity,s.velocity)>16 || distance2(local.velocity,s.velocity)>36 ||
            distance2(s.pos,local.pos)>64) return host.pos;
        return add(host.pos,sub(local.pos,s.pos));
    }
    void applied(uint32_t ack,Point delta) {
        for (auto& s:samples) if (s.tick && s.tick-ack<64) s.pos=add(s.pos,delta);
    }
};

// Preserve local suspension motion below the noise floor. Large collisions
// restore the full basis, including pitch and roll on banked sections.
struct Correction {
    Car next{};
    bool pose{},linear{},angular{};
};
inline Correction plan(const Car& local,const Car& host,Point target,unsigned hz) {
    Correction out{};
    if (local.phase!=2 || host.phase!=2 || !local.valid() || !host.valid() || !sane(target) ||
        distance2(local.pos,host.pos)>1600 || distance2(local.pos,target)>1600) return out;
    float d=distance2(local.pos,target);
    float alignment=(std::min)(dot(local.x,host.x),dot(local.y,host.y));
    bool hard=d>4 || alignment<.72f;
    float t=hard?1.f:1.f-std::pow(.68f,60.f/std::clamp(hz,30u,120u));
    out.pose=d>.0144f || alignment<.998f;
    out.linear=distance2(local.velocity,host.velocity)>.16f;
    out.angular=distance2(local.spin,host.spin)>.04f;
    auto& c=out.next;
    c.phase=2;
    c.pos=out.pose?mix(local.pos,target,t):local.pos;
    c.x=unit(mix(local.x,host.x,t));
    auto y=mix(local.y,host.y,t);
    c.y=unit(sub(y,scale(c.x,dot(c.x,y))));
    c.velocity=mix(local.velocity,host.velocity,t);
    c.spin=mix(local.spin,host.spin,t);
    return c.valid()?out:Correction{};
}
} // namespace em2dx::net::cars
