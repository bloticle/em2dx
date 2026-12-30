#pragma once
#include "live_renderer.hpp"
#include <algorithm>
#include <numeric>
#include <unordered_map>
#include <vector>

namespace em2dx::render64 {
struct StaticSpan { unsigned first,count; };

inline unsigned static_index(const uint8_t* ib,unsigned k,bool wide) {
    unsigned index=0;
    if (wide) memcpy(&index,ib+size_t(k)*4,4);
    else memcpy(&index,ib+size_t(k)*2,2);
    return index;
}

// The captured binding may describe a shared vertex pool even when the
// entire index buffer only addresses one small contiguous region in it.
inline StaticSpan static_span(const uint8_t* ib,unsigned count,bool wide,unsigned vertices) {
    if (!count || count>=2ull*vertices) return {0,vertices};
    unsigned low=vertices,high=0;
    for (unsigned k=0;k<count;++k) {
        unsigned index=static_index(ib,k,wide);
        low=(std::min)(low,index);
        high=(std::max)(high,index);
    }
    if (high>=vertices) return {0,vertices};
    return {low,high-low+1};
}

// For complete immutable static streams only. Match exact positions on both
// ends of a manifold edge, never just a point. Only merge unambiguous pairs.
// Read from the CPU stream, never from the write-combined upload heap.
inline unsigned soften_static_seams(const uint8_t* src,unsigned vertices,const uint8_t* ib,
                                    unsigned count,bool wide,std::vector<NormalPatch>& out,unsigned first=0) {
    using namespace DirectX;
    using V=XMFLOAT3;
    constexpr unsigned stride=72;
    if (count<6 || count%3 || count>0x1000000 || vertices<4 || vertices>0x400000) return 0;
    auto get=[&](unsigned i,unsigned off=0) {
        V p;
        memcpy(&p,src+size_t(i)*stride+off,12);
        return p;
    };
    auto index=[&](unsigned i) { return static_index(ib,i,wide)-first; };
    auto equal=[](V a,V b){return a.x==b.x && a.y==b.y && a.z==b.z;};
    unsigned capacity=8;
    while (capacity<vertices*2u) capacity*=2;
    std::vector<unsigned> slots(capacity),id(vertices);
    constexpr unsigned conflict=~0u;
    // Most duplicate positions belong to sharp corners or perfectly
    // smooth UV splits. Reject those before constructing any edge table.
    auto normal=[&](unsigned i){ V n=get(i,12);return XMVector3Normalize(XMLoadFloat3(&n)); };
    auto aligned=[](XMVECTOR a,XMVECTOR b){return XMVectorGetX(XMVector3Dot(a,b));};
    std::vector<unsigned> prev(vertices);
    std::vector<unsigned char> split(vertices);
    bool any=false;
    for (unsigned i=0;i<vertices;++i) {
        V p=get(i);
        auto bits=[](float f){ unsigned u; memcpy(&u,&f,4); return f==0?0u:u; };
        unsigned h=(bits(p.x)*16777619u+bits(p.y))*16777619u+bits(p.z);
        h^=h>>16; h*=0x7feb352du; h^=h>>15;
        unsigned j=h&(capacity-1);
        while (slots[j] && !equal(get(slots[j]-1),p)) j=(j+1)&(capacity-1);
        prev[i]=slots[j];
        id[i]=prev[i]?id[prev[i]-1]:i;
        slots[j]=i+1;
        if (prev[i] && !split[id[i]]) {
            auto n=normal(i);
            unsigned steps=0;
            for (unsigned k=prev[i];k;k=prev[k-1]) {
                float d=aligned(n,normal(k-1));
                if ((d>.819152f && d<.996195f) || ++steps>=12) {
                    split[id[i]]=1;
                    any=true;
                    break;
                }
            }
        }
    }
    if (!any) return 0;
    // Reuse position buckets for edges. A dense list avoids one node
    // allocation per candidate and keeps the traversal in insertion order.
    struct Pair { unsigned lo,hi,first,second,link; };
    std::vector<Pair> edges;
    std::fill(slots.begin(),slots.end(),0u);
    auto next=[](unsigned k){return k%3==2?k-2:k+1;};
    for (unsigned k=0;k<count;++k) {
        unsigned a=index(k),b=index(next(k));
        if (a>=vertices || b>=vertices) return 0;
        if (!(split[id[a]] || split[id[b]]) || id[a]==id[b]) continue;
        unsigned lo=(std::min)(id[a],id[b]),hi=(std::max)(id[a],id[b]);
        auto& head=slots[(lo*0x9e3779b1u+hi*0x7feb352du)&(capacity-1)];
        unsigned link=head;
        while (link && (edges[link-1].lo!=lo || edges[link-1].hi!=hi))
            link=edges[link-1].link;
        if (!link) {
            edges.push_back({lo,hi,k,conflict,head});
            head=unsigned(edges.size());
        } else {
            auto& pair=edges[link-1];
            if (pair.second==conflict) pair.second=k;
            else pair.first=conflict;
        }
    }
    auto& partner=prev;
    std::fill(partner.begin(),partner.end(),0u);
    auto offer=[&](unsigned i,unsigned j) {
        if (i==j) return;
        partner[i]=(!partner[i] || partner[i]==j+1)?j+1:conflict;
    };
    auto point=[&](unsigned i){ V p=get(i);return XMLoadFloat3(&p); };
    for (const auto& entry:edges) {
        unsigned i=entry.first,j=entry.second;
        if (i==conflict || j==conflict) continue;
        unsigned a=index(i),b=index(next(i)),c=index(next(j)),d=index(j);
        if ((a==c && b==d) || id[a]!=id[c] || id[b]!=id[d]) continue;
        // Limit the dihedral angle to 25 degrees and the shading break
        // to 35. Skip near-identical frames and authored sharp boundaries.
        float gap=(std::min)(aligned(normal(a),normal(c)),aligned(normal(b),normal(d)));
        if (!(gap>.819152f && gap<.996195f)) continue;
        auto p=point(a),edge=point(b)-p;
        auto left=XMVector3Normalize(XMVector3Cross(edge,point(index(next(next(i))))-p));
        auto right=XMVector3Normalize(XMVector3Cross(point(index(next(next(j))))-p,edge));
        if (!(aligned(left,right)>.906308f)) continue;
        offer(a,c);offer(c,a);offer(b,d);offer(d,b);
    }
    // Emit in vertex order so upload can splice corrections into a single
    // forward copy, with no second pass over the write-combined buffer.
    for (unsigned i=0;i<vertices;++i) {
        unsigned j=partner[i]-1;
        if (j>=vertices || partner[j]!=i+1) continue;
        V n;
        XMStoreFloat3(&n,XMVector3Normalize(normal(i)+normal(j)));
        out.push_back({i+first,n});
    }
    return unsigned(out.size());
}

inline void copy_static_stream(uint8_t* dst,const uint8_t* src,size_t bytes,
                               std::span<const NormalPatch> patches,
                               std::span<const uint32_t> duplicates={},unsigned first=0) {
    constexpr size_t stride=72;
    size_t cursor=0;
    for (const auto& patch:patches) {
        const size_t offset=(patch.vertex-first)*stride+12;
        memcpy(dst+cursor,src+cursor,offset-cursor);
        memcpy(dst+offset,&patch.normal,12);
        cursor=offset+12;
    }
    memcpy(dst+cursor,src+cursor,bytes-cursor);
    // Secondary UV splits can repeat any source vertex in any order.
    for (auto id:duplicates) {
        auto it=std::lower_bound(patches.begin(),patches.end(),id,
            [](const NormalPatch& patch,unsigned key){return patch.vertex<key;});
        auto* row=src+size_t(id)*stride;
        memcpy(dst+bytes,row,stride);
        if (it!=patches.end() && it->vertex==id) memcpy(dst+bytes+12,&it->normal,12);
        bytes+=stride;
    }
}

// Join shading only across matching, oppositely directed mesh edges.
// Vertex indices, UV islands, pigments, and silhouette stay untouched.
inline unsigned repair_normals(std::span<LiveVertex> vertices,const uint8_t* indices,
                               unsigned count,bool wide,bool smooth,int base=0) {
    using namespace DirectX;
    using V=XMFLOAT3;
    struct Hash {
        size_t operator()(const V& p) const {
            std::hash<float> h;
            return (h(p.x)*16777619u+h(p.y))*16777619u+h(p.z);
        }
    };
    struct Equal {
        bool operator()(const V& a,const V& b) const {return a.x==b.x && a.y==b.y && a.z==b.z;}
    };
    // Outside the referenced interval, the accumulator is necessarily
    // empty. Keep valid normals and apply the same isolated-point default
    // without allocating edge and normal tables for the unused pool.
    if (base==0 && vertices.size()<=0x400000 && count<vertices.size()) {
        auto range=static_span(indices,count,wide,unsigned(vertices.size()));
        if (range.count<vertices.size()) {
            auto fill=[](std::span<LiveVertex> unused) {
                for (auto& v:unused)
                    if (!v.nrm.x && !v.nrm.y && !v.nrm.z) v.nrm={0,1,0};
            };
            fill(vertices.first(range.first));
            fill(vertices.subspan(range.first+range.count));
            vertices=vertices.subspan(range.first,range.count);
            base=-int(range.first);
        }
    }
    std::vector<unsigned> parent(vertices.size()),pos(vertices.size());
    std::iota(parent.begin(),parent.end(),0u);
    std::vector<V> sum(vertices.size(),V{0,0,0});
    std::vector<float> weights(vertices.size());
    auto root=[&](unsigned a){
        while (a!=parent[a]) {parent[a]=parent[parent[a]]; a=parent[a];}
        return a;
    };
    std::unordered_map<V,unsigned,Hash,Equal> ids;
    if (smooth) {
        // Cutaway draws can reference a tiny part of a shared mesh.
        // Only referenced positions can contribute an edge to a join.
        ids.reserve((std::min)(vertices.size(),size_t(count)));
        unsigned used=0;
        if (count<vertices.size()) {
            for (unsigned k=0;k<count;++k) {
                unsigned i=static_index(indices,k,wide)+base;
                if (i>=vertices.size() || pos[i]) continue;
                pos[i]=ids.try_emplace(vertices[i].pos,i+1).first->second;
                ++used;
            }
        } else {
            for(unsigned i=0;i<vertices.size();++i)
                pos[i]=ids.try_emplace(vertices[i].pos,i).first->second;
            used=unsigned(vertices.size());
        }
        if (ids.size()==used) smooth=false;
    }
    struct Edge {unsigned a,b; V face;};
    std::unordered_map<uint64_t,Edge> edges;
    if (smooth) edges.reserve(count/2);
    auto join=[&](unsigned a,unsigned b){
        if (a==b) return;
        auto na=XMLoadFloat3(&vertices[a].nrm),nb=XMLoadFloat3(&vertices[b].nrm);
        if (XMVectorGetX(XMVector3LengthSq(na))>0 && XMVectorGetX(XMVector3LengthSq(nb))>0 &&
            XMVectorGetX(XMVector3Dot(na,nb))<.69f) return;
        parent[root(a)]=root(b);
    };
    for(unsigned i=0;i+2<count;i+=3) {
        unsigned tri[3]{};
        for(unsigned k=0;k<3;k++) {
            tri[k]=static_index(indices,i+k,wide)+base;
        }
        if (tri[0]>=vertices.size() || tri[1]>=vertices.size() || tri[2]>=vertices.size()) continue;
        auto p=XMLoadFloat3(&vertices[tri[0]].pos);
        auto q=XMLoadFloat3(&vertices[tri[1]].pos);
        auto r=XMLoadFloat3(&vertices[tri[2]].pos);
        auto area=XMVector3Cross(q-p,r-p);
        float size=XMVectorGetX(XMVector3Length(area));
        if (!(size>1e-12f) || !std::isfinite(size)) continue;
        auto face=area/size;
        for(unsigned k=0;k<3;k++) {
            unsigned a=tri[k],b=tri[(k+1)%3],c=tri[(k+2)%3];
            auto point=XMLoadFloat3(&vertices[a].pos);
            float angle=atan2f(size,XMVectorGetX(XMVector3Dot(XMLoadFloat3(&vertices[b].pos)-point,
                                                             XMLoadFloat3(&vertices[c].pos)-point)));
            weights[a]+=angle;
            XMStoreFloat3(&sum[a],XMLoadFloat3(&sum[a])+face*angle);
            if (!smooth) continue;
            auto key=(uint64_t((std::min)(pos[a],pos[b]))<<32)|(std::max)(pos[a],pos[b]);
            auto [it,newEdge]=edges.try_emplace(key);
            auto& edge=it->second;
            if (newEdge) {edge.a=a;edge.b=b;XMStoreFloat3(&edge.face,face);}
            else if (pos[edge.b]==pos[a] && XMVectorGetX(XMVector3Dot(face,XMLoadFloat3(&edge.face)))>=.69f) {
                join(edge.a,b);join(edge.b,a);
            }
        }
    }
    std::vector<V> result(vertices.size(),V{0,0,0});
    for(unsigned i=0;i<vertices.size();++i) {
        auto n=XMLoadFloat3(&vertices[i].nrm);
        auto& dst=result[root(i)];
        auto contribution=XMVectorGetX(XMVector3LengthSq(n))>0?n*weights[i]:XMLoadFloat3(&sum[i]);
        XMStoreFloat3(&dst,XMLoadFloat3(&dst)+contribution);
    }
    unsigned changed=0;
    for(unsigned i=0;i<vertices.size();++i) {
        auto n=XMLoadFloat3(&result[root(i)]);
        auto& out=vertices[i].nrm;
        if (out.x || out.y || out.z) continue; // Keep authored normals.
        if (XMVectorGetX(XMVector3LengthSq(n))>1e-12f) {
            n=XMVector3Normalize(n);
            if (XMVectorGetX(XMVector3Dot(n,XMLoadFloat3(&out)))<.99999f) {
                XMStoreFloat3(&out,n); ++changed;
            }
        } else if (!out.x && !out.y && !out.z) out={0,1,0};
    }
    return changed;
}
}
