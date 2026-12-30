#pragma once
#include <d3d9.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstring>
#include <span>

namespace em2dx::scene::curves {
// Ear-palette prepass only. Caller owns constants, shaders,
// render states and device lifetime. Release before Reset or device change.
class DepthStream {
    using VB=Microsoft::WRL::ComPtr<IDirect3DVertexBuffer9>;
    using IB=Microsoft::WRL::ComPtr<IDirect3DIndexBuffer9>;
    using Decl=Microsoft::WRL::ComPtr<IDirect3DVertexDeclaration9>;
    Decl declaration;
    VB vertices;
    IB indices;
    UINT vertexCapacity{},indexCapacity{};
    static UINT bucket(UINT n) {
        UINT c=256;
        while (c<n) c*=2;
        return c;
    }
public:
    void reset() {
        declaration.Reset();vertices.Reset();indices.Reset();
        vertexCapacity=indexCapacity=0;
    }
    struct Result {
        HRESULT status;
        bool submitted;
        bool restored;
    };
    // Submit through the original DIP entry point. Never repeat a submitted
    // draw or continue from a failed restore as though nothing changed.
    template<class Submit>
    Result draw(IDirect3DDevice9* dev,std::span<const uint8_t> packed,
                std::span<const UINT> faces,Submit submit) {
        constexpr UINT stride=56;
        if (!dev || packed.empty() || packed.size()%stride || packed.size()>65536*stride ||
            faces.empty() || faces.size()%3 || faces.size()>393216) return {E_INVALIDARG,false,true};
        const UINT n=UINT(packed.size()/stride),m=UINT(faces.size());
        for (UINT i:faces) if (i>=n) return {E_INVALIDARG,false,true};
        constexpr DWORD usage=D3DUSAGE_DYNAMIC|D3DUSAGE_WRITEONLY;
        HRESULT hr;
        if (!declaration) {
            const D3DVERTEXELEMENT9 layout[]={
                {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},
                {1,0,D3DDECLTYPE_UBYTE4N,0,D3DDECLUSAGE_COLOR,0},D3DDECL_END()};
            hr=dev->CreateVertexDeclaration(layout,&declaration);
            if (FAILED(hr)) return {hr,false,true};
        }
        if (vertexCapacity<n) {
            VB vb;
            hr=dev->CreateVertexBuffer(bucket(n)*16,usage,0,D3DPOOL_DEFAULT,&vb,nullptr);
            if (FAILED(hr)) return {hr,false,true};
            vertices=vb;vertexCapacity=bucket(n);
        }
        if (indexCapacity<m) {
            IB ib;
            hr=dev->CreateIndexBuffer(bucket(m)*4,usage,D3DFMT_INDEX32,D3DPOOL_DEFAULT,&ib,nullptr);
            if (FAILED(hr)) return {hr,false,true};
            indices=ib;indexCapacity=bucket(m);
        }
        void* data=nullptr;
        hr=vertices->Lock(0,n*16,&data,D3DLOCK_DISCARD);
        if (FAILED(hr)) return {hr,false,true};
        auto* dst=static_cast<uint8_t*>(data);
        for (UINT i=0;i<n;++i) {
            auto* src=packed.data()+i*stride;
            float selector;
            memcpy(&selector,src+36,4);
            if (!(selector>=0 && selector<=1)) {
                vertices->Unlock();
                return {E_INVALIDARG,false,true};
            }
            memcpy(dst+i*12,src,12);
            DWORD color=DWORD(selector*255.f+.5f)<<8;
            memcpy(dst+n*12+i*4,&color,4);
        }
        hr=vertices->Unlock();
        if (FAILED(hr)) return {hr,false,true};
        hr=indices->Lock(0,m*4,&data,D3DLOCK_DISCARD);
        if (FAILED(hr)) return {hr,false,true};
        memcpy(data,faces.data(),m*4);
        hr=indices->Unlock();
        if (FAILED(hr)) return {hr,false,true};

        Decl oldDecl;
        hr=dev->GetVertexDeclaration(&oldDecl);
        if (FAILED(hr)) return {hr,false,true};
        VB old[2];
        IB oldIB;
        UINT offset[2]{},step[2]{};
        for (UINT i=0;i<2;++i) {
            hr=dev->GetStreamSource(i,&old[i],&offset[i],&step[i]);
            if (FAILED(hr)) return {hr,false,true};
        }
        hr=dev->GetIndices(&oldIB);
        if (FAILED(hr)) return {hr,false,true};
        hr=dev->SetVertexDeclaration(declaration.Get());
        if (SUCCEEDED(hr)) hr=dev->SetStreamSource(0,vertices.Get(),0,12);
        if (SUCCEEDED(hr)) hr=dev->SetStreamSource(1,vertices.Get(),n*12,4);
        if (SUCCEEDED(hr)) hr=dev->SetIndices(indices.Get());
        bool submitted=SUCCEEDED(hr);
        if (submitted) hr=submit(n,m/3);
        bool restored=SUCCEEDED(dev->SetIndices(oldIB.Get()));
        for (UINT i=0;i<2;++i)
            if (FAILED(dev->SetStreamSource(i,old[i].Get(),offset[i],step[i]))) restored=false;
        if (FAILED(dev->SetVertexDeclaration(oldDecl.Get()))) restored=false;
        return {restored?hr:E_FAIL,submitted,restored};
    }
};
}
