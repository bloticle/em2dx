#pragma once
#include "../render64/render_ipc.hpp"
#include <cmath>
#include <string_view>
#include <cstring>
#include <initializer_list>

namespace em2dx::scene {
struct ExitFlash {
    uint64_t vertex;
    unsigned uv,phase,tile;
};
constexpr ExitFlash exitFlash(uint64_t pixel) {
    switch(pixel) {
    case 0xe370faad11542fbcull: return {0x262d652a784c42deull,7,9,17};
    case 0x787b7fa8ae660784ull: return {0x546bfd9f437be3e4ull,4,7,7};
    case 0x45ec04246310be20ull: return {0x82efa5499e11f199ull,7,12,8};
    case 0x254216d90a509568ull: return {0x1b94675d2898c510ull,7,9,11};
    default: return {};
    }
}
inline bool exitBulbs(const uint8_t* top) {
    // Full 512x64 BC3 mip of TransitionExit_05b. No texture ID survives
    // recycling of the shared arena.
    uint32_t hash=2166136261u;
    for(unsigned i=0;i<32768;++i) hash=(hash^top[i])*16777619u;
    return hash==0x6bd6e79fu;
}

inline std::string_view shader_name(std::string_view data) {
    // Debug metadata can place ScreenSpaceUVs.fxh before the actual
    // effect when a brush or spot light enables additional shader inputs.
    auto ext=data.find(".fx");
    const auto fallback=ext;
    while (ext!=data.npos && ext+3<data.size() && data[ext+3]=='h')
        ext=data.find(".fx",ext+4);
    if (ext==data.npos) ext=fallback; // some effects only embed a shared header
    if (ext==data.npos) return {};
    auto first=ext;
    while (first && ext-first<64 && data[first-1]>32 &&
           data[first-1]!='/' && data[first-1]!='\\') --first;
    return data.substr(first,ext-first+3);
}

// Only opaque variants with known inputs are eligible for the hybrid pass.
// A match on a family prefix can silently replace glow or brush materials.
// Static material variants share the ordinary opaque pipeline. Reserve
// harmonics[7].z for the surface kind and t5 for the fourth sampler.
enum class ExtraSurface : unsigned { None, Detail, Metal, EnvMask, Stencil, Interior, InteriorTint, EnvEmissive, FloorMetal, FloorCheap };
constexpr ExtraSurface extra_surface(std::string_view file) {
    if (file=="Gen3_StaticEnv_DetailAlpha_DL.fx") return ExtraSurface::Detail;
    if (file=="Gen3_StatEnv_MetalSheen_DL.fx") return ExtraSurface::Metal;
    return ExtraSurface::None;
}
// The fading family embeds the same filename as the opaque metal shader.
// Its c5 opacity and Constant_Color_3 tint require ordered compositing.
inline bool metal_fade(std::string_view code) {
    return code.find("Constant_Color_3")!=code.npos &&
        extra_surface(shader_name(code))==ExtraSurface::Metal;
}
// This effect draws its base and four alpha shells inline in the opaque
// queue. The shells are local to the material, before later scenery and fog.
constexpr bool inline_shells(std::string_view path) {
    return path.substr(path.find_last_of("/\\")+1)=="Gen3_StaticEnv_CarpetShells.fx";
}

constexpr bool supports_opaque(std::string_view path) {
    const auto file=path.substr(path.find_last_of("/\\")+1);
    return extra_surface(file)!=ExtraSurface::None || file=="Gen3_StaticEnv.fx" || file=="Gen3_StaticEnv_DL.fx" ||
           file=="Gen3_StaticEnv_Blend.fx" || file=="Gen3_StaticEnv_Blend_DL.fx" ||
           file=="Gen3_StaticEnv_Blend_2UV.fx" || file=="Gen3_StaticEnv_Blend_2UV_DL.fx" ||
           file=="Gen3_StaticEnv_BlendMask.fx" || file=="Gen3_StaticEnv_BlendMask_DL.fx" ||
           file=="Gen3_StaticEnv_BlendMask_2UV_DL.fx" || file=="Gen3_StaticEnv_DecalMask.fx" ||
           file=="Gen3_StaticEnv_DecalMask_DL.fx";
}

// The glow-only pass shares the include and both emissive samplers.
// Only the full opaque pass has normals, specular and a screen shadow.
inline bool emission_program(std::string_view data) {
    for (const char* key:{"Gen3_StaticEnv_EmissMask_DL_CommonShaders.fxh",
            "emissionMapTiling","emissiveMapSampler","emissiveMaskSampler",
            "normalMapSampler","diffuseMapSampler","screenShadowMapSampler",
            "specPower","specStrength","StaticLightingSpecularDirection","MinimumColourLevel",
            "uScrollRate","vScrollRate"})
        if (data.find(key)==data.npos) return false;
    return true;
}

// Match SM3 declarations, literals and instructions, ignoring debug comments
// and the preshader metadata that varies by effect. IDs index the HLSL variants.
inline uint64_t instruction_id(std::string_view code) {
    if (code.size()<8 || code.size()%4) return 0;
    auto word=[&](size_t i){uint32_t w; std::memcpy(&w,code.data()+4*i,4); return w;};
    uint64_t h=14695981039346656037ull;
    const size_t n=code.size()/4;
    for (size_t i=1;i<n;) {
        const uint32_t op=word(i);
        if (op==65535) return i+1==n?h:0;
        if ((op&65535)==65534) { i+=1+((op>>16)&32767); continue; }
        size_t end=i+1+((op>>24)&15);
        if (end>n) return 0;
        while (i<end) h=(h^word(i++))*1099511628211ull;
    }
    return 0;
}

constexpr uint64_t projectorScreenPS=0x598efa94c713aa56ull;
constexpr uint64_t projectorScreenVS=0x51915fbe5dca9a35ull;
// FadeOut_DL, LOD0, LODP1, LP1S1 have distinct bindings and stage pairs.
constexpr uint64_t fadeStaticVertex(uint64_t ps,int fadeReg) {
    switch(ps) {
    case 0xe537da6b62fffbb4ull: return fadeReg==17?0x45dbd68a0cb562caull:0;
    case 0xb3ea1892f16e26dbull: return fadeReg==7?0xf171ff75f959a010ull:0;
    case 0x476058249be4b59dull: return fadeReg==8?0x19e5c46aebaff81eull:0;
    case 0x8462940a12620ba8ull: return fadeReg==11?0x8b20886a86261138ull:0;
    default:return 0;
    }
}
constexpr uint64_t vertexColorPS=0xb25ae2d0526b2b02ull;
constexpr uint64_t vertexColorVS=0x74ddd2908d757adeull;

// StaticEnv_Mask_Colorize_Kon1. The base, LOD0, LODP1 and LP1S1
// variants pair standard StaticEnv vertices with different tint registers.
constexpr uint64_t kon1Vertex(uint64_t ps,int tintReg) {
    switch (ps) {
    case 0xade1d609014b0748ull: return tintReg==17?0x6cad0eaa0b464c87ull:0;
    case 0x245dc1019264b249ull: return tintReg==7?0x4cbdbc8d786cdeb7ull:0;
    case 0x7b0b1b1850920b45ull: return tintReg==8?0x4980c5784d593dbbull:0;
    case 0x04ee5c5f788a1fc0ull: return tintReg==11?0xdedf4a63c38f466dull:0;
    default: return 0;
    }
}

struct Kon1Bindings {
    uint32_t maps[3];
    float tint[4];

