#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace em2dx::render64 {

struct CrystalCenter {
    float x,y,z,radius; // Local position and half the longest local extent.
};

// Call once per *identified* crystal draw at upload. The input starts at
// the position attribute and first referenced index, in original CPU data.
// Material assignment and object-to-world transforms belong to the caller.
inline std::vector<CrystalCenter> crystal_centers(const void* vertices,unsigned vertexCount,
        unsigned stride,const void* indices,unsigned indexCount,bool wide,int base=0) {
    if (!vertices || !indices || stride<12 || !vertexCount || !indexCount ||
        indexCount%3 || indexCount>65535) return {};

    // Exact position welding joins the differently shaded sides of one
    // spike. Work on references so unused pool vertices never enter a box.
    using XYZ=std::array<float,3>;
    struct Corner { XYZ pos; unsigned tri; };
    std::vector<Corner> corners(indexCount);
    std::vector<unsigned> parent(indexCount/3);
    for (unsigned i=0;i<indexCount;++i) {
        uint32_t index=0;
        const auto* src=static_cast<const uint8_t*>(indices);
        if (wide) std::memcpy(&index,src+size_t(i)*4,4);
        else std::memcpy(&index,src+size_t(i)*2,2);
        int64_t vertex=int64_t(index)+base;
        if (vertex<0 || vertex>=vertexCount) return {};
        auto& c=corners[i];
        std::memcpy(c.pos.data(),static_cast<const uint8_t*>(vertices)+size_t(vertex)*stride,12);
        for (float f:c.pos) if (!std::isfinite(f)) return {};
        c.tri=parent[i/3]=i/3;
    }
    auto root=[&](unsigned i) {
        while (parent[i]!=i) {parent[i]=parent[parent[i]];i=parent[i];}
        return i;
    };
    std::sort(corners.begin(),corners.end(),[](const Corner& a,const Corner& b){return a.pos<b.pos;});
    for (unsigned i=1;i<indexCount;++i) if (corners[i].pos==corners[i-1].pos) {
        unsigned a=root(corners[i].tri),b=root(corners[i-1].tri);
        parent[a]=b;
    }
    struct Spike {
        XYZ lo,hi;
        void include(XYZ p) {
            for (unsigned k=0;k<3;++k) {
                lo[k]=(std::min)(lo[k],p[k]);
                hi[k]=(std::max)(hi[k],p[k]);
            }
        }
        XYZ middle() const {
            return {(lo[0]+hi[0])*.5f,(lo[1]+hi[1])*.5f,(lo[2]+hi[2])*.5f};
        }
        float size() const {
            return (std::max)({hi[0]-lo[0],hi[1]-lo[1],hi[2]-lo[2]});
        }
    };
    std::vector<unsigned> lookup(parent.size(),~0u);
    std::vector<Spike> spikes;
    for (const auto& c:corners) {
        auto& slot=lookup[root(c.tri)];
        if (slot==~0u) {
            if (spikes.size()>=256) return {}; // Bound pair work on fragmented input.
            slot=static_cast<unsigned>(spikes.size());
            spikes.push_back({c.pos,c.pos});
        } else spikes[slot].include(c.pos);
    }
    // Merged batches contain whole clusters tens of world units apart.
    // Group around each dominant spike without letting a chain of small
    // neighbors drag its center into a different cluster or an empty gap.
    std::sort(spikes.begin(),spikes.end(),[](const Spike& a,const Spike& b) {
        if (a.size()!=b.size()) return a.size()>b.size();
        return a.lo!=b.lo?a.lo<b.lo:a.hi<b.hi;
    });
    std::vector<bool> used(spikes.size());
    std::vector<CrystalCenter> result;
    for (unsigned i=0;i<spikes.size();++i) {
        if (used[i]) continue;
        const Spike& seed=spikes[i];
        float span=seed.size();
        if (!(span>1.e-6f)) break;
        if (!std::isfinite(span)) return {};
        XYZ p=seed.middle();
        Spike group=seed;
        for (unsigned j=i+1;j<spikes.size();++j) {
            if (used[j]) continue;
            const Spike& s=spikes[j];
            XYZ q=s.middle();
            float d2=0,gap2=0;
            for (unsigned k=0;k<3;++k) {
                float gap=(std::max)({0.f,seed.lo[k]-s.hi[k],s.lo[k]-seed.hi[k]});
                gap2+=gap*gap;
                d2+=(p[k]-q[k])*(p[k]-q[k]);
            }
            if (gap2>span*span*.16f || d2>span*span) continue;
            used[j]=true;
            group.include(s.lo);
            group.include(s.hi);
        }
        XYZ q=group.middle();
        // Keep the source on the dominant spike even in asymmetric fans.
        for (unsigned k=0;k<3;++k) q[k]=std::clamp(q[k],seed.lo[k],seed.hi[k]);
        for (float f:q) if (!std::isfinite(f)) return {};
        result.push_back({q[0],q[1],q[2],group.size()*.5f});
    }
    return result;
}
}
