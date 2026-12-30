#pragma once
#include "../render64/render_ipc.hpp"
#include "skin_stream.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace em2dx::scene {

struct HoseLight {
    float start[3]{},end[3]{},color[3]{},weight{};
    bool thinner{},billboard{};
};

namespace hose_detail {
// MK_PaintHose_02a and MK_ThinnerHose_02A share the accumulation PS.
// The VS distinguishes the liquid even when the particle colors are gray.
// PaintHose.fx is also used by background splashes and guardian effects.
inline bool classify(uint64_t vs,uint64_t ps,bool& thinner,bool& billboard) {
    if (ps!=0x6ca9ed60f43702bdull) return false;
    switch (vs) {
        case 0x9a78c010f33ece44ull: thinner=false; billboard=false; return true;
        case 0x719718f5096ce737ull: thinner=false; billboard=true;  return true;
        case 0xe10206aaa67b9f28ull: thinner=true;  billboard=false; return true;
        case 0x73ea495665ada2e3ull: thinner=true;  billboard=true;  return true;
        default: return false;
    }
}

// NiPSFacingQuadGenerator uses four consecutive vertices per particle.
// The CPU-expanded stream stores corners and the billboard stream repeats
// the emission center. In both cases their mean is independent of roll.
constexpr unsigned maxQuads=256;
inline bool segment(const uint8_t* vertices,unsigned stride,unsigned count,
                    const render_ipc::SceneDrawCmd& draw,float alpha,
                    bool thinner,bool billboard,HoseLight& out) {
    if (!vertices || count<8 || count%4 || count>4*maxQuads || stride<12) return false;
    struct Point { float p[3]; };
    Point centers[maxQuads];
    const unsigned n=count/4;
    const auto& m=draw.world;
    float lo[3]{},hi[3]{};
    for (unsigned i=0;i<n;++i) {
        float sum[3]{};
        for (unsigned j=0;j<4;++j) {
            float p[3];
            std::memcpy(p,vertices+size_t(i*4+j)*stride,sizeof(p));
            for (unsigned a=0;a<3;++a) sum[a]+=p[a];
        }
        for (unsigned a=0;a<3;++a) {
            float v=m[12+a]+.25f*(sum[0]*m[a]+sum[1]*m[4+a]+sum[2]*m[8+a]);
            if (!std::isfinite(v)) return false;
            centers[i].p[a]=v;
            if (!i || v<lo[a]) lo[a]=v;
            if (!i || v>hi[a]) hi[a]=v;
        }
    }
    // Particle storage order changes as old droplets expire. Sort along the
    // longest span, then average the outer eighths to damp individual splats.
    unsigned axis=0;
    for (unsigned i=1;i<3;++i)
        if (hi[i]-lo[i]>hi[axis]-lo[axis]) axis=i;
    if (hi[axis]-lo[axis]<.01f) return false;
    std::sort(centers,centers+n,[axis](const Point& a,const Point& b){return a.p[axis]<b.p[axis];});
    unsigned samples=(n+7)/8;
    HoseLight result{};
    float startDist=0,endDist=0;
    for (unsigned a=0;a<3;++a) {
        for (unsigned i=0;i<samples;++i) {
            result.start[a]+=centers[i].p[a];
            result.end[a]+=centers[n-i-1].p[a];
        }
        result.start[a]/=samples;
        result.end[a]/=samples;
        float nearDelta=result.start[a]-draw.camera.camera_pos[a];
        float farDelta=result.end[a]-draw.camera.camera_pos[a];
        startDist+=nearDelta*nearDelta;
        endDist+=farDelta*farDelta;
    }
    if (!std::isfinite(startDist+endDist)) return false;
    // This is an undirected light segment. Prefer camera-near first so a
    // reversed particle submission does not swap the ends on the next frame.
    if (endDist<startDist) std::swap(result.start,result.end);
    result.thinner=thinner;
    result.billboard=billboard;
    result.weight=alpha;
    result.color[0]=thinner?.12f:.025f;
    result.color[1]=thinner?1.f:.38f;
    result.color[2]=thinner?.075f:1.f;
    out=result;
    return true;
}
} // namespace hose_detail

