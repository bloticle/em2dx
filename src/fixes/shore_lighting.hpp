#pragma once
#include "tube_lighting.hpp"
#include <vector>
#include <tuple>

namespace em2dx::shore {
using Point=tube::detail::Point;
struct Edge { Point a,b; };
struct Boundary {
    unsigned count{};
    Edge edges[256];
};

// Weld UV and normal seams, then retain only the single-sided edges.
// Reject oversized or non-manifold batches instead of lighting their AABB.
inline bool boundary(Boundary& out,const Point* v,unsigned n,const uint16_t* idx,
                     unsigned first,unsigned triangles) {
    out.count=0;
    if (!n || n>4096 || !triangles || triangles>8192) return false;
    std::vector<unsigned> order(n),weld(n),edges(3*triangles);
    for (unsigned i=0;i<n;++i) {
        if (!v[i].valid()) return false;
        order[i]=i;
    }
    auto less=[&](unsigned a,unsigned b) {
        return std::tie(v[a].x,v[a].y,v[a].z)<std::tie(v[b].x,v[b].y,v[b].z);
    };
    std::sort(order.begin(),order.end(),less);
    for (unsigned i=0;i<n;++i)
        weld[order[i]]=i && !less(order[i-1],order[i])?weld[order[i-1]]:order[i];
    for (unsigned k=0;k<edges.size();++k) {
        unsigned a=idx[k]-first,b=idx[k%3==2?k-2:k+1]-first;
        if (a>=n || b>=n) return false;
        a=weld[a];b=weld[b];
        edges[k]=(std::min(a,b)<<16)|std::max(a,b);
    }
    std::sort(edges.begin(),edges.end());
    for (unsigned i=0;i<edges.size();) {
        unsigned j=i+1;
        while (j<edges.size() && edges[j]==edges[i]) ++j;
        if (j-i>2) return false;
        if (j==i+1) {
            if (out.count==256) return false;
            out.edges[out.count++]={v[edges[i]>>16],v[edges[i]&65535]};
        }
        i=j;
    }
    return out.count>0;
}
struct Geometry {
    unsigned index,start,first,n,tris,offset;
    uint64_t revision;
    bool operator==(const Geometry&) const=default;
};
struct Cached { Geometry key; Boundary outline; };
inline constexpr GUID shoreKey{0x7b77d247,0x33f0,0x4104,{0x97,0x3b,0x39,0x93,0x52,0x40,0x76,0xa3}};
inline bool load(IDirect3DDevice9* dev,int base,unsigned first,unsigned n,
                 unsigned start,unsigned tris,Cached& cache) {
    using Microsoft::WRL::ComPtr;
    if (!n || n>4096 || !tris || tris>8192 || int64_t(base)+first<0) return false;
    ComPtr<IDirect3DVertexBuffer9> vb;
    ComPtr<IDirect3DIndexBuffer9> ib;
    unsigned off,stride;
    if (FAILED(dev->GetStreamSource(0,&vb,&off,&stride)) || !vb || stride!=sizeof(Point) ||
        FAILED(dev->GetIndices(&ib)) || !ib) return false;
    D3DVERTEXBUFFER_DESC vd{};
    D3DINDEXBUFFER_DESC id{};
    uint64_t offset=off+uint64_t(int64_t(base)+first)*stride;
    if (FAILED(vb->GetDesc(&vd)) || FAILED(ib->GetDesc(&id)) || id.Format!=D3DFMT_INDEX16 ||
        ((vd.Usage|id.Usage)&(D3DUSAGE_DYNAMIC|D3DUSAGE_WRITEONLY)) ||
        offset+n*stride>vd.Size || (uint64_t(start)+3*tris)*2>id.Size) return false;
    skin::StreamRevision rev;
    skin::resource_identity(vb.Get(),&rev);
    Geometry key{skin::resource_identity(ib.Get()),start,first,n,tris,unsigned(offset),rev.latest};
    if (!rev.complete || !key.index) return false;
    DWORD bytes=sizeof(cache);
    if (SUCCEEDED(vb->GetPrivateData(shoreKey,&cache,&bytes)) && bytes==sizeof(cache) &&
        cache.key==key) return cache.outline.count!=0;
    std::vector<Point> points(n);
    std::vector<uint16_t> indices(3*tris);
    auto read=[](auto* src,unsigned from,unsigned size,void* dst) {
        void* ptr=nullptr;
        if (FAILED(src->Lock(from,size,&ptr,D3DLOCK_READONLY))) return false;
        if (ptr) memcpy(dst,ptr,size);
        return SUCCEEDED(src->Unlock()) && ptr;
    };
    if (!read(vb.Get(),key.offset,n*stride,points.data()) ||
        !read(ib.Get(),start*2,tris*6,indices.data())) return false;
    cache.key=key;
    if (!boundary(cache.outline,points.data(),n,indices.data(),first,tris)) cache.outline.count=0;
    vb->SetPrivateData(shoreKey,&cache,sizeof(cache),0);
    return cache.outline.count!=0;
}

// Reserve most of the renderer's 32 segments for hoses, reliefs and pipes.
struct Nearby {
    struct Candidate { Edge edge; float distance; bool lava; } candidates[12];
    unsigned count{};
    void add(const Boundary& path,const float* m,const float* eye,bool lava) {
        auto transform=[&](Point p) {
            auto axis=[&](int j){return p.x*m[j]+p.y*m[4+j]+p.z*m[8+j]+m[12+j];};
            return Point{axis(0),axis(1),axis(2)};
        };
        for (unsigned i=0;i<path.count;++i) {
            Point a=transform(path.edges[i].a),b=transform(path.edges[i].b);
            Point d=b-a,to=Point{eye[0],eye[1],eye[2]}-a;
            float len=d.squared();
            if (!(len>.01f && len<9900 && d.y*d.y<.05f*len)) continue;
            float dist=(to-d*std::clamp(to.dot(d)/len,0.f,1.f)).squared();
            if (!(dist<28*28)) continue;
            unsigned j=0;
            while (j<count && candidates[j].distance<=dist) {
                const auto& e=candidates[j].edge;
                if (((a+b)-(e.a+e.b)).squared()<.04f) break;
                ++j;
            }
            if (j==12 || (j<count && candidates[j].distance<=dist)) continue;
            if (count<12) ++count;
            for (unsigned k=count-1;k>j;--k) candidates[k]=candidates[k-1];
            candidates[j]={{a,b},dist,lava};
        }
    }
};
}
