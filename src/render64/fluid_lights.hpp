#pragma once
#include "shm_transport.hpp"
#include <DirectXMath.h>
#include <algorithm>
#include <cmath>

namespace em2dx::render64::bindings {
struct WorldFluids {
    using Vec=DirectX::XMFLOAT4;
    using Source=render_ipc::FluidSource;
    // The IPC payload is unchanged. Material lights are collected in the
    // helper and must still fit when the entire stream payload is occupied.
    static constexpr unsigned capacity=render_ipc::kMaxFluids+96;
    static constexpr unsigned pages=capacity/32;
    static_assert(capacity==192 && pages==6);
    // Contiguous types avoid 32-bit shift aliases between pages.
    uint32_t count{},brush{},electric{},sockets{};
    struct Cylinder { Vec origin,segment,energy; } lights[capacity]{};
    uint32_t bins[pages][64][4]{};

    WorldFluids(const Source* src,unsigned n,Vec eye,unsigned firstSocket=capacity,
                unsigned stageBegin=capacity,unsigned stageCount=0) {
        if (!src || n>capacity) return;
        struct Candidate { const Source* s; float distance,length2; bool socket; };
        Candidate pool[capacity];
        unsigned valid=0;
        if (!std::isfinite(eye.x+eye.y+eye.z)) eye={};
        for (unsigned i=0;i<n;++i) {
            const auto& s=src[i];
            if (!(s.gain>0 && s.gain<=2 && s.radius>0 && s.radius<=8 &&
                (s.brush==0 || s.brush==1 || s.brush==2))) continue;
            float length2=0, dot=0;
            const float cam[]={eye.x,eye.y,eye.z};
            bool ok=true;
            for (unsigned j=0;j<3;++j) {
                ok &= s.rgb[j]>=0 && s.rgb[j]<=1;
                float v=s.b[j]-s.a[j];
                length2+=v*v;
                dot+=v*(cam[j]-s.a[j]);
            }
            if (!ok || !(length2>.00001f && length2<=10000)) continue;
            const float t=std::clamp(dot/length2,0.f,1.f);
            float d2=0;
            for (unsigned j=0;j<3;++j) {
                float d=s.a[j]+(s.b[j]-s.a[j])*t-cam[j];
                d2+=d*d;
            }
            if (std::isfinite(d2)) pool[valid++]={&s,d2,length2,!s.brush && i>=firstSocket && i-firstSocket<6};
        }
        std::sort(pool,pool+valid,[](const Candidate& a,const Candidate& b){
            if (a.s->brush!=b.s->brush) return a.s->brush>b.s->brush;
            if (a.socket!=b.socket) return a.socket>b.socket;
            // Only the leading bolt is used for the air halo. Keep the
            // stationary lights in world order as the camera passes them.
            if (a.s->brush==2 && a.distance!=b.distance) return a.distance<b.distance;
            for (unsigned i=0;i<3;++i) {
                if (a.s->a[i]!=b.s->a[i]) return a.s->a[i]<b.s->a[i];
                if (a.s->b[i]!=b.s->b[i]) return a.s->b[i]<b.s->b[i];
            }
            return a.s->gain>b.s->gain;
        });
        for (;count<valid;++count) {
            const auto& c=pool[count];
            const auto& s=*c.s;
            const bool arc=s.brush==2, spray=s.brush==1;
            electric+=arc;
            sockets+=c.socket;
            brush+=spray;
            // Only the renderer can mark an area source. Keep IPC particles
            // and material emitters at their original radii.
            const bool stage=unsigned(c.s-src)-stageBegin<stageCount;
            const float core=stage?s.radius:arc?.52f:spray?.32f:std::clamp(s.radius*1.45f,.32f,1.25f);
            // The bridge scales the authored .52/.32 radii with the range sliders.
            // Keep the luminous core fixed and use the same extent for binning and falloff.
            const float range=stage?4.5f*core:arc?5.8f*std::clamp(s.radius/.52f,.02f,2.f):
                              spray?3.2f*std::clamp(s.radius/.32f,.02f,2.f):
                              std::clamp(core*7.5f,3.f,8.f);
            float len=std::sqrt(c.length2);
            // Keep bends made of many short, bright pieces from blowing out.
            const float gain=s.gain*(arc?13.f:spray?11.f:7.f*len/(len+core));
            lights[count]={{s.a[0],s.a[1],s.a[2],1.f/(range*range)},
                {s.b[0]-s.a[0],s.b[1]-s.a[1],s.b[2]-s.a[2],1.f/c.length2},
                {s.rgb[0]*gain,s.rgb[1]*gain,s.rgb[2]*gain,core}};
            const float mid[]={.5f*(s.a[0]+s.b[0])-eye.x,.5f*(s.a[1]+s.b[1])-eye.y,
                .5f*(s.a[2]+s.b[2])-eye.z};
            float far2=0;
            for (unsigned j=0;j<3;++j) {
                float edge=std::abs(mid[j])+.5f*std::abs(s.b[j]-s.a[j]);
                far2+=edge*edge;
            }
            // The radial minimum can be inside the segment.
            for (unsigned j=0;j<4;++j) {
                float half=j<3?.5f*std::abs(s.b[j]-s.a[j]):0.f;
                float lo=j<3?mid[j]-half:std::sqrt(c.distance);
                float hi=j<3?mid[j]+half:std::sqrt(far2);
                auto bin=[&](float x){return unsigned(std::clamp(x*.5f+(j==3?0.f:32.f),0.f,63.f));};
                unsigned end=eye.w?bin(hi+range+.125f):63;
                for (unsigned k=eye.w?bin(lo-range-.125f):0;k<=end;++k)
                    bins[count/32][k][j]|=1u<<(count%32);
            }
        }
    }
};
static_assert(sizeof(WorldFluids)==16+192*48+6*64*16);
}
