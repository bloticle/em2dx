#pragma once
#include "coop_surfaces.hpp"
#include "../net/paint_strokes.hpp"

namespace em2dx::coop::strokes {
using players::Object;
using players::field;

inline bool verified(const players::Game& g) {
    return surfaces::verified(g) &&
        g.match(0x9d3076,"\x83\xbe\x90\x00\x00\x00\x00") &&
        g.match(0x9d3099,"\x80\x7e\x60\x00\x74\x0d") &&
        g.match(0x9d30ac,"\x50\xe8\x5e\xb0\xf9\xff\x83\xc4\x04\x8b\x4e\x30") &&
        g.match(0x9d30ba,"\x80\x79\x4d\x00") &&
        g.match(0x96e110,"\x8b\x4c\x24\x04\x85\xc9\x75\x03\x33\xc0\xc3\x8b\x41\x4c") &&
        g.match(0x96c480,"\x55\x8b\xec\x83\xe4\xf0\x8b\x45\x08\xd9\xee\x83\xec\x20") &&
        g.match(0x9d5240,"\xd9\xee\x8b\xc1\x8b\x4c\x24\x04\x89\x08") &&
        g.match(0x9d2dc0,"\x51\x56\x8b\xf1\x8b\x4c\x24\x14\xd9\x46\x40") &&
        g.match(0x9d2dd3,"\xd9\x46\x0c\xeb\x03\xd9\x46\x08") &&
        g.match(0x9d2ec6,"\x50\xe8\x94\xf2\xff\xff\x32\xc0\x5e\x59\xc2\x10\x00") &&
        g.match(0x9d21e6,"\x8d\x56\x20\x52\x8d\x5e\x30\x53\x57");
}

struct Counter {
    Object data{};
    float amount{},limit{};
    uint8_t sample() const {return net::strokeSample(amount,limit);}
};

inline Counter read(Object actor,Object body,int solid) {
    auto owner=field<Object>(body,0x30);
    auto data=field<Object>(body,0x90);
    if (!owner || owner+8!=actor || !data || field<Object>(data,0)!=actor ||
        field<uint8_t>(body,0x60) || field<uint8_t>(owner,0x4d)) return {};
    return {data,field<float>(data,0x40),field<float>(data,solid?0xc:8)};
}

inline bool adjust(const surfaces::Engine& scene,const net::SurfaceRef& ref,int solid,
                   uint8_t expected,uint8_t target) {
    Object body=nullptr;
    auto actor=scene.lookup(ref);
    if (scene.value(actor,ref,!solid && target>expected,&body)!=solid || !body) return false;
    auto counter=read(actor,body,solid);
    auto data=counter.data;
    // Don't overwrite a pending local hit or start an effect while the
    // guest's normal brush is still draining the hit into the counter.
    if (!data || counter.sample()!=expected || field<float>(data,0x44)!=0.f ||
        field<float>(data,0x4c)!=0.f) return false;
    float delta=net::strokeAdjustment(counter.amount,counter.limit,target);
    if (!delta || !(counter.amount+delta<counter.limit)) return false;
    const auto& g=scene.base.g;
    using Scene=Object(__cdecl*)(Object);
    auto graph=reinterpret_cast<Scene>(g.at(0x96e110))(actor);
    if (!graph) return false;
    if (!counter.amount) {
        // 9D5240 leaves the first contact point uninitialized. For a
        // completely missed hit, supply local contact data as 9D36F5 does.
        // Neither arbitrary coordinates nor source IDs come from the peer.
        struct alignas(16) Vec {float x,y,z,w;};
        Vec center{},up{0,1,0,0};
        using Position=void(__cdecl*)(Object,Vec*);
        reinterpret_cast<Position>(g.at(0x96c480))(actor,&center);
        for (float v:{center.x,center.y,center.z,center.w})
            if (!(std::abs(v)<100000.f)) return false;
        std::memcpy(data+0x20,&up,sizeof(up));
        std::memcpy(data+0x30,&center,sizeof(center));
    }
    using Accumulate=uint8_t(__thiscall*)(Object,float,int,int,Object);
    return !reinterpret_cast<Accumulate>(g.at(0x9d2dc0))(data,delta,1-solid,solid,graph);
}
}
