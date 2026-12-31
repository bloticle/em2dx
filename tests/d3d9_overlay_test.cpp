#include "../src/fixes/opaque_overlay.hpp"
#include "../src/fixes/decal_stream.hpp"
#include "../src/fixes/static_color.hpp"
#include "../src/fixes/opaque_hooks.hpp"
#include "../src/fixes/managed_warmup.hpp"
#include <functional>
#include <d3d9on12.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <cstring>

using Microsoft::WRL::ComPtr;
#define OK(expr) do { HRESULT hr=(expr); if (FAILED(hr)) { printf("line %d: hr=%08x\n",__LINE__,unsigned(hr)); return 1; } } while (0)

#include "../src/render64/shm_transport.hpp"
#include "../src/render64/asset_arena.hpp"
#include "../src/render64/tex_arena.hpp"
#include <vector>
#include <algorithm>
#include "env_mask_test.hpp"
#include "music_land_test.hpp"
#include "glass_ball_test.hpp"
#include "spray_test.hpp"
#include "toon_stencil_test.hpp"
#include "transfer_bench.hpp"
#include "transfer_resize.hpp"
#include "actor_depth_fixture.hpp"
#include "paint_sampler_test.hpp"
#include "pose_bridge_fixture.hpp"

// Only the pixel shader changes. Give the two UV sets and vertex color
// independent gradients so swapping semantics, mask channels or alpha fails.
static int check_direct_masks(IDirect3DDevice9* dev,bool scroll=false) {
    using namespace em2dx::scene;
    _setmode(_fileno(stdin),_O_BINARY);
    constexpr int size=64;
    ComPtr<IDirect3DSurface9> target,read;
    OK(dev->SetDepthStencilSurface(nullptr));
    OK(dev->SetRenderState(D3DRS_ZENABLE,FALSE));
    OK(dev->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE));
    OK(dev->CreateRenderTarget(size,size,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&target,nullptr));
    OK(dev->SetRenderTarget(0,target.Get()));
    OK(dev->CreateOffscreenPlainSurface(size,size,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&read,nullptr));
    constexpr char probe[]=R"(
        float4 vs(float3 p:POSITION0,float4 color:COLOR0,float4 uv:TEXCOORD0,
                  out float4 c:COLOR0,out float4 src:TEXCOORD0,out float4 image:TEXCOORD1,
                  out float4 depth:TEXCOORD2,out float4 axes:TEXCOORD3,out float4 clip:TEXCOORD5):POSITION0 {
            c=color; src=uv; image=float4(uv.zw,color.r,color.a);
            axes=float4(color.g,uv.xy,1+uv.z);
            clip=float4(0,0,color.b,1+uv.x);
            depth=float4(color.bg,color.g,1+uv.y);
            return float4(p,1);
        }
    )";
    ComPtr<ID3DBlob> blob;
    OK(D3DCompile(probe,sizeof(probe),nullptr,nullptr,nullptr,"vs","vs_3_0",0,0,&blob,nullptr));
    ComPtr<IDirect3DVertexShader9> vs;
    OK(dev->CreateVertexShader(static_cast<const DWORD*>(blob->GetBufferPointer()),&vs));
    OK(dev->SetVertexShader(vs.Get()));
    OK(dev->SetFVF(D3DFVF_XYZ|D3DFVF_DIFFUSE|D3DFVF_TEX1|D3DFVF_TEXCOORDSIZE4(0)));
    struct Vertex { float x,y,z; DWORD tint; float u,v,s,t; };
    const Vertex quad[]={
        {-1, 1,.5f,0x41843abd,0,0,.32f,1.04f},{1, 1,.5f,0xd9ec7217,1,0,.01f,.08f},
        {-1,-1,.5f,0xabe3ae8c,0,1,.95f,.74f},{1,-1,.5f,0xff2d65fa,1,1,1.2f,.21f}};
    // Reflected glow reads a normal (s0), an environment ramp (s1) and
    // the independent green-channel emissive mask (s2).
    constexpr UINT slots=3;
    constexpr uint64_t reflectedGlow=0xb19d8e722bd8d467ull;
    for (UINT s=0;s<slots;++s) {
        ComPtr<IDirect3DTexture9> tex;
        OK(dev->CreateTexture(16,16,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&tex,nullptr));
        D3DLOCKED_RECT lock{};
        OK(tex->LockRect(0,&lock,nullptr,0));
        for (int y=0;y<16;++y) for (int x=0;x<16;++x) {
            auto row=reinterpret_cast<DWORD*>(static_cast<char*>(lock.pBits)+y*lock.Pitch);
            row[x]=D3DCOLOR_ARGB((x*17+y*13+51*s)%256,(x*13+62*s)%256,(y*17+77*s)%256,7*x+9*y);
        }
        OK(tex->UnlockRect(0));
        OK(dev->SetTexture(s,tex.Get()));
        OK(dev->SetSamplerState(s,D3DSAMP_MINFILTER,D3DTEXF_LINEAR));
        OK(dev->SetSamplerState(s,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR));
    }
    std::array<DWORD,size*size> reference{};
    std::vector<uint64_t> ids(scroll?22:38);
    for (auto& id:ids) {
        DWORD bytes=0;
        if (fread(&bytes,4,1,stdin)!=1 || !bytes || bytes%4 || bytes>16384) return 61;
        std::vector<DWORD> raw(bytes/4);
        if (fread(raw.data(),1,bytes,stdin)!=bytes || raw.back()!=0xffff) return 62;
        id=instruction_id({reinterpret_cast<const char*>(raw.data()),bytes});
        const char* name=fragment_entry(id);
        if (!name || paired_pixel(id) || !fragment_code(name) || std::count(ids.begin(),ids.end(),id)!=1) return 63;
        ComPtr<IDirect3DPixelShader9> ps[3];
        const char* effect=nullptr;
        if (particle_candidate(id)) {
            for (uint64_t vertex:{0xd425db43313b968eull,0x2b32f7916062cafeull,0x3d0337cb0c6d42acull,
                                  0x45c3c99da5e6ce26ull,0x1c03a80be4a6314aull,0xd531ef8d269e7f53ull,
                                  0xc4e15316e062e617ull,0x6d686d6435812b7eull}) {
                if (world_particle(id,vertex,2,4) || world_particle(id,vertex,38,77) ||
                    world_particle(id,vertex+1,38,76)) return 67;
                if (auto* entry=world_particle(id,vertex,38,76)) effect=entry;
            }
            if (!effect || !fragment_code(effect)) return 67;
            OK(dev->CreatePixelShader(fragment_code(effect),&ps[2]));
        } else if (id==0x1343d7cda9240f57ull) {
            effect=lighting_fragment(id,name,true);
            if (!effect || !fragment_code(effect)) return 67;
            OK(dev->CreatePixelShader(fragment_code(effect),&ps[2]));
        }
        unsigned changed=0;
        OK(dev->CreatePixelShader(raw.data(),&ps[0]));
        OK(dev->CreatePixelShader(fragment_code(name),&ps[1]));
        // Check both the unblended result and how its opacity affects scene color.
        const unsigned passes=scroll || effect ? 4u : 6u;
        for (unsigned trial=0;trial<passes;++trial) {
            const unsigned pass=trial%4;
            OK(dev->SetRenderState(D3DRS_ALPHABLENDENABLE,trial>=4));
            OK(dev->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA));
            OK(dev->SetRenderState(D3DRS_DESTBLEND,trial==4?D3DBLEND_ONE:D3DBLEND_INVSRCALPHA));
            for (UINT s=0;s<slots;++s) {
                const bool clamp=s==2?(pass==1 || pass==2):(pass&(1u<<s))!=0;
                DWORD address=clamp?D3DTADDRESS_CLAMP:D3DTADDRESS_WRAP;
                OK(dev->SetSamplerState(s,D3DSAMP_ADDRESSU,address));
                OK(dev->SetSamplerState(s,D3DSAMP_ADDRESSV,address));
            }
            float k[][4]={{.27f+.16f*pass,.91f,.73f,.64f},{1.12f,.62f,.25f,.81f},
                                {-.51f,.32f,.58f,0},{-.5f,-.5f,0,1},{.08f+.11f*pass,0,0,0},
                                {2,0,0,0},{.4f,.27f,.1f,0},{.32f,-.15f,.8f,0}};
            if (scroll) {
                k[1][0]=.27f; k[2][0]=.35f; k[3][0]=.4f;
                k[5][0]=.17f; k[7][0]=3.5f;
            }
            if (id==0xca656d933764645aull) {
                k[1][0]=.13f+.16f*pass;
                k[2][0]=1.25f;
            }
            if (id==0xf941ab1651cdc253ull || id==0x9d11e58092de33faull) {
                k[0][0]=.07f+.04f*pass;
                k[1][0]=3.5f;
            }
            if (id==0x1343d7cda9240f57ull) {
                k[2][0]=.18f*pass; k[3][0]=3.5f; k[5][3]=.83f; k[6][3]=1.25f;
            }
            if (id==0x982eef90f7758d0aull) k[6][0]=float(pass&1);
            if (id==reflectedGlow) {
                // The probe exports UV and all three packed basis vectors
                // in TEXCOORD1..3. Test a rotated normal and a signed ramp V.
                const float glow[][4]={{.8f,0,.6f,0},{0,1,0,0},{-.6f,0,.8f,0},
                    {1,0,0,0},{0,.8f,-.6f,0},{.04f*pass,.07f,.18f,0}};
                memcpy(k,glow,sizeof(glow));
            }
            if (id==0xc5f71ec87b911937ull || id==0x62647adac248cf29ull || id==0xd68cea597898c6e7ull) {
                // Reconstruct depth on both sides of the fragment. Keep the
                // animated UV rows distinct from the projection scale.
                const float fade[][4]={{0,0,2.6f,.1f+.15f*pass},{0,0,.125f,1},{.6f,.23f,.85f,1},
                    {.55f,.45f,0,0},{.4f,.4f,1,0},{.6f,.25f,1,.9f},
                    {.13f,.6f,.2f,0},{0,0,1,0},{.06f,.12f,.3f,0}};
                OK(dev->SetPixelShaderConstantF(2,fade[0],9));
            } else if (id==0x8bd1db1e490288aeull) {
                k[5][3]=.85f;
                OK(dev->SetPixelShaderConstantF(0,k[0],8));
            } else OK(dev->SetPixelShaderConstantF(0,k[0],8));
            for (int i=0;i<(effect?3:2);++i) {
                OK(dev->SetPixelShader(ps[i].Get()));
                OK(dev->Clear(0,nullptr,D3DCLEAR_TARGET,trial>=4?0x61312214u:0u,1,0));
                OK(dev->BeginScene());
                OK(dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(Vertex)));
                OK(dev->EndScene());
                OK(dev->GetRenderTargetData(target.Get(),read.Get()));
                D3DLOCKED_RECT lock{};
                OK(read->LockRect(&lock,nullptr,D3DLOCK_READONLY));
                unsigned errors=0;
                for (int y=0;y<size;++y) {
                    auto row=static_cast<const char*>(lock.pBits)+y*lock.Pitch;
                    auto ref=reference.data()+y*size;
                    if (!i) memcpy(ref,row,4*size);
                    else if (i==2) {
                        auto out=reinterpret_cast<const DWORD*>(row);
                        for (int x=0;x<size;++x) {
                            errors+=abs(int(ref[x]>>24)-int(out[x]>>24))>1;
                            changed+=((ref[x]^out[x])&0xffffffu)!=0;
                        }
                    } else errors+=memcmp(ref,row,4*size)!=0;
                }
                OK(read->UnlockRect());
                // Zero opacity can legitimately leave just the background in
                // blended trials. Always compare bytes and require varied raw RGBA.
                if (errors || (trial<4 && std::all_of(reference.begin(),reference.end(),
                                                     [&](DWORD c){return c==reference[0];}))) {
                    printf("Direct fragment %s pass %u mismatched rows %u or uniform output\n",name,trial,errors);
                    return 64;
                }
            }
        }
        if (effect && !changed) return 68;
        if (effect) printf("%s changed %u colors, coverage preserved\n",effect,changed);
        printf("Direct fragment %s matched %u RGBA pixels\n",name,passes*size*size);
    }
    if (!scroll && std::find(ids.begin(),ids.end(),reflectedGlow)==ids.end()) return 65;
    return fgetc(stdin)==EOF?0:65;
}

