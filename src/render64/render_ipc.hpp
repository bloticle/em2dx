#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>

namespace em2dx::render_ipc {

constexpr uint32_t kMagic = 0x324D4558; // "XEM2"
constexpr uint32_t kVersion = 36;
// Exact standalone value. Static lighting uses the bit together with 4.
constexpr uint32_t kVertexColor = 256;
constexpr uint32_t kProjectorScreen = 258; // Exact value, five-map opaque screen.
constexpr uint32_t kPaintScreen = 1u<<19; // Exact value only, shared bit with glow variants.
enum class ParticleMode : uint32_t {
    Single, Color, ScaleAlpha, Depth, Halo, Cutout, CutoutDepth, Smooth, Composite, DualUV, TwoColor, TwoColorAdd, SmokePuff, FierySmoke, Accumulate, Tinted
};
constexpr ParticleMode particle_mode(unsigned flags) { return ParticleMode(flags>>28); }
constexpr uint32_t kTube = 1u<<21; // DualUV tube or masked subtype extension
constexpr uint32_t kHoseAdd = 1u<<20; // Additive hose or masked subtype extension
constexpr uint32_t kSpritePalette = 1u<<22; // Only with kParticle
constexpr uint32_t kParticle = 1u<<23;
// The top bits are a tagged union. Particle modes own them when kParticle is set.
constexpr uint32_t kAlphaSurface = 1u<<28;
constexpr uint32_t kWave = 1u<<27;
constexpr unsigned alpha_program(unsigned variant) { return kAlphaSurface|(variant<<29); }
// Environment passes have a distinct low-bit tag. The high five bits
// select the exact paired pixel and vertex programs.
constexpr uint32_t kScrollTag=1u<<22;
constexpr unsigned scroll_program(unsigned variant) { return kScrollTag|(variant<<27); }
constexpr bool scroll_surface(unsigned flags) { return (flags&0x07ffffffu)==kScrollTag; }
constexpr unsigned scroll_textures(unsigned variant) {
    switch (variant) {
    case 15: case 19: return 0;
    case 2: case 3: case 4: case 5: case 21: return 2;
    case 7: case 8: case 9: case 17: case 20: return 3;
    default: return 1;
    }
}
constexpr bool scroll_depth(unsigned variant) { return variant==4 || variant==8 || variant==12 || variant==19; }
constexpr bool alpha_surface(unsigned flags) { return !scroll_surface(flags) && (flags&(kAlphaSurface|kParticle))==kAlphaSurface; }
constexpr uint32_t kSoft = 1u<<24;
constexpr uint32_t kBright = 1u<<25;
constexpr uint32_t kClampParticle = 1u<<27;
constexpr uint32_t kRibbon = 1u<<26;
constexpr unsigned particle_flags(ParticleMode mode) { return kParticle|(unsigned(mode)<<28); }
// The material subtype shares the particle geometry but has its own
// texture transforms, opacity tests and indirect texture lookups.
constexpr unsigned kMaskedParticle=kParticle|(1u<<19);
// Masked modes use bits 21 and 20 above the high nibble. Other passes reuse them for tube and hose effects.
constexpr unsigned masked_program(unsigned mode) { return kMaskedParticle|((mode&15)<<28)|((mode&16)<<17)|((mode&32)<<15); }
constexpr unsigned mask_mode(unsigned flags) { return (flags>>28)|((flags>>17)&16)|((flags>>15)&32); }
constexpr bool masked_particle(unsigned flags) { return (flags&kMaskedParticle)==kMaskedParticle; }
constexpr bool needs_vertex_color(unsigned flags) {
    const auto m=mask_mode(flags);
    return !masked_particle(flags) || (m!=7 && m!=9 && m!=10 && m!=11 && m!=20 && m!=22 && m!=23 && m!=24 && m!=25 && m!=27 && m!=28);
}
constexpr bool dual_mask(unsigned flags) {
    return (flags&kParticle) && (particle_mode(flags)==ParticleMode::Composite ||
                                particle_mode(flags)==ParticleMode::DualUV);
}
constexpr unsigned particle_textures(unsigned flags) {
    if (!(flags&kParticle)) return 1;
    if (masked_particle(flags)) {
        switch (mask_mode(flags)) {
        case 9: case 24: case 25: return 1;
        case 13: case 27: case 31: case 32: case 33: return 3;
        default: return 2;
        }
    }
    if (dual_mask(flags) || particle_mode(flags)==ParticleMode::FierySmoke) return 2;
    return (flags&kSpritePalette) && particle_mode(flags)!=ParticleMode::CutoutDepth?2:1;
}
constexpr unsigned particle_stage(unsigned flags,unsigned slot) {
    if (!(flags&kSoft)) return slot;
    return particle_mode(flags)==ParticleMode::Color && !(flags&kSpritePalette)?slot:slot+1;
}
constexpr uint32_t kGlow = 262144;
constexpr bool rgba_layer(unsigned flags) {
    return (flags&kGlow) || scroll_surface(flags) || alpha_surface(flags);
}
constexpr bool depth_layer(unsigned flags) {
    if (scroll_surface(flags)) return scroll_depth(flags>>27);
    const unsigned mode=flags>>29;
    return alpha_surface(flags)?(mode!=3 && mode!=4 && mode!=6):(flags==masked_program(15) || flags==masked_program(24));
}
constexpr uint32_t glow_program(unsigned variant) { return kGlow | (variant<<19); }
constexpr unsigned glow_textures(unsigned program) {
    switch (program>>19) {
    case 2: return 0;
    case 5: case 6: case 12: return 2;
    case 9: case 13: case 14: return 3;
    default: return 1;
    }
}
constexpr uint32_t kEmission = 131072;
constexpr uint32_t kHose = 32768;
constexpr uint32_t kHoseBillboard = 65536;
constexpr uint32_t kHoseStride = 96;
// Standard vertex plus the model's signed TANGENT0. Both UV sets stay independent.
constexpr uint32_t kStaticBasisStride = 72;
// Opaque props use the extended vertex layout for their signed tangent.
constexpr uint32_t kProp = (1u<<20)|kHoseBillboard;
constexpr bool prop_surface(unsigned flags) { return (flags&~(128u|4096u))==kProp; }
constexpr uint32_t kSketch = 16384;
constexpr uint32_t kSketchLimit = 96;
struct SketchTile {
    int32_t dx{}, dy{}; // Integer pixel offset into the packed layer texture.
    uint32_t channel{}; // One-based, zero when unavailable.
};
constexpr uint32_t kMaxViews = 2;
constexpr uint32_t kMaxDrawCommands = 4096;
constexpr uint32_t kRingSlots = 3; // Triple-buffered snapshots

enum class MaterialKind : uint8_t {
    Opaque = 0,
    ToonPaintable = 1,
    ToonThinnable = 2,
    Character = 3,
    Water = 4,
    Transparent = 5,
    Sky = 6,
    ActorCaster = 7,
};

struct alignas(16) SceneView {
    uint32_t view_id = 0;         // 0 = P1, 1 = P2
    uint32_t swapchain_id = 0;    // 0 = main monitor, 1 = dual-monitor P2
    float view_proj[16]{};
    float camera_pos[4]{};
    float viewport[4]{};          // x, y, w, h (normalized)
    float ui_rect[4]{};           // Scaleform overlay rect
    float fov_deg = 60.0f;
    float near_z = 0.1f;
    float far_z = 2000.0f;
    uint32_t flags = 0;
    uint32_t guardian_ink = 0;
    uint32_t jump_serial = 0;    // Tagged Mickey state in views[0], shared by both cameras
};
static_assert(sizeof(SceneView)==144 && offsetof(SceneView,guardian_ink)==136);

struct SceneLight {
    float vector[4]{}; // direction toward light (w=3), or world position
    float color[4]{};
    float attenuation[4]{};

