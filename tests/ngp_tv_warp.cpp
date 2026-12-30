// Private offscreen D3D11 WARP check for machines without D3D9 display access.
// Use exactly the runtime mesh, texture and shader source.
#include "../src/fixes/ngp_tv_render.hpp"
#include <d3d11.h>
#include <cstdio>

using Microsoft::WRL::ComPtr;
using namespace em2dx;
#define CHECK(x) do {if (!(x)) {printf("failed line %d %s\n",__LINE__,#x); return 1;}} while(0)
#define OK(x) CHECK(SUCCEEDED(x))

int wmain(int argc,wchar_t** argv) {
    if (argc!=3) return 2;
    statue::Model model;
    CHECK(model.load(argv[1]));
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    OK(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,&ctx));
    const auto compile=[](const char* entry,const char* level,ID3DBlob** out){
        ComPtr<ID3DBlob> errors;
        const auto& s=statue::Renderer::shader;
        HRESULT hr=D3DCompile(s,sizeof(s)-1,nullptr,nullptr,nullptr,entry,level,
                              D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY,0,out,&errors);
        if (errors) puts(static_cast<const char*>(errors->GetBufferPointer()));
        return hr;
    };
    ComPtr<ID3DBlob> vs,ps,legacyV,legacyP;
    OK(compile("place","vs_3_0",&legacyV)); OK(compile("paint","ps_3_0",&legacyP));
    OK(compile("place","vs_4_0",&vs)); OK(compile("paint","ps_4_0",&ps));
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> pixel;
    OK(dev->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&vertex));
    OK(dev->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&pixel));
    ctx->VSSetShader(vertex.Get(),nullptr,0); ctx->PSSetShader(pixel.Get(),nullptr,0);
    D3D11_INPUT_ELEMENT_DESC elements[]={
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0},
        {"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,0,12},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,24}};
    ComPtr<ID3D11InputLayout> layout;
    OK(dev->CreateInputLayout(elements,3,vs->GetBufferPointer(),vs->GetBufferSize(),&layout));
    ctx->IASetInputLayout(layout.Get());
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ComPtr<ID3D11Buffer> vb,ib,cb;
    D3D11_BUFFER_DESC desc{sizeof(model.verts),D3D11_USAGE_DEFAULT,D3D11_BIND_VERTEX_BUFFER};
    D3D11_SUBRESOURCE_DATA data{model.verts.data()};
    OK(dev->CreateBuffer(&desc,&data,&vb));
    desc.ByteWidth=sizeof(model.indices);desc.BindFlags=D3D11_BIND_INDEX_BUFFER;data.pSysMem=model.indices.data();
    OK(dev->CreateBuffer(&desc,&data,&ib));
    desc.ByteWidth=96;desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    OK(dev->CreateBuffer(&desc,nullptr,&cb));
    UINT stride=sizeof(statue::Model::Vertex),offset=0;
    ctx->IASetVertexBuffers(0,1,vb.GetAddressOf(),&stride,&offset);
    ctx->IASetIndexBuffer(ib.Get(),DXGI_FORMAT_R16_UINT,0);
    ctx->VSSetConstantBuffers(0,1,cb.GetAddressOf());
    ctx->PSSetConstantBuffers(0,1,cb.GetAddressOf());
    ComPtr<ID3D11Texture2D> tex,back,depth,read;
    D3D11_TEXTURE2D_DESC td{128,64,1,1,DXGI_FORMAT_B8G8R8A8_UNORM,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_SHADER_RESOURCE};
    data={model.diffuse.data()+354,512};
    OK(dev->CreateTexture2D(&td,&data,&tex));
    ComPtr<ID3D11ShaderResourceView> srv;
    OK(dev->CreateShaderResourceView(tex.Get(),nullptr,&srv));
    ctx->PSSetShaderResources(0,1,srv.GetAddressOf());
    D3D11_SAMPLER_DESC sd{D3D11_FILTER_MIN_MAG_MIP_LINEAR,D3D11_TEXTURE_ADDRESS_WRAP,D3D11_TEXTURE_ADDRESS_WRAP,D3D11_TEXTURE_ADDRESS_WRAP};
    ComPtr<ID3D11SamplerState> ss;
    OK(dev->CreateSamplerState(&sd,&ss));
    ctx->PSSetSamplers(0,1,ss.GetAddressOf());
    td.Width=td.Height=512;td.BindFlags=D3D11_BIND_RENDER_TARGET;
    OK(dev->CreateTexture2D(&td,nullptr,&back));
    td.BindFlags=0; td.CPUAccessFlags=D3D11_CPU_ACCESS_READ; td.Usage=D3D11_USAGE_STAGING;
    OK(dev->CreateTexture2D(&td,nullptr,&read));
    td.BindFlags=D3D11_BIND_DEPTH_STENCIL;td.CPUAccessFlags=0;td.Usage=D3D11_USAGE_DEFAULT;td.Format=DXGI_FORMAT_D32_FLOAT;
    OK(dev->CreateTexture2D(&td,nullptr,&depth));
    ComPtr<ID3D11DepthStencilView> dsv;
    ComPtr<ID3D11RenderTargetView> rtv;
    OK(dev->CreateRenderTargetView(back.Get(),nullptr,&rtv));
    OK(dev->CreateDepthStencilView(depth.Get(),nullptr,&dsv));
    ctx->OMSetRenderTargets(1,rtv.GetAddressOf(),dsv.Get());
    D3D11_VIEWPORT viewport{0,0,512,512,0,1};
    ctx->RSSetViewports(1,&viewport);
    D3D11_RASTERIZER_DESC rs{D3D11_FILL_SOLID,D3D11_CULL_NONE};
    rs.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> raster;
    OK(dev->CreateRasterizerState(&rs,&raster));ctx->RSSetState(raster.Get());
    std::vector<uint8_t> keys[2];
    CHECK(statue::Model::glyphs(argv[1],keys[0],keys[1]));
    for (int i=0;i<5;++i) {
        unsigned side=i==4?32:64;
        D3D11_TEXTURE2D_DESC kd{side,side,1,1,DXGI_FORMAT_BC3_UNORM,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_SHADER_RESOURCE};
        ComPtr<ID3D11Texture2D> key;
        ComPtr<ID3D11ShaderResourceView> icon;
        data={keys[i==4].data()+270,side*4};
        OK(dev->CreateTexture2D(&kd,&data,&key));
        OK(dev->CreateShaderResourceView(key.Get(),nullptr,&icon));
        ctx->PSSetShaderResources(1,1,icon.GetAddressOf());
        const float sign=i==1?-1.f:1.f;
        const float color[4]={.1f,.12f,.2f,1};
        ctx->ClearRenderTargetView(rtv.Get(),color);
        ctx->ClearDepthStencilView(dsv.Get(),D3D11_CLEAR_DEPTH,i==2?.01f:1.f,0);
        using namespace statue;
        float constants[]={-.8f*sign,0,0,0, 0,.8f,0,0, 0,0,-.1f*sign,0,
            .8f*x*sign,-.8f*(y+1.1f),.1f*z*sign+.3f,1,
            x,y,z,float(i>=3?i-2:0), x,y+1,z+3*sign,1};
        ctx->UpdateSubresource(cb.Get(),0,nullptr,constants,0,0);
        ctx->DrawIndexed(UINT(model.indices.size()),0,0);
        ctx->CopyResource(read.Get(),back.Get());
        D3D11_MAPPED_SUBRESOURCE map{};
        OK(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&map));
        const auto file=std::wstring(argv[2])+std::to_wstring(i)+L".bmp";
        auto f=_wfopen(file.c_str(),L"wb"); CHECK(f);
        BITMAPFILEHEADER hdr{0x4d42,54+512*512*4,0,0,54};
        BITMAPINFOHEADER info{40,512,-512,1,32};
        fwrite(&hdr,14,1,f); fwrite(&info,40,1,f);
        unsigned pixels=0;
        for (int j=0;j<512;++j) {
            auto row=reinterpret_cast<const unsigned*>(static_cast<char*>(map.pData)+j*map.RowPitch);
            for (int k=0;k<512;++k) pixels+=row[k]!=*static_cast<unsigned*>(map.pData);
            fwrite(row,4,512,f);
        }
        fclose(f);
        ctx->Unmap(read.Get(),0);
        printf("View %d: %u TV pixels\n",i,pixels);
        CHECK(i==2?pixels==0:pixels>30000);
    }
    return 0;
}
