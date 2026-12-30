#pragma once
#include <d3d9.h>
#include <d3dcompiler.h>

namespace em2dx {
inline bool overlay_opaque(IDirect3DDevice9* dev,IDirect3DTexture9* texture,IDirect3DTexture9* depth,UINT w,UINT h,bool shared=false,bool inkDepth=false) {
    // Retain Gamebryo's prepass visibility. In particular, the environment
    // behind a painted wall must never overwrite the wall itself.
    static IDirect3DPixelShader9* ps=nullptr;
    static IDirect3DDevice9* owner=nullptr;
    if (ps && owner!=dev) {
        ps->Release();
        ps=nullptr;
    }
    if (!ps) {
        owner=dev;
        constexpr char source[]=R"(
            sampler2D scene : register(s0);
            sampler2D visibility : register(s1);
            float4 bias : register(c0);
            void main(float2 uv:TEXCOORD0,out float4 color:COLOR0,out float z:DEPTH) {
                color=tex2D(scene,uv);
                clip(color.a-0.5);
                float d=tex2D(visibility,uv).r;
                z=saturate(d-min(bias.x,(1-d)*.001)-.000001);
            })";
        ID3DBlob* code=nullptr;
        if (FAILED(D3DCompile(source,sizeof(source)-1,nullptr,nullptr,nullptr,"main","ps_2_0",0,0,&code,nullptr)))
            return false;
        HRESULT hr=dev->CreatePixelShader(static_cast<DWORD*>(code->GetBufferPointer()),&ps);
        code->Release();
        if (FAILED(hr)) return false;
    }
    IDirect3DStateBlock9* saved=nullptr;
    if (FAILED(dev->CreateStateBlock(D3DSBT_ALL,&saved))) return false;
    struct Vertex { float x,y,z,rhw,u,v; };
    const float r=float(w)-.5f,b=float(h)-.5f;
    const Vertex quad[]={{-.5f,-.5f,0,1,0,0},{r,-.5f,0,1,1,0},{-.5f,b,0,1,0,1},{r,b,0,1,1,1}};
    D3DVIEWPORT9 viewport{0,0,w,h,0,1};
    float bias[4]={shared?6e-6f:0.f};
    bool ok=SUCCEEDED(dev->SetPixelShaderConstantF(0,bias,1)) && SUCCEEDED(dev->SetViewport(&viewport)) &&
        SUCCEEDED(dev->SetPixelShader(ps)) && SUCCEEDED(dev->SetTexture(1,depth)) && SUCCEEDED(dev->SetVertexShader(nullptr)) &&
        SUCCEEDED(dev->SetFVF(D3DFVF_XYZRHW|D3DFVF_TEX1)) && SUCCEEDED(dev->SetTexture(0,texture));
    auto state=[&](D3DRENDERSTATETYPE key,DWORD value){ok &= SUCCEEDED(dev->SetRenderState(key,value));};
    // This quad runs inside the first blended game draw. With a null VS the
    // fixed-function vertex stage still honors the game's coordinate routing
    // and wrap flags, even when the pixel shader uses point sampling.
    ok &= SUCCEEDED(dev->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,0));
    ok &= SUCCEEDED(dev->SetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE));
    state(D3DRS_WRAP0,0); state(D3DRS_FILLMODE,D3DFILL_SOLID);
    state(D3DRS_MULTISAMPLEMASK,0xffffffffu);
    state(D3DRS_DEPTHBIAS,0); state(D3DRS_SLOPESCALEDEPTHBIAS,0);
    state(D3DRS_ZENABLE,1); state(D3DRS_ZFUNC,D3DCMP_LESSEQUAL); state(D3DRS_ZWRITEENABLE,0); state(D3DRS_STENCILENABLE,0);
    state(D3DRS_FOGENABLE,0); state(D3DRS_LIGHTING,0); state(D3DRS_SCISSORTESTENABLE,0);
    state(D3DRS_CULLMODE,D3DCULL_NONE); state(D3DRS_ALPHABLENDENABLE,0);
    state(D3DRS_COLORWRITEENABLE,7); state(D3DRS_SRGBWRITEENABLE,0);
    state(D3DRS_ALPHATESTENABLE,0);
    for (DWORD i=0;i<2;++i) {
        ok &= SUCCEEDED(dev->SetSamplerState(i,D3DSAMP_SRGBTEXTURE,0));
        ok &= SUCCEEDED(dev->SetSamplerState(i,D3DSAMP_MINFILTER,D3DTEXF_POINT));
        ok &= SUCCEEDED(dev->SetSamplerState(i,D3DSAMP_MAGFILTER,D3DTEXF_POINT));
        ok &= SUCCEEDED(dev->SetSamplerState(i,D3DSAMP_MIPFILTER,D3DTEXF_NONE));
    }
    ok=ok && SUCCEEDED(dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(Vertex)));
    if (ok && inkDepth) {
        // The skydome, fog and transparent props still test against retail Z.
        // Add only the helper's procedural silhouette. Ordinary World pixels,
        // skin contact and foreground blockers retain the original depth.
        state(D3DRS_COLORWRITEENABLE,0);
        state(D3DRS_ZWRITEENABLE,TRUE);
        state(D3DRS_ALPHAREF,254);
        state(D3DRS_ALPHAFUNC,D3DCMP_EQUAL);
        state(D3DRS_ALPHATESTENABLE,TRUE);
        ok=ok && SUCCEEDED(dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(Vertex)));
    }
    ok &= SUCCEEDED(saved->Apply());
    saved->Release();
    return ok;
}

} // namespace em2dx