static bool check_static_route() {
    using namespace em2dx;
    scene::StaticColorRoute s{};
    static_assert(scene::requiresLiveConstants(scene::metalSheenPS) &&
                  scene::requiresLiveConstants(scene::singleUvMaskPS) &&
                  scene::requiresLiveConstants(scene::emissiveMaskPS) &&
                  !scene::requiresLiveConstants(scene::staticColorPS));
    D3DSURFACE_DESC rt{};
    rt.Width=2560; rt.Height=1440; rt.Format=D3DFMT_X8R8G8B8;
    render_ipc::SceneDrawCmd dc{};
    dc.target=42; dc.surface.shader_flags=0x104; dc.mesh_hash=9;
    dc.material_hash=17; dc.index_count=6; dc.camera.flags=1;
    dc.camera.viewport[2]=dc.camera.viewport[3]=1;
    dc.depth=1|(D3DCMP_LESSEQUAL<<2);
    auto test=[&](const auto& draw) { return s.eligible(draw,scene::staticColorPS); };
    s.beginTarget(42,rt,true);
    if (test(dc)) return false;
    s.ready=42;
    if (s.finish(true) || s.previous!=42) return false;
    for (int i=0;i<5;++i) {
        auto other=rt;
        if (!i) other.Format=D3DFMT_A8R8G8B8;
        if (i==1) other.MultiSampleType=D3DMULTISAMPLE_2_SAMPLES;
        s.control=i==4;
        s.beginTarget(i==2?43:42,other,i!=3);
        if (s.target) return false;
    }
    s.control=false;
    s.beginTarget(42,rt,true);
    constexpr uint64_t point=0x13276a8a20bcddb2ull, full=0x8c8eb770cbcc4916ull;
    static_assert(scene::staticVertexFor(point)==0xdedf4a63c38f466dull);
    static_assert(scene::staticVertexFor(full)==0x6cad0eaa0b464c87ull);
    static_assert(!scene::staticVertexFor(0) && !scene::staticVertexFor(full^1));
    {
        auto draw=dc;
        constexpr auto tint=scene::tintedColorPS;
        if (s.eligible(draw,tint)) return false;
        draw.material_hash=0x0300020001ull;
        draw.surface.harmonics[7][2]=12.f;
        if (!s.eligible(draw,tint)) return false;
        draw.surface.shader_flags=0x11c;
        draw.surface.harmonics[7][2]=0.f;
        draw.surface.harmonics[7][0]=draw.surface.harmonics[7][1]=1.f;
        draw.material_hash|=4ull<<48;
        draw.surface.emission_texture=5;
        for(auto pair:{0xbc7a37848438cac5ull,0x07fd4f70b1c8a11eull,0x427a84e3bc2b72edull}) {
            if(!s.eligible(draw,pair) || s.eligible(draw,pair^1) || s.eligible(draw,tint)) return false;
            for(unsigned i=0;i<4;++i) {
                auto missing=draw;
                missing.material_hash&=~(0xffffull<<(16*i));
                if(s.eligible(missing,pair)) return false;
            }
            auto missing=draw;
            missing.surface.emission_texture=0;
            if(s.eligible(missing,pair)) return false;
            missing=draw;
            missing.surface.harmonics[7][1]=0;
            if(s.eligible(missing,pair)) return false;
            if(!s.eligible(missing,scene::singleUvMaskPS) || s.eligible(draw,scene::singleUvMaskPS)) return false;
        }
        draw.surface.shader_flags=0x104;
        draw.surface.harmonics[7][2]=2;
        if(!s.eligible(draw,scene::metalSheenPS) || s.eligible(draw,scene::emissiveMaskPS)) return false;
        draw.surface.shader_flags|=render_ipc::kEmission;
        if(s.eligible(draw,scene::metalSheenPS) || !s.eligible(draw,scene::emissiveMaskPS)) return false;
        draw.surface.emission_texture=0;
        if(s.eligible(draw,scene::emissiveMaskPS)) return false;
    }
    if (!test(dc) || !s.eligible(dc,point) || !s.eligible(dc,full) ||
        s.eligible(dc,full^1) || s.eligible(dc,scene::staticColorVS)) return false;
    for (int i=0;i<11;++i) {
        auto bad=dc;
        switch (i) {
        case 0: bad.target++; break;
        case 1: bad.surface.shader_flags|=4096; break;
        case 2: bad.camera.flags=0; break;
        case 3: bad.camera.viewport[2]=.5f; break;
        case 4: bad.blend=1; break;
        case 5: bad.depth|=2; break;
        case 6: bad.color_mask=7; break;
        case 7: bad.surface.alpha_flags|=512; break;
        case 8: bad.mesh_hash=0; break;
        case 9: bad.material_hash=0; break;
        case 10: bad.depth=1|(D3DCMP_EQUAL<<2); break;
        }
        if (test(bad) || s.eligible(bad,point) || s.eligible(bad,full)) return false;
    }
    s.owned=1;
    if (!s.finish(false) || s.previous || s.owned || s.target) return false;
    s.beginTarget(42,rt,true);
    if (test(dc) || s.finish(false)) return false;
    s.previous=42;
    s.beginTarget(42,rt,true);
    s.owned=1; s.ready=42;
    return !s.finish(true) && s.previous==42 && !s.owned;
}

