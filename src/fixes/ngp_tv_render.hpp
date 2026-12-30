#pragma once
#include "ngp_tv_hook.hpp"
#include "../ui/controller_icons.hpp"
#include "../core/pak_reader.hpp"
#include "../render64/render_ipc.hpp"
#include <d3d9.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <array>
#include <cmath>

namespace em2dx::statue {
// Load only the artwork from the player's archive. Instantiating the
// Television sketch also starts its distraction AI, timer and expiry.
struct Model {
    struct Vertex { float position[3],normal[3],uv[2]; };
    std::array<Vertex,368> verts{};
    std::array<uint16_t,1236> indices{};
    std::vector<uint8_t> diffuse;
    static bool get(PakReader& pak,const char* name,size_t bytes,uint32_t signature,
                    std::vector<uint8_t>& out) {
        auto file=pak.find(name);
        if (!file || file->uncomp_size!=bytes || file->comp_size!=bytes ||
            !pak.read_raw_entry(*file,out)) return false;
        uint32_t hash=2166136261u;
        for (auto b:out) hash=(hash^b)*16777619u;
        return hash==signature;
    }
    static bool glyphs(const wchar_t* path,std::vector<uint8_t>& keyboard,std::vector<uint8_t>& pad) {
        std::wstring dir(path);
        dir.resize(dir.find_last_of(L"\\/")+1);
        PakReader ui;
        return ui.load_index((dir+L"UIhud.pak").c_str()) &&
            get(ui,"button_b_pcr_tex.nif",4374,0x5607e184,keyboard) &&
            get(ui,"button_b_xbox_tex.nif",1302,0x52164e57,pad);
    }
    bool load(const wchar_t* path) {
        PakReader pak;
        std::vector<uint8_t> mesh;
        if (!pak.load_index(path) ||
            !get(pak,"television.nif",27636,0x91eb37cf,mesh) ||
            !get(pak,"television_d_tex.nif",44054,0x40c74e79,diffuse)) return false;
        // Fingerprinted NiDataStreams 38..41: INDEX, COLOR+UV, POSITION, NORMAL.
        memcpy(indices.data(),mesh.data()+5871+28,sizeof(indices));
        for (auto index:indices) if (index>=verts.size()) return false;
        for (size_t i=0;i<verts.size();++i) {
            auto& v=verts[i];
            memcpy(v.position,mesh.data()+12821+28+i*12,12);
            memcpy(v.normal,mesh.data()+17266+28+i*12,12);
            memcpy(v.uv,mesh.data()+8372+32+i*12+4,8);
            for (float& n:v.normal) n*=.002f;
            for (float& p:v.position) p*=.1f;
        }
        return true;
    }
};

struct Renderer {
    template<class T> using Com=Microsoft::WRL::ComPtr<T>;
    Com<IDirect3DVertexShader9> vs;
    Com<IDirect3DPixelShader9> ps;
    Com<IDirect3DTexture9> texture,keys[2];
    IDirect3DDevice9* owner{};
    bool ready{};
    Model model;

