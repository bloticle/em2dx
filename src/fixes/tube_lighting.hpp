#pragma once
#include "skin_stream.hpp"
#include <algorithm>
#include <cmath>

namespace em2dx::tube {
using Microsoft::WRL::ComPtr;
struct Light {
    float a[3],b[3],rgb[3],radius,gain;
};
namespace detail {
constexpr unsigned MaxVertices=256,MaxTriangles=512,MaxRings=24;
struct Point {
    float x,y,z;
    Point operator+(Point p) const { return {x+p.x,y+p.y,z+p.z}; }
    Point operator-(Point p) const { return {x-p.x,y-p.y,z-p.z}; }
    Point operator*(float f) const { return {x*f,y*f,z*f}; }
    float dot(Point p) const { return x*p.x+y*p.y+z*p.z; }
    float squared() const { return dot(*this); }
    bool valid() const { return std::isfinite(squared()); }
};
struct Ring {
    Point center;
    float radius,tint[4];
};
struct Curve {
    Ring rings[MaxRings];
    unsigned count;
    // Join straight runs while the light stays within 40% of each local
    // radius. Keep meaningful vertex-color and reveal gradients intact.
    void simplify() {
        unsigned kept=1;
        for (unsigned i=0;i+1<count;) {
            const auto& a=rings[i];
            unsigned end=i+1;
            for (unsigned j=i+2;j<count;++j) {
                const auto& b=rings[j];
                const Point v=b.center-a.center;
                const float length2=v.squared();
                if (!(length2>1e-10f)) break;
                bool fits=true;
                float previous=0;
                for (unsigned k=i+1;k<j && fits;++k) {
                    const auto& q=rings[k];
                    const Point d=q.center-a.center;
                    const float t=d.dot(v)/length2;
                    if (t<previous || t>1 || (d-v*t).squared()>.16f*q.radius*q.radius)
                        fits=false;
                    for (unsigned c=0;c<4;++c)
                        if (std::abs(q.tint[c]-(a.tint[c]+t*(b.tint[c]-a.tint[c])))>.04f)
                            fits=false;
                    previous=t;
                }
                if (!fits) break;
                end=j;
            }
            rings[kept++]=rings[end];
            i=end;
        }
        count=kept;
    }
};

// The Falls pipe meshes have UV seams, unequal numbers of vertices on
// successive bends, and shuffled indices. Weld the seam, find the open
// boundary and flood in topological layers. A chord through a bent pipe
// would light the empty space between its ends.
inline bool curve(Curve& out,const Point* xyz,const uint8_t (*rgba)[4],unsigned n,
                  const uint16_t* indices,unsigned tris) {
    out.count=0;
    if (n<6 || n>MaxVertices || !tris || tris>MaxTriangles) return false;
    uint16_t weld[MaxVertices];
    for (unsigned i=0;i<n;++i) {
        if (!xyz[i].valid()) return false;
        unsigned j=0;
        while (j<i && (xyz[i]-xyz[j]).squared()>1e-10f) ++j;
        weld[i]=uint16_t(j);
    }
    uint16_t edges[MaxTriangles*3];
    unsigned size=0;
    for (unsigned tri=0;tri<tris;++tri) for (unsigned k=0;k<3;++k) {
        const unsigned a=indices[3*tri+k],b=indices[3*tri+(k+1)%3];
        if (a>=n || b>=n || weld[a]==weld[b]) return false;
        edges[size++]=uint16_t((std::min(weld[a],weld[b])<<8)|std::max(weld[a],weld[b]));
    }
    std::sort(edges,edges+size);
    unsigned unique=0,borders=0;
    uint16_t boundary[MaxVertices];
    for (unsigned i=0;i<size;) {
        unsigned j=i+1;
        while (j<size && edges[i]==edges[j]) ++j;
        if (j-i>2) return false;
        if (j==i+1) {
            if (borders>=MaxVertices) return false;
            boundary[borders++]=edges[i];
        }
        edges[unique++]=edges[i];
        i=j;
    }
    if (borders<3) return false;
    uint8_t layer[MaxVertices];
    std::memset(layer,255,sizeof(layer));
    layer[boundary[0]>>8]=0;
    // Visit just one open loop, then grow through all triangle edges.
    auto expand=[&](const uint16_t* list,unsigned length,unsigned from,unsigned to) {
        bool added=false;
        for (unsigned i=0;i<length;++i) {
            auto& a=layer[list[i]>>8];
            auto& b=layer[list[i]&255];
            if (a==from && b==255) { b=uint8_t(to); added=true; }
            if (b==from && a==255) { a=uint8_t(to); added=true; }
        }
        return added;
    };
    // RBC_fallsPipeFallPaint_01a's outlet consists of two disconnected
    // matching sheets. Their boundaries run along the flow as well as
    // across it. The 20 parallel long edges locate the three cross sections.
    const bool outlet=n==30 && tris==32 && borders==24;
    if (outlet) {
        Point axis{};
        unsigned best=0;
        auto delta=[&](unsigned i) { return xyz[edges[i]>>8]-xyz[edges[i]&255]; };
        for (unsigned i=0;i<unique;++i) {
            Point d=delta(i);
            d=d*(1.f/std::sqrt(d.squared()));
            unsigned similar=0;
            for (unsigned j=0;j<unique;++j) {
                const Point q=delta(j);
                const float f=q.dot(d);
                if (f*f>.999f*q.squared()) ++similar;
            }
            if (similar>best) { axis=d; best=similar; }
        }
        if (best<20) return false;
        float lo=axis.dot(xyz[0]),hi=lo;
        for (unsigned i=1;i<n;++i) {
            lo=std::min(lo,axis.dot(xyz[i]));
            hi=std::max(hi,axis.dot(xyz[i]));
        }
        if (!(hi-lo>1e-5f)) return false;
        unsigned counts[3]{};
        for (unsigned i=0;i<n;++i) {
            const float t=(axis.dot(xyz[i])-lo)/(hi-lo);
            layer[i]=t<.25f?0:t>.75f?2:1;
            ++counts[layer[i]];
        }
        for (unsigned size:counts) if (size!=10) return false;
    } else {
        while (expand(boundary,borders,0,0)) {}
    }
    for (unsigned j=0;;++j) {
        if (j==MaxRings) return false;
        Ring r{};
        unsigned count=0;
        for (unsigned i=0;i<n;++i) if (layer[i]==j) {
            r.center=r.center+xyz[i];
            for (int k=0;k<4;++k) r.tint[k]+=rgba[i][k];
            ++count;
        }
        if (count<3) break; // optional cap pole
        r.center=r.center*(1.f/count);
        for (float& c:r.tint) c/=255.f*count;
        for (unsigned i=0;i<n;++i) if (layer[i]==j)
            r.radius+=std::sqrt((xyz[i]-r.center).squared());
        r.radius/=count;
        if (!(r.radius>0 && std::isfinite(r.radius))) return false;
        out.rings[out.count++]=r;
        if (outlet ? j==2 : !expand(edges,unique,j,j+1)) break;
    }
    if (out.count<2) return false;
    out.simplify();
    return true;
}

struct Binding {
    unsigned index,color,start,vertices,triangles,first,pOffset,cOffset;
    uint64_t revision;
    bool operator==(const Binding&) const =default;
};
struct Cached {
    Binding binding;
    Curve path;
};
inline constexpr GUID geometryKey{0xa2f7b510,0xaa50,0x451d,{0x89,0x31,0x99,0x24,0x02,0x12,0x34,0x5c}};
inline bool geometry(IDirect3DDevice9* dev,int base,unsigned first,unsigned vertices,
                     unsigned start,unsigned triangles,Cached& cached) {
    if (vertices<6 || vertices>MaxVertices || !triangles || triangles>MaxTriangles ||
        int64_t(base)+first<0 || int64_t(base)+first>UINT32_MAX) return false;
    ComPtr<IDirect3DVertexBuffer9> position,color;
    ComPtr<IDirect3DIndexBuffer9> index;
    unsigned po,ps,co,cs;
    if (FAILED(dev->GetStreamSource(0,&position,&po,&ps)) || !position || ps!=12 ||
        FAILED(dev->GetStreamSource(2,&color,&co,&cs)) || !color || cs!=4 ||
        FAILED(dev->GetIndices(&index)) || !index) return false;
    skin::StreamRevision revision{};
    skin::resource_identity(position.Get(),&revision);
    const unsigned iid=skin::resource_identity(index.Get()),cid=skin::resource_identity(color.Get(),&revision);
    if (!iid || !cid) return false;
    const Binding key{iid,cid,start,vertices,triangles,first,po,co,revision.latest};
    DWORD bytes=sizeof(cached);
    if (revision.complete && base==0 &&
        SUCCEEDED(position->GetPrivateData(geometryKey,&cached,&bytes)) && bytes==sizeof(cached) &&
        cached.binding==key) return cached.path.count>=2;
    D3DVERTEXBUFFER_DESC pd{},cd{};
    D3DINDEXBUFFER_DESC id{};
    const uint64_t begin=int64_t(base)+first;
    if (FAILED(position->GetDesc(&pd)) || FAILED(color->GetDesc(&cd)) ||
        FAILED(index->GetDesc(&id)) || id.Format!=D3DFMT_INDEX16 ||
        ((pd.Usage|cd.Usage|id.Usage)&D3DUSAGE_DYNAMIC) ||
        po+(begin+vertices)*ps>pd.Size || co+(begin+vertices)*cs>cd.Size ||
        (uint64_t(start)+3*triangles)*2>id.Size) return false;
    Point xyz[MaxVertices];
    uint8_t rgba[MaxVertices][4];
    uint16_t idx[MaxTriangles*3];
    auto read=[](auto* buffer,unsigned offset,unsigned count,void* dst) {
        void* ptr=nullptr;
        if (FAILED(buffer->Lock(offset,count,&ptr,D3DLOCK_READONLY))) return false;
        if (ptr) std::memcpy(dst,ptr,count);
        return SUCCEEDED(buffer->Unlock()) && ptr!=nullptr;
    };
    if (!read(position.Get(),unsigned(po+begin*ps),vertices*ps,xyz) ||
        !read(color.Get(),unsigned(co+begin*cs),vertices*cs,rgba) ||
        !read(index.Get(),start*2,triangles*6,idx)) return false;
    for (unsigned i=0;i<triangles*3;++i) {
        if (idx[i]<first || idx[i]-first>=vertices) return false;
        idx[i]=uint16_t(idx[i]-first);
    }
    cached.binding=key;
    if (!curve(cached.path,xyz,rgba,vertices,idx,triangles)) cached.path.count=0;
    if (revision.complete && base==0) position->SetPrivateData(geometryKey,&cached,sizeof(cached),0);
    return cached.path.count>=2;
}

// Integrate the two scrolling masks in texture space. A single UV sample
// would move the intensity of the whole tube with every passing highlight.
struct Mask {
    float green[8]{},probability[8]{};
};
inline constexpr GUID maskKey{0x860196b8,0x10fb,0x4172,{0xa8,0x26,0xe2,0xa5,0x58,0x3f,0x35,0x01}};
inline bool distribution(Mask& m,const uint8_t* data,unsigned pitch,D3DFORMAT format,unsigned w,unsigned h) {
    const bool bc3=format==D3DFMT_DXT5;
    if (!data || !w || !h || w>512 || h>512 || (bc3 && ((w|h)&3)) ||
        pitch<w*4 || (!bc3 && format!=D3DFMT_A8R8G8B8 && format!=D3DFMT_X8R8G8B8 &&
                       format!=D3DFMT_A8B8G8R8 && format!=D3DFMT_X8B8G8R8)) return false;
    m={};
    auto add=[&](unsigned g) {
        m.green[g>>5]+=float(g);
        ++m.probability[g>>5];
    };
    if (bc3) {
        for (unsigned y=0;y<h;y+=4) for (unsigned x=0;x<w;x+=4) {
            const auto* c=data+(y/4)*pitch+4*x+8;
            auto green=[](const uint8_t* p) {
                const unsigned v=((p[0]+256*p[1])>>5)&63;
                return (v<<2)|(v>>4);
            };
            const auto a=green(c),b=green(c+2);
            const unsigned table[4]={a,b,(2*a+b)/3,(a+2*b)/3};
            for (unsigned j=0;j<4;++j) for (unsigned i=0;i<4;++i)
                add(table[(c[4+j]>>(2*i))&3]);
        }
    } else {
        for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x)
            add(data[y*pitch+x*4+1]);
    }
    for (unsigned i=0;i<8;++i) if (m.probability[i]) {
        m.green[i]/=255.f*m.probability[i];
        m.probability[i]/=float(w*h);
    }
    return true;
}
inline bool mask(IDirect3DDevice9* dev,unsigned stage,Mask& out) {
    ComPtr<IDirect3DBaseTexture9> bound;
    if (FAILED(dev->GetTexture(stage,&bound)) || !bound || bound->GetType()!=D3DRTYPE_TEXTURE)
        return false;
    auto* src=static_cast<IDirect3DTexture9*>(bound.Get());
    DWORD size=sizeof(out);
    if (SUCCEEDED(src->GetPrivateData(maskKey,&out,&size)) && size==sizeof(out)) return true;
    D3DSURFACE_DESC desc{};
    D3DLOCKED_RECT lr{};
    if (FAILED(src->GetLevelDesc(0,&desc)) || desc.Pool!=D3DPOOL_MANAGED ||
        desc.Width>512 || desc.Height>512 || (desc.Usage&D3DUSAGE_DYNAMIC) ||
        FAILED(src->LockRect(0,&lr,nullptr,D3DLOCK_READONLY))) return false;
    bool ok=lr.Pitch>0 && distribution(out,static_cast<const uint8_t*>(lr.pBits),lr.Pitch,
                                     desc.Format,desc.Width,desc.Height);
    if (FAILED(src->UnlockRect(0)) || !ok) return false;
    src->SetPrivateData(maskKey,&out,sizeof(out),0);
    return true;
}

struct Material {
    float k[7][4];
    Mask masks[2];
    bool shade(Light& l,const float* tint) const {
        // Same reveal and resolved color delta as paintTubeTransition.
        float coverage=0,weighted=0;
        for (int i=0;i<8;++i) for (int j=0;j<8;++j) {
            const float amount=masks[0].green[i]*masks[1].green[j];
            const float opacity=std::min(amount+k[2][0],1.f)*tint[3]*k[5][3];
            const float t=std::clamp((opacity*k[6][3]-k[4][0])*k[3][0],0.f,1.f);
            const float alpha=t*t*(3-2*t)*masks[0].probability[i]*masks[1].probability[j];
            coverage+=alpha;
            weighted+=amount*alpha;
        }
        if (!(coverage>.0001f)) return false;
        float peak=0;
        for (int i=0;i<3;++i) {
            const float c=(k[0][i]+k[1][i]*(weighted/coverage))*tint[i];
            if (!std::isfinite(c)) return false;
            l.rgb[i]=std::max(0.f,c);
            peak=std::max(peak,l.rgb[i]);
        }
        if (!(peak>.0001f)) return false;
        for (float& c:l.rgb) c/=peak;
        l.gain=std::min(peak,1.f)*std::min(coverage,1.f);
        return true;
    }
};

template<class Emit>
inline void emit_curve(const Curve& curve,const Material& mat,const float* world,Emit emit) {
    const float scale=std::sqrt(world[0]*world[0]+world[1]*world[1]+world[2]*world[2]);
    if (!(std::isfinite(scale) && scale>0)) return;
    auto transform=[&](Point p,float* dest) {
        for (unsigned i=0;i<3;++i) {
            dest[i]=p.x*world[i]+p.y*world[4+i]+p.z*world[8+i]+world[12+i];
            if (!std::isfinite(dest[i])) return false;
        }
        return true;
    };
    for (unsigned i=0;i+1<curve.count;++i) {
        const Ring& r=curve.rings[i];
        const Ring& s=curve.rings[i+1];
        if ((s.center-r.center).squared()<1e-10f) continue;
        float tint[4];
        for (unsigned j=0;j<4;++j) tint[j]=.5f*(r.tint[j]+s.tint[j]);
        Light light{};
        light.radius=scale*.5f*(r.radius+s.radius);
        if (std::isfinite(light.radius) && transform(r.center,light.a) &&
            transform(s.center,light.b) && mat.shade(light,tint)) emit(light);
    }
}
} // namespace detail

// Only for PS 1343d7cda9240f57 on Gamebryo's tube triangle lists.
template<class Emit>
inline void extract(IDirect3DDevice9* dev,const float* world,int base,unsigned first,unsigned vertices,
                    unsigned start,unsigned triangles,Emit emit) {
    detail::Material mat{};
    if (!world || !dev || FAILED(dev->GetPixelShaderConstantF(0,mat.k[0],7))) return;
    // c2..4 are scalar .x and c5..6 scalar .w. Other lanes can be stale.
    for (int row=2;row<7;++row)
        if (!std::isfinite(mat.k[row][row<5?0:3])) return;
    detail::Cached cached{};
    if (!detail::geometry(dev,base,first,vertices,start,triangles,cached) ||
        !detail::mask(dev,0,mat.masks[0]) || !detail::mask(dev,1,mat.masks[1])) return;
    detail::emit_curve(cached.path,mat,world,emit);
}
} // namespace em2dx::tube
