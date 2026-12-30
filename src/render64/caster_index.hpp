#pragma once
#include "render_ipc.hpp"
#include <array>
#include <cstdint>

namespace em2dx::render64 {
// Indices survive vector growth. Keep the original traversal and eviction
// order and always compare the complete key, even on a hash collision.
template<unsigned Limit,bool scenery>
struct CasterIndex {
    using Draw=render_ipc::SceneDrawCmd;
    static_assert(Limit<65535 && (Limit&(Limit-1))==0);
    std::array<uint16_t,2*Limit> head{};
    std::array<uint16_t,Limit> next;
    static unsigned bucket(const Draw& d) {
        uint64_t x=d.mesh_hash ^ (uint64_t(d.start_index)<<32);
        if constexpr (scenery) x^=uint64_t(d.object_id)*0x9e3779b1u+uint32_t(d.base_vertex);
        x^=x>>33;
        x*=0xff51afd7ed558ccdull;
        return unsigned(x^(x>>32))&(2*Limit-1);
    }
    void add(const Draw& d,unsigned index) {
        auto& h=head[bucket(d)];
        next[index]=h;
        h=uint16_t(index+1);
    }
    template<class Get> unsigned find(const Draw& d,Get get) const {
        for(unsigned i=head[bucket(d)];i;i=next[i-1]) {
            const Draw& candidate=get(i-1);
            if (candidate.mesh_hash==d.mesh_hash && candidate.start_index==d.start_index &&
                (!scenery || (candidate.object_id==d.object_id && candidate.base_vertex==d.base_vertex)))
                return i-1;
        }
        return Limit;
    }
};
}