static std::function<void(IDirect3DDevice9*,IDirect3DSurface9*,bool)> observe;
struct BoundaryProbe {
    explicit BoundaryProbe(IDirect3DDevice9* dev) {
        em2dx::scene::OpaqueHooks::install(dev,[](auto* d,auto* next,bool detach){
            if (observe) observe(d,next,detach);
        });
    }
    bool ready() const {
        return em2dx::scene::OpaqueHooks::colorReady() && em2dx::scene::OpaqueHooks::depthReady();
    }
    ~BoundaryProbe(){ em2dx::scene::OpaqueHooks::uninstall(); observe={}; }
};

// Run the same boundary logic used by the bridge before either device
// unbind. A new camera cannot depend on the last scene's target identity.
static int check_boundaries(IDirect3DDevice9* dev,IDirect3DSurface9* scene,int argc,char** argv) {
    using namespace em2dx;
    using namespace render_ipc;
    ComPtr<IDirect3DSurface9> back,offscreen,depth;
    OK(dev->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back));
    OK(dev->GetDepthStencilSurface(&depth));
    OK(dev->CreateRenderTarget(128,128,D3DFMT_X8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&offscreen,nullptr));
    auto id=[](IDirect3DSurface9* s){ return uint32_t(reinterpret_cast<uintptr_t>(s)); };
    SceneDrawCmd dc{};
    dc.camera.flags=1;
    dc.camera.viewport[2]=dc.camera.viewport[3]=1;
    dc.target=id(scene); dc.index_count=3; dc.mesh_hash=7; dc.depth=1;
    unsigned calls=0;
    auto submit=[&](auto*){++calls;};
    scene::OpaqueBoundary boundary{dev,0};
    auto reject=[&](const SceneDrawCmd& cmd,IDirect3DSurface9* next){
        return !boundary.close(dev,cmd.target,0,next,false,&cmd,1,submit) && !calls;
    };
    if (!reject(dc,scene) || !reject(dc,nullptr)) return 81;
    for (unsigned i=0;i<8;++i) {
        auto bad=dc;
        switch (i) {
        case 0: bad.camera.flags=0; break;
        case 1: bad.color_mask=8; break;
        case 2: bad.depth=0; break;
        case 3: bad.blend=1; break;
        case 4: bad.target=id(offscreen.Get()); break;
        case 5: bad.camera.viewport[2]=.5f; break;
        case 6: bad.index_count=0; break;
        case 7: bad.mesh_hash=0; break;
        }
        if (!reject(bad,back.Get())) return 82;
    }
    boundary.first=1;
    if (!reject(dc,back.Get())) return 83;
    boundary.first=0;
    OK(dev->SetRenderTarget(0,offscreen.Get()));
    auto off=dc;
    off.target=id(offscreen.Get());
    if (!reject(off,back.Get())) return 84;
    OK(dev->SetRenderTarget(0,scene));
    OK(dev->SetDepthStencilSurface(nullptr));
    if (!reject(dc,back.Get())) return 85;
    OK(dev->SetDepthStencilSurface(depth.Get()));
    ComPtr<IDirect3DSurface9> replacement;
    D3DSURFACE_DESC desc{};
    OK(depth->GetDesc(&desc));
    OK(dev->CreateDepthStencilSurface(desc.Width,desc.Height,desc.Format,desc.MultiSampleType,
                                      desc.MultiSampleQuality,FALSE,&replacement,nullptr));
    BoundaryProbe probe(dev);
    if (!probe.ready()) return 91;
    // Even if this is the previous frame's target, neither an initial
    // bind nor a temporary swap before fresh scene geometry can submit.
    observe=[&](auto* d,auto* next,bool changeDepth) {
        boundary.close(d,id(scene),id(scene),next,changeDepth,&dc,1,submit);
    };
    boundary.first=1;
    OK(dev->SetDepthStencilSurface(replacement.Get()));
    OK(dev->SetDepthStencilSurface(nullptr));
    boundary.first=0;
    OK(dev->SetDepthStencilSurface(depth.Get()));
    dc.camera.viewport[2]=.5f;
    OK(dev->SetDepthStencilSurface(replacement.Get()));
    OK(dev->SetDepthStencilSurface(depth.Get()));
    dc.camera.viewport[2]=1;
    observe={};
    if (calls || boundary.device!=dev) return 95;
    for (int i=1;i<argc;++i) {
        std::vector<SceneDrawCmd> draws{dc};
        if (i>1) {
            std::unique_ptr<FILE,decltype(&fclose)> file(fopen(argv[i],"rb"),&fclose);
            SceneSnapshotHeader h{};
            if (!file || fseek(file.get(),16,SEEK_SET) || fread(&h,sizeof h,1,file.get())!=1 ||
                h.version!=kVersion || !h.scene_target || !h.draw_count || h.draw_count>4096) return 86;
            draws.resize(h.draw_count);
            if (fread(draws.data(),sizeof(SceneDrawCmd),h.draw_count,file.get())!=h.draw_count) return 87;
            for (auto& d:draws) d.target=d.target==h.scene_target?id(scene):0;
        }
        unsigned colors=0,depths=0,swaps=0,wrongDepth=0;
        const unsigned before=calls;
        for (unsigned frame=0;frame<120;++frame) {
            boundary={dev,0};
            observe=[&](auto* d,auto* next,bool detach) {
                if (boundary.close(d,id(scene),(frame/3)%2?id(back.Get()):0,next,detach,
                                   draws.data(),unsigned(draws.size()),[&](auto* rt) {
                    ComPtr<IDirect3DSurface9> active;
                    if (FAILED(d->GetDepthStencilSurface(&active)) || active.Get()!=depth.Get()) ++wrongDepth;
                    submit(rt);
                })) {
                    if (!detach) ++colors;
                    else if (next) ++swaps;
                    else ++depths;
                }
            };
            OK(dev->BeginScene());
            // A redundant bind must not end the pass.
            OK(dev->SetDepthStencilSurface(depth.Get()));
            if (calls!=before+frame) return 94;
            if (frame%3==0) OK(dev->SetDepthStencilSurface(nullptr));
            if (frame%3==1) OK(dev->SetDepthStencilSurface(replacement.Get()));
            OK(dev->SetRenderTarget(0,back.Get()));
            OK(dev->SetDepthStencilSurface(nullptr));
            OK(dev->SetRenderTarget(0,scene));
            OK(dev->SetDepthStencilSurface(depth.Get()));
            OK(dev->EndScene());
            observe={};
            if (calls!=before+frame+1) {
                printf("boundary rejected %s frame=%u\n",argv[i],frame);
                return 88;
            }
        }
        printf("%s draws=%zu submissions=%u/120 depth=%u color=%u swaps=%u wrongDepth=%u\n",
               argv[i],draws.size(),calls-before,depths,colors,swaps,wrongDepth);
        if (colors!=40 || depths!=40 || swaps!=40 || wrongDepth) return 92;
    }
    printf("Opaque boundary controls passed\n");
    return 0;
}

template<class T> struct ReplayView {
    const T* data=nullptr;
    explicit ReplayView(const wchar_t* name) {
        HANDLE file=OpenFileMappingW(FILE_MAP_READ,FALSE,name);
        if (file) {
            data=static_cast<const T*>(MapViewOfFile(file,FILE_MAP_READ,0,0,sizeof(T)));
            CloseHandle(file);
        }
    }
    ~ReplayView(){ if (data) UnmapViewOfFile(data); }
};

