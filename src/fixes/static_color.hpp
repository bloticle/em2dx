#pragma once
#include "../render64/render_ipc.hpp"
#include <d3d9.h>
#include <wrl/client.h>

namespace em2dx::scene {
// Exact gen3_staticenv_dl_lod0 pair. The base variant uses the same
// source name and a longer light program. Neither is the Z prepass.
constexpr uint64_t staticColorVS=0x4cbdbc8d786cdeb7ull;
constexpr uint64_t staticColorPS=0x672e091a4352ff2cull;
constexpr uint64_t tintedColorPS=0x245dc1019264b249ull;
constexpr uint64_t singleUvMaskPS=0x8e1b24995772d1ccull;
constexpr uint64_t metalSheenPS=0x9e4b335efba269d1ull;
constexpr uint64_t emissiveMaskPS=0xce42b910cf051341ull;
constexpr bool requiresLiveConstants(uint64_t pixel) {
    return pixel==singleUvMaskPS || pixel==metalSheenPS || pixel==emissiveMaskPS;
}
constexpr bool layeredColor(uint64_t pixel) {
    return pixel==0xbc7a37848438cac5ull || pixel==0x07fd4f70b1c8a11eull ||
           pixel==0x427a84e3bc2b72edull;
}
// Gen3_StaticEnv_DL switches light programs on the same rigid mesh.
// Match exact PS/VS pairs, never just the shared effect filename.
constexpr uint64_t staticVertexFor(uint64_t pixel) {
    switch(pixel) {
    case singleUvMaskPS: return 0xa0ed800a831896a7ull;
    case metalSheenPS:
    case emissiveMaskPS: return 0xf171ff75f959a010ull;
    case tintedColorPS: return staticColorVS;
    case 0xbc7a37848438cac5ull: return 0xbc015253510cd2d8ull;
    case 0x07fd4f70b1c8a11eull: return 0x2417e597f66645dcull;
    case 0x427a84e3bc2b72edull: return 0x4f9b122f1499978dull;
    case staticColorPS: return staticColorVS;
    case 0x13276a8a20bcddb2ull: return 0xdedf4a63c38f466dull;
    case 0x8c8eb770cbcc4916ull: return 0x6cad0eaa0b464c87ull;
    default: return 0;
    }
}

// PP_CopyBackBuffer starts a candidate scene. An actual full-viewport
// color draw after the copy can confirm the target even if the preceding
// camera used another surface or never reached its transparent pass.
struct OpaqueBoundary {
    IDirect3DDevice9* device{};
    unsigned first{};

    template<class Submit>
    bool close(IDirect3DDevice9* dev,uint32_t target,uint32_t previous,
               IDirect3DSurface9* next,bool depthChange,
               const render_ipc::SceneDrawCmd* draws,unsigned count,Submit submit) {
        if (!dev || dev!=device || !target || !draws || !count || first>count) return false;
        if (!depthChange && (!next || reinterpret_cast<uintptr_t>(next)==target)) return false;
        const bool confirmed=!depthChange && previous==target;
        Microsoft::WRL::ComPtr<IDirect3DSurface9> depth;
        if (depthChange && next) {
            if (FAILED(dev->GetDepthStencilSurface(&depth)) || !depth || depth.Get()==next) return false;
        }
        bool opaque=false;
        for (unsigned i=count;i>(confirmed?0u:first);--i) {
            const auto& d=draws[i-1];
            if (d.target!=target || !d.camera.flags || !d.mesh_hash || !d.index_count ||
                !(d.color_mask&7) || d.blend || !(d.depth&1)) continue;
            const auto& v=d.camera.viewport;
            if (!confirmed && (v[0]!=0 || v[1]!=0 || v[2]!=1 || v[3]!=1)) continue;
            opaque=true;
            break;
        }
        if (!opaque) return false;
        Microsoft::WRL::ComPtr<IDirect3DSurface9> current;
        if (FAILED(dev->GetRenderTarget(0,&current)) || reinterpret_cast<uintptr_t>(current.Get())!=target) return false;
        if (!depth && (FAILED(dev->GetDepthStencilSurface(&depth)) || !depth)) return false;
        if (!confirmed) {
            Microsoft::WRL::ComPtr<IDirect3DSurface9> back;
            D3DSURFACE_DESC frame{},scene{};
            if (FAILED(dev->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back)) ||
                FAILED(back->GetDesc(&frame)) || FAILED(current->GetDesc(&scene)) ||
                scene.Width!=frame.Width || scene.Height!=frame.Height ||
                scene.MultiSampleType!=D3DMULTISAMPLE_NONE ||
                (scene.Format!=D3DFMT_X8R8G8B8 && scene.Format!=D3DFMT_A8R8G8B8)) return false;
        }
        // Disarm before the submission touches any device state.
        device=nullptr;
        submit(current.Get());
        return true;
    }
};

