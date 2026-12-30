#pragma once
#include "render_ipc.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdint>

namespace em2dx::render64 {
// Mesh pools can hold many fixtures. Only the emitting draw's indexed
// vertices define its light. Store local bounds with the uploaded generation
// so a moving fixture needs only a transform on subsequent frames.
struct EmittingRange {
    unsigned first{},count{};
    int base{};
    float lo[3]{},hi[3]{};
    bool matches(const render_ipc::SceneDrawCmd& d) const {
        return first==d.start_index && count==d.index_count && base==d.base_vertex;
    }
    bool measure(const render_ipc::SceneDrawCmd& d,const uint8_t* vb,unsigned vertexBytes,
                 unsigned stride,int offset,const uint8_t* ib,unsigned indexBytes,bool wide) {
        const unsigned width=wide?4u:2u;
        const unsigned available=indexBytes/width;
        if (!vb || !ib || stride<12 || offset<0 || unsigned(offset)>stride-12 ||
            !d.index_count || d.index_count%3 ||
            d.start_index>=available || d.index_count>available-d.start_index) return false;
        for(unsigned i=0;i<d.index_count;++i) {
            uint32_t raw=0;
            std::memcpy(&raw,ib+(d.start_index+i)*width,width);
            const int64_t index=int64_t(raw)+d.base_vertex;
            if (index<0 || index>=vertexBytes/stride) return false;
            float xyz[3];
            std::memcpy(xyz,vb+index*stride+offset,12);
            for(unsigned j=0;j<3;++j) {
                if (!std::isfinite(xyz[j])) return false;
                if (!i || lo[j]>xyz[j]) lo[j]=xyz[j];
                if (!i || hi[j]<xyz[j]) hi[j]=xyz[j];
            }
        }
        first=d.start_index;count=d.index_count;base=d.base_vertex;
        return true;
    }
};

// Match propMaterial and StaticEnv EnvEmissive. In particular the same
// constant row represents a specular direction in the metal variants.
struct MaterialLight {
    float rgb[3]{},gain{};
    static MaterialLight read(const render_ipc::SceneDrawCmd& d) {
        const auto& s=d.surface;
        if (d.blend || !(d.depth&1) || !(d.color_mask&7) ||
            d.material_kind==render_ipc::MaterialKind::ActorCaster ||
            !(d.material_hash>>32&65535)) return {};
        const float* row=nullptr;
        float power=0;
        if (render_ipc::prop_surface(s.shader_flags)) {
            if (s.vertex_mode>=2 && s.vertex_mode<=4) {
                row=s.lights[2].color;
                if (s.vertex_mode>=3 && !(s.lights[2].attenuation[0]>0)) return {};
            } else if ((s.vertex_mode==5 || s.vertex_mode==6) && s.emission_texture) {
                if (s.vertex_mode==6 && !(s.lights[1].color[1]>0)) return {};
                row=s.lights[2].attenuation;
            } else return {};
            power=row[3];
        } else if ((s.shader_flags&4) && s.harmonics[7][2]==7 && s.emission_texture) {
            // The W component controls texture sampling, not brightness.
            row=s.harmonics[6];
            power=.68f;
        } else return {};
        if (!(power>.02f && std::isfinite(power) && std::isfinite(row[0]+row[1]+row[2]) &&
              std::max({row[0],row[1],row[2]})>.02f)) return {};
        return {{std::clamp(row[0],0.f,1.f),std::clamp(row[1],0.f,1.f),
                 std::clamp(row[2],0.f,1.f)},.57f*std::min(power,1.f)};
    }
};
}
