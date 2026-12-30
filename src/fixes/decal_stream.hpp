#pragma once
#include <d3d9.h>
#include <wrl/client.h>
#include <cstring>
#include "skin_stream.hpp"

namespace em2dx::scene {
// A splat mesh is generated on the CPU. Preserve the original declaration,
// strip order and shader inputs while streaming all four planes together.
class DecalStream {
    using VB=Microsoft::WRL::ComPtr<IDirect3DVertexBuffer9>;
    using IB=Microsoft::WRL::ComPtr<IDirect3DIndexBuffer9>;
    static constexpr UINT capacity=256*1024;
    VB vertices;
    IB indices;
    UINT cursor{},index{};
    IDirect3DDevice9* owner{};
    uint64_t vertexPage{},indexPage{};
    inline static std::atomic<uint64_t> pageSerial{};
    using Snapshot=Microsoft::WRL::ComPtr<skin::Pose>;
    static bool complete(const Snapshot& s,UINT bytes) {
        return s && s->firstUpload && s->valid && s->completeSnapshot(bytes);
    }
    template<class Buffer>
    static bool upload(Buffer* stream,UINT& head,uint64_t& page,Snapshot* planes,UINT count,UINT bytes) {
        bool resident=page!=0;
        for(UINT i=0;i<count;++i) resident &= planes[i]->decalPage==page;
        if(resident) return true;
        if(head+bytes>capacity) head=0;
        void* dst=nullptr;
        if(FAILED(stream->Lock(head,bytes,&dst,head?D3DLOCK_NOOVERWRITE:D3DLOCK_DISCARD))) return false;
        // Invalidate all old ranges immediately after DISCARD, even if Unlock fails.
        if(!head) page=++pageSerial;
        UINT pos=0;
        for(UINT i=0;i<count;++i) {
            memcpy(static_cast<unsigned char*>(dst)+pos,planes[i]->data,planes[i]->size);
            pos+=planes[i]->size;
        }
        if(FAILED(stream->Unlock())) {page=0;head=0;return false;}
        for(UINT i=0;i<count;++i) {
            planes[i]->decalPage=page;
            planes[i]->decalOffset=head;
            head+=planes[i]->size;
        }
        return true;
    }
public:
    unsigned hits{},attempts{},layouts{},reads{};
    void reset(IDirect3DDevice9* d) {
        if(d!=owner) return;
        vertices.Reset();indices.Reset();
        owner=nullptr;cursor=index=0;vertexPage=indexPage=0;
    }
    template<class Submit>
    bool draw(IDirect3DDevice9* d,UINT n,UINT triangles,Submit submit,HRESULT& result) {
        ++attempts;
        if(!n || n>512 || !triangles || triangles>1024 || (owner && owner!=d)) return false;
        VB original[4]; IB faces;
        UINT stride[4]{},bytes=0;
        Snapshot source[4];
        for(UINT i=0;i<4;++i) {
            D3DVERTEXBUFFER_DESC desc{};
            UINT base=0;
            if(FAILED(d->GetStreamSource(i,&original[i],&base,&stride[i])) || !original[i] ||
               FAILED(original[i]->GetDesc(&desc))) return false;
            if(base || (stride[i]!=8 && stride[i]!=12) || desc.Size!=stride[i]*n ||
               desc.Pool!=D3DPOOL_MANAGED || desc.Usage!=D3DUSAGE_WRITEONLY) return false;
            source[i]=skin::lookup(original[i].Get());
            if(!complete(source[i],desc.Size)) return false;
            bytes+=desc.Size;
        }
        D3DINDEXBUFFER_DESC desc{};
        if(FAILED(d->GetIndices(&faces)) || !faces || FAILED(faces->GetDesc(&desc)) ||
           desc.Format!=D3DFMT_INDEX16 || desc.Size!=triangles*6 || desc.Pool!=D3DPOOL_MANAGED ||
           desc.Usage!=D3DUSAGE_WRITEONLY) return false;
        ++layouts;
        constexpr DWORD usage=D3DUSAGE_DYNAMIC|D3DUSAGE_WRITEONLY;
        owner=d;
        if(!vertices && FAILED(d->CreateVertexBuffer(capacity,usage,0,D3DPOOL_DEFAULT,&vertices,nullptr))) return false;
        if(!indices && FAILED(d->CreateIndexBuffer(capacity,usage,D3DFMT_INDEX16,D3DPOOL_DEFAULT,&indices,nullptr))) return false;
        auto faceData=skin::lookup(faces.Get());
        if(!complete(faceData,desc.Size) ||
           !upload(vertices.Get(),cursor,vertexPage,source,4,bytes) ||
           !upload(indices.Get(),index,indexPage,std::addressof(faceData),1,desc.Size)) return false;
        ++reads;
        UINT changed=0;
        while(changed<4 && SUCCEEDED(d->SetStreamSource(changed,vertices.Get(),source[changed]->decalOffset,stride[changed]))) ++changed;
        bool bound=changed==4 && SUCCEEDED(d->SetIndices(indices.Get()));
        bool restored=true;
        if(bound) {
            result=submit(faceData->decalOffset/2);
            ++hits;
            restored=SUCCEEDED(d->SetIndices(faces.Get()));
        }
        for(UINT i=0;i<changed;++i)
            if(FAILED(d->SetStreamSource(i,original[i].Get(),0,stride[i]))) restored=false;
        if(!restored) result=E_FAIL;
        return bound || !restored;
    }
};
}