// The captured AlphaStencil surfaces use BC1 chains with no padding
// between levels. D3D9 locks may supply a larger row pitch.
static int load_mask(IDirect3DDevice9* dev,const em2dx::render_ipc::TexArena& arena,
                     UINT id,ComPtr<IDirect3DTexture9>& mask) {
    using namespace em2dx::render_ipc;
    if (!id || id>kMaxTexAssets || id>arena.tex_count || arena.magic!=kTexArenaMagic ||
        arena.version!=kTexArenaVersion || arena.data_write_cursor>kTexDataBytes) return 11;
    const auto& e=arena.textures[id-1];
    if (e.tex_id!=id || e.ready!=2 || e.format!=TexFormat::BC1 || !e.width || !e.height ||
        e.width>8192 || e.height>8192 || !e.mip_count || e.mip_count>14 ||
        uint64_t(e.data_offset)+e.data_bytes>arena.data_write_cursor) return 11;
    OK(dev->CreateTexture(e.width,e.height,e.mip_count,0,D3DFMT_DXT1,D3DPOOL_MANAGED,&mask,nullptr));
    UINT used=0;
    for (UINT i=0;i<e.mip_count;++i) {
        UINT bytes=8*((std::max(1u,e.width>>i)+3)/4);
        UINT rows=(std::max(1u,e.height>>i)+3)/4;
        if (bytes*rows>e.data_bytes-used) return 11;
        D3DLOCKED_RECT lock{};
        OK(mask->LockRect(i,&lock,nullptr,0));
        for (UINT y=0;y<rows;++y) {
            memcpy(static_cast<char*>(lock.pBits)+lock.Pitch*y,arena.data+e.data_offset+used,bytes);
            used+=bytes;
        }
        OK(mask->UnlockRect(i));
    }
    return used==e.data_bytes?0:11;
}

