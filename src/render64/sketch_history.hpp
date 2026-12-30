#pragma once
#include "render_ipc.hpp"
#include <vector>
#include <cstring>

namespace em2dx::render_ipc {

// Preserve the most recent small surface on a miss, but keep at most one
// large surface per effect class. The caller owns textures and atlas metadata.
template<class Layer> struct LayerCache {
    Layer surfaces[2]{};
    unsigned recent{};
    Layer& select(unsigned width,unsigned height) {
        auto& last=surfaces[recent];
        if (last.width!=width || last.height!=height) {
            auto& other=surfaces[1-recent];
            if ((other.width==width && other.height==height) ||
                (last.color && last.width<=1024 && last.height<=1024))
                recent=1-recent;
        }
        return surfaces[recent];
    }
};

inline constexpr char layerCode[]=R"(
    sampler2D layer : register(s0);
    float4 scale : register(c0);
    float4 main(float2 xy:VPOS):COLOR0 { return tex2D(layer,(xy+scale.zw+0.5)*scale.xy); })";

// Keep 24 bits of depth across the RGBA8 transport, preserving mask alpha.
inline constexpr char depthLayerCode[]=R"(
    sampler2D layer : register(s0);
    float4 scale : register(c0);
    float4 main(float2 xy:VPOS):COLOR0 {
        float4 v=tex2D(layer,(xy+scale.zw+0.5)*scale.xy);
        float z=dot(v.rgb,float3(65536,256,1)*(255.0/16777215.0));
        return float4(z,z,z,v.a);
    })";

inline constexpr char sketchCode[]=R"(
            sampler2D layer : register(s0);
            float4 scale : register(c0);
            float4 component : register(c1);
            float4 main(float2 xy:VPOS):COLOR0 {
                float4 opacity=tex2D(layer,(xy+scale.zw+0.5)*scale.xy);
                return float4(1,1,1,dot(opacity,component));
            })";

// Previous draws supply candidate geometry only. Every returned opacity tile
// or RGBA tile must match a live draw in this frame before presentation.
class SketchHistory {
    struct Entry { SceneDrawCmd cmd; SketchTile tile; bool stable; };
    std::vector<SceneDrawCmd> previous, current, pending;
    std::vector<Entry> ready;
    uint32_t generation{},textures{},width{},height{};
    uint64_t frame{};
    static bool matches(const SceneDrawCmd& a,const SceneDrawCmd& b) {
        if (a.surface.shader_flags!=b.surface.shader_flags) return false;
        if (rgba_layer(a.surface.shader_flags)) {
            // Includes UV matrices, wave phases, sampler state and packed texture IDs.
            // Compare the unmarked inputs, never the outgoing transport marker.
            return !std::memcmp(&a,&b,sizeof(SceneDrawCmd));
        }
        return a.mesh_hash==b.mesh_hash && a.target==b.target && a.cull==b.cull &&
            a.start_index==b.start_index && a.index_count==b.index_count &&
            a.base_vertex==b.base_vertex &&
            a.surface.harmonics[0][0]==b.surface.harmonics[0][0] &&
            a.surface.harmonics[1][0]==b.surface.harmonics[1][0] &&
            !std::memcmp(a.world,b.world,sizeof(a.world)) &&
            !std::memcmp(&a.camera,&b.camera,sizeof(a.camera));
    }
public:
    SketchTile observe(const SceneDrawCmd& cmd,uint64_t now,uint32_t gen,uint32_t w,uint32_t h,uint32_t tex=0) {
        if (tex!=textures) {
            ready.clear(); previous.clear(); current.clear(); pending.clear();
            textures=tex;
        }
        if (now!=frame || gen!=generation || width!=w || height!=h) {
            previous.clear();
            if (now==frame+1 && gen==generation && width==w && height==h) {
                previous.swap(current);
                // The dedicated sketch texture survives opaque and other FX
                // uploads. Reuse a static tile only for identical draw inputs.
                std::erase_if(ready,[](const Entry& entry){return !entry.stable;});
            } else ready.clear();
            current.clear();
            frame=now; generation=gen; width=w; height=h;
        }
        if (current.size()<kSketchLimit) current.push_back(cmd);
        for (const auto& e:ready) if (matches(cmd,e.cmd)) return e.tile;
        return {};
    }
    template<class IsStatic>
    unsigned prepare(const SceneDrawCmd& cmd,SceneDrawCmd* out,IsStatic stable) {
        ready.clear();
        out[0]=cmd;
        unsigned n=1;
        // Once a new texture is needed, skip candidates already presented.
        for (size_t i=0;i<previous.size() && n<kSketchLimit;++i) {
            auto candidate=previous[i];
            if (candidate.target!=cmd.target || !stable(candidate.mesh_hash) ||
                std::memcmp(candidate.camera.viewport,cmd.camera.viewport,sizeof(cmd.camera.viewport))) continue;
            candidate.camera=cmd.camera;
            bool consumed=false;
            for (const auto& draw:current) if (matches(draw,candidate)) { consumed=true; break; }
            if (rgba_layer(cmd.surface.shader_flags)) {
                for (unsigned j=0;j<n && !consumed;++j) consumed=matches(out[j],candidate);
            }
            if (!consumed) out[n++]=candidate;
        }
        pending.assign(out,out+n);
        if (rgba_layer(cmd.surface.shader_flags))
            for (unsigned i=0;i<n;++i) out[i].surface.rgba_tile=1;
        return n;
    }
    template<class IsStatic>
    void uploaded(const SketchTile* tiles,IsStatic stable) {
        for (size_t i=0;i<pending.size();++i)
            if (tiles[i].channel && tiles[i].channel<=4) ready.push_back({pending[i],tiles[i],stable(pending[i].mesh_hash)});
        pending.clear();
    }
};
}
