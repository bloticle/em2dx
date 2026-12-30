#pragma once
#include <d3d9.h>
#include <wrl/client.h>
#include <span>
#include <cstdint>
#include <cstring>

namespace em2dx::scene::curves {
// Immutable position/UV stream shared by the projected depth and stencil passes.
// The caller owns the shaders, constants, render states and device lifetime.
class StaticPaintStream {
    using VB=Microsoft::WRL::ComPtr<IDirect3DVertexBuffer9>;
    using IB=Microsoft::WRL::ComPtr<IDirect3DIndexBuffer9>;
    using Decl=Microsoft::WRL::ComPtr<IDirect3DVertexDeclaration9>;
    VB vertices;
    IB indices;
    Decl layout;
    UINT count{},triangles{};
public:
    HRESULT upload(IDirect3DDevice9* dev,std::span<const uint8_t> packed,UINT stride,
                   std::span<const UINT> faces) {
        // A failed replacement must never leave the previous draw eligible.
        count=triangles=0;
        if (!dev || (stride!=56 && stride!=72) || packed.empty() || packed.size()%stride ||
            packed.size()/stride>458752 || faces.empty() || faces.size()%3 || faces.size()>1572864)
            return E_INVALIDARG;
        const UINT n=UINT(packed.size()/stride);
        for (UINT i:faces) if (i>=n) return E_INVALIDARG;
        const D3DVERTEXELEMENT9 elements[]={
            {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},
            {0,12,D3DDECLTYPE_FLOAT2,0,D3DDECLUSAGE_TEXCOORD,0},D3DDECL_END()};
        layout.Reset(); vertices.Reset(); indices.Reset();
        HRESULT hr=dev->CreateVertexDeclaration(elements,&layout);
        if (FAILED(hr)) return hr;
        hr=dev->CreateVertexBuffer(20*n,D3DUSAGE_WRITEONLY,0,D3DPOOL_DEFAULT,&vertices,nullptr);
        if (FAILED(hr)) return hr;
        hr=dev->CreateIndexBuffer(UINT(faces.size_bytes()),D3DUSAGE_WRITEONLY,D3DFMT_INDEX32,
                                  D3DPOOL_DEFAULT,&indices,nullptr);
        if (FAILED(hr)) return hr;
        void* ptr=nullptr;
        hr=vertices->Lock(0,0,&ptr,0);
        if (FAILED(hr)) return hr;
        for (UINT i=0;i<n;++i) {
            auto dst=static_cast<uint8_t*>(ptr)+20*i;
            auto src=packed.data()+stride*i;
            memcpy(dst,src,12);
            memcpy(dst+12,src+24,8);
        }
        hr=vertices->Unlock();
        if (FAILED(hr)) return hr;
        hr=indices->Lock(0,0,&ptr,0);
        if (FAILED(hr)) return hr;
        memcpy(ptr,faces.data(),faces.size_bytes());
        hr=indices->Unlock();
        if (FAILED(hr)) return hr;
        count=n; triangles=UINT(faces.size()/3);
        return S_OK;
    }
    template<class Submit>
    HRESULT draw(IDirect3DDevice9* dev,Submit submit) const {
        if (!dev || !count) return E_INVALIDARG;
        VB vb;
        IB ib;
        Decl decl;
        UINT offset=0,stride=0;
        HRESULT hr=dev->GetVertexDeclaration(&decl);
        if (SUCCEEDED(hr)) hr=dev->GetStreamSource(0,&vb,&offset,&stride);
        if (SUCCEEDED(hr)) hr=dev->GetIndices(&ib);
        if (FAILED(hr)) return hr;
        hr=dev->SetVertexDeclaration(layout.Get());
        if (SUCCEEDED(hr)) hr=dev->SetStreamSource(0,vertices.Get(),0,20);
        if (SUCCEEDED(hr)) hr=dev->SetIndices(indices.Get());
        if (SUCCEEDED(hr)) hr=submit(count,triangles);
        const HRESULT a=dev->SetIndices(ib.Get());
        const HRESULT b=dev->SetStreamSource(0,vb.Get(),offset,stride);
        const HRESULT c=dev->SetVertexDeclaration(decl.Get());
        return FAILED(a)||FAILED(b)||FAILED(c)?E_FAIL:hr;
    }
};
}