// Independent D24 prepass for captured triangles with optional green-channel cutout.
// Mark visibility in alpha. The production quad writes only RGB.
static int replay_depth(IDirect3DDevice9* dev,IDirect3DSurface9* target,IDirect3DSurface9* read,UINT w,UINT h,ActorDepthFixture* archive,bool hasDepth=false,int boundaryMode=-1) {
    using namespace em2dx::render_ipc;
    ReplayView<SharedChannel> scene(L"Local\\EM2DX_ReplayScene");
    ReplayView<AssetArena> geo(L"Local\\EM2DX_ReplayMesh");
    if (!scene.data || !geo.data || scene.data->version!=kChannelVersion ||
        geo.data->magic!=kAssetArenaMagic || geo.data->data_write_cursor>kAssetDataBytes) return 5;
    ReplayView<TexArena> textures(L"Local\\EM2DX_ReplayTex");
    auto& slot=scene.data->slots[0];
    if (slot.state || slot.header.width!=w || slot.header.height!=h ||
        !slot.header.draw_count || slot.header.draw_count>kMaxDrawCommands) return 5;
    constexpr char source[]=R"(
        row_major float4x4 clip : register(c0);
        float4 ears[6] : register(c4);
        float4 skin : register(c10);
        sampler2D mask : register(s0);
        float4 project(float3 p:POSITION,float4 color:TEXCOORD0,float2 uv:TEXCOORD1,
                       out float3 maskData:TEXCOORD0):POSITION {
            maskData=float3(uv,color.a);
            float4 local=float4(p,1);
            if (skin.x && color.y>=.48) {
                float side=color.y<.9;
                local.xyz=float3(dot(local,ears[0]+side*ears[3]),
                                 dot(local,ears[1]+side*ears[4]),
                                 dot(local,ears[2]+side*ears[5]));
            }
            return mul(local,clip);
        }
        float4 mark():COLOR0 { return float4(0,0,0,1); }
        float4 stencil(float3 data:TEXCOORD0):COLOR0 {
            return float4(0,0,0,tex2D(mask,data.xy).g*data.z);
        }
    )";
    ComPtr<ID3DBlob> vb,pb,mb;
    OK(D3DCompile(source,sizeof(source),nullptr,nullptr,nullptr,"project","vs_3_0",0,0,&vb,nullptr));
    OK(D3DCompile(source,sizeof(source),nullptr,nullptr,nullptr,"mark","ps_3_0",0,0,&pb,nullptr));
    ComPtr<IDirect3DVertexShader9> vs;
    ComPtr<IDirect3DPixelShader9> ps,masked;
    OK(D3DCompile(source,sizeof(source),nullptr,nullptr,nullptr,"stencil","ps_3_0",0,0,&mb,nullptr));
    OK(dev->CreatePixelShader(static_cast<DWORD*>(mb->GetBufferPointer()),&masked));
    OK(dev->CreateVertexShader(static_cast<DWORD*>(vb->GetBufferPointer()),&vs));
    OK(dev->CreatePixelShader(static_cast<DWORD*>(pb->GetBufferPointer()),&ps));
    ComPtr<IDirect3DTexture9> color,depth;
    OK(dev->CreateTexture(w,h,1,0,D3DFMT_A8B8G8R8,D3DPOOL_MANAGED,&color,nullptr));
    OK(dev->CreateTexture(w,h,1,0,D3DFMT_R32F,D3DPOOL_MANAGED,&depth,nullptr));
    D3DLOCKED_RECT c{},z{};
    OK(color->LockRect(0,&c,nullptr,0));
    OK(depth->LockRect(0,&z,nullptr,0));
    for (UINT y=0;y<h;++y) {
        auto* row=reinterpret_cast<DWORD*>(static_cast<char*>(c.pBits)+y*c.Pitch);
        // Keep actual World RGB for boundary comparisons. Reserve one
        // blue bit so a black accepted pixel still differs from a Z reject.
        const DWORD mark=boundaryMode>=0 ? 0x10000u : 0xffffffu;
        for (UINT x=0;x<w;++x) row[x]=scene.data->rgba[y*w+x]|mark;
        memcpy(static_cast<char*>(z.pBits)+y*z.Pitch,scene.data->depth+y*w,w*4);
    }
    OK(color->UnlockRect(0)); OK(depth->UnlockRect(0));
    if (!hasDepth) OK(dev->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0,1,0));
    OK(dev->BeginScene());
    const D3DVERTEXELEMENT9 format[]={
        {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},
        {0,24,D3DDECLTYPE_FLOAT2,0,D3DDECLUSAGE_TEXCOORD,1},
        {0,32,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_TEXCOORD,0},D3DDECL_END()};
    ComPtr<IDirect3DVertexDeclaration9> decl;
    OK(dev->CreateVertexDeclaration(format,&decl));
    OK(dev->SetVertexDeclaration(decl.Get()));
    OK(dev->SetVertexShader(vs.Get()));
    OK(dev->SetPixelShader(ps.Get()));
    OK(dev->SetRenderState(D3DRS_ZENABLE,TRUE));
    OK(dev->SetRenderState(D3DRS_ZWRITEENABLE,TRUE));
    OK(dev->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESSEQUAL));
    std::vector<ComPtr<IDirect3DTexture9>> masks(kMaxTexAssets+1);
    std::vector<UINT> indices;
    for (UINT j=0;!hasDepth && j<slot.header.draw_count;++j) {
        auto& cmd=slot.draws[j];
        if (!cmd.mesh_hash || cmd.mesh_hash>kMaxMeshAssets || cmd.mesh_hash>geo.data->mesh_count) return 6;
        auto& m=geo.data->meshes[cmd.mesh_hash-1];
        const UINT item=m.ib_is_32bit?4:2;
        const bool insideMask=archive && archive->paint && cmd.surface.shader_flags==0x1004;
        const UINT stride=(cmd.material_kind==MaterialKind::ActorCaster || insideMask)?56:72;
        if (m.ready!=2 || m.pos_offset || m.vb_stride!=stride || m.vb_bytes%stride ||
            uint64_t(m.vb_data_offset)+m.vb_bytes>geo.data->data_write_cursor ||
            uint64_t(m.ib_data_offset)+m.ib_bytes>geo.data->data_write_cursor ||
            !cmd.index_count || cmd.index_count%3 ||
            uint64_t(cmd.start_index)+cmd.index_count>m.ib_bytes/item) return 7;
        indices.assign(cmd.index_count,0);
        for (UINT i=0;i<cmd.index_count;++i) {
            memcpy(&indices[i],geo.data->data+m.ib_data_offset+(cmd.start_index+i)*item,item);
            int64_t value=int64_t(indices[i])+cmd.base_vertex;
            if (value<0 || value>=m.vb_bytes/stride) return 8;
            indices[i]=UINT(value);
        }
        if ((cmd.surface.shader_flags&4) && cmd.surface.harmonics[7][2]==4) {
            UINT id=UINT(cmd.material_hash>>32)&65535;
            if (!textures.data || id>kMaxTexAssets || (!masks[id] && load_mask(dev,*textures.data,id,masks[id]))) return 11;
            if (((cmd.surface.alpha_flags>>10)&7)!=6) return 12;
            OK(dev->SetTexture(0,masks[id].Get()));
            OK(dev->SetPixelShader(masked.Get()));
            OK(dev->SetRenderState(D3DRS_ALPHATESTENABLE,TRUE));
            OK(dev->SetRenderState(D3DRS_ALPHAFUNC,D3DCMP_GREATEREQUAL));
            OK(dev->SetRenderState(D3DRS_ALPHAREF,cmd.surface.alpha_ref));
            const auto& row=cmd.surface.harmonics[6];
            if (row[2]!=6) return 13;
            const unsigned bits=unsigned(row[1]);
            DWORD bias=0,border=0;
            memcpy(&bias,&row[3],4);
            memcpy(&border,&row[0],4);
            OK(dev->SetSamplerState(0,D3DSAMP_ADDRESSU,bits&7));
            OK(dev->SetSamplerState(0,D3DSAMP_ADDRESSV,(bits>>3)&7));
            OK(dev->SetSamplerState(0,D3DSAMP_MINFILTER,(bits>>6)&3));
            OK(dev->SetSamplerState(0,D3DSAMP_MAGFILTER,(bits>>8)&3));
            OK(dev->SetSamplerState(0,D3DSAMP_MIPFILTER,(bits>>10)&3));
            OK(dev->SetSamplerState(0,D3DSAMP_MAXMIPLEVEL,(bits>>12)&15));
            OK(dev->SetSamplerState(0,D3DSAMP_MAXANISOTROPY,1+((bits>>16)&15)));
            OK(dev->SetSamplerState(0,D3DSAMP_BORDERCOLOR,border));
            OK(dev->SetSamplerState(0,D3DSAMP_MIPMAPLODBIAS,bias));
        } else {
            OK(dev->SetPixelShader(ps.Get()));
            OK(dev->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE));
        }
        OK(dev->SetRenderState(D3DRS_CULLMODE,cmd.cull));
        if (archive && cmd.material_kind==MaterialKind::ActorCaster && cmd.surface.shader_flags==65) {
            if (archive->draw(dev,cmd,geo.data->data+m.vb_data_offset,m.vb_bytes/stride,indices)) return 33;
            OK(dev->SetVertexDeclaration(decl.Get()));
            OK(dev->SetVertexShader(vs.Get()));
            continue;
        }
        if (archive && archive->rigid) {
            const bool cutout=cmd.surface.shader_flags==260 && cmd.surface.harmonics[7][2]==4 &&
                              (cmd.surface.alpha_flags&512) && stride==72;
            if (archive->cutout!=cutout || (cmd.surface.shader_flags&64) ||
                (!cutout && (cmd.surface.alpha_flags&512))) return 37;
            archive->marker=ps.Get();
            if (archive->drawRigid(dev,cmd,geo.data->data+m.vb_data_offset,m.vb_bytes/stride,stride,indices)) return 38;
            OK(dev->SetVertexDeclaration(decl.Get()));
            OK(dev->SetVertexShader(vs.Get()));
            continue;
        }
        OK(dev->SetVertexShaderConstantF(0,cmd.object_clip,4));
        float skin[4]={float((cmd.surface.shader_flags&64)!=0)};
        OK(dev->SetVertexShaderConstantF(4,cmd.ear_rows[0],6));
        OK(dev->SetVertexShaderConstantF(10,skin,1));
        OK(dev->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST,0,m.vb_bytes/stride,cmd.index_count/3,
             indices.data(),D3DFMT_INDEX32,geo.data->data+m.vb_data_offset,stride));
    }
    auto overlay=[&](){return em2dx::overlay_opaque(dev,color.Get(),depth.Get(),w,h,true);};
    if (boundaryMode<=0) {
        if (!overlay()) return 9;
    } else {
        BoundaryProbe probe(dev);
        if (!probe.ready()) return 91;
        ComPtr<IDirect3DSurface9> back,zBuffer,replacement;
        OK(dev->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back));
        OK(dev->GetDepthStencilSurface(&zBuffer));
        if (boundaryMode==3) {
            OK(dev->CreateDepthStencilSurface(w,h,D3DFMT_D24S8,D3DMULTISAMPLE_NONE,0,FALSE,&replacement,nullptr));
            OK(dev->SetDepthStencilSurface(replacement.Get()));
            OK(dev->Clear(0,nullptr,D3DCLEAR_ZBUFFER,0,0.f,0));
            OK(dev->SetDepthStencilSurface(zBuffer.Get()));
        }
        const auto id=uint32_t(reinterpret_cast<uintptr_t>(target));
        std::vector<SceneDrawCmd> draws(slot.draws,slot.draws+slot.header.draw_count);
        for (auto& d:draws) d.target=d.target==slot.header.scene_target?id:0;
        em2dx::scene::OpaqueBoundary boundary{dev,0};
        bool drawn=false;
        observe=[&](auto* d,auto* next,bool detach) {
            boundary.close(d,id,0,next,detach,draws.data(),unsigned(draws.size()),[&](auto* rt){
                auto* expected=boundaryMode>=2?replacement.Get():back.Get();
                drawn=rt==target && detach==(boundaryMode>=2) && next==expected && overlay();
            });
        };
        if (boundaryMode>=2) OK(dev->SetDepthStencilSurface(replacement.Get()));
        OK(dev->SetRenderTarget(0,back.Get()));
        if (boundaryMode>=2) OK(dev->SetDepthStencilSurface(zBuffer.Get()));
        OK(dev->SetRenderTarget(0,target));
        observe={};
        if (!drawn) return 93;
    }
    OK(dev->EndScene());
    OK(dev->GetRenderTargetData(target,read));
    OK(read->LockRect(&c,nullptr,D3DLOCK_READONLY));
    FILE* mismatches=nullptr;
    if (const char* path=getenv("EM2DX_TEST_DEPTH_DIFF")) fopen_s(&mismatches,path,"w");
    uint64_t digest=14695981039346656037ULL;
    UINT marked=0,only12=0,missing=0,rejected=0,accepted=0,extraInk=0,extraSoft=0,extraOpaque=0;
    for (UINT y=0;y<h;++y) for (UINT x=0;x<w;++x) {
        DWORD pixel;
        memcpy(&pixel,static_cast<char*>(c.pBits)+y*c.Pitch+x*4,4);
        if (boundaryMode>=0) digest=(digest^pixel)*1099511628211ULL;
        bool visible=(pixel>>24)!=0,covered=(scene.data->rgba[y*w+x]>>24)>=128;
        if (mismatches && (visible!=covered || (visible && !(pixel&255))))
            fprintf(mismatches,"%u,%u,%s\n",x,y,!visible?"extra":!covered?"missing":"rejected");
        if (!visible && covered) {
            const DWORD alpha=scene.data->rgba[y*w+x]>>24;
            if (alpha==254) ++extraInk;
            else if (alpha==255) ++extraOpaque;
            else ++extraSoft;
        }
        marked+=visible; only12+=!visible && covered; missing+=visible && !covered;
        rejected+=visible && covered && !(pixel&255);
        accepted+=visible && (pixel&255);
    }
    if (mismatches) fclose(mismatches);
    OK(read->UnlockRect());
    if (boundaryMode>=0) printf("marked_rgba=%016llx extra_ink=%u extra_soft=%u extra_opaque=%u ",
                                digest,extraInk,extraSoft,extraOpaque);
    printf("draws=%u marked=%u accepted=%u missing=%u rejected=%u only12=%u\n",
           slot.header.draw_count,marked,accepted,missing,rejected,only12);
    if (fflush(stdout) || ferror(stdout)) return 11;
    return marked && accepted && accepted+missing+rejected==marked?0:10;
}

