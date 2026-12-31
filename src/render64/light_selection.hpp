#pragma once
#include "surface_bindings.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace em2dx::render64 {
// Gather before merging. In a chain A-B-C, B can be close to both
// endpoints while A and C are distinct. Replacing an accepted endpoint
// in place would make the surviving lights depend on draw order.
class LightSelection {
    using Emitter=bindings::WorldEmitter;
    struct Candidate {
        Emitter light;
        float score;
        bool operator<(const Candidate& other) const {
            if (score!=other.score) return score<other.score;
            // The native copy keeps its identity across frames even when
            // the prop reporting the same source leaves the camera.
            if (light.has_node()!=other.light.has_node()) return other.light.has_node();
            // Prefer the spot representation with actual cone parameters.
            if (light.packed_node()!=other.light.packed_node()) return other.light.packed_node();
            // Four initialized float4s and one identity row. Break ties on the complete payload,
            // including cone direction, color and attenuation.
            static_assert(sizeof(Emitter)==20*sizeof(float));
            return std::memcmp(&light,&other.light,sizeof(light))<0;
        }
    };
    Candidate key{},fill{};
    std::vector<Candidate> local;

    static bool overlaps(const Emitter& a,const Emitter& b) {
        const auto& p=a.vector;
        const auto& q=b.vector;
        if (a.has_node() && b.has_node()) return a.same_node(b);
        // A packed point-light pass can report the same source without
        // its node ID. Its copy must not add a second contribution, nor
        // suppress an unrelated, differently colored light at the same point.
        if (a.has_node() || b.has_node()) {
            const auto& other=a.has_node()?b:a;
            return p.x==q.x && p.y==q.y && p.z==q.z &&
                other.cone.w==0 && other.cone.x==0 && other.cone.y==0 && other.cone.z==0 &&
                a.energy.x==b.energy.x && a.energy.y==b.energy.y && a.energy.z==b.energy.z;
        }
        if (a.cone.w<0 && b.cone.w<0) {
            const float x=p.x-q.x,y=p.y-q.y,z=p.z-q.z;
            return x*x+y*y+z*z<64.f;
        }
        return p.x==q.x && p.y==q.y && p.z==q.z &&
            a.cone.x==b.cone.x && a.cone.y==b.cone.y && a.cone.z==b.cone.z;
    }
public:
    void clear() { key={}; fill={}; local.clear(); }
    void offer(const Emitter& light,float score) {
        if (!(score>0) || !std::isfinite(score)) return;
        Candidate c{light,score};
        if (light.vector.w==1) { if (fill<c) fill=c; }
        else if (light.vector.w==3) { if (key<c) key=c; }
        else local.push_back(c);
    }
    void resolve(bindings::WorldLighting& scene) {
        // Directional energy.w tracks the synthetic daylight share through
        // stabilize_key. Only admit that light where the sky is visible.
        scene.sources[0]=key.score>0?key.light:Emitter{{-.62f,.56f,.55f,3},{1.f,.84f,.63f,1}};
        scene.ambient=fill.light.energy;
        scene.ambient.w=fill.score;
        // Only pop as many candidates as needed to fill seven local slots.
        std::make_heap(local.begin(),local.end());
        unsigned next=1;
        while (next<8 && !local.empty()) {
            std::pop_heap(local.begin(),local.end());
            const auto& e=local.back().light;
            unsigned j=1;
            while (j<next && !overlaps(e,scene.sources[j])) ++j;
            if (j==next) scene.sources[next++]=e;
            local.pop_back();
        }
        while (next<15) scene.sources[next++]={};
    }
};
}
