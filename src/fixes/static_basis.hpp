#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace em2dx::scene {
struct TangentRange {
    uint32_t first{},length{};
    int32_t base{};
    bool operator==(const TangentRange&) const = default;
    bool fits(unsigned size) const {
        return length && length%3==0 && first<=size && length<=size-first;
    }
    uint64_t key(uint64_t binding) const {
        for (uint32_t v:{0x52414e47u,first,length,uint32_t(base)})
            binding=(binding^v)*1099511628211ull;
        return binding;
    }
};

// The packed static vertex contains position, normal, UV, color, UV2 and
// signed tangent. Repair only absent directions. Never weld authored seams.
inline unsigned repair_static_tangents(float* vertices,unsigned count,const uint8_t* indices,
                                       unsigned capacity,bool wide,TangentRange range) {
    if (!range.fits(capacity)) return 0;
    const unsigned bytes=wide?4:2;
    indices+=size_t(range.first)*bytes;
    const unsigned length=range.length;
    constexpr unsigned stride=18;
    struct Candidate { float t[3]{}, sign{}, area{}; };
    std::vector<Candidate> best(count);
    auto dot=[](const float* a,const float* b) {
        return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
    };
    auto cross=[](float* d,const float* a,const float* b) {
        for (int k=0;k<3;++k) d[k]=a[(k+1)%3]*b[(k+2)%3]-a[(k+2)%3]*b[(k+1)%3];
    };
    for (unsigned i=0;i+2<length;i+=3) {
        unsigned ids[3]{};
        bool valid=true;
        for (unsigned k=0;k<3;++k) {
            uint32_t raw=0;
            std::memcpy(&raw,indices+size_t(i+k)*bytes,bytes);
            const int64_t id=int64_t(raw)+range.base;
            if (id<0 || id>=count) { valid=false; break; }
            ids[k]=unsigned(id);
        }
        if (!valid) continue;
        const auto a=vertices+stride*ids[0], b=vertices+stride*ids[1], c=vertices+stride*ids[2];
        const float du=b[6]-a[6],dv=b[7]-a[7],su=c[6]-a[6],sv=c[7]-a[7];
        const float det=du*sv-dv*su;
        if (!(std::abs(det)>1e-10f)) continue;
        float e[3],f[3],t[3],bit[3],face[3];
        for (int k=0;k<3;++k) {
            e[k]=b[k]-a[k]; f[k]=c[k]-a[k];
            t[k]=(sv*e[k]-dv*f[k])/det;
            bit[k]=(du*f[k]-su*e[k])/det;
        }
        cross(face,e,f);
        const float area=dot(face,face);
        // On shared corners use the largest incident valid triangle. This
        // avoids averaging opposite handedness from mirrored texture islands.
        for (auto id:ids) {
            auto v=vertices+stride*id;
            auto& out=best[id];
            if (dot(v+14,v+14)>.001f || !(area>out.area)) continue;
            const auto n=v+3;
            const float nn=dot(n,n);
            if (!(nn>1e-8f)) continue;
            // At a rounded corner N can lie in the incident triangle's
            // plane. Projecting dP/du would collapse an entire UV axis.
            // Rotate the face frame to N so both axes keep their lengths.
            const float orientation=dot(face,n)<0?-1.f:1.f;
            const float scale=orientation/std::sqrt(area);
            float from[3],to[3],axis[3],delta[3],second[3],u[3],binormal[3];
            for (int k=0;k<3;++k) {
                from[k]=face[k]*scale;
                to[k]=n[k]/std::sqrt(nn);
            }
            cross(axis,from,to);
            cross(delta,axis,t);
            cross(second,axis,delta);
            const float denom=1+dot(from,to);
            for(int k=0;k<3;++k) u[k]=t[k]+delta[k]+second[k]/denom;
            const float len=std::sqrt(dot(u,u));
            cross(binormal,t,from);
            const float side=dot(binormal,bit);
            if (!(len>1e-8f) || !std::isfinite(len) || !std::isfinite(side) || side==0) continue;
            for(int k=0;k<3;++k) out.t[k]=u[k]/len;
            out.sign=side<0?-1.f:1.f;
            out.area=area;
        }
    }
    unsigned fixed=0;
    for (unsigned i=0;i<count;++i) if (best[i].area>0) {
        auto v=vertices+stride*i;
        std::memcpy(v+14,best[i].t,12);
        v[17]=best[i].sign;
        ++fixed;
    }
    return fixed;
}
}