// Run the depth shader before the color stream is available. Only after
// confirmation can the x64 helper see the mesh and return its color/depth.
struct PairedReplay final : PosePass {
    IDirect3DDevice9* dev;
    IDirect3DSurface9 *target,*read;
    ActorDepthFixture actor;
    ReplayView<em2dx::render_ipc::SharedChannel> scene{L"Local\\EM2DX_ReplayScene"};
    em2dx::render_ipc::AssetArenaHandle arena;
    int run(IDirect3DDevice9* d,IDirect3DSurface9* t,IDirect3DSurface9* r) {
        dev=d;target=t;read=r;
        if (!scene.data || scene.data->version!=em2dx::render_ipc::kChannelVersion ||
            !arena.open_or_create(L"Local\\EM2DX_ReplayMesh") || arena.get()->mesh_count!=1 ||
            arena.get()->data_write_cursor || arena.get()->meshes[0].ready || actor.init(dev)) return 94;
        return check_pose_bridge(dev,false,"NUL",this);
    }
    const float* ears() const override {return scene.data->slots[0].draws[0].ear_rows[0];}
    int draw(const em2dx::scene::curves::Mesh& mesh) override {
        const auto& slot=scene.data->slots[0];
        const auto& cmd=slot.draws[0];
        if (slot.header.draw_count!=1 || cmd.surface.shader_flags!=65) return 95;
        OK(dev->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0,1,0));
        OK(dev->BeginScene());
        OK(dev->SetRenderState(D3DRS_ZENABLE,TRUE));
        OK(dev->SetRenderState(D3DRS_ZWRITEENABLE,TRUE));
        OK(dev->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESSEQUAL));
        OK(dev->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE));
        OK(dev->SetRenderState(D3DRS_CULLMODE,cmd.cull));
        int rc=actor.draw(dev,cmd,reinterpret_cast<const uint8_t*>(mesh.vertices.data()),
                          UINT(mesh.vertices.size()),mesh.indices);
        OK(dev->EndScene());
        return rc;
    }
    int finish(em2dx::scene::curves::ActorPair& pair,UINT frame,
               const em2dx::scene::curves::Binding& color,
               std::span<const em2dx::scene::curves::Vertex> v,
               std::span<const UINT> ib,const float* clip) override {
        if (memcmp(scene.data->slots[0].draws[0].object_clip,clip,64) ||
            !pair.publish(frame,color,v,ib,clip,ears(),arena,1,1)) return 96;
        const auto& m=arena.get()->meshes[0];
        printf("MESH %u %u %u\n",m.vb_bytes/56,m.ib_bytes/4,arena.get()->data_write_cursor);
        fflush(stdout);
        if (getchar()!='F') return 97;
        int rc=replay_depth(dev,target,read,2560,1440,nullptr,true);
        fflush(stdout);
        return rc;
    }
};

// Run against the real D3D9On12 creation path, without presenting a frame.
static int managed_preloads(IDirect3DDevice9* dev) {
    using Hooks=em2dx::scene::OpaqueHooks;
    static em2dx::scene::ManagedWarmup queue;
    queue.bind(dev);
    Hooks::streams(dev,[](IDirect3DDevice9* d,IDirect3DResource9* data,unsigned bytes) {
        queue.enqueue(d,data,bytes);
    });
    struct Cleanup { ~Cleanup() { Hooks::uninstall(); queue.clear(); } } cleanup;
    ComPtr<IDirect3DVertexBuffer9> vb,dynamic;
    ComPtr<IDirect3DIndexBuffer9> ib;
    OK(dev->CreateVertexBuffer(256,0,0,D3DPOOL_MANAGED,&vb,nullptr));
    OK(dev->CreateIndexBuffer(128,0,D3DFMT_INDEX16,D3DPOOL_MANAGED,&ib,nullptr));
    OK(dev->CreateVertexBuffer(256,D3DUSAGE_DYNAMIC|D3DUSAGE_WRITEONLY,0,D3DPOOL_DEFAULT,&dynamic,nullptr));
    ComPtr<IDirect3DTexture9> texture;
    OK(dev->CreateTexture(64,64,0,0,D3DFMT_DXT1,D3DPOOL_MANAGED,&texture,nullptr));
    if (queue.pending()!=3) return 2;
    void* data=nullptr;
    OK(vb->Lock(0,0,&data,0));
    memset(data,42,256);
    OK(vb->Unlock());
    ib.Reset(); // The queued reference must survive the game's last release.
    queue.present(dev,true);
    if (queue.pending()!=3) return 3;
    queue.present(dev,true);
    queue.present(dev,true);
    queue.present(dev,true);
    if (queue.pending()) return 4;
    OK(vb->Lock(0,0,&data,D3DLOCK_READONLY));
    bool intact=true;
    for (unsigned i=0;i<256;++i) intact&=static_cast<unsigned char*>(data)[i]==42;
    OK(vb->Unlock());
    if (!intact) return 5;

    queue.enqueue(dev,vb.Get(),128u<<20);
    queue.enqueue(dev,vb.Get(),1);
    if (queue.pending()!=1) return 6;
    queue.reset(dev);
    if (queue.pending()) return 7;
    queue.enqueue(dev,texture.Get(),96u<<20);
    queue.enqueue(dev,texture.Get(),64);
    queue.enqueue(dev,vb.Get(),256);
    if (queue.pending()!=2) return 11; // Leave the final 32 MiB for meshes.
    queue.reset(dev);
    for (unsigned i=0;i<4100;++i) queue.enqueue(dev,vb.Get(),256);
    if (queue.pending()!=4096) return 8;
    queue.present(dev,false);
    queue.present(dev,false);
    if (queue.pending()<4088 || queue.pending()==4096) return 9;
    queue.reset(dev);
    if (queue.pending()) return 10;
    return 0;
}

// Exercise the real handoff shader on a private, never-presented D3D9On12 device.
static int check_decals(IDirect3DDevice9* dev) {
    using namespace em2dx;
    ComPtr<IDirect3DVertexBuffer9> streams[4];
    ComPtr<IDirect3DIndexBuffer9> faces;
    constexpr UINT strides[]={12,12,12,8};
    constexpr UINT n=512, triangles=1024;
    auto upload=[](auto* buffer,UINT bytes)->int {
        skin::prepareUpload(buffer,bytes);
        void* out=nullptr;
        OK(buffer->Lock(0,bytes,&out,0));
        memset(out,0,bytes);
        OK(buffer->Unlock());
        return 0;
    };
    for (UINT i=0;i<4;++i) {
        OK(dev->CreateVertexBuffer(n*strides[i],D3DUSAGE_WRITEONLY,0,D3DPOOL_MANAGED,&streams[i],nullptr));
        if (upload(streams[i].Get(),n*strides[i])) return 1;
        OK(dev->SetStreamSource(i,streams[i].Get(),0,strides[i]));
    }
    OK(dev->CreateIndexBuffer(triangles*6,D3DUSAGE_WRITEONLY,D3DFMT_INDEX16,D3DPOOL_MANAGED,&faces,nullptr));
    if (upload(faces.Get(),triangles*6)) return 1;
    OK(dev->SetIndices(faces.Get()));
    scene::DecalStream ring;
    HRESULT result=E_FAIL;
    unsigned calls=0;
    UINT allocation=0;
    auto submit=[&](UINT first)->HRESULT {
        ComPtr<IDirect3DIndexBuffer9> bound;
        if (FAILED(dev->GetIndices(&bound)) || !bound || bound==faces ||
            first!=(allocation%42)*triangles*3) return E_FAIL;
        UINT base=(allocation%11)*n*44;
        for (UINT i=0;i<4;++i) {
            ComPtr<IDirect3DVertexBuffer9> vb;
            UINT offset,stride;
            if (FAILED(dev->GetStreamSource(i,&vb,&offset,&stride)) || !vb || vb==streams[i] ||
                stride!=strides[i] || offset!=base) return E_FAIL;
            base+=stride*n;
        }
        ++calls;
        return S_OK;
    };
    // The index and vertex rings wrap at different times.
    for (UINT j=0;j<90;++j) {
        allocation=j;
        // Simulate a new set of stream snapshots, then repeat the same
        // draw. The repeat must reference the identical allocation.
        skin::lookup(streams[0].Get())->decalPage=0;
        skin::lookup(faces.Get())->decalPage=0;
        if (!ring.draw(dev,n,triangles,submit,result) || FAILED(result)) return 1;
        if (!ring.draw(dev,n,triangles,submit,result) || FAILED(result)) return 1;
        ComPtr<IDirect3DIndexBuffer9> restored;
        OK(dev->GetIndices(&restored));
        if (restored!=faces) return 1;
        for (UINT i=0;i<4;++i) {
            ComPtr<IDirect3DVertexBuffer9> vb;
            UINT offset,stride;
            OK(dev->GetStreamSource(i,&vb,&offset,&stride));
            if (vb!=streams[i] || offset || stride!=strides[i]) return 1;
        }
    }
    void* partial=nullptr;
    OK(streams[2]->Lock(12,12,&partial,0));
    memset(partial,0,12);
    OK(streams[2]->Unlock());
    if (ring.draw(dev,n,triangles,submit,result) || calls!=180) return 1;
    ring.reset(dev);
    return 0;
}

