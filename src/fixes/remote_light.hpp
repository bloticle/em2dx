#pragma once
#include "skin_stream.hpp"
#include "../render64/shm_transport.hpp"
#include <cmath>

namespace em2dx::scene::remote {
using Source=render_ipc::FluidSource;
// The gameplay arc varies in length. Average the paired edges
// so that the beam light doesn't orbit the ribbon as the camera turns.
inline bool ribbon(UINT count) {
    // Observed 182 and 206 vertices in the same scene. The longest
    // observed backing buffer holds 590 positions.
    return count>=4 && count<=590 && !(count&1);
}
inline bool endpoints(const unsigned char* vertices,UINT stride,UINT count,
                      const float* world,Source& out) {
    if (!vertices || stride<12 || !ribbon(count) || !world) return false;
    auto center=[&](unsigned index,float* point) {
        float a[3],b[3];
        memcpy(a,vertices+index*stride,12);
        memcpy(b,vertices+(index+1)*stride,12);
        for (unsigned j=0;j<3;++j)
            point[j]=world[12+j]+.5f*((a[0]+b[0])*world[j]+(a[1]+b[1])*world[4+j]+(a[2]+b[2])*world[8+j]);
    };
    center(0,out.a); center(count-2,out.b);
    float d2=0;
    for (unsigned j=0;j<3;++j) {
        float v=out.a[j]-out.b[j];
        d2+=v*v;
    }
    if (!(d2>.0025f && d2<10000.f)) return false;
    out.rgb[0]=.105f; out.rgb[1]=.53f; out.rgb[2]=1.f;
    out.radius=.52f; out.brush=2.f; out.gain=.96f;
    return true;
}
inline bool capture(IDirect3DDevice9* dev,int base,UINT first,UINT count,const float* world,Source& out) {
    Microsoft::WRL::ComPtr<IDirect3DVertexBuffer9> vb;
    UINT offset=0,stride=0;
    D3DVERTEXBUFFER_DESC d{};
    if (int64_t(base)+first<0 || !ribbon(count) ||
        FAILED(dev->GetStreamSource(0,&vb,&offset,&stride)) || !vb || stride<12 ||
        FAILED(vb->GetDesc(&d))) return false;
    const uint64_t at=offset+uint64_t(int64_t(base)+first)*stride;
    if (at+count*stride>d.Size) return false;
    if (d.Usage&(D3DUSAGE_DYNAMIC|D3DUSAGE_WRITEONLY)) {
        auto copy=skin::track(vb.Get(),d.Size);
        if (copy && copy->size==d.Size) {
            copy->monitorRange=true;
            if (copy->valid || (copy->rangeValid && at>=copy->mappedStart &&
                at+count*stride<=copy->mappedStart+copy->mappedBytes))
                return endpoints(copy->data+at,stride,count,world,out);
        }
    }
    if (d.Usage&D3DUSAGE_WRITEONLY) return false;
    void* data=nullptr;
    if (FAILED(vb->Lock(UINT(at),count*stride,&data,D3DLOCK_READONLY))) return false;
    bool ok=endpoints(static_cast<const unsigned char*>(data),stride,count,world,out);
    return SUCCEEDED(vb->Unlock()) && ok;
}
}