#pragma once
#include "../render64/render_ipc.hpp"
#include <cmath>

namespace em2dx::scene {

enum class ActorInk : unsigned { None, Indelible, Invisible };
constexpr uint64_t inkEarVS=0xfd241dd2bf1b5860ull;
constexpr uint64_t inkRigidVS=0x519a2e984568e8fcull;

// Both archive techniques use the same PS with and without the ear palette.
// The ordinary body, inkwell prop, ghost and depth programs are distinct.
constexpr ActorInk ink_pixel(uint64_t ps) {
    if (ps==0x8eb8d1510f55bc0aull) return ActorInk::Indelible;
    if (ps==0xa63bb3518ffcda1eull) return ActorInk::Invisible;
    return ActorInk::None;
}
constexpr ActorInk actor_ink(uint64_t ps,uint64_t vs) {
    return vs==inkEarVS || vs==inkRigidVS ? ink_pixel(ps) : ActorInk::None;
}

// These two programs both output one in alpha. Only capture draws where
// that value passes the original test. D3DCMP_* values start at NEVER=1.
constexpr bool ink_alpha_pass(bool test,unsigned func,unsigned ref) {
    if (!test) return true;
    switch (func) {
    case 3: case 4: return ref==255;
    case 5: case 6: return ref<255;
    case 7: case 8: return true;
    default: return false;
    }
}

// The actor path does not use the static SH coefficients. Keep the ordinary
// actor flags and the ear matrices intact. Commit the tag and texture IDs
// together, after every required binding has been resolved for this draw.
template<class Read,class Texture>
bool capture_ink(render_ipc::SceneDrawCmd& cmd,ActorInk ink,Read read,Texture texture,
                 unsigned envSampler) {
    if (ink!=ActorInk::Indelible && ink!=ActorInk::Invisible) return false;
    float rows[5][4]{},phase[4]{},refraction[2][4]{};
    const bool metal=ink==ActorInk::Indelible;
    if (metal) {
        // c8..10 = World, c11..12 = View, c38.w = Constant_Color_1.a.
        if (!read(8,rows[0],5) || !read(38,phase,1) || !std::isfinite(phase[3])) return false;
        for (auto& row:rows) for (int k=0;k<3;++k) if (!std::isfinite(row[k])) return false;
    } else {
        // The preshader writes viewport-scaled distortion to c8.x and
        // 1-Constant_Color_1.a to c9.x. Do not invert the resolved mix.
        if (!read(8,refraction[0],2) || !std::isfinite(refraction[0][0]) ||
            !std::isfinite(refraction[1][0])) return false;
    }
    uint64_t maps=0;
    // Invisibility's s3 is a frame-dependent refraction target. Reading it
    // into the static texture cache would freeze the scene behind the actor.
    for (unsigned i=0;i<(metal?4u:3u);++i) {
        uint32_t id=texture(i);
        if (!id || id>65535) return false;
        maps|=uint64_t(id)<<(16*i);
    }
    uint32_t threshold=metal?texture(4):0;
    if (metal && (!threshold || threshold>65535)) return false;
    auto& sh=cmd.surface.harmonics;
    if (metal) {
        std::memcpy(sh[1],rows[3],2*sizeof(rows[0]));
        std::memcpy(sh[3],rows[0],3*sizeof(rows[0]));
        sh[6][3]=float(envSampler);
    }
    sh[0][0]=metal?phase[3]:refraction[1][0];
    sh[0][1]=metal?0.f:refraction[0][0];
    sh[0][3]=float(static_cast<unsigned>(ink));
    cmd.material_hash=maps;
    cmd.surface.emission_texture=threshold;
    return true;
}
}