int main(int argc,char** argv) {
    const auto lib=LoadLibraryExW(L"d3d9.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto create=lib?reinterpret_cast<PFN_Direct3DCreate9On12>(GetProcAddress(lib,"Direct3DCreate9On12")):nullptr;
    if (!create) { printf("D3D9On12 unavailable, error %lu\n",GetLastError()); return 77; }
    D3D9ON12_ARGS opts{}; opts.Enable9On12=TRUE;
    const bool smallSoak=argc==2 && !strcmp(argv[1],"--transfer-soak");
    const bool soak=smallSoak || (argc==2 && !strcmp(argv[1],"--transfer-soak-1440"));
    const bool resize=argc==2 && !strcmp(argv[1],"--transfer-resize");
    const bool nativeResize=argc==2 && !strcmp(argv[1],"--native-resize");
    const bool delayed=argc==2 && !strcmp(argv[1],"--delayed-copy");
    const bool transfer=delayed || resize || soak || (argc==2 && !strcmp(argv[1],"--transfer"));
    if (transfer) {
        int rc=em2dx::test_transfer::prepare(opts);
        if (rc) return rc;
        if (delayed) return em2dx::test_transfer::delayedCopy();
    }
    ComPtr<IDirect3D9> api;
    const bool native=nativeResize || (argc>=2 && !strcmp(argv[1],"--native-boundary"));
    if (native) {
        auto legacy=reinterpret_cast<decltype(&Direct3DCreate9)>(GetProcAddress(lib,"Direct3DCreate9"));
        if (!legacy) return 77;
        api.Attach(legacy(D3D_SDK_VERSION));
    } else api.Attach(create(D3D_SDK_VERSION,&opts,1));
    if (!api) { printf("Direct3DCreate9On12 failed\n"); return 77; }
    const UINT w=smallSoak?256:2560,h=smallSoak?144:1440;
    struct Window { HWND hwnd; ~Window(){if (hwnd) DestroyWindow(hwnd);} };
    Window win{CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,w,h,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr)};
    if (!win.hwnd) { printf("Test window unavailable, error %lu\n",GetLastError()); return 77; }
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed=TRUE; pp.SwapEffect=D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow=win.hwnd;
    pp.BackBufferWidth=w; pp.BackBufferHeight=h;
    pp.EnableAutoDepthStencil=TRUE; pp.AutoDepthStencilFormat=D3DFMT_D24S8;
    ComPtr<IDirect3DDevice9> dev;
    HRESULT created=api->CreateDevice(0,D3DDEVTYPE_HAL,win.hwnd,D3DCREATE_HARDWARE_VERTEXPROCESSING,&pp,&dev);
    // A fullscreen game can own adapter zero. Keep the isolated spray
    // fixture windowed and try an available secondary output instead.
    if (argc==2 && !strcmp(argv[1],"--spray") && created==D3DERR_DEVICELOST) {
        for(UINT adapter=1;adapter<api->GetAdapterCount() && FAILED(created);++adapter) {
            created=api->CreateDevice(adapter,D3DDEVTYPE_HAL,win.hwnd,D3DCREATE_HARDWARE_VERTEXPROCESSING,&pp,&dev);
            if(SUCCEEDED(created)) fprintf(stderr,"Spray test used adapter %u\n",adapter);
        }
    }
    if (FAILED(created)) { printf("D3D9On12 device unavailable, hr=%08x\n",unsigned(created)); return 77; }
    ComPtr<IDirect3DDevice9On12> interop;
    if (!native) OK(dev.As(&interop));
    if (argc==2 && !strcmp(argv[1],"--decal-stream")) return check_decals(dev.Get());
    if (argc==2 && !strcmp(argv[1],"--managed-preloads")) return managed_preloads(dev.Get());
    if (resize || nativeResize) return em2dx::test_transfer::resize(dev.Get(),pp,native);
    if (argc==2 && !strcmp(argv[1],"--spray")) return check_spray(dev.Get());
    if (argc==2 && !strcmp(argv[1],"--paint-samplers")) return check_paint_samplers(dev.Get());
    if (argc==2 && !strcmp(argv[1],"--depth-controls")) {
        if (!check_static_route()) return 89;
        return depth_stream_controls(dev.Get());
    }
    if (argc==2 && !strcmp(argv[1],"--pose-controls")) return check_pose_bridge(dev.Get(),true);
    if (argc==3 && !strcmp(argv[1],"--pose-report")) return check_pose_bridge(dev.Get(),false,argv[2]);
    if (argc==2 && !strcmp(argv[1],"--pose-bridge")) return check_pose_bridge(dev.Get());
    if ((argc==2 || argc==3) && !strcmp(argv[1],"--glass-ball")) return check_ball(dev.Get(),argc==3?argv[2]:nullptr);
    if (argc==2 && !strcmp(argv[1],"--env-mask")) return check_environment_masks(dev.Get());
    if (argc==2 && !strcmp(argv[1],"--scroll-layers")) return check_direct_masks(dev.Get(),true);
    if (argc==2 && !strcmp(argv[1],"--music-land")) return check_music_land(dev.Get());
    if (argc==2 && !strcmp(argv[1],"--direct-masks")) return check_direct_masks(dev.Get());
    ComPtr<IDirect3DSurface9> target,read;
    OK(dev->CreateRenderTarget(w,h,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&target,nullptr));
    OK(dev->SetRenderTarget(0,target.Get()));
    OK(dev->CreateOffscreenPlainSurface(w,h,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&read,nullptr));
    if (native || (argc>=2 && !strcmp(argv[1],"--opaque-boundary")))
        return check_boundaries(dev.Get(),target.Get(),argc,argv);
    if (transfer) return em2dx::test_transfer::run(dev.Get(),target.Get(),read.Get(),w,h,soak);
    if (argc==2 && !strcmp(argv[1],"--paired-poses")) return PairedReplay{}.run(dev.Get(),target.Get(),read.Get());
    if (argc==2 && !strcmp(argv[1],"--toon-prepass"))
        return check_toon_stencil(dev.Get(),target.Get(),read.Get(),w,h,true);
    if (argc==2 && !strcmp(argv[1],"--toon-stencil"))
        return check_toon_stencil(dev.Get(),target.Get(),read.Get(),w,h);
    if (argc==3 && !strcmp(argv[1],"--boundary-depth"))
        return replay_depth(dev.Get(),target.Get(),read.Get(),w,h,nullptr,false,atoi(argv[2]));
    if (argc==2 && !strcmp(argv[1],"--replay-depth"))
        return replay_depth(dev.Get(),target.Get(),read.Get(),w,h,nullptr);
    const bool archivedMask=argc==2 && !strcmp(argv[1],"--mask-depth");
    const bool archivedJT=argc==2 && !strcmp(argv[1],"--archive-chain");
    const bool chain=archivedJT || (argc==2 && !strcmp(argv[1],"--paint-chain"));
    const bool projected=chain || (argc==2 && !strcmp(argv[1],"--paint-depth"));
    const bool archivedScene=projected || archivedMask || (argc==2 && !strcmp(argv[1],"--scene-depth"));
    if (argc==2 && (archivedScene || !strcmp(argv[1],"--actor-depth") || !strcmp(argv[1],"--actor-stream"))) {
        ActorDepthFixture actor;
        if (actor.init(dev.Get(),archivedScene,archivedMask,projected,archivedJT)) return 30;
        if (chain && actor.enablePaintChain(dev.Get(),!archivedJT)) return 40;
        auto frame=[&]() {return replay_depth(dev.Get(),target.Get(),read.Get(),w,h,&actor);};
        if (archivedScene || !strcmp(argv[1],"--actor-depth")) return frame();
        int ch;
        while ((ch=getchar())=='F') {
            if (int rc=frame()) return rc;
            fflush(stdout);
        }
        return ch==EOF && !ferror(stdin)?0:36;
    }
    BoundaryProbe probe(dev.Get());
    if (!probe.ready()) return 91;
    const DWORD background=0x57223344;
    unsigned failed=0;
    for (unsigned shared=0;shared<=1;++shared) {
        // Use the game's two destination formats and pools. Populate default
        // render targets via staging instead of requiring a second process.
        const auto pool=shared?D3DPOOL_SYSTEMMEM:D3DPOOL_MANAGED;
        ComPtr<IDirect3DTexture9> color,depth;
        OK(dev->CreateTexture(w,h,1,0,D3DFMT_A8B8G8R8,pool,&color,nullptr));
        OK(dev->CreateTexture(w,h,1,0,D3DFMT_R32F,pool,&depth,nullptr));
        D3DLOCKED_RECT c{},z{};
        OK(color->LockRect(0,&c,nullptr,0));
        OK(depth->LockRect(0,&z,nullptr,0));
        for (UINT y=0;y<h;++y) for (UINT x=0;x<w;++x) {
            const uint32_t rgba=(x%4==0?0u:x%4==3?0xfe000000u:0xff000000u)|(123u<<16)|((y&255)<<8)|(x&255);
            // Include a near tie and a surface just outside the allowance.
            const float raw=x%4==1?.500010f:x%4==2?.500005f:.3f;
            const float d=shared?raw:raw-.000006f;
            memcpy(static_cast<char*>(c.pBits)+y*c.Pitch+x*4,&rgba,4);
            memcpy(static_cast<char*>(z.pBits)+y*z.Pitch+x*4,&d,4);
        }
        OK(color->UnlockRect(0)); OK(depth->UnlockRect(0));
        if (shared) for (auto* plane:{std::addressof(color),std::addressof(depth)}) {
            ComPtr<IDirect3DTexture9> rt;
            ComPtr<IDirect3DSurface9> src,dst;
            D3DSURFACE_DESC desc{};
            OK((*plane)->GetLevelDesc(0,&desc));
            OK(dev->CreateTexture(w,h,1,D3DUSAGE_RENDERTARGET,desc.Format,D3DPOOL_DEFAULT,&rt,nullptr));
            OK((*plane)->GetSurfaceLevel(0,&src));
            OK(rt->GetSurfaceLevel(0,&dst));
            OK(dev->UpdateSurface(src.Get(),nullptr,dst.Get(),nullptr));
            *plane=rt;
        }
        for (unsigned pass=0;pass<8;++pass) {
            D3DMATRIX m{}; m._11=m._22=.25f; m._33=m._44=1;
            OK(dev->SetTransform(D3DTS_TEXTURE0,&m));
            OK(dev->SetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,(pass==1 || pass==7)?D3DTTFF_COUNT2:D3DTTFF_DISABLE));
            OK(dev->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,(pass==2 || pass==7)?1:0));
            OK(dev->SetRenderState(D3DRS_WRAP0,(pass==3 || pass==7)?D3DWRAP_U|D3DWRAP_V:0));
            OK(dev->SetRenderState(D3DRS_FILLMODE,(pass==4 || pass==7)?D3DFILL_WIREFRAME:D3DFILL_SOLID));
            OK(dev->SetRenderState(D3DRS_MULTISAMPLEMASK,(pass==5 || pass==7)?0:0xffffffff));
            OK(dev->SetRenderState(D3DRS_SHADEMODE,(pass==6 || pass==7)?D3DSHADE_FLAT:D3DSHADE_GOURAUD));
            OK(dev->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,background,.5f,0));
            OK(dev->BeginScene());
            bool drawn=false;
            if (pass<4) drawn=em2dx::overlay_opaque(dev.Get(),color.Get(),depth.Get(),w,h,shared!=0);
            else {
                ComPtr<IDirect3DSurface9> back,z;
                OK(dev->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back));
                OK(dev->GetDepthStencilSurface(&z));
                em2dx::scene::OpaqueBoundary boundary{dev.Get(),0};
                em2dx::render_ipc::SceneDrawCmd cmd{};
                cmd.camera.flags=1; cmd.camera.viewport[2]=cmd.camera.viewport[3]=1;
                cmd.target=uint32_t(reinterpret_cast<uintptr_t>(target.Get()));
                cmd.mesh_hash=7; cmd.index_count=3; cmd.depth=1;
                bool detach=(pass&1)!=0;
                observe=[&](auto* d,auto* next,bool depthFirst){
                    boundary.close(d,cmd.target,pass<6?0:cmd.target,next,depthFirst,&cmd,1,[&](auto* rt) {
                        drawn=depthFirst==detach && rt==target.Get() &&
                            em2dx::overlay_opaque(d,color.Get(),depth.Get(),w,h,shared!=0);
                    });
                };
                if (detach) {
                    OK(dev->SetDepthStencilSurface(nullptr));
                    OK(dev->SetDepthStencilSurface(z.Get()));
                } else {
                    OK(dev->SetRenderTarget(0,back.Get()));
                    OK(dev->SetRenderTarget(0,target.Get()));
                }
                observe={};
            }
            OK(dev->EndScene());
            if (!drawn) return 2;
            DWORD coord,wrap,fill,mask,transform,shade;
            OK(dev->GetTextureStageState(0,D3DTSS_TEXCOORDINDEX,&coord));
            OK(dev->GetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,&transform));
            OK(dev->GetRenderState(D3DRS_WRAP0,&wrap));
            OK(dev->GetRenderState(D3DRS_FILLMODE,&fill));
            OK(dev->GetRenderState(D3DRS_MULTISAMPLEMASK,&mask));
            OK(dev->GetRenderState(D3DRS_SHADEMODE,&shade));
            if (coord!=DWORD(pass==2 || pass==7) ||
                transform!=DWORD((pass==1 || pass==7)?D3DTTFF_COUNT2:D3DTTFF_DISABLE) ||
                wrap!=DWORD((pass==3 || pass==7)?D3DWRAP_U|D3DWRAP_V:0) ||
                fill!=DWORD((pass==4 || pass==7)?D3DFILL_WIREFRAME:D3DFILL_SOLID) ||
                mask!=DWORD((pass==5 || pass==7)?0:0xffffffff) ||
                shade!=DWORD((pass==6 || pass==7)?D3DSHADE_FLAT:D3DSHADE_GOURAUD)) return 4;
            OK(dev->GetRenderTargetData(target.Get(),read.Get()));
            OK(read->LockRect(&c,nullptr,D3DLOCK_READONLY));
            unsigned errors=0;
            for (UINT y=0;y<h;++y) for (UINT x=0;x<w;++x) {
                const DWORD wanted=x%4<2?background:0x5700007bu|((x&255)<<16)|((y&255)<<8);
                DWORD pixel;
                memcpy(&pixel,static_cast<char*>(c.pBits)+y*c.Pitch+x*4,4);
                if (pixel!=wanted) ++errors;
            }
            OK(read->UnlockRect());
            printf("overlay shared=%u pass=%u incorrect=%u/%u\n",shared,pass,errors,w*h);
            failed+=errors;
        }
        // A later full-screen layer at .4 should cover all retail pixels
        // (.5) except the procedural ink (.3). Byte 254 alone is inert
        // unless the matching frame also signaled an ink draw.
        ComPtr<IDirect3DTexture9> sky,farZ;
        OK(dev->CreateTexture(1,1,1,0,D3DFMT_A8B8G8R8,D3DPOOL_MANAGED,&sky,nullptr));
        OK(dev->CreateTexture(1,1,1,0,D3DFMT_R32F,D3DPOOL_MANAGED,&farZ,nullptr));
        OK(sky->LockRect(0,&c,nullptr,0));
        OK(farZ->LockRect(0,&z,nullptr,0));
        *static_cast<DWORD*>(c.pBits)=0xffffffff;
        *static_cast<float*>(z.pBits)=.4f;
        OK(sky->UnlockRect(0)); OK(farZ->UnlockRect(0));
        for (bool ink:{false,true}) {
            OK(dev->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,background,.5f,0));
            OK(dev->BeginScene());
            if (!em2dx::overlay_opaque(dev.Get(),color.Get(),depth.Get(),w,h,shared!=0,ink) ||
                !em2dx::overlay_opaque(dev.Get(),sky.Get(),farZ.Get(),w,h)) return 5;
            OK(dev->EndScene());
            OK(dev->GetRenderTargetData(target.Get(),read.Get()));
            OK(read->LockRect(&c,nullptr,D3DLOCK_READONLY));
            unsigned errors=0;
            for (UINT y=0;y<h;++y) for (UINT x=0;x<w;++x) {
                DWORD pixel;
                memcpy(&pixel,static_cast<char*>(c.pBits)+y*c.Pitch+x*4,4);
                const DWORD expected=ink && x%4==3 ? 0x5700007bu|((x&255)<<16)|((y&255)<<8) : 0x57ffffffu;
                errors+=pixel!=expected;
            }
            OK(read->UnlockRect());
            printf("ink depth shared=%u enabled=%d incorrect=%u/%u\n",shared,ink,errors,w*h);
            failed+=errors;
        }
    }
    return failed?3:0;
}