struct StaticColorRoute {
    uint32_t previous{},ready{},target{};
    unsigned owned{};
    bool control{};
    uint64_t lastOwnedProgram{};

    void beginTarget(uint32_t id,const D3DSURFACE_DESC& d,bool world) {
        target=world && !control && previous==id && d.Format==D3DFMT_X8R8G8B8 &&
            d.MultiSampleType==D3DMULTISAMPLE_NONE && d.Width && d.Height ? id:0;
    }

    static bool material(const render_ipc::SceneDrawCmd& dc,uint64_t pixel) {
        if (!staticVertexFor(pixel)) return false;
        const auto maps=dc.material_hash;
        const bool three=(maps&65535) && ((maps>>16)&65535) && ((maps>>32)&65535);
        const auto& s=dc.surface;
        if (pixel==metalSheenPS)
            return s.shader_flags==0x104 && s.harmonics[7][2]==2.f && three && s.emission_texture;
        if (pixel==emissiveMaskPS)
            return s.shader_flags==(0x104|render_ipc::kEmission) && three && s.emission_texture;
        if (layeredColor(pixel) || pixel==singleUvMaskPS)
            return s.shader_flags==0x11c && three && (maps>>48) && s.emission_texture &&
                   s.harmonics[7][0]==1.f && s.harmonics[7][1]==(pixel==singleUvMaskPS?0.f:1.f);
        return s.shader_flags==0x104 && (pixel!=tintedColorPS || (three && s.harmonics[7][2]==12.f));
    }
    bool eligible(const render_ipc::SceneDrawCmd& dc,uint64_t pixel) const {
        const auto& v=dc.camera.viewport;
        return target && dc.target==target && material(dc,pixel) &&
               dc.material_kind==render_ipc::MaterialKind::Opaque &&
               dc.mesh_hash && dc.index_count && (dc.material_hash&65535) && dc.camera.flags &&
               v[0]==0 && v[1]==0 && v[2]==1 && v[3]==1 &&
               dc.color_mask==15 && !dc.blend && !(dc.surface.alpha_flags&512) &&
               dc.depth==(1|(D3DCMP_LESSEQUAL<<2));
    }
    // Any opaque world/character draw whose depth was already written by the
    // Z-prepass (ZWRITEENABLE==0, LESSEQUAL) and whose full-screen color is
    // overwritten by the D3D12 overlay can safely skip the duplicate D3D9 draw.
    bool eligibleOpaque(const render_ipc::SceneDrawCmd& dc) const {
        const auto& v=dc.camera.viewport;
        return target && dc.target==target &&
               (dc.material_kind==render_ipc::MaterialKind::Opaque ||
                dc.material_kind==render_ipc::MaterialKind::ActorCaster) &&
               dc.mesh_hash && dc.index_count && (dc.material_hash&65535) && dc.camera.flags &&
               v[0]==0 && v[1]==0 && v[2]==1 && v[3]==1 &&
               dc.color_mask==15 && !dc.blend && !(dc.surface.alpha_flags&512) &&
               dc.depth==(1|(D3DCMP_LESSEQUAL<<2));
    }

    // A missed response cannot expose an incomplete scene. Require a fresh
    // successful handoff before dropping any more duplicate color work.
    bool finish(bool bound) {
        const bool incomplete=owned && (!bound || target!=ready);
        previous=bound && !incomplete?ready:0;
        owned=target=ready=0;
        return incomplete;
    }
};
}
