#pragma once
#include "skin_stream.hpp"
#include "actor_curves.hpp"

namespace em2dx::scene::curves {
// A pose copy belongs to a vertex buffer. Holding just the CPU mirror
// never pins the device resource. A replaced resource stops producing
// writes and cannot satisfy a subsequent frame's freshness test.
struct Attribute {
    Microsoft::WRL::ComPtr<skin::Pose> pose;
    UINT offset{},stride{};
    bool operator==(const Attribute& other) const {
        return pose.Get()==other.pose.Get() && offset==other.offset && stride==other.stride;
    }
    bool covers(UINT count,UINT size) const {
        return count && stride>=size && pose && pose->data &&
            uint64_t(offset)+uint64_t(count-1)*stride+size<=pose->size;
    }
    long long updated() const {
        return pose && pose->valid && !pose->destination ? pose->writeTick : 0;
    }
    const unsigned char* row(UINT i) const { return pose->data+offset+i*stride; }
};
struct Binding {
    uint32_t mesh{},indices{},attributes{},first{},count{},vertices{};
    Attribute positions,normals,tangents;
    bool compatible(const Binding& b) const {
        return mesh && indices && attributes && mesh==b.mesh && indices==b.indices &&
               attributes==b.attributes && first==b.first && count==b.count && vertices==b.vertices &&
               positions==b.positions;
    }
};
class PoseBridge {
    Binding learned;
    long long posTick{},normalTick{},tangentTick{};
    std::vector<Vertex> candidate;
public:
    void learn(const Binding& color) {
        learned=color;
        posTick=normalTick=tangentTick=0;
    }
    // Only positions and the packed color/UV buffer are bound in the depth
    // pass. Check the previously observed normal and tangent mirrors too.
    bool predict(const Binding& depth,long long frameStart,long long now) {
        posTick=normalTick=tangentTick=0;
        const UINT n=depth.vertices;
        if (!learned.compatible(depth) || !learned.positions.covers(n,12) ||
            !learned.normals.covers(n,12) || !learned.tangents.covers(n,16)) return false;
        auto p=learned.positions.updated(),a=learned.normals.updated(),t=learned.tangents.updated();
        if (frameStart<=0 || p<=frameStart || a<=frameStart || t<=frameStart ||
            p>=now || a>=now || t>=now) return false;
        posTick=p;normalTick=a;tangentTick=t;
        return true;
    }
    bool unchanged(const Binding& color) const {
        return posTick && learned.compatible(color) && learned.normals==color.normals &&
            learned.tangents==color.tangents && posTick==color.positions.updated() &&
            normalTick==color.normals.updated() && tangentTick==color.tangents.updated();
    }
    // Static attributes come from the matching immutable UV/color stream.
    // All quantities that vary with skinning are taken from this pose.
    std::span<const Vertex> assemble(std::span<const Vertex> layout) {
        if (layout.size()!=learned.vertices || !unchanged(learned)) return {};
        candidate.resize(layout.size());
        for (UINT i=0;i<layout.size();++i) {
            auto& f=candidate[i].f;
            memcpy(f,learned.positions.row(i),12);
            memcpy(f+3,learned.normals.row(i),12);
            f[6]=layout[i].f[6];f[7]=layout[i].f[7];f[9]=layout[i].f[9];
            float tangent[4];
            memcpy(tangent,learned.tangents.row(i),16);
            f[8]=tangent[0];f[10]=tangent[1];f[11]=tangent[2];f[12]=tangent[3];f[13]=2.f;
        }
        return candidate;
    }
};
}