    template<class Texture,class Read>
    bool capture(unsigned reg,Texture texture,Read read) {
        if (reg>=224 || !read(reg,tint)) return false;
        for (float v:tint) if (!std::isfinite(v)) return false;
        for (unsigned slot=0;slot<3;++slot) {
            maps[slot]=texture(slot);
            if (!maps[slot] || maps[slot]>0xffffu) return false;
        }
        return true;
    }
    void pack(render_ipc::SceneDrawCmd& cmd) const {
        // s2 is an RGB mask. Leave the upper word free for paint projection.
        cmd.material_hash=maps[0] | uint64_t(maps[1])<<16 | uint64_t(maps[2])<<32;
        std::memcpy(cmd.surface.harmonics[6],tint,sizeof tint);
        cmd.surface.harmonics[7][2]=12;
    }
};

// VCABlend_EmisMsk base, LOD0, LODP1 and LP1S1. Each vertex program
// supplies the blend weight in COLOR0.a and two independent UV sets.
constexpr uint64_t vcaEmissiveVertex(uint64_t ps) {
    switch (ps) {
    case 0x9ab6483b4bab392aull: return 0xf31a0ae68a9f3724ull;
    case 0xbc8ed3f02f9e5299ull: return 0xd8c2e18cbeed9c84ull;
    case 0xa98877cb25d24591ull: return 0x177b0da5a18ee87aull;
    case 0xe0b21ae2784ef61cull: return 0x3154a252704960b8ull;
    default: return 0;
    }
}

inline void packVcaEmissive(render_ipc::SceneDrawCmd& cmd,const uint32_t (&tex)[8]) {
    // Preserve the layered projection layout. Here s6 supplies the blend
    // mask, leaving s4/s5 as emission masks and s7 as the emissive map.
    cmd.material_hash=tex[0] | uint64_t(tex[2])<<16 | uint64_t(tex[6])<<32 | uint64_t(tex[3])<<48;
    auto& s=cmd.surface;
    s.emission_texture=tex[1];
    s.harmonics[4][0]=float(tex[4]);
    s.harmonics[4][1]=float(tex[5]);
    s.harmonics[4][2]=float(tex[7]);
    s.harmonics[7][0]=1;
    s.harmonics[7][1]=1;
    s.harmonics[7][2]=11;
}

// Match color passes only. These files also carry multiple depth and
// transition programs with different inputs.
constexpr ExtraSurface static_color(uint64_t id) {
    switch (id) {
    case 0x6563da33105275c2ull: case 0x34efc65875353af4ull:
    case 0x47cc70509b8a98d1ull: case 0x0f333c4f6525c35bull:
        return ExtraSurface::FloorMetal;
    case 0xa71fbfc4a064e63eull: case 0xb97f4e44806fbe66ull:
    case 0xf1dd4c3de944ca63ull: case 0x19fddd9b13236f83ull:
        return ExtraSurface::FloorCheap;
    case 0x570cf7f199d18f4full: case 0x15c264a0d7cdeebdull:
    case 0x675e61a2f8516214ull: case 0x15b1ccd2ce6968f6ull:
        return ExtraSurface::EnvEmissive;
    case 0xab84f92a3b90360cull: case 0x340cbbb81bde9f79ull:
    case 0xdd72da16bc8fa4a5ull: case 0x17c2e4b5b5395e87ull:
        return ExtraSurface::EnvMask;
    case 0xc3abd5a8da7364feull: case 0xbb5777b1ad609787ull:
    case 0x11a1ba32469cc05bull: case 0x9df2b5408f1abb7eull:
        return ExtraSurface::Stencil;
    case 0xca5ec6bb8c10fb19ull: case 0x8a95554176ca4067ull:
        return ExtraSurface::Interior;
    case 0x466d86890392f619ull: return ExtraSurface::InteriorTint;
    default: return ExtraSurface::None;
    }
}

inline unsigned glow_program_id(std::string_view code) {
    if (code.find("psEmissMaskBloom")==code.npos) return 0;
    switch (instruction_id(code)) {
    case 0x162b131b7ef4e8eeull: return render_ipc::glow_program(0); // gen3_char_beetleworx.fxo
    case 0xb7b8d494eb92b841ull: return render_ipc::glow_program(1); // gen3_char_blotworxmelee.fxo
    case 0x25497e5e4f6e03cfull: return render_ipc::glow_program(2); // gen3_char_dragonboss.fxo
    case 0x2ffa3b988c403033ull: return render_ipc::glow_program(3); // gen3_char_generic.fxo
    case 0xcf4fc6e843f5416full: return render_ipc::glow_program(4); // gen3_char_generic_alpha.fxo
    case 0xac6fedadc0f01309ull: return render_ipc::glow_program(5); // gen3_char_pete_tron.fxo
    case 0x3b13536ae9702074ull: return render_ipc::glow_program(6); // gen3_char_pete_tron_armor.fxo
    case 0xe9893c65b4113a79ull: return render_ipc::glow_program(7); // gen3_char_spatter_emissx2.fxo
    case 0xa5ca0f0ba50f5b22ull: return render_ipc::glow_program(8); // gen3_char_spidermech.fxo
    case 0xfcf0c19cb80c07c5ull: return render_ipc::glow_program(9); // gen3_fx_vca_emismsk_emismap.fxo
    case 0xa47fc508dc1ab675ull: return render_ipc::glow_program(10); // gen3_prop_alphamask_emiss.fxo
    case 0xf8f856ca4601a85cull: return render_ipc::glow_program(11); // gen3_prop_emiss.fxo
    case 0x60854344957dd3c4ull: return render_ipc::glow_program(12); // gen3_staticenv_emissmask_dl.fxo
    case 0xb19d8e722bd8d467ull: return render_ipc::glow_program(13); // gen3_staticenv_env_emiss_dl.fxo
    case 0x75a77b43ec101c26ull: return render_ipc::glow_program(14); // gen3_staticenv_flash_dl.fxo
    case 0x16abf2c54844ec25ull: return render_ipc::glow_program(15); // gen3_staticenv_stainedglass.fxo
    default: return 0;
    }
}

inline int glow_vertex_id(std::string_view code) {
    if (code.find("vsEmissMaskBloom")==code.npos) return -1;
    switch (instruction_id(code)) {
    case 0xdf4b705ed972de3full: return 0; // gen3_char_beetleworx.fxo
    case 0x356d03d07f2e267dull: return 1; // gen3_char_blotworxmelee.fxo
    case 0x82aa9b967635647eull: return 2; // gen3_char_gen_ref_alpha.fxo
    case 0x51915fbe5dca9a35ull: return 3; // gen3_char_pete_tron.fxo
    case 0xe10206aaa67b9f28ull: return 4; // gen3_fx_vca_emismsk_emismap.fxo
    case 0x50f32e4590f056e4ull: return 5; // gen3_prop_alphamask_emiss.fxo
    case 0x524d7e9ed380704bull: return 6; // gen3_staticenv_env_emiss_dl.fxo
    case 0x618fc4db88edce94ull: return 7; // gen3_staticenv_flash_dl.fxo
    default: return -1;
    }
}

enum class MaskUV { Raw, Matrix, RawMatrix, ScaleOffset, Dual, Reversed, Caustics, Beam, CenterScale };
struct MaskLayout {
    uint64_t modes;
    int uv,controls;
    MaskUV mapping;
    bool fade=false;
    int eye=-1;
};
inline void pack_mask_uv(render_ipc::SceneSurface& surface,MaskUV mapping,const float data[][4]) {
    auto& rows=surface.harmonics;
    rows[0][0]=rows[1][1]=rows[7][0]=rows[8][1]=1;
    switch (mapping) {
    case MaskUV::Raw: break;
    case MaskUV::CenterScale:
        rows[0][0]=rows[1][1]=data[0][0];
        rows[0][2]=rows[1][2]=.5f*(1-data[0][0]);
        break;
    case MaskUV::Beam:
        memcpy(rows[0],data,32);
        memcpy(rows[7],data[2],32);
        memcpy(surface.diffuse,data[4],16);
        memcpy(surface.ambient,data[5],16);
        break;
    case MaskUV::Caustics:
        rows[0][0]=data[3][0]; rows[1][1]=data[3][1];
        rows[0][2]=data[0][0]; rows[1][2]=data[0][1];
        rows[7][0]=data[4][0]; rows[8][1]=data[4][1];
        rows[7][2]=data[1][0]; rows[8][2]=data[1][1];
        surface.diffuse[0]=data[5][0]; surface.diffuse[1]=0; surface.diffuse[2]=data[2][0];
        surface.ambient[0]=0; surface.ambient[1]=data[5][1]; surface.ambient[2]=data[2][1];
        break;
    case MaskUV::Matrix:
        memcpy(rows[0],data,32); memcpy(rows[7],data,32); break;
    case MaskUV::RawMatrix:
        memcpy(rows[7],data,32); break;
    case MaskUV::ScaleOffset:
        for (unsigned i=0;i<2;++i) {
            const unsigned j=i?7:0;
            rows[j][0]=data[2+i][0]; rows[j+1][1]=data[2+i][1];
            rows[j][2]=data[i][0]; rows[j+1][2]=data[i][1];
        }
        break;
    case MaskUV::Dual: case MaskUV::Reversed:
        memcpy(rows[0],data[mapping==MaskUV::Dual?0:2],32);
        memcpy(rows[7],data[mapping==MaskUV::Dual?2:0],32);
        break;
    }
}
inline void pack_mask_constants(render_ipc::SceneSurface& s,const float ps[][4]) {
    memcpy(s.diffuse,ps[0],16); memcpy(s.ambient,ps[1],16);
    memcpy(s.emissive,ps[2],16); memcpy(s.specular,ps[3],16);
    memcpy(s.harmonics[2],ps[4],48);
}
inline MaskLayout mask_layout(std::string_view code) {
    switch (instruction_id(code)) {
    case 0xb39590cb57678c3eull: return {3u<<24,4,-1,MaskUV::Matrix};
    case 0xc4952a111cad9c9cull: return {1u<<27,4,-1,MaskUV::Beam};
    case 0x5174b861cc92fe39ull: return {1u<<29,4,-1,MaskUV::Dual};
    case 0x29946fbff3445ad9ull: return {1u<<31,-1,-1,MaskUV::Raw};
    case 0x0b9d8ec05506021bull: return {3u<<16,6,11,MaskUV::CenterScale};
    case 0xbd3463d24b8fdb21ull: return {3u<<16,4,-1,MaskUV::CenterScale};
    case 0x1a5fe9163c12ed76ull: return {1u<<18,10,17,MaskUV::Dual};
    case 0xc8b76607ab27f9dcull: return {1u<<18,4,-1,MaskUV::Dual};
    case 0x6081f7b7fd4625ccull: return {1u<<19,10,16,MaskUV::Dual};
    case 0x6e625f0200f06063ull: return {1u<<19,4,-1,MaskUV::Dual};
    case 0x01c037c15279d0f5ull: return {3u<<22,10,14,MaskUV::Dual};
    case 0xf7c7f97a9540b449ull: return {3u<<22,4,-1,MaskUV::Dual};
    case 0xd4ba3e9283ce8f52ull: return {1,10,12,MaskUV::Matrix};
    case 0xf0b0d0fd8ddff0a5ull: return {33,4,-1,MaskUV::Matrix};
    case 0xd531ef8d269e7f53ull: return {26|(3ull<<32),10,12,MaskUV::RawMatrix};
    case 0x3d0337cb0c6d42acull: return {30|(3ull<<32),4,-1,MaskUV::RawMatrix};
    case 0xac91d79baa166be5ull: return {32|(1u<<14)|(1u<<26)|(1u<<30),-1,10,MaskUV::Raw};
    case 0x183ba12d28def49eull: return {32,4,-1,MaskUV::Matrix,true};
    case 0xbfd23576589cf122ull: return {64,6,14,MaskUV::ScaleOffset};
    case 0xd512d601747abf27ull: return {64,4,-1,MaskUV::ScaleOffset};
    case 0xe48ea54d2a555eecull: return {64,4,-1,MaskUV::ScaleOffset,true};
    case 0x967e680e559989b1ull: return {128|(1u<<20)|(1u<<28),10,14,MaskUV::Dual};
    case 0x2c7e9e63393fc433ull: return {128|(1u<<20)|(1u<<28),4,-1,MaskUV::Dual};
    case 0xd08695903a242757ull: return {256|(1u<<21),10,14,MaskUV::Reversed};
    case 0x1b058d4bfcbe4accull: return {256|(1u<<21),4,-1,MaskUV::Reversed};
    case 0x51915fbe5dca9a35ull: return {512|(1u<<10)|(1u<<11),-1,-1,MaskUV::Raw};
    case 0x9d3fc58cbc7fe3d6ull: return {1u<<12,4,-1,MaskUV::Caustics};
    case 0xfa2de501fdd0d1efull: return {1u<<13,4,-1,MaskUV::Beam,false,10};
    case 0x9e8dcdac2b205219ull: return {1u<<13,10,16,MaskUV::Beam};
    case 0x1954a6870280d81eull: return {1u<<13,4,-1,MaskUV::Beam};
    case 0x332796aa3188478aull: return {(1u<<14)|(1u<<26)|(1u<<30),-1,-1,MaskUV::Raw};
    case 0x91fefa8e13862682ull: return {1u<<14,-1,-1,MaskUV::Raw};
    case 0x4040af2f976a9f5bull: return {1u<<15,4,-1,MaskUV::RawMatrix};
    case 0x2a46930fabdecaffull: return {512,-1,10,MaskUV::Raw};
    default: return {};
    }
}

inline unsigned particle_program(std::string_view code) {
    using namespace render_ipc;
    if (code.find("Gen3_SFX_StainedGlass")!=code.npos || code.find("Gen3_StatEnv_DL_AStncil_Ind")!=code.npos) {
        switch (instruction_id(code)) {
        case 0x29b293866699f750ull: return masked_program(10);
        case 0xaf6f537d1ae4fb2dull: return masked_program(11);
        case 0x460d7fc78298f483ull: return masked_program(15);
        }
    }
    if (code.find("Gen3_FX_")!=code.npos) {
        switch (instruction_id(code)) {
        case 0x038e670bb690b1a0ull: return masked_program(32);
        case 0x9b91b5371debff60ull: return masked_program(33);
        case 0x2f10b12422570abcull: return masked_program(24);
        case 0xdc6c5eea6f824932ull: return masked_program(25);
        case 0x9bf0b9eb5ec264fcull: return masked_program(26);
        case 0x4dbaafeb33868388ull: return masked_program(27);
        case 0x2ad6f792be337038ull: return masked_program(28);
        case 0x5d549c7adadac621ull: return masked_program(29);
        case 0x53fd4c19398456e7ull: return masked_program(30);
        case 0x432137fc8c48d5afull: return masked_program(31);
        case 0x87a9c07e4ed25de1ull: return masked_program(16);
        case 0xaa31bef68377c01bull: return masked_program(17);
        case 0xd013209964ef8103ull: return masked_program(18);
        case 0x508b06968b1ee74full: return masked_program(19);
        case 0x340bd7fa9b192da4ull: return masked_program(20);
        case 0x92fa5d03534b0339ull: return masked_program(21);
        case 0x789a10f8c64cfcf6ull: return masked_program(22);
        case 0x8bd1db1e490288aeull: return masked_program(23);
        case 0x5c2b0d22d3488e4full: return masked_program(12);
        case 0xe948c28b67b14bf8ull: return masked_program(13);
        case 0x1b42a42311d81e07ull: return masked_program(14);
        case 0x5db8e2b2c43c570bull: return masked_program(0);
        case 0x9a5b30290e46570bull: return masked_program(1);
        case 0xca656d933764645aull: return masked_program(2);
        case 0x8f6a428cfcdc90eeull: return masked_program(3);
        case 0xa388708ffdb3573aull: return masked_program(4);
        case 0xbc3681a1026a5ba5ull: return masked_program(5);
        case 0x4552ae20748fbabeull: return masked_program(6);
        case 0x4e8ccf806ea68271ull: return masked_program(7);
        case 0x05643c249c0bbb55ull: return masked_program(8);
        case 0xc4154568deb74fcfull: return masked_program(9);
        }
    }
    if (code.find("Gen3_FX_PaintTubesTransition.fx")!=code.npos &&
        instruction_id(code)==0x1343d7cda9240f57ull) return particle_flags(ParticleMode::DualUV)|kTube;
    if ((code.find("Gen3_FX_Paint_Accumulate.fx")!=code.npos ||
         code.find("Gen3_FX_Thinner_Accumulate.fx")!=code.npos) &&
        instruction_id(code)==0x6ca9ed60f43702bdull) return particle_flags(ParticleMode::Accumulate);
    if (code.find("Gen3_FX_Diff_VertexCol_Alpha")!=code.npos &&
        instruction_id(code)==0xcfef9bbca4cea89full) return particle_flags(ParticleMode::Tinted);
    if (code.find("Gen3_FX_SpriteRand")!=code.npos) {
        switch (instruction_id(code)) {
        case 0xabdbef73ffa19f72ull: return particle_flags(ParticleMode::Cutout)|kSpritePalette;
        case 0xf941ab1651cdc253ull: return particle_flags(ParticleMode::Smooth)|kSpritePalette;
        case 0x436950487ad09b01ull: return particle_flags(ParticleMode::Color)|kSpritePalette|kSoft;
        case 0x972bf5ce878f2b7eull: return particle_flags(ParticleMode::Color)|kSpritePalette;
        case 0xdc5a13487fe7afc0ull: return particle_flags(ParticleMode::CutoutDepth)|kSpritePalette;
        }
    }
    if (code.find("Gen3_FX_FierySmoke.fx")!=code.npos || code.find("Gen3_FX_smokePuff.fx")!=code.npos) {
        switch (instruction_id(code)) {
        case 0xfd7a225f06b4e33bull: return particle_flags(ParticleMode::FierySmoke)|kSoft;
        case 0xe4b956bac9de96fdull: return particle_flags(ParticleMode::FierySmoke);
        case 0x4d4d8c95aea6aa14ull: return particle_flags(ParticleMode::SmokePuff)|kSoft;
        case 0xad3f8d881dc438adull: return particle_flags(ParticleMode::SmokePuff);
        }
    }
    // Common include names alone do not identify color, depth or halo passes.
    if (code.find("FX_SimpleBlendCommonCode.fxh")!=code.npos ||
        code.find("Gen3_FX_SimpleHaloT.fx")!=code.npos ||
        code.find("Gen3_FX_AlphaThreshold")!=code.npos ||
        code.find("Gen3_FX_compositeAlpha")!=code.npos ||
        code.find("Gen3_FX_Mask_2Color_")!=code.npos) {
        switch (instruction_id(code)) {
        case 0x62647adac248cf29ull: return particle_flags(ParticleMode::TwoColorAdd)|kSoft;
        case 0x40f0487bfd7aedf3ull: return particle_flags(ParticleMode::TwoColorAdd);
        case 0xd68cea597898c6e7ull: return particle_flags(ParticleMode::TwoColor)|kSoft;
        case 0xc51df18a0f8a9d94ull: return particle_flags(ParticleMode::TwoColor);
        case 0x7ba3e6aaaf79af2eull: return particle_flags(ParticleMode::CutoutDepth);
        case 0x9534ea1459deea65ull: return particle_flags(ParticleMode::Cutout);
        case 0x9d11e58092de33faull: return particle_flags(ParticleMode::Smooth);
        case 0x98c784f6fe64b591ull: return particle_flags(ParticleMode::Composite);
        case 0x4d2642c59572b591ull: return particle_flags(ParticleMode::DualUV);
        case 0xc3c50283b5f9ea2aull: return particle_flags(ParticleMode::Color);
        case 0x5f71ec4ddfaaad8aull: return particle_flags(ParticleMode::ScaleAlpha);
        case 0x0832d7a5c5f6bb11ull: return particle_flags(ParticleMode::Depth);
        case 0xa8841eafff0d507bull: return particle_flags(ParticleMode::Color)|kSoft;
        case 0xc5f71ec87b911937ull: return particle_flags(ParticleMode::Halo)|kSoft;
        case 0xd6492a0893ed6802ull: return particle_flags(ParticleMode::Halo);
        }
    }
    const unsigned clamped=code.find("Gen3_FX_AddBlend_sc_Clamp_PSM.fx")!=code.npos?kClampParticle:0;
    if (!clamped && code.find("Gen3_FX_AddBlend_sc.fx")==code.npos &&
        code.find("Gen3_FX_AlphaBlend_sc.fx")==code.npos &&
        code.find("Gen3_FX_AddBlend_sc_PSM.fx")==code.npos &&
        code.find("Gen3_FX_AlphaBlend_sc_PSM.fx")==code.npos) return 0;
    switch (instruction_id(code)) {
    case 0x3b2e0fe29df2620cull: return kParticle|kSoft|kBright;
    case 0x45b12b690f35365dull: return kParticle|kSoft|clamped;
    case 0x49be20ab3def45a3ull: return kParticle|kBright;
    case 0x79dda142bd495b06ull: return kParticle|clamped;
    case 0xab206f217c35365dull: return kParticle|kSoft;
    case 0xb7fc60e4e5695b06ull: return kParticle;
    default: return 0;
    }
}

// UV transform, vertex tint, billboard controls, view-space Z and ribbon eye.
// Negative registers are unused. Projection always comes from NiCamera.
// uv == -2 denotes a raw UV. Projected billboards can omit local W.
struct ParticleLayout { int uv,tint,controls,z,eye; bool xyzOnly=false, palette=false, accumulate=false; };
inline ParticleLayout particle_layout(std::string_view code) {
    switch (instruction_id(code)) {
    // Paint has separate World, View and Projection parameters, thinner
    // has a combined matrix. Both use the captured scene transforms.
    case 0x719718f5096ce737ull: return {-2,-1,18,-1,-1,false,false,true};
    case 0x73ea495665ada2e3ull: return {-2,-1,10,-1,-1,false,false,true};
    case 0x9a78c010f33ece44ull:
    case 0xe10206aaa67b9f28ull: return {-2,-1,-1,-1,-1,false,false,true};
    case 0x9fc9d00f35b3bb07ull: return {8,10,-1,2,11};
    case 0xb87b61268d21bb34ull: return {14,18,16,8,-1};
    case 0x2b32f7916062cafeull: return {8,10,-1,2,-1};
    case 0xe4aebeff59446a57ull: return {4,6,-1,-1,7};
    case 0xff9351e0ed385b26ull: return {10,14,12,-1,-1};
    case 0x045cd5d7dc89c4f0ull: return {4,6,-1,-1,-1};
    case 0x1c03a80be4a6314aull: return {14,16,17,8,-1};
    case 0x45c3c99da5e6ce26ull: return {10,12,13,-1,-1};
    case 0xd425db43313b968eull: return {4,6,-1,-1,-1};
    case 0xac91d79baa166be5ull: return {-2,-1,10,-1,-1};
    case 0x332796aa3188478aull: return {-2,-1,-1,-1,-1};
    case 0x18c32ccf6b701357ull: return {10,-1,14,-1,-1};
    case 0x31929248cb7858ccull: return {4,-1,-1,-1,-1};
    case 0x497622781dd97bb4ull: return {10,-1,14,-1,-1,true};
    case 0xb61f96d99741807cull: return {4,-1,-1,-1,-1};
    case 0x879d63350693415cull: return {14,-1,16,8,-1};
    case 0x6ad0c5af8d6e13d7ull: return {8,-1,-1,2,-1};
    case 0xd4ba3e9283ce8f52ull: return {10,-1,12,-1,-1};
    case 0xf0b0d0fd8ddff0a5ull: return {4,-1,-1,-1,-1};
    case 0xf440a1dfcb7f1b5bull: return {-2,-1,14,8,-1};
    case 0x1890981a44f88624ull: return {-2,-1,-1,2,-1};
    case 0x58efd7ffb142c102ull: return {10,-1,11,-1,-1,false,true};
    case 0xcf538f1de3ae6804ull: return {4,-1,-1,-1,-1,false,true};
    case 0x3c47045dc451be8eull: return {14,-1,15,8,-1,false,true};
    case 0xd5e1674fc457a038ull: return {8,-1,-1,2,-1,false,true};
    case 0x1fc449140dfb12c1ull: return {10,-1,11,-1,-1,false,true};
    case 0x1d2ac9c64ad09407ull: return {4,-1,-1,-1,-1,false,true};
    case 0x16465bb900ba10dbull: return {14,-1,18,8,-1};
    case 0x9b3ce25fbca537c6ull: return {8,-1,-1,2,-1};
    default: return {-1,-1,-1,-1,-1};
    }
}

// Game shader filenames, including the original spelling of Transistion.
constexpr unsigned transition(std::string_view file) {
    if (file=="Gen3_SFX_paintToSketchOpaque.fx") return 512;
    if (file=="Gen3_SFX_sketchOpaqueTransition.fx") return 1024;
    if (file=="Gen3_SFX_sketchTransistionMask.fx") return 2048;
    if (file=="Gen3_SFX_sketchDistort.fx") return 8192;
    return 0;
}

constexpr unsigned hose_vertex(std::string_view data) {
    auto has=[&](std::string_view token){return data.find(token)!=data.npos;};
    if (has("Gen3_FX_PaintHose_AddBlend.fx")) {
        switch (instruction_id(data)) {
        case 0xab9d5d6c82c5b006ull: return render_ipc::kHose|render_ipc::kHoseAdd|render_ipc::kHoseBillboard;
        case 0x7a7f823f5b3cad3dull: return render_ipc::kHose|render_ipc::kHoseAdd;
        default: return 0;
        }
    }
    if (!has("Gen3_FX_PaintHose.fx") || !has("WorldViewProjection")) return 0;
    if (has("ParticlesScreenAlign.fxh") || has("UseCameraUpVector") || has("OneOverUpTransformScale"))
        return has("UseCameraUpVector") && has("OneOverUpTransformScale") ?
            render_ipc::kHose|render_ipc::kHoseBillboard : 0;
    return render_ipc::kHose;
}

// The depth prepass, sketch distortion and stencil mask all contain psSimpleMask.
// Exact SM3 signatures. Positive values locate the two three-wave banks.
inline int alpha_vertex(std::string_view data) {
    switch (instruction_id(data)) {
    case 0xa42c151abe76650aull: return -2;
    case 0x93b613f0bf02ebd7ull: return 0;
    case 0x928f5951ddd01b04ull: return 13;
    case 0x1c475db96b94c493ull: return 29;
    case 0xfeb6118051c72e60ull: return 11;
    case 0x41f605341b91ba71ull: return 16;
    case 0x2a10ac8ab888964dull: return 21;
    default: return -1;
    }
}

inline bool paint_screen_vertex(std::string_view code) {
    return instruction_id(code)==0xab8fd19cbb1bf636ull;
}

// All four layouts pass clip zw to the same depth writer.
inline int depth_layout_id(uint64_t id) {
    switch (id) {
    case 0xc37f5e957ee0fea6ull: return 0; // rigid
    case 0x5b295425ae623eb8ull: return 1; // two ear transforms
    case 0xc9d2da92087af668ull: return 2; // lava
    case 0x9457b080f451e924ull: return 3; // pool, normal and UV swapped
    default: return -1;
    }
}

inline int depth_layout(std::string_view code) {
    return depth_layout_id(instruction_id(code));
}

inline bool scroll_vertex_id(uint64_t id,unsigned variant) {
    if (variant==19) return depth_layout_id(id)>=0;
    switch (id) {
    case 0xa25889dd87eb02fbull: return variant==21;
    case 0x7ac87d88b97c8ce3ull: return variant==20;
    case 0xd0498efe0c5858e8ull: return variant==0;
    case 0xe4981330e48c661bull: return variant==1 || variant==2;
    case 0x7ea00082b89ef3b6ull: return variant==3 || variant==7;
    case 0xf498c36e71e227c4ull: return variant==4 || variant==5 || variant==8 || variant==9;
    case 0x2488b3c3632d72a6ull: return variant==6 || variant==17;
    case 0xa12c18016c74930cull: return variant==18;
    case 0x8b532d766af64ef2ull: return variant==10;
    case 0xfd76f75124efe7f1ull: return variant==11;
    case 0x7e59c03349a30839ull: return variant==12 || variant==13;
    case 0x3cfb55d8a21a7f6full: return variant==14;
    case 0x9286eaeece84d6d1ull: return variant==15;
    case 0x7233c55482738e12ull: return variant==16;
    default: return false;
    }
}

inline bool scroll_vertex(std::string_view code,unsigned variant) {
    return scroll_vertex_id(instruction_id(code),variant);
}

inline int prop_variant(std::string_view code) {
    switch (instruction_id(code)) {
    // Glint AlphaStencil shares the four Glint vertex programs.
    case 0xd0e7b9b09fb82f4cull: return 36;
    case 0x9a39d5720c42f647ull: return 37;
    case 0x559cb94fcdb9cc81ull: return 38;
    case 0x99a17dabab99e755ull: return 39;
    case 0x1a3da98b3b8820b5ull: return 33;
    case 0xd2e8209c5338a6abull: return 34;
    case 0x34502bb22c25ab1cull: return 35;
    case 0x18ce1982fc0bd758ull: return 32; // Prop MetalSheen
    case 0xacbd4659d09b62c8ull: return 29;
    case 0x25e386551a6cf3c8ull: return 30;
    case 0xf6f2733f10b7b7a3ull: return 31;
    case 0x9539321ba832e8beull: return 28; // Glint, three spots
    case 0xa06a9701980c28f7ull: return 0;
    case 0xed46b14646d94ae5ull: return 1;
    case 0xe972f0302ee0e83cull: return 2;
    case 0x10cd4bfedfb17edeull: return 3;
    case 0xbf5d1fa857d2d9e1ull: return 4;
    case 0x6da9e38e59be7d50ull: return 5;
    case 0x6a63c13f81e4610full: return 6;
    case 0x9de439711f056e0bull: return 7;
    case 0xb95dd52d8ff31073ull: return 8;
    case 0x82d120839354193cull: return 9;
    case 0xe9764da21dd9c404ull: return 10;
    case 0x033d6b266bd4e471ull: return 11;
    case 0xe92a4534ac3ff650ull: return 12;
    case 0xc899e3924c34783bull: return 13;
    case 0x2dd491a66be6aebfull: return 14;
    case 0x2190452dd11ccebcull: return 15;
    case 0x5c74f14882247403ull: return 16;
    case 0xd7b705de309a1bd4ull: return 17;
    case 0x27ec1af66efd7799ull: return 18;
    case 0x64f9e9dd96cec4a7ull: return 19;
    case 0x21af21425e6291abull: return 20;
    case 0x3efafaabceea762cull: return 21;
    case 0x5d36260fa828acbdull: return 22;
    case 0x56b99a56b22a4301ull: return 23;
    case 0x74b2a8e5c80b6268ull: return 24;
    case 0xab4d1b602b6bb5b3ull: return 25;
    case 0x3579eebffee528fdull: return 26;
    case 0xd7f5670684a2439eull: return 27;
    default: return -1;
    }
}
inline int prop_vertex(std::string_view code) {
    switch (instruction_id(code)) {
    case 0x6aaa154b68748fbcull: return 9;
    case 0xed5a2317850949f6ull: return 10;
    case 0x532db35e03ec83cdull: return 11;
    case 0x32c051e57ecd2bb1ull: return 8;
    case 0xeae3f34537269fa7ull: return 0;
    case 0x0ee7ce26581c7ca0ull: return 1;
    case 0xc6a9fdf263465addull: return 2;
    case 0xe4ef4968073ac3e5ull: return 3;
    case 0xa8b268e6977a9556ull: return 5;
    case 0x01eab7cab8fc6007ull: return 6;
    case 0xc1f32d7130c6f1e5ull: return 7;
    case 0x2d88479691d4eb99ull: return 4;
    default: return -1;
    }
}
constexpr int prop_bank(int variant) { return variant>=36?variant-32:variant>=28?variant-24:variant/7; }
constexpr int prop_kind(int variant) { return variant>=36?9:variant>=32?8:variant>=28?2:variant%7; }
constexpr unsigned prop_light_layout(unsigned bank) { return (bank-1)%4; }
inline unsigned prop_shadow(unsigned kind) { return kind>=5?4:kind>=2?3:2; }
inline unsigned prop_light_register(unsigned kind) { return kind>=5?8:kind==1?4:3; }
// Packing a prop overwrites SceneSurface::lights. Associate the packed
// world positions with the original submission, independent of array order.
// If several nodes coincide, require exactly one matching color.
inline void attach_prop_nodes(render_ipc::SceneDrawCmd& cmd,const render_ipc::SceneSurface& native) {
    auto& s=cmd.surface;
    if (!s.light_count || !render_ipc::prop_surface(s.shader_flags)) return;
    auto find=[&](float type,const float* xyz,const float* rgb) {
        unsigned count=0,colors=0;
        uint32_t only=0,tinted=0;
        for (unsigned i=0;i<native.light_count && i<4;++i) {
            const auto& l=native.lights[i];
            if (l.vector[3]!=type) continue;
            float dx=l.vector[0]-xyz[0],dy=l.vector[1]-xyz[1],dz=l.vector[2]-xyz[2];
            if (!(dx*dx+dy*dy+dz*dz<=1e-6f)) continue;
            ++count;
            only=l.node_id();
            float r=l.color[0]-rgb[0],g=l.color[1]-rgb[1],b=l.color[2]-rgb[2];
            if (r*r+g*g+b*b<=1e-6f) { ++colors; tinted=only; }
        }
        return count==1?only:colors==1?tinted:0u;
    };
    const auto& h=s.harmonics;
    const auto& c=s.lights[3];
    const float point[]={h[0][3],h[1][3],h[2][3]};
    const float color[]={c.vector[3],c.color[3],c.attenuation[3]};
    s.rgba_tile=find(2,point,color);
    for (unsigned i=0;i<3 && i+1<s.light_count;++i) {
        auto& spot=cmd.spot[i];
        const auto id=find(4,spot.position,spot.color);
        if (id) spot.set_node_id(id);
    }
}

// Resolved VS c4..18 and variant-specific PS parameters. Leave the six projector rows intact.
inline void pack_prop(render_ipc::SceneSurface& s,unsigned variant,const float vs[][4],const float ps[][4]) {
    s.vertex_mode=variant;
    s.light_count=0;
    memcpy(s.diffuse,vs[6],16);
    memcpy(&s.lights[3],vs,48);
    if (variant<5) memcpy(s.lights,ps,144);
    else {
        // PS c0..4 transform the perturbed normal into reflection coordinates.
        memcpy(s.ambient,ps[0],16);
        memcpy(s.emissive,ps[1],16);
        memcpy(s.specular,ps[2],16);
        auto& projection=s.lights[0];
        memcpy(projection.vector,ps[3],16);
        memcpy(projection.color,ps[4],16);
        projection.attenuation[0]=ps[5][0]; projection.attenuation[1]=ps[7][2];
        projection.attenuation[2]=ps[6][0]; projection.attenuation[3]=ps[6][1];
        const int offset=variant==6;
        auto& material=s.lights[1];
        material.vector[0]=ps[8][0]; material.vector[1]=ps[9][0];
        material.vector[2]=ps[15+offset][0]; material.vector[3]=ps[14+offset][0];
        material.color[0]=ps[13+offset][0];
        material.color[1]=offset?ps[13][0]:1.f;
        memcpy(&s.lights[2],ps[10],48);
    }
    for (int j=0;j<3;++j) s.harmonics[0][j]=vs[3+j][0];
    memcpy(s.harmonics[1],vs[7],128);
}

// The one-light pass inserts a world matrix and point parameters into
// the VS bank and one light color into the PS bank. Geometry still uses
// the captured scene transform. Only the unused SH and basis w lanes
// carry the additional values, leaving the paint projection independent.
inline void pack_lit_prop(render_ipc::SceneSurface& s,unsigned kind,const float vs[][4],const float ps[][4]) {
    float v[15][4],p[17][4]{};
    memcpy(v,vs,3*16);
    memcpy(v[3],vs[6],4*16);
    memcpy(v[7],vs[12],8*16);
    const unsigned light=prop_light_register(kind);
    for (unsigned i=0;i<17;++i) memcpy(p[i],ps[i+(i>=light)],16);
    pack_prop(s,kind,v,p);
    s.light_count=1;
    for (unsigned i=0;i<3;++i) s.harmonics[i][3]=vs[10][i];
    for (unsigned i=0;i<4;++i) s.harmonics[i+3][3]=vs[11][i];
    s.lights[3].vector[3]=ps[light][0];
    s.lights[3].color[3]=ps[light][1];
    s.lights[3].attenuation[3]=ps[light][2];
}

// Classic MetalSheenFlr uses the same per-vertex attenuation as props.
// Return -1 for mismatched shader pairs before reading any constants.
inline int floor_light_count(uint64_t vs, int gain, bool cheap) {
    const int reg=gain+int(cheap);
    if (vs==0xf171ff75f959a010ull && gain==(cheap?4:7)) return 0;
    if (vs==0x19e5c46aebaff81eull && reg==8) return 1;
    if (vs==0x8b20886a86261138ull && reg==11) return 2;
    if (vs==0x45dbd68a0cb562caull && reg==17) return 4;
    return -1;
}

// VS starts at c7 (local eye). PS starts at c2 (specular power).
inline void pack_floor_lights(render_ipc::SceneDrawCmd& cmd,unsigned count,const float v[][4],const float p[][4],bool cheap) {
    auto& s=cmd.surface;
    s.light_count=count;
    if (!count) return;
    const unsigned spots=count-1,point=1+4*spots,mask=cheap?3:4,color=mask+1+3*spots;
    auto& h=s.harmonics;
    h[7][3]=1;
    memcpy(h[4],v[0],12);
    h[5][0]=p[color+2][0];
    h[5][1]=p[color+3][0];
    h[2][0]=p[0][0];
    h[3][0]=p[1][0];
    h[6][1]=h[6][3]; // preserve environment sampler before writing point range
    for (unsigned i=0;i<3;++i) h[i][3]=v[point][i];
    for (unsigned i=0;i<4;++i) h[i+3][3]=v[point+1][i];
    s.lights[3].vector[3]=p[color][0];
    s.lights[3].color[3]=p[color][1];
    s.lights[3].attenuation[3]=p[color][2];
    for (unsigned i=0;i<spots;++i) {
        auto& spot=cmd.spot[i];
        const unsigned base=1+4*i,pos=mask+spots+1+2*i;
        memcpy(spot.position,v[base],16);
        memcpy(spot.direction,v[base+1],16);
        memcpy(spot.attenuation,v[base+2],16);
        spot.position[3]=v[base+3][1];
        spot.direction[3]=v[point+2][i];
        memcpy(spot.shadow,p[mask+i],16);
        memcpy(spot.local,p[pos],16);
        memcpy(spot.color,p[pos+1],16);
    }
}

// VS starts at c4. The spotlight pass moves the SH constant band
// ahead of the inverse transpose and inserts shadow selectors before the position/color pairs.
inline void pack_spot_prop(render_ipc::SceneDrawCmd& cmd,unsigned kind,const float vs[][4],const float ps[][4],unsigned count) {
    float v[20][4]{},p[18][4]{};
    memcpy(v,vs[4],6*16);
    memcpy(v[6],vs,3*16);
    memcpy(v[9],vs[10],16);
    memcpy(v[10],vs[11+4*count],10*16);
    const unsigned first=prop_light_register(kind);
    for (unsigned i=0;i<18;++i) memcpy(p[i],ps[i+(i>=first?3*count:0)],16);
    pack_lit_prop(cmd.surface,kind,v,p);
    cmd.surface.light_count=1+count;
    for (unsigned i=0;i<count;++i) {
        auto& spot=cmd.spot[i];
        const unsigned base=11+4*i, pos=first+count+2*i;
        memcpy(spot.position,vs[base],16);
        memcpy(spot.direction,vs[base+1],16);
        memcpy(spot.attenuation,vs[base+2],16);
        spot.position[3]=vs[base+3][1];
        spot.direction[3]=vs[3][i];
        memcpy(spot.shadow,ps[first+i],16);
        memcpy(spot.local,ps[pos],16);
        memcpy(spot.color,ps[pos+1],16);
    }
}

// MetalSheen packs UV in the eye and irradiance w lanes. Reuse the
// corresponding prop layout with reflection at t2 and specular at t5.
inline void pack_metal_prop(render_ipc::SceneDrawCmd& cmd,unsigned layout,const float vs[][4],const float ps[][4]) {
    float packed[27][4]{};
    memcpy(packed,ps,48);
    memcpy(packed[3],ps[6],32);
    memcpy(packed[5],ps[3],32);
    const unsigned extra=layout==3?10:layout==2?4:layout;
    memcpy(packed[7],ps[8],(5+extra)*16);
    auto& s=cmd.surface;
    if (layout>=2) pack_spot_prop(cmd,5,vs,packed,layout==3?3:1);
    else if (layout) pack_lit_prop(s,5,vs,packed);
    else pack_prop(s,5,vs,packed);
    s.vertex_mode=8;
    memcpy(s.lights[2].attenuation,ps[13+extra],16);
    s.lights[1].color[0]=ps[14+extra][0];
    s.lights[1].color[1]=layout?ps[15+extra][0]:1.f;
    s.lights[1].color[2]=layout?ps[16+extra][0]:0.f;
    s.lights[1].color[3]=ps[5][0];
}

// Glint exchanges clip and color varyings. Move the viewport, spotlight
// selectors and specular constants to the standard prop layout.
inline void pack_glint_prop(render_ipc::SceneDrawCmd& cmd,unsigned layout,const float vs[][4],const float ps[][4],bool masked=false) {
    const unsigned count=layout==3?3:layout==2?1:0;
    const unsigned viewport=7+2*count+(layout!=0);
    const unsigned spec=viewport+count+1;
    float packed[27][4]{};
    memcpy(packed,ps,32);
    memcpy(packed[2],ps[viewport],16);
    memcpy(packed[3],ps[viewport+1],16*count);
    memcpy(packed[3+count],ps[7],16*(viewport-7));
    memcpy(packed[spec-5],ps[5],32);
    memcpy(packed[spec-3],ps[spec],48);
    auto& s=cmd.surface;
    if (count) pack_spot_prop(cmd,2,vs,packed,count);
    else if (layout) pack_lit_prop(s,2,vs,packed);
    else pack_prop(s,2,vs,packed);
    s.vertex_mode=masked?9:7;
    memcpy(s.ambient,ps[3],16);
    memcpy(s.emissive,ps[4],16);
    memcpy(s.specular,ps[2],16);
    s.specular[2]=ps[spec+2][3];
}

inline unsigned transition_program(std::string_view data) {
    switch (instruction_id(data)) {
    case 0x22244c27919ae8e6ull: return render_ipc::scroll_program(19);
    case 0xae379e162aada983ull: return render_ipc::scroll_program(21);
    case 0x78bb837178b9856bull: return render_ipc::scroll_program(20);
    }
    if (data.find("Gen3_StaticEnv_")!=data.npos) {
        switch (instruction_id(data)) {
        case 0x3d7a25a549baa3c0ull: return render_ipc::scroll_program(17);
        case 0x165c9d5c90e7d6cfull: return render_ipc::scroll_program(18);
        case 0x4fdae6109080c956ull: return render_ipc::alpha_program(6);
        }
    }
    if (data.find("Gen3_StaticEnv_Simple")!=data.npos || data.find("Gen3_StaticEnv_SS_NoAlpha.fx")!=data.npos) {
        switch (instruction_id(data)) {
        case 0xc307443f5676eab2ull: return render_ipc::scroll_program(0);
        case 0x7b6f992711265466ull: return render_ipc::scroll_program(1);
        case 0x3c7f3cafdac46aeeull: return render_ipc::scroll_program(2);
        case 0x94895fede77006f1ull: return render_ipc::scroll_program(3);
        case 0x68257c7a4c8cd7e4ull: return render_ipc::scroll_program(4);
        case 0x7ec62dadda155105ull: return render_ipc::scroll_program(5);
        case 0xfb3346f53ab5d91eull: return render_ipc::scroll_program(6);
        case 0xb64df925cdd70f67ull: return render_ipc::scroll_program(7);
        case 0x546e232d8770f09full: return render_ipc::scroll_program(8);
        case 0xac9e4736a9e0f047ull: return render_ipc::scroll_program(9);
        case 0x95a8d7e82a2586ecull: return render_ipc::scroll_program(10);
        case 0x6011187133e58666ull: return render_ipc::scroll_program(11);
        case 0x7d02d20346444f42ull: return render_ipc::scroll_program(12);
        case 0x5a750a415caaa80dull: return render_ipc::scroll_program(13);
        case 0x5806e2adeb7fed0full: return render_ipc::scroll_program(14);
        case 0xd7aedfe34c3432cdull: return render_ipc::scroll_program(15);
        case 0xed054d02db19ea2aull: return render_ipc::scroll_program(16);
        }
    }
    if (data.find("OffscreenPaintSamp")!=data.npos && instruction_id(data)==0xd9c1a592152576f7ull)
        return render_ipc::kPaintScreen;
    if (data.find("alphaMaskMapSampler")!=data.npos) {
        switch (instruction_id(data)) {
        case 0x90190908eae2a158ull: return render_ipc::alpha_program(0);
        case 0x982eef90f7758d0aull: return render_ipc::alpha_program(1);
        case 0x24a5b5cadc67347full: return render_ipc::alpha_program(2);
        case 0x5166b30bb044dc30ull: return render_ipc::alpha_program(3);
        case 0x07111039aeab931cull: return render_ipc::alpha_program(4);
        case 0xf80c2f7f28c48defull: return render_ipc::alpha_program(5);
        }
    }
    auto has=[&](std::string_view token){ return data.find(token)!=data.npos; };
    if (auto particle=particle_program(data)) return particle;
    if (auto glow=glow_program_id(data)) return glow;
    if (has("Gen3_FX_PaintHose_AddBlend.fx") && instruction_id(data)==0x7e2db7f499734637ull)
        return render_ipc::kHose|render_ipc::kHoseAdd;
    if (has("Gen3_FX_PaintHose.fx") && has("normMapSampler") && has("envMapSampler") &&
        has("alphaThreshold") && has("bumpiness")) return render_ipc::kHose;
    if (has("Gen3_SFX_sketchOpaque.fx") && has("fresnelExp") && has("effectAlpha"))
        return render_ipc::kSketch;
    if (!has("projectionMatrix") || !has("maskMapSampler")) return 0;
    if (has("Gen3_SFX_JT_ZPrepass.fx")) return 0;
    if (has("distortionTextureSampler") && has("g_jigsawTransitionDistortFadeTime")) return 8192;
    if (has("paintThinnerProgress")) {
        if (has("psTransitionToSketch") && has("lightTransitionColourPaint")) return 512;
        if (has("psSketchTransition") && has("fresnelExp")) return 1024;
        if (has("psSimpleMask") && !has("distortionTextureSampler")) return 2048;
    }
    for (const char* file:{"Gen3_SFX_paintToSketchOpaque.fx","Gen3_SFX_sketchOpaqueTransition.fx",
                           "Gen3_SFX_sketchTransistionMask.fx","Gen3_SFX_sketchDistort.fx"})
        if (has(file)) return transition(file);
    return 0;
}
}
