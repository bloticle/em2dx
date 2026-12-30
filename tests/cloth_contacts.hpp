#pragma once
#include <algorithm>
#include <array>
#include <vector>
#include <cstdint>
#include <cstdio>

// Offline regression check for crossings. Input supplies welded indices,
// outer faces first, then the inside of both cuffs and the leg meshes.
namespace cloth_test {
struct Vec {float x,y,z;};
inline Vec operator-(Vec a, Vec b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
inline float dot(Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline Vec cross(Vec a, Vec b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
struct Face {uint16_t ix[3];};
struct Tri {
    Vec p[3],lo,hi;
    bool separate(const Tri& b) const {
        return hi.x<b.lo.x || hi.y<b.lo.y || hi.z<b.lo.z || lo.x>b.hi.x || lo.y>b.hi.y || lo.z>b.hi.z;
    }
    bool pierces(const Tri& t) const {
        const Vec a=t.p[1]-t.p[0],b=t.p[2]-t.p[0],n=cross(a,b);
        for (int k=0;k<3;++k) {
            const Vec from=p[k]-t.p[0],to=p[(k+1)%3]-t.p[0];
            const float d=dot(from,n),e=dot(to,n);
            if (d*e>=0) continue;
            const Vec q=cross(from,to);
            float u=dot(q,b)/(d-e),v=-dot(q,a)/(d-e);
            if (u>0 && v>0 && u+v<1) return true;
        }
        return false;
    }
};
inline int contacts() {
    uint32_t h[3];
    if (fread(h,sizeof(h),1,stdin)!=1 || h[0]!=5169 || h[1]>h[2] || h[2]>8448) return 6;
    std::vector<Face> faces(h[2]);
    if (fread(faces.data(),sizeof(Face),h[2],stdin)!=h[2]) return 7;
    for (auto& face:faces) for (auto j:face.ix) if (j>=h[0]) return 8;
    Vec points[5169];
    std::vector<Tri> tris(h[2]);
    while (fread(points,sizeof(points),1,stdin)==1) {
        for (unsigned i=0;i<h[2];++i) {
            auto& t=tris[i];
            for (int j=0;j<3;++j) t.p[j]=points[faces[i].ix[j]];
            auto a=t.p[0],b=t.p[1],c=t.p[2];
            t.lo={std::min({a.x,b.x,c.x}),std::min({a.y,b.y,c.y}),std::min({a.z,b.z,c.z})};
            t.hi={std::max({a.x,b.x,c.x}),std::max({a.y,b.y,c.y}),std::max({a.z,b.z,c.z})};
        }
        for (unsigned i=0;i<h[1];++i) for(unsigned j=i+1;j<h[2];++j) {
            const auto& a=tris[i];const auto& b=tris[j];
            if (a.separate(b)) continue;
            bool adjacent=false;
            for (auto k:faces[i].ix) for (auto m:faces[j].ix) adjacent|=k==m;
            if (!adjacent && (a.pierces(b)||b.pierces(a))) {
                uint16_t pair[]={uint16_t(i),uint16_t(j)};
                fwrite(pair,sizeof(pair),1,stdout);
            }
        }
        uint32_t sentinel=~0u;
        fwrite(&sentinel,sizeof(sentinel),1,stdout);
    }
    return 0;
}
}
