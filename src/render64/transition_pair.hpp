#pragma once
#include "render_ipc.hpp"
#include <cstring>

namespace em2dx::render_ipc {

// Learn adjacent passes without delaying either game draw. Predictions only
// save a wait if the real second pass matches every D3D12 input it consumes.
class TransitionPairs {
    struct History {
        uint64_t frame{}, mesh_id{};
        uintptr_t object{};
        uint32_t first{}, generation{}, program{}, cull{};
        float tail[3][4]{};
    } history[64]{};
    SceneDrawCmd previous{}, predicted{};
    uint64_t last_frame{};
    uintptr_t last_object{};
    uint32_t last_draw{}, pending{}, last_width{}, last_height{};
public:
    enum class Action { Single, Batch, Reuse };
    Action observe(const SceneDrawCmd& draw, uintptr_t object, uint64_t frame,
                   uint32_t ordinal, uint32_t generation, uint32_t width,
                   uint32_t height, uint32_t sequence, SceneDrawCmd& second) {
        const auto program=draw.surface.shader_flags;
        if (!object || (program!=512 && program!=1024)) {
            pending=0;
            return Action::Single;
        }
        auto& hint=history[((object>>4)^draw.start_index)%64];
        const bool adjacent=last_object==object && last_frame==frame && ordinal==last_draw+1 &&
            last_width==width && last_height==height && previous.target==draw.target &&
            previous.start_index==draw.start_index && previous.index_count==draw.index_count &&
            previous.base_vertex==draw.base_vertex && previous.surface.shader_flags!=program;
        const bool reuse=adjacent && pending && pending==sequence && same_inputs(predicted,draw);
        pending=0;
        if (adjacent) {
            hint={frame,draw.mesh_hash,object,draw.start_index,generation,program,draw.cull};
            std::memcpy(hint.tail,draw.surface.harmonics+6,sizeof(hint.tail));
            last_object=0;
            return reuse ? Action::Reuse : Action::Single;
        }
        last_object=object; last_frame=frame; last_draw=ordinal; previous=draw;
        last_width=width; last_height=height;
        if (hint.object!=object || hint.first!=draw.start_index || hint.frame+1!=frame ||
            hint.generation!=generation || hint.program==program) return Action::Single;
        second=draw;
        second.mesh_hash=hint.mesh_id;
        second.cull=hint.cull;
        second.surface.shader_flags=hint.program;
        std::memcpy(second.surface.harmonics+6,hint.tail,sizeof(hint.tail));
        predicted=second;
        return Action::Batch;
    }
    void delivered(uint32_t sequence) { pending=sequence; }

private:
    static bool same_inputs(const SceneDrawCmd& a,const SceneDrawCmd& b) {
        if (a.mesh_hash!=b.mesh_hash || a.material_hash!=b.material_hash ||
            a.cull!=b.cull || a.surface.shader_flags!=b.surface.shader_flags ||
            a.surface.depth_source!=b.surface.depth_source ||
            std::memcmp(a.ear_rows[5]+1,b.ear_rows[5]+1,3*sizeof(float)) ||
            std::memcmp(a.world,b.world,sizeof(a.world)) ||
            std::memcmp(&a.camera,&b.camera,sizeof(a.camera))) return false;
        const auto& x=a.surface.harmonics;
        const auto& y=b.surface.harmonics;
        if (std::memcmp(x,y,4*sizeof(x[0])) || x[4][0]!=y[4][0] || x[5][0]!=y[5][0]) return false;
        if (a.surface.shader_flags==512)
            return !std::memcmp(x[6],y[6],3*sizeof(float)) && !std::memcmp(x[7],y[7],3*sizeof(float));
        return x[6][0]==y[6][0] && x[7][0]==y[7][0] && x[8][0]==y[8][0];
    }
};
}
