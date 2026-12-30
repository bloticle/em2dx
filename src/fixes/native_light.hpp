#pragma once
#include "../render64/render_ipc.hpp"

namespace em2dx::scene {
// Retail Win32 offsets, including the extra fields after NiLight and
// before NiPointLight attenuation. The caller guards game memory reads.
inline void capture_light(const unsigned char* light,uint32_t id,render_ipc::SceneDrawCmd& cmd) {
    auto& s=cmd.surface;
    if (!light || s.light_count>=4 || !light[0xc4]) return;
    unsigned type=light[0xc5];
    if (type==1 || type>7) return;
    if (type==0) type=1; // Gamebryo ambient is zero. Scene type zero terminates a list.
    if (type>=5) type-=3;
    auto field=[&](unsigned offset) {
        float value;
        std::memcpy(&value,light+offset,sizeof(value));
        return value;
    };
    const unsigned index=s.light_count++;
    auto& out=s.lights[index];
    out.vector[3]=float(type);
    if (type==2 || type==4) out.set_node_id(id);
    const float dim=field(0xf8);
    for (unsigned j=0;j<3;++j) {
        out.color[j]=dim*field((type==1?0xfc:0x108)+4*j);
        if (type!=1) out.vector[j]=type==3?-field(0x12c+4*j):field(0xa0+4*j);
        if (type==2 || type==4) out.attenuation[j]=field(0x130+4*j);
    }
    if (type==4) {
        render_ipc::NativeCone cone{};
        for (unsigned j=0;j<3;++j) cone.direction[j]=field(0x13c+4*j);
        cone.outer=field(0x154);
        cone.inner=field(0x158);
        cone.exponent=field(0x150);
        cmd.set_native_cone(index,cone);
    }
}
}