    // Native point and spot lights use only RGB and three attenuation
    // coefficients. Store the opaque x86 object identity as two exact
    // 16-bit integers. Do not interpret packed prop material rows this way.
    uint32_t node_id() const {
        if (!(color[3]>=0 && color[3]<=65535 && attenuation[3]>=0 && attenuation[3]<=65535))
            return 0;
        return uint32_t(color[3]) | (uint32_t(attenuation[3])<<16);
    }
    void set_node_id(uint32_t id) {
        color[3]=float(id&65535u);
        attenuation[3]=float(id>>16);
    }
};

// Each new sampler occupies a marked 16-bit lane. Older recordings
// have two 7-bit descriptions at offsets 0 and 8 and neither marker.
constexpr uint32_t paint_sampler(unsigned u,unsigned v,unsigned minify,unsigned magnify,
                                 unsigned mip,unsigned aniso) {
    return 0x8000u|(u&7)|((v&7)<<3)|((minify&3)<<6)|((magnify==1?1u:0u)<<8)|
           ((mip&3)<<9)|(((aniso>16?16:aniso?aniso:1)-1)<<11);
}

struct SceneSurface {
    float diffuse[4]{1,1,1,1};
    float ambient[4]{1,1,1,0};
    float emissive[4]{};
    float specular[4]{}; // w = shininess
    uint32_t alpha_flags{}, alpha_ref{}, vertex_mode{}, light_count{};
    SceneLight lights[4]{};
    float harmonics[9][4]{};
    uint32_t shader_flags{}, emission_texture{}, rgba_tile{}, depth_source{};
    // Props never use the RGBA atlas. Its word carries the point node
    // without disturbing sh[8].w, which holds projected paint polarity.
    uint32_t prop_point_id() const { return prop_surface(shader_flags)?rgba_tile:0; }
    // Projected paint programs never use the soft-particle depth ID.
    // Preserve the v36 layout. A zero byte means legacy wrap sampling.
    void projection_samplers(uint32_t mask, uint32_t detail=0) {
        depth_source=mask|(detail<<(((mask|detail)&0x8000u)?16:8));
    }
};

struct PropSpot {
    float position[4]{}; // xyz in world space, w = outer cone cosine
    float direction[4]{}; // xyz in world space, w = reciprocal cone width
    float attenuation[4]{};
    float shadow[4]{};
    float local[4]{};
    float color[4]{};
    // Prop shaders read XYZ and RGB. Tagged, exact integer halves in W
    // distinguish a captured node from unmodified legacy shader constants.
    void set_node_id(uint32_t id) {
        local[3]=-float(0x10000u+(id&65535u));
        color[3]=-float(0x10000u+(id>>16));
    }
    uint32_t node_id() const {
        float lo=-local[3]-65536.f,hi=-color[3]-65536.f;
        if (!(lo>=0 && lo<=65535 && hi>=0 && hi<=65535) ||
            lo!=float(uint32_t(lo)) || hi!=float(uint32_t(hi))) return 0;
        return uint32_t(lo) | (uint32_t(hi)<<16);
    }
};

// Non-prop draws do not bind PropSpot constants. Reuse that storage
// for native spot cones without changing the shared v36 command stride.
struct NativeCone {
    float direction[3]{},outer{},inner{},exponent{};
};
static_assert(4*sizeof(NativeCone)==sizeof(PropSpot));

struct alignas(16) SceneDrawCmd {
    SceneSurface surface{};
    SceneView camera{};
    float ear_rows[6][4]{};
    uint32_t map_mask{}, texture_flags{}, start_index{}, index_count{};
    int32_t base_vertex{};
    uint32_t cull{}, depth{}, blend{};

