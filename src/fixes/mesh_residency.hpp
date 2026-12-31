#pragma once
#include "../render64/asset_arena.hpp"

namespace em2dx::scene {
// Producer-only. Retire byte ranges at frame completion, never during a draw.
// IDs remain unique until a generation change, including on the GPU.
struct MeshResidency {
    static constexpr unsigned capacity=render_ipc::kMaxMeshAssets;
    struct Span { unsigned offset,size; };
    Span holes[capacity]{};
    uint64_t keys[capacity]{},seen[capacity]{};
    unsigned count{},scan{},reused{},available{};
    void touch(unsigned id,uint64_t frame) { if (id && id<=capacity) seen[id-1]=frame; }
    void release(Span s) {
        available+=s.size;
        unsigned i=0;
        while(i<count && holes[i].offset<s.offset) ++i;
        if(i && holes[i-1].offset+holes[i-1].size==s.offset) {
            --i;
            holes[i].size+=s.size;
        } else {
            memmove(holes+i+1,holes+i,(count-i)*sizeof(Span));
            holes[i]=s;
            ++count;
        }
        if(i+1<count && holes[i].offset+holes[i].size==holes[i+1].offset) {
            holes[i].size+=holes[i+1].size;
            memmove(holes+i+1,holes+i+2,(count-i-2)*sizeof(Span));
            --count;
        }
    }
    bool take(unsigned bytes,unsigned& offset) {
        if (!bytes || bytes>available) return false;
        const unsigned size=(bytes+15u)&~15u;
        unsigned best=count;
        for(unsigned i=0;i<count;++i)
            if(holes[i].size>=size && (best==count || holes[i].size<holes[best].size)) best=i;
        if(best==count) return false;
        auto& s=holes[best];
        offset=s.offset;
        s.offset+=size;
        s.size-=size;
        available-=size;
        reused+=size;
        if(!s.size) {
            --count;
            memmove(holes+best,holes+best+1,(count-best)*sizeof(Span));
        }
        return true;
    }
    template<class Cache>
    void collect(render_ipc::AssetArena& arena,Cache& cache,uint64_t frame) {
        // Limit extra GPU residency since the helper retains retired IDs.
        if(arena.data_write_cursor<render_ipc::kAssetDataBytes/4 ||
           reused>=64u*1024*1024 || available>=24u*1024*1024) return;
        const unsigned n=arena.mesh_count;
        for(unsigned j=0;j<16 && j<n;++j) {
            if(scan>=n) scan=0;
            const unsigned i=scan++;
            auto& e=arena.meshes[i];
            if(e.ready!=2 || frame<=seen[i] || frame-seen[i]<240) continue;
            auto it=cache.find(keys[i]);
            if(it==cache.end() || it->second!=i+1) continue;
            const unsigned end=e.ib_data_offset+((e.ib_bytes+15u)&~15u);
            if(end<=e.vb_data_offset || end>arena.data_write_cursor) continue;
            cache.erase(it);
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&e.ready),0);
            release({e.vb_data_offset,end-e.vb_data_offset});
        }
    }
    void reset() { count=scan=reused=available=0; }
};
}
