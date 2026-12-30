// Run the same test without a window or access to the fullscreen adapter.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <io.h>
#include <fcntl.h>
#include <cstdio>
#include <vector>
#include <string>
#include "../src/fixes/fragment_shaders.hpp"
using Microsoft::WRL::ComPtr;
#define OK(call) do { HRESULT hr=(call); if(FAILED(hr)) {fprintf(stderr,"%d: %08x\n",__LINE__,unsigned(hr));return 1;} } while(0)

int main() {
    _setmode(_fileno(stdin),_O_BINARY);
    _setmode(_fileno(stdout),_O_BINARY);
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    OK(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,&ctx));
    const std::string source=em2dx::scene::fragment_source;
    auto section=[&](const char* first,const char* next) {
        auto start=source.find(first);
        return source.substr(start,source.find(next,start)-start);
    };
    // Skip unrelated SM3-only declarations (e.g. VPOS).
    // D3D11 assigns implicit texture slots in first-use order even
    // when legacy samplers have explicit s0/s1. Bind both by name.
    auto hlsl=std::string(R"(
    Texture2D a:register(t0);
    Texture2D b:register(t1);
    SamplerState linearClamp:register(s0);
    #define tex2D(s,uv) s.Sample(linearClamp,uv)
    float4 k[37]:register(c0);
    )")+
              section("float3 plumeNormal(","float3 plumeLight(")+
              section("float4 worldSpray(","float4 sparkCore(")+
              section("float4 dualMaskCutout(","half4 scrollSoftEdge(")+R"(
    struct Probe {float4 pos:SV_Position; float4 uv:TEXCOORD0; float4 tint:TEXCOORD1;};
    Probe place(uint id:SV_VertexID) {
        float2 p=float2((id<<1)&2,id&2);
        Probe v;
        v.uv=p.xyxy; v.tint=float4(k[1].x,0,0,1);
        v.pos=float4(p*float2(2,-2)+float2(-1,1),.5,1);
        return v;
    }
    float4 retail(Probe v):SV_Target {return dualMaskCutout(v.uv,v.tint);}
    float4 world(Probe v):SV_Target {return worldSpray(v.uv,v.tint);}
    )";
    auto compile=[&](const char* entry,const char* target,ID3DBlob** blob) {
        ComPtr<ID3DBlob> errors;
        auto result=D3DCompile(hlsl.c_str(),hlsl.size(),nullptr,nullptr,nullptr,entry,target,
                               D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY,0,blob,&errors);
        if(FAILED(result) && errors) fputs(static_cast<char*>(errors->GetBufferPointer()),stderr);
        return result;
    };
    ComPtr<ID3DBlob> vs;
    OK(compile("place","vs_4_0",&vs));
    ComPtr<ID3D11VertexShader> vertex;
    OK(dev->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&vertex));
    ctx->VSSetShader(vertex.Get(),nullptr,0);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    D3D11_BUFFER_DESC bd{37*16,D3D11_USAGE_DEFAULT,D3D11_BIND_CONSTANT_BUFFER};
    ComPtr<ID3D11Buffer> cb;
    OK(dev->CreateBuffer(&bd,nullptr,&cb));
    ctx->VSSetConstantBuffers(0,1,cb.GetAddressOf());
    ctx->PSSetConstantBuffers(0,1,cb.GetAddressOf());
    D3D11_SAMPLER_DESC sd{};
    sd.Filter=D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.ComparisonFunc=D3D11_COMPARISON_NEVER;
    ComPtr<ID3D11SamplerState> sampler;
    OK(dev->CreateSamplerState(&sd,&sampler));
    for(unsigned s=0;s<2;++s) ctx->PSSetSamplers(s,1,sampler.GetAddressOf());
    constexpr UINT size=384;
    D3D11_TEXTURE2D_DESC td{size,size,1,1,DXGI_FORMAT_B8G8R8A8_UNORM,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET};
    ComPtr<ID3D11Texture2D> target,read;
    OK(dev->CreateTexture2D(&td,nullptr,&target));
    td.BindFlags=0; td.Usage=D3D11_USAGE_STAGING; td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    OK(dev->CreateTexture2D(&td,nullptr,&read));
    ComPtr<ID3D11RenderTargetView> rtv;
    OK(dev->CreateRenderTargetView(target.Get(),nullptr,&rtv));
    ctx->OMSetRenderTargets(1,rtv.GetAddressOf(),nullptr);
    D3D11_VIEWPORT viewport{0,0,size,size,0,1};
    ctx->RSSetViewports(1,&viewport);
    ComPtr<ID3D11ShaderResourceView> textures[3];
    const DXGI_FORMAT fmts[]={DXGI_FORMAT_B4G4R4A4_UNORM,DXGI_FORMAT_BC3_UNORM,DXGI_FORMAT_B8G8R8A8_UNORM};
    for(UINT i=0;i<3;++i) {
        UINT side=i?128:64, pitch=side*(i?4:2);
        std::vector<unsigned char> pixels(pitch*(i==1?side/4:side));
        if(fread(pixels.data(),pixels.size(),1,stdin)!=1) return 81;
        D3D11_SUBRESOURCE_DATA data{pixels.data(),pitch};
        D3D11_TEXTURE2D_DESC desc{side,side,1,1,fmts[i],{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_SHADER_RESOURCE};
        ComPtr<ID3D11Texture2D> tex;
        OK(dev->CreateTexture2D(&desc,&data,&tex));
        OK(dev->CreateShaderResourceView(tex.Get(),nullptr,&textures[i]));
    }
    ctx->PSSetShaderResources(0,1,textures[0].GetAddressOf());
    const float dye[][4]={{1,1,1,1},{.08f,.46f,.98f,1},{.16f,.91f,.08f,1}};
    for(const char* name:{"retail","world"}) {
        ComPtr<ID3DBlob> ps;
        OK(compile(name,"ps_4_0",&ps));
        ComPtr<ID3D11PixelShader> pixel;
        OK(dev->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&pixel));
        ctx->PSSetShader(pixel.Get(),nullptr,0);
        for(unsigned mask:{1u,2u}) for(const auto& tint:dye) for(unsigned level:{32u,96u,160u,208u}) {
            ctx->PSSetShaderResources(1,1,textures[mask].GetAddressOf());
            float c[37*4]={tint[0],tint[1],tint[2],1,level/255.f};
            ctx->UpdateSubresource(cb.Get(),0,nullptr,c,0,0);
            ctx->Draw(3,0);
            ctx->CopyResource(read.Get(),target.Get());
            D3D11_MAPPED_SUBRESOURCE map{};
            OK(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&map));
            for(UINT y=0;y<size;++y)
                if(fwrite(static_cast<char*>(map.pData)+y*map.RowPitch,size*4,1,stdout)!=1) return 82;
            ctx->Unmap(read.Get(),0);
        }
    }
    return 0;
}
