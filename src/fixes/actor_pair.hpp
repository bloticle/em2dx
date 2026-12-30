#pragma once
#include "actor_pose_bridge.hpp"
#include "actor_page.hpp"

namespace em2dx::scene::curves {
// One per actor. Geometry is built at depth time using only the previous
// color layout plus this frame's skin writes. The later color pass may
// consume that exact mesh once, after checking the pose and topology.
class ActorPair {
    PoseBridge bridge;
    ActorPage page;
    Mesh mesh;
    std::vector<Vertex> layout;
    std::vector<uint32_t> topology;
    std::span<const Vertex> prediction;
    uint64_t pending{},last{};
    float projection[16]{},palette[24]{};
public:
    bool learn(const Binding& b,std::span<const Vertex> v,std::span<const uint32_t> ib) {
        if (pending || v.empty() || v.size()!=b.vertices || v.size()>65536 ||
            ib.empty() || ib.size()!=b.count || ib.size()>393216 || ib.size()%3 || b.first)
            return false;
        for (auto i:ib) if (i>=v.size()) return false;
        layout.assign(v.begin(),v.end());
        topology.assign(ib.begin(),ib.end());
        bridge.learn(b);
        return true;
    }
    const Mesh* prepare(uint64_t frame,const Binding& depth,long long start,long long now,
                        const float* clip,const float* ears,UINT width,UINT height,double gain) {
        if (!frame || frame<=last) return nullptr;
        last=frame;
        pending=0;
        prediction={};
        if (!ears) return nullptr;
        for (int i=0;i<24;++i) if (!std::isfinite(ears[i])) return nullptr;
        if (!bridge.predict(depth,start,now)) return nullptr;
        prediction=bridge.assemble(layout);
        if (!mesh.build(prediction,topology,clip,width,height,gain) ||
            mesh.vertices.size()>65536 || mesh.indices.size()>393216) return nullptr;
        memcpy(projection,clip,sizeof(projection));
        memcpy(palette,ears,sizeof(palette));
        pending=frame;
        return &mesh;
    }
    // A late change invalidates the pair. Never publish a different pose in
    // place of the depth geometry or reuse the previous frame's command.
    bool confirm(uint64_t frame,const Binding& color,std::span<const Vertex> v,
                 std::span<const uint32_t> ib,const float* clip,const float* ears) {
        if (!pending || frame!=pending) return false;
        pending=0;
        return bridge.unchanged(color) && ears && !memcmp(ears,palette,sizeof(palette)) &&
            clip && !memcmp(clip,projection,sizeof(projection)) &&
            ib.size()==topology.size() && !memcmp(ib.data(),topology.data(),ib.size_bytes()) &&
            v.size()==prediction.size() && !memcmp(v.data(),prediction.data(),v.size_bytes());
    }
    bool publish(uint64_t frame,const Binding& color,std::span<const Vertex> v,
                 std::span<const uint32_t> ib,const float* clip,const float* ears,
                 render_ipc::AssetArenaHandle& arena,uint32_t id,uint32_t epoch) {
        return confirm(frame,color,v,ib,clip,ears) &&
            page.publish(arena,id,epoch,color.vertices,color.count,mesh);
    }
};
}
