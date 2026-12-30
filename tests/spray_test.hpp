#pragma once

// Read the top mip of the two machine-room masks and the pipe swatch
// from the local archive test. No fixture data is linked into the DLL.
static int check_spray(IDirect3DDevice9* dev) {
    using namespace em2dx::scene;
    _setmode(_fileno(stdin),_O_BINARY);
    _setmode(_fileno(stdout),_O_BINARY);
    constexpr UINT size=384;
    ComPtr<IDirect3DSurface9> target,read;
    OK(dev->SetDepthStencilSurface(nullptr));
    OK(dev->SetRenderState(D3DRS_ZENABLE,FALSE));
    OK(dev->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE));
    OK(dev->CreateRenderTarget(size,size,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&target,nullptr));
    OK(dev->SetRenderTarget(0,target.Get()));
    OK(dev->CreateOffscreenPlainSurface(size,size,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&read,nullptr));
    constexpr char source[]=R"(
        float4 main(float3 p:POSITION0,float4 color:COLOR0,float2 uv:TEXCOORD0,
                    out float4 c:COLOR0,out float4 coords:TEXCOORD0):POSITION0 {
            c=color; coords=uv.xyxy;
            return float4(p,1);
        }
    )";
    ComPtr<ID3DBlob> blob;
    OK(D3DCompile(source,sizeof(source),nullptr,nullptr,nullptr,"main","vs_3_0",0,0,&blob,nullptr));
    ComPtr<IDirect3DVertexShader9> vs;
    OK(dev->CreateVertexShader(static_cast<const DWORD*>(blob->GetBufferPointer()),&vs));
    OK(dev->SetVertexShader(vs.Get()));
    OK(dev->SetFVF(D3DFVF_XYZ|D3DFVF_DIFFUSE|D3DFVF_TEX1));
    struct V { float x,y,z; DWORD color; float u,v; };
    V quad[]={{-1,1,.5,0,0,0},{1,1,.5,0,1,0},{-1,-1,.5,0,0,1},{1,-1,.5,0,1,1}};
    ComPtr<IDirect3DTexture9> textures[3];
    const D3DFORMAT formats[]={D3DFMT_A4R4G4B4,D3DFMT_DXT5,D3DFMT_A8R8G8B8};
    for(unsigned i=0;i<3;++i) {
        UINT side=i?128:64;
        OK(dev->CreateTexture(side,side,1,D3DUSAGE_DYNAMIC,formats[i],D3DPOOL_DEFAULT,&textures[i],nullptr));
        D3DLOCKED_RECT r{};
        OK(textures[i]->LockRect(0,&r,nullptr,D3DLOCK_DISCARD));
        for(UINT y=0;y<(i==1?side/4:side);++y)
            if(fread(static_cast<char*>(r.pBits)+r.Pitch*y,side*(i?4:2),1,stdin)!=1) return 81;
        OK(textures[i]->UnlockRect(0));
    }
    for(unsigned s=0;s<2;++s) {
        OK(dev->SetSamplerState(s,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR));
        OK(dev->SetSamplerState(s,D3DSAMP_MINFILTER,D3DTEXF_LINEAR));
        OK(dev->SetSamplerState(s,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP));
        OK(dev->SetSamplerState(s,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP));
    }
    OK(dev->SetTexture(0,textures[0].Get()));
    const float dye[][4]={{1,1,1,1},{.08f,.46f,.98f,1},{.16f,.91f,.08f,1}};
    for(const auto* name:{"dualMaskCutout","worldSpray"}) {
        ComPtr<IDirect3DPixelShader9> ps;
        OK(dev->CreatePixelShader(fragment_code(name),&ps));
        OK(dev->SetPixelShader(ps.Get()));
        for(unsigned mask:{1u,2u}) for(const auto& tint:dye) for(unsigned level:{32u,96u,160u,208u}) {
            OK(dev->SetTexture(1,textures[mask].Get()));
            OK(dev->SetPixelShaderConstantF(0,tint,1));
            for(auto& v:quad) v.color=D3DCOLOR_ARGB(255,level,0,0);
            OK(dev->BeginScene());
            OK(dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(V)));
            OK(dev->EndScene());
            OK(dev->GetRenderTargetData(target.Get(),read.Get()));
            D3DLOCKED_RECT r{};
            OK(read->LockRect(&r,nullptr,D3DLOCK_READONLY));
            for(UINT y=0;y<size;++y)
                if(fwrite(static_cast<char*>(r.pBits)+r.Pitch*y,size*4,1,stdout)!=1) return 82;
            OK(read->UnlockRect());
        }
    }
    return 0;
}
