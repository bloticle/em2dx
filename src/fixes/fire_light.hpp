#pragma once
#include "skin_stream.hpp"
#include "../render64/shm_transport.hpp"
#include <algorithm>
#include <cmath>

namespace em2dx::scene::fire {
using Source=render_ipc::FluidSource;

// FierySmoke mixes the flame with the red channel of the particle.
// Keep the hot portion separate from blue-channel smoke and weight it
// by coverage. D3DDECLTYPE_D3DCOLOR stores BGRA on the Steam build.
inline bool sample(const unsigned char* data,UINT stride,UINT count,UINT pos,UINT color,
                   BYTE type,const float* world,const float* tint,Source& out) {
    const UINT bytes=type==D3DDECLTYPE_FLOAT4?16:
        (type==D3DDECLTYPE_D3DCOLOR || type==D3DDECLTYPE_UBYTE4N)?4:0;
    if (!data || !count || count>8192 || !bytes || stride<12 || pos>stride-12 ||
        bytes>stride || color>stride-bytes || !world || !tint) return false;
    float flux=0,center[3]{},peak=0;
    for (UINT i=0;i<count;++i) {
        auto row=data+size_t(i)*stride;
        float c[4]{};
        if (bytes==16) memcpy(c,row+color,16);
        else {
            c[0]=row[color+(type==D3DDECLTYPE_D3DCOLOR?2:0)]/255.f;
            c[1]=row[color+1]/255.f;
            c[3]=row[color+3]/255.f;
        }
        float heat=c[0]*std::clamp(c[3]+.5f*c[1],0.f,1.f);
        if (!(heat>.005f && heat<=1)) continue;
        float p[3];
        memcpy(p,row+pos,12);
        for (unsigned j=0;j<3;++j) center[j]+=heat*p[j];
        peak=std::max(peak,heat);
        flux+=heat;
    }
    if (!(flux>.01f && std::isfinite(tint[0]+tint[1]+tint[2]))) return false;
    const float power=std::max({tint[0],tint[1],tint[2]});
    if (power<.02f) return false;
    for (unsigned j=0;j<3;++j) {
        const float p=world[12+j]+(center[0]*world[j]+center[1]*world[4+j]+center[2]*world[8+j])/flux;
        if (!std::isfinite(p)) return false;
        out.a[j]=out.b[j]=p;
        out.rgb[j]=std::clamp(tint[j]/power,0.f,1.f);
    }
    out.radius=.18f+.26f*peak;
    out.a[1]-=out.radius;
    out.b[1]+=out.radius;
    out.gain=.74f*std::min(1.f,power)*peak;
    out.brush=0;
    return true;
}

// Never stall the render thread to read particles from a GPU buffer.
// The existing write observer owns the bytes and invalidates partial
// writes. The first draw can arm observation for a later update.
inline bool capture(IDirect3DDevice9* dev,int base,UINT first,UINT count,
                    const float* world,bool soft,Source& out) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IDirect3DVertexDeclaration9> layout;
    D3DVERTEXELEMENT9 el[MAXD3DDECLLENGTH+1];
    UINT n=MAXD3DDECLLENGTH+1;
    if (!count || count>8192 || int64_t(base)+first<0 ||
        FAILED(dev->GetVertexDeclaration(&layout)) || !layout ||
        FAILED(layout->GetDeclaration(el,&n)) || n>MAXD3DDECLLENGTH+1) return false;
    const D3DVERTEXELEMENT9 *p=nullptr,*c=nullptr;
    for (UINT i=0;i<n && el[i].Stream!=0xff;++i) if (!el[i].UsageIndex) {
        if (el[i].Usage==D3DDECLUSAGE_POSITION && el[i].Type==D3DDECLTYPE_FLOAT3) p=&el[i];
        if (el[i].Usage==D3DDECLUSAGE_COLOR) c=&el[i];
    }
    if (!p || !c || p->Stream!=c->Stream) return false;
    ComPtr<IDirect3DVertexBuffer9> vb;
    UINT offset=0,stride=0;
    D3DVERTEXBUFFER_DESC desc{};
    if (FAILED(dev->GetStreamSource(p->Stream,&vb,&offset,&stride)) || !vb ||
        stride<12 || stride>1024 || FAILED(vb->GetDesc(&desc))) return false;
    const auto at=offset+uint64_t(int64_t(base)+first)*stride;
    if (at+count*stride>desc.Size) return false;
    auto copy=skin::track(vb.Get(),desc.Size);
    if (!copy || copy->size!=desc.Size) return false;
    copy->monitorRange=true;
    if (!copy->valid && !(copy->rangeValid && at>=copy->mappedStart &&
        at+count*stride<=copy->mappedStart+copy->mappedBytes)) return false;
    float tint[4];
    return SUCCEEDED(dev->GetPixelShaderConstantF(soft?9:1,tint,1)) &&
        sample(copy->data+at,stride,count,p->Offset,c->Offset,c->Type,world,tint,out);
}
}