// Capture on the accumulation target before replacing its VS. The caller
// owns frame selection and expiry; never cache a device, draw or VB here.
inline bool hose_light(IDirect3DDevice9* dev,const render_ipc::SceneDrawCmd* draw,
                       uint64_t vs,uint64_t ps,INT base,UINT firstVertex,
                       UINT vertexCount,HoseLight& out) {
    bool thinner,billboard;
    const int64_t first=int64_t(base)+firstVertex;
    if (!dev || !draw || !draw->camera.flags || first<0 || vertexCount<8 ||
        vertexCount%4 || vertexCount>4*hose_detail::maxQuads ||
        !hose_detail::classify(vs,ps,thinner,billboard)) return false;
    // All three authored hose systems use warp=50. The splats, main
    // ribbon and translucent drips have different maxAlpha values.
    float psRows[2][4];
    if (FAILED(dev->GetPixelShaderConstantF(0,psRows[0],2))) return false;
    const float alpha=psRows[0][0];
    if (!(alpha>0 && alpha<=1 && std::abs(psRows[1][0]-50.f)<.001f)) return false;
    Microsoft::WRL::ComPtr<IDirect3DVertexDeclaration9> decl;
    D3DVERTEXELEMENT9 elems[MAXD3DDECLLENGTH+1];
    UINT count=MAXD3DDECLLENGTH+1;
    if (FAILED(dev->GetVertexDeclaration(&decl)) || !decl ||
        FAILED(decl->GetDeclaration(elems,&count)) || count>MAXD3DDECLLENGTH+1) return false;
    const D3DVERTEXELEMENT9* pos=nullptr;
    for (UINT i=0;i<count && elems[i].Stream!=0xff;++i) {
        if (elems[i].Usage==D3DDECLUSAGE_POSITION && !elems[i].UsageIndex) pos=&elems[i];
    }
    if (!pos || pos->Type!=D3DDECLTYPE_FLOAT3) return false;
    Microsoft::WRL::ComPtr<IDirect3DVertexBuffer9> vb;
    D3DVERTEXBUFFER_DESC desc{};
    UINT offset=0,stride=0;
    if (FAILED(dev->GetStreamSource(pos->Stream,&vb,&offset,&stride)) || !vb ||
        stride<unsigned(pos->Offset)+12 || FAILED(vb->GetDesc(&desc))) return false;
    const uint64_t at=uint64_t(offset)+pos->Offset+uint64_t(first)*stride;
    const uint64_t bytes=uint64_t(vertexCount-1)*stride+12;
    if (at>desc.Size || bytes>desc.Size-at) return false;
    auto fit=[&](const uint8_t* p) {
        return hose_detail::segment(p,stride,vertexCount,*draw,alpha,thinner,billboard,out);
    };
    if (desc.Usage&D3DUSAGE_DYNAMIC) {
        // NiDX9DataStream writes volatile positions by full DISCARD.
        // Arm the existing CPU snapshot on first use. Skip that frame or
        // a partial write instead of stalling or reading write-only VRAM.
        auto pose=skin::track(vb.Get(),desc.Size);
        if (pose && pose->valid && pose->size==desc.Size) return fit(pose->data+UINT(at));
    }
    if (desc.Usage&D3DUSAGE_WRITEONLY) return false;
    void* data=nullptr;
    if (FAILED(vb->Lock(UINT(at),UINT(bytes),&data,D3DLOCK_READONLY))) return false;
    const bool ok=fit(static_cast<const uint8_t*>(data));
    return SUCCEEDED(vb->Unlock()) && ok;
}
} // namespace em2dx::scene