    void reset() {
        keys[0].Reset(); keys[1].Reset();
        texture.Reset(); vs.Reset(); ps.Reset(); owner=nullptr; ready=false;
        drawnAt=0;
    }
    static constexpr char shader[]=R"(
            row_major float4x4 vp : register(c0);
            float4 origin : register(c4);
            float4 eye : register(c5);
            sampler2D art : register(s0);
            sampler2D button : register(s1);
            struct V { float4 clip:POSITION; float3 n:TEXCOORD0; float2 uv:TEXCOORD1; float3 look:TEXCOORD2; float3 local:TEXCOORD3; };
            V place(float3 pos:POSITION,float3 n:NORMAL,float2 uv:TEXCOORD0) {
                V v;
                float3 w=origin.xyz+pos;
                v.clip=mul(float4(w,1),vp);
                v.local=pos;
                // Keep lettering readable with either screen-right convention.
                if (vp[0][0]>0) v.local.x=-v.local.x;
                v.n=n; v.uv=uv; v.look=eye.xyz-w;
                return v;
            }
            float4 paint(V v):COLOR0 {
                float3 n=normalize(v.n), view=normalize(v.look);
                float3 color=tex2D(art,v.uv).rgb;
                float key=saturate(dot(n,float3(-.42,.79,.44)));
                float3 light=float3(.59,.61,.74)+float3(.60,.47,.32)*key;
                float rim=pow(1-saturate(dot(n,view)),3);
                float2 q=float2(-v.local.x,v.local.y-1.005);
                float2 st=.5+float2(q.x,-q.y)/.57;
                float4 icon=tex2D(button,st);
                float glow=saturate(origin.w);
                float3 result=color*light+rim*float3(.17,.38,.50)*lerp(.18,1,glow);
                if (v.local.z>.2 && n.z>.35 && abs(q.x)<.62 && abs(q.y)<.42) {
                    float falloff=saturate(1-dot(q*float2(1.6,2.4),q*float2(1.6,2.4)));
                    result+=float3(.18,.37,.33)*glow*falloff;
                    if (origin.w>0 && origin.w<3 && all(abs(st-.5)<.5))
                        result=lerp(result,icon.rgb,icon.a);
                }
                return float4(result,1);
            }
        )";
    bool init(IDirect3DDevice9* dev,const wchar_t* path) {
        reset();
        owner=dev;
        if (!model.load(path)) return false;
        Com<ID3DBlob> vertex,pixel;
        if (FAILED(D3DCompile(shader,sizeof(shader)-1,nullptr,nullptr,nullptr,"place","vs_3_0",0,0,&vertex,nullptr)) ||
            FAILED(D3DCompile(shader,sizeof(shader)-1,nullptr,nullptr,nullptr,"paint","ps_3_0",0,0,&pixel,nullptr)) ||
            FAILED(dev->CreateVertexShader(static_cast<DWORD*>(vertex->GetBufferPointer()),&vs)) ||
            FAILED(dev->CreatePixelShader(static_cast<DWORD*>(pixel->GetBufferPointer()),&ps)) ||
            FAILED(dev->CreateTexture(128,64,8,D3DUSAGE_DYNAMIC,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&texture,nullptr)))
            return false;
        size_t offset=354;
        for (unsigned m=0;m<8;++m) {
            const unsigned w=128>>m,h=m==7?1:64>>m;
            D3DLOCKED_RECT r{};
            if (FAILED(texture->LockRect(m,&r,nullptr,m?0:D3DLOCK_DISCARD))) return false;
            for (unsigned row=0;row<h;++row,offset+=w*4)
                memcpy(static_cast<uint8_t*>(r.pBits)+row*r.Pitch,model.diffuse.data()+offset,w*4);
            if (FAILED(texture->UnlockRect(m))) return false;
        }
        // Native UIhud keyboard and controller icons, one BC3 mip.
        std::vector<uint8_t> keyboard,pad;
        if (Model::glyphs(path,keyboard,pad)) for (unsigned i=0;i<2;++i) {
            const unsigned side=i?32:64;
            if (FAILED(dev->CreateTexture(side,side,1,D3DUSAGE_DYNAMIC,D3DFMT_DXT5,D3DPOOL_DEFAULT,&keys[i],nullptr)))
                continue;
            D3DLOCKED_RECT r{};
            if (FAILED(keys[i]->LockRect(0,&r,nullptr,D3DLOCK_DISCARD))) { keys[i].Reset(); continue; }
            const auto* src=(i?pad:keyboard).data()+270;
            for (unsigned j=0;j<side/4;++j)
                memcpy(static_cast<uint8_t*>(r.pBits)+j*r.Pitch,src+j*side*4,side*4);
            if (FAILED(keys[i]->UnlockRect(0))) keys[i].Reset();
        }
        return ready=true;
    }
    bool draw(IDirect3DDevice9* dev,const render_ipc::SceneView& view,unsigned w,unsigned h,unsigned prompt) {
        if (!dev || !view.flags || !w || !h) return false;
        if (owner!=dev && !init(dev,L"packfiles\\_Dynamic.pak")) return false;
        if (!ready) return false;
        Com<IDirect3DStateBlock9> saved;
        if (FAILED(dev->CreateStateBlock(D3DSBT_ALL,&saved))) return false;
        D3DVIEWPORT9 viewport{0,0,w,h,0,1};
        auto replacement=prompt==2?glyph::icon(dev,keys[1].Get(),glyph::B,glyph::playerOne.load(),true):glyph::Texture{};
        auto* glyph=replacement?replacement.Get():keys[prompt==2].Get();
        const float center[]={x,y,z,float(prompt && !glyph?3:prompt)};
        bool ok=SUCCEEDED(dev->SetViewport(&viewport)) &&
            SUCCEEDED(dev->SetFVF(D3DFVF_XYZ|D3DFVF_NORMAL|D3DFVF_TEX1)) &&
            SUCCEEDED(dev->SetVertexShader(vs.Get())) && SUCCEEDED(dev->SetPixelShader(ps.Get())) &&
            SUCCEEDED(dev->SetTexture(0,texture.Get())) && SUCCEEDED(dev->SetTexture(1,glyph?glyph:texture.Get())) &&
            SUCCEEDED(dev->SetVertexShaderConstantF(0,view.view_proj,4)) &&
            SUCCEEDED(dev->SetVertexShaderConstantF(4,center,1)) &&
            SUCCEEDED(dev->SetVertexShaderConstantF(5,view.camera_pos,1)) &&
            SUCCEEDED(dev->SetPixelShaderConstantF(4,center,1));
        auto set=[&](auto k,DWORD v){ok &= SUCCEEDED(dev->SetRenderState(k,v));};
        set(D3DRS_ALPHABLENDENABLE,0); set(D3DRS_ALPHATESTENABLE,0);
        set(D3DRS_CULLMODE,D3DCULL_NONE); set(D3DRS_SCISSORTESTENABLE,0);
        set(D3DRS_ZENABLE,1); set(D3DRS_ZWRITEENABLE,1); set(D3DRS_ZFUNC,D3DCMP_LESSEQUAL);
        set(D3DRS_COLORWRITEENABLE,15); set(D3DRS_STENCILENABLE,0);
        set(D3DRS_SRGBWRITEENABLE,0); set(D3DRS_DEPTHBIAS,0); set(D3DRS_SLOPESCALEDEPTHBIAS,0);
        set(D3DRS_FOGENABLE,0); set(D3DRS_CLIPPLANEENABLE,0); set(D3DRS_WRAP0,0); set(D3DRS_WRAP1,0);
        auto sampler=[&](auto k,DWORD v){ok &= SUCCEEDED(dev->SetSamplerState(0,k,v));};
        sampler(D3DSAMP_MAGFILTER,D3DTEXF_LINEAR); sampler(D3DSAMP_MINFILTER,D3DTEXF_LINEAR);
        sampler(D3DSAMP_MIPFILTER,D3DTEXF_LINEAR); sampler(D3DSAMP_SRGBTEXTURE,0);
        sampler(D3DSAMP_ADDRESSU,D3DTADDRESS_WRAP); sampler(D3DSAMP_ADDRESSV,D3DTADDRESS_WRAP);
        sampler(D3DSAMP_MAXMIPLEVEL,0); sampler(D3DSAMP_MIPMAPLODBIAS,0);
        ok &= SUCCEEDED(dev->SetSamplerState(1,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR));
        ok &= SUCCEEDED(dev->SetSamplerState(1,D3DSAMP_MINFILTER,D3DTEXF_LINEAR));
        ok &= SUCCEEDED(dev->SetSamplerState(1,D3DSAMP_SRGBTEXTURE,0));
        ok &= SUCCEEDED(dev->SetSamplerState(1,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP));
        ok &= SUCCEEDED(dev->SetSamplerState(1,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP));
        ok &= SUCCEEDED(dev->SetSamplerState(1,D3DSAMP_MIPFILTER,D3DTEXF_NONE));
        if (ok) ok=SUCCEEDED(dev->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST,0,UINT(model.verts.size()),
            UINT(model.indices.size()/3),model.indices.data(),D3DFMT_INDEX16,model.verts.data(),sizeof(Model::Vertex)));
        return SUCCEEDED(saved->Apply()) && ok;
    }
};
}