    uint64_t mesh_hash = 0;
    uint64_t material_hash = 0; // Four 16-bit IDs: base, secondary, material mask, projection mask.
    float world[16]{};
    float object_clip[16]{}; // (NiAVObject world * NiCamera view) * projection
    MaterialKind material_kind = MaterialKind::Opaque;
    uint8_t view_mask = 0x3;      // Bit 0 = P1, Bit 1 = P2
    uint8_t color_mask = 15;
    uint8_t srgb = 0;
    uint32_t target = 0;
    PropSpot spot[3]{};
    void set_native_cone(unsigned i,const NativeCone& src) {
        if (i<4) std::memcpy(reinterpret_cast<unsigned char*>(spot)+i*sizeof(src),&src,sizeof(src));
    }
    NativeCone native_cone(unsigned i) const {
        NativeCone dst{};
        if (i<4 && !prop_surface(surface.shader_flags))
            std::memcpy(&dst,reinterpret_cast<const unsigned char*>(spot)+i*sizeof(dst),sizeof(dst));
        return dst;
    }
    float toon_state = 1.0f;      // 0 = thinned, 1 = painted
    uint32_t object_id{}; // Opaque x86 NiMesh identity. Never dereference in the helper.
};

// Opaque cutouts read the ramp in c5.x. Animated edges keep projection
// in harmonics, leaving the last two ear rows free for mask and noise.
// Tagged metadata keeps old v36 captures on the original sampler defaults.
struct MaskSampling {
    uint32_t level{},border{};
    float bias{};
    void store(SceneDrawCmd& cmd,unsigned stage=0) const {
        if (stage>1 || (stage && cmd.surface.shader_flags!=8192u)) return;
        const uint32_t tag=0x4d530000u|(level>15?15:level);
        auto row=cmd.ear_rows[5-stage];
        std::memcpy(row+1,&tag,4);
        row[2]=bias;
        std::memcpy(row+3,&border,4);
    }
    static MaskSampling read(const SceneDrawCmd& cmd,unsigned stage=0) {
        const auto program=cmd.surface.shader_flags;
        if (stage>1 || (stage && program!=8192u)) return {};
        if (!(program&4096u) && program!=512 && program!=1024 && program!=2048 && program!=8192) return {};
        const auto row=cmd.ear_rows[5-stage];
        uint32_t tag;
        std::memcpy(&tag,row+1,4);
        if ((tag&~15u)!=0x4d530000u) return {};
        MaskSampling state{tag&15u,0,row[2]};
        std::memcpy(&state.border,row+3,4);
        return state;
    }
};

// Gamebryo supplies a 16-bit texture flag word. On projected two-layer
// draws the upper half retains the second normal displaced by the mask.
// Older captures leave it zero, so a mask can never be mistaken for a normal.
inline void attach_projection(SceneDrawCmd& cmd, uint16_t mask) {
    const auto flags=cmd.surface.shader_flags;
    if ((flags&12)==12 && !(flags&32) && cmd.surface.harmonics[7][0]==1)
        cmd.texture_flags=(cmd.texture_flags&0xffffu)|(uint32_t(cmd.material_hash>>48)<<16);
    cmd.material_hash=(cmd.material_hash&0xffffffffffffull)|(uint64_t(mask)<<48);
    cmd.surface.shader_flags|=4096;
}

inline uint32_t projected_layer_normal(const SceneDrawCmd& cmd) {
    const auto flags=cmd.surface.shader_flags;
    return (flags&(4096|32|12))==(4096|12) && cmd.surface.harmonics[7][0]==1 ?
        cmd.texture_flags>>16 : 0;
}

// Preshader phases and two triplets of waves in retail register order.
inline void pack_waves(SceneDrawCmd& cmd,const float phases[6][4],const float p[19][4]) {
    constexpr unsigned offsets[]={0,13,16,4,7,10};
    cmd.surface.harmonics[8][0]=p[3][0];
    for (int j=0;j<6;++j) {
        auto& row=cmd.ear_rows[j];
        unsigned i=offsets[j];
        row[0]=p[i+1][0]*p[i+2][0];
        row[1]=p[i+1][0]*p[i+2][1];
        row[2]=phases[j][0];
        row[3]=p[i][0];
    }
}

struct alignas(16) SceneSnapshotHeader {
    uint32_t magic = kMagic;
    uint32_t version = kVersion;
    uint64_t frame_index = 0;
    float frame_dt = 0.0f;
    uint32_t view_count = 1;
    uint32_t draw_count = 0;
    uint32_t mesh_generation = 0;
    uint32_t texture_generation = 0;
    uint32_t game_hwnd{}, game_pid{};
    uint32_t width{}, height{}, request{};
    uint32_t shadow_width{}, shadow_height{};
    uint32_t scene_target = 0;
    float casters[8][4]{}; // NiAVObject world bounds for animated characters
    // Previously alignment padding. Only opaque requests in an explicit
    // timing capture carry a sample number and a cross-process QPC stamp.
    uint32_t pacing_sample{};
    int64_t published_qpc{};
    SceneView views[kMaxViews]{};
};

static_assert(sizeof(SceneSnapshotHeader)==496);
static_assert(offsetof(SceneSnapshotHeader,views)==208);
static_assert(sizeof(SceneDrawCmd)==1152);
} // namespace em2dx::render_ipc
