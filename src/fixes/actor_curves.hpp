#pragma once
#include <algorithm>
#ifdef EM2DX_CURVE_PROFILE
#include <chrono>
#endif
#include <cmath>
#include <bit>
#include <emmintrin.h>
#include <cstdint>
#include <cstring>
#include <span>
#include <type_traits>
#include <vector>

namespace em2dx::scene::curves {
struct Vertex { float f[14]; };
static_assert(sizeof(Vertex)==56);
struct Vec {
    double x,y,z;
    Vec operator+(Vec v) const {return {x+v.x,y+v.y,z+v.z};}
    Vec operator-(Vec v) const {return {x-v.x,y-v.y,z-v.z};}
    Vec operator*(double s) const {return {x*s,y*s,z*s};}
    Vec cross(Vec v) const {return {y*v.z-z*v.y,z*v.x-x*v.z,x*v.y-y*v.x};}
    double dot(Vec v) const {return x*v.x+y*v.y+z*v.z;}
    void store(float* p) const {p[0]=float(x);p[1]=float(y);p[2]=float(z);}
};
inline Vec load(const float* p) {return {p[0],p[1],p[2]};}

// One cache per indexed skin. Only connectivity survives pose changes.
// The returned arrays are valid until the next build on this object.
struct StaticVertex { float f[18]; };
static_assert(sizeof(StaticVertex)==72);
template<bool Static>
class CurveMesh {
    using Vertex=std::conditional_t<Static,StaticVertex,em2dx::scene::curves::Vertex>;
    using Id=uint32_t;
    struct Pair { Id first,second,i,j,k,l; };
    std::vector<Id> source,mid;
    std::vector<Vec> normals;
    std::vector<Pair> pairs;
    Id count=0;
    static Id next(Id i) {return i%3==2?i-2:i+1;}
    static bool equal(const Vertex& a,const Vertex& b) {
        return a.f[0]==b.f[0] && a.f[1]==b.f[1] && a.f[2]==b.f[2] && (Static || a.f[9]==b.f[9]);
    }
    std::vector<Id> group,prior,table;
    struct Edge {Id next,other,first,second;};
    std::vector<Edge> edges;
    static constexpr Id none=~Id(0);

    // Rebuild the equivalence classes each pose. Skinning can move two
    // copies onto the same point even when the index data never changes.
    bool classify(std::span<const Vertex> v) {
        const Id cap=std::bit_ceil(Id(v.size()*2));
        table.assign(cap,none);
        group.resize(v.size());
        for (Id i=0;i<v.size();++i) {
            const auto& f=v[i].f;
            auto bits=[](float x){return x==0.f?0u:std::bit_cast<Id>(x);};
            Id h=bits(f[0])*0x9e3779b9u+bits(f[1])*0x85ebca6bu+bits(f[2])*0xc2b2ae35u+(Static?0u:bits(f[9]));
            h=(h^(h>>16))&(cap-1);
            while (table[h]!=none && !equal(v[table[h]],v[i])) h=(h+1)&(cap-1);
            if (table[h]==none) table[h]=i;
            group[i]=table[h];
        }
        return group!=prior;
    }
    void prepare(std::span<const Vertex> v,std::span<const Id> ib) {
        // Most vertices have very few neighbors. Bucket by the canonical
        // first endpoint and retain only edges with exactly two faces.
        table.assign(v.size(),none);
        edges.clear();
        edges.reserve(ib.size());
        for (Id i=0;i<ib.size();++i) {
            Id a=group[ib[i]],b=group[ib[next(i)]];
            if (a==b) continue;
            if (a>b) std::swap(a,b);
            Id e=table[a];
            while (e!=none && edges[e].other!=b) e=edges[e].next;
            if (e==none) {
                Id slot=Id(edges.size());
                edges.push_back({table[a],b,i,none});
                table[a]=slot;
            } else {
                auto& hit=edges[e];
                if (hit.second!=none) hit.first=none;
                hit.second=i;
            }
        }
        pairs.clear();
        for (const auto& edge:edges) {
            const Id a=edge.first,b=edge.second;
            if (a!=none && b!=none && group[ib[a]]==group[ib[next(b)]]) pairs.push_back({a,b,ib[a],ib[next(a)],ib[next(b)],ib[b]});
        }
        prior=group;
        source.assign(ib.begin(),ib.end());
        count=Id(v.size());
    }
public:
    std::vector<Vertex> vertices;
    std::vector<Id> indices;
#ifdef EM2DX_CURVE_PROFILE
    unsigned frames=0;
    double prepareMs=0,edgeMs=0,indexMs=0;
#endif
    unsigned rebuilds=0;
    bool build(std::span<const Vertex> v,std::span<const Id> ib,const float* clip,
               double width,double height,double gain) {
#ifdef EM2DX_CURVE_PROFILE
        using Clock=std::chrono::steady_clock;
        const auto t0=Clock::now();
#endif
        vertices.clear(); indices.clear();
        if (v.empty() || v.size()>65536 || ib.empty() || ib.size()>393216 || ib.size()%3 ||
            !clip || !(width>0 && height>0 && gain>0 && gain<=1)) return false;
        for (int i=0;i<16;++i) if (!std::isfinite(clip[i])) return false;
        normals.resize(v.size());
        for (Id i=0;i<v.size();++i) {
            const auto& f=v[i].f;
            // Reject non-finite values and magnitudes that could overflow pairwise sums.
            for (float x:f) if ((std::bit_cast<Id>(x)&0x7f800000u)>=0x7f000000u) return false;
            if constexpr (Static) {
                if (std::abs(f[17])!=1.f) return false;
            } else if (f[13]!=2) return false;
            Vec n=load(f+3);
            double length2=n.dot(n);
            if (!(length2>1e-12)) return false;
            normals[i]=n*(1/std::sqrt(length2));
        }
        if (classify(v) || count!=v.size() || source.size()!=ib.size() || std::memcmp(ib.data(),source.data(),ib.size_bytes())) {
            for (Id i:ib) if (i>=v.size()) return false;
            prepare(v,ib);
            ++rebuilds;
        }
#ifdef EM2DX_CURVE_PROFILE
        const auto t1=Clock::now();
#endif
        mid.assign(ib.size(),0);
        // Overwrite the active prefix. Avoid reallocation checks on both
        // charts of each midpoint and keep the input's vertex numbering.
        vertices.reserve(v.size()+pairs.size()*2);
        vertices.assign(v.begin(),v.end());
        auto add=[&](Id i,Id j,const Vec& p) {
            auto& m=vertices.emplace_back();
            const __m128 half=_mm_set1_ps(.5f);
            auto average=[&](int k) {
                _mm_storeu_ps(m.f+k,_mm_mul_ps(half,_mm_add_ps(_mm_loadu_ps(v[i].f+k),_mm_loadu_ps(v[j].f+k))));
            };
            average(6);average(10);
            p.store(m.f);
            Vec n=normals[i]+normals[j];
            if constexpr (Static) {
                average(14);
                n=n*(1/std::sqrt(n.dot(n)));
                Vec tangent=load(m.f+14);
                tangent=tangent-n*tangent.dot(n);
                (tangent*(1/std::sqrt(tangent.dot(tangent)))).store(m.f+14);
            }
            n.store(m.f+3);
            return Id(vertices.size()-1);
        };
        const __m128d cx=_mm_cvtps_pd(_mm_loadu_ps(clip));
        const __m128d cy=_mm_cvtps_pd(_mm_loadu_ps(clip+4));
        const __m128d cz=_mm_cvtps_pd(_mm_loadu_ps(clip+8));
        const __m128d ct=_mm_cvtps_pd(_mm_loadu_ps(clip+12));
        const __m128d pixels=_mm_set_pd(height*.5,width*.5);
        auto depth=[&](const Vec& p){return p.x*clip[3]+p.y*clip[7]+p.z*clip[11]+clip[15];};
        auto xy=[&](const Vec& p,double w) {
            auto q=_mm_add_pd(_mm_mul_pd(cx,_mm_set1_pd(p.x)),_mm_mul_pd(cy,_mm_set1_pd(p.y)));
            q=_mm_add_pd(q,_mm_mul_pd(cz,_mm_set1_pd(p.z)));
            return _mm_div_pd(_mm_add_pd(q,ct),_mm_set1_pd(w));
        };
        for (const auto& [s,t,i,j,k,l]:pairs) {
            if constexpr (Static) {
                // UV charts may be mirrored across a shared edge. Preserve
                // their independent signs and reject a fold within a chart.
                auto valid=[&](Id u,Id w) {
                    const Vec n=normals[u]+normals[w];
                    const Vec t=load(v[u].f+14)+load(v[w].f+14);
                    return v[u].f[17]==v[w].f[17] &&
                        n.dot(n)*t.dot(t)-n.dot(t)*n.dot(t)>1e-6;
                };
                if (!valid(i,j) || !valid(k,l)) continue;
            } else if (v[i].f[9]!=v[j].f[9] || v[i].f[12]!=v[j].f[12] || v[k].f[12]!=v[l].f[12]) continue;
            const Vec a=normals[i],b=normals[j];
            if (a.dot(b)<=.60 || (i!=k && a.dot(normals[k])<=.9999) || (j!=l && b.dot(normals[l])<=.9999)) continue;
            const Vec x=load(v[i].f),y=load(v[j].f),edge=y-x;
            const Vec delta=(b*edge.dot(b)-a*edge.dot(a))*(gain*.125);
            if (delta.dot(delta)>=.01*edge.dot(edge)) continue;
            const Vec center=(x+y)*.5,target=center+delta;
            // Static surfaces keep one immutable shape across the color,
            // depth and stencil cameras. Leave flat edges untouched.
            if constexpr (Static) {
                if (delta.dot(delta)<1e-6*edge.dot(edge)) continue;
                mid[s]=add(i,j,target);
                mid[t]=(i==k && j==l)?mid[s]:add(k,l,target);
                continue;
            }
            const double w=depth(center),w2=depth(target);
            if (w<=.001 || w2<=.001) continue;
            auto d=_mm_mul_pd(_mm_sub_pd(xy(target,w2),xy(center,w)),pixels);
            auto d2=_mm_mul_pd(d,d);
            const double length2=_mm_cvtsd_f64(_mm_add_sd(d2,_mm_unpackhi_pd(d2,d2)));
            if (!(length2>.075*.075)) continue;
            // Most visible curves are inside the full-strength interval.
            Vec p=target;
            if (length2<.225*.225) p=center+delta*((std::sqrt(length2)-.075)/.15);
            else if (length2>9.) p=center+delta*(3./std::sqrt(length2));
            mid[s]=add(i,j,p);
            mid[t]=(i==k && j==l)?mid[s]:add(k,l,p);
        }
#ifdef EM2DX_CURVE_PROFILE
        const auto t2=Clock::now();
#endif
        indices.resize(ib.size()*4);
        Id* dst=indices.data();
        auto emit=[&](Id a,Id b,Id c){*dst++=a;*dst++=b;*dst++=c;};
        for (Id i=0;i<ib.size();i+=3) {
            const Id a=ib[i],b=ib[i+1],c=ib[i+2];
            const Id ab=mid[i],bc=mid[i+1],ca=mid[i+2];
            const auto first=dst;
            switch (unsigned(ab!=0)+2*unsigned(bc!=0)+4*unsigned(ca!=0)) {
            case 0: emit(a,b,c); break;
            case 1: emit(a,ab,c);emit(ab,b,c); break;
            case 2: emit(b,bc,a);emit(bc,c,a); break;
            case 3: emit(a,ab,c);emit(ab,b,bc);emit(ab,bc,c); break;
            case 4: emit(c,ca,b);emit(ca,a,b); break;
            case 5: emit(c,ca,b);emit(ca,a,ab);emit(ca,ab,b); break;
            case 6: emit(b,bc,a);emit(bc,c,ca);emit(bc,ca,a); break;
            case 7: emit(a,ab,ca);emit(ab,b,bc);emit(ca,bc,c);emit(ab,bc,ca); break;
            }
            if constexpr (Static) {
                // Narrow triangles may fold even for a small edge offset.
                // Reject the entire refinement so adjacent faces never split alone.
                if (dst-first==3) continue;
                auto area=[&](Id x,Id y,Id z) {
                    Vec p=load(vertices[x].f);
                    return (load(vertices[y].f)-p).cross(load(vertices[z].f)-p);
                };
                const Vec parent=area(a,b,c);
                for (auto tri=first;tri<dst;tri+=3) {
                    if (!(area(tri[0],tri[1],tri[2]).dot(parent)>.01*parent.dot(parent))) {
                        indices.clear();
                        vertices.clear();
                        return false;
                    }
                }
            }
        }
        indices.resize(dst-indices.data());
#ifdef EM2DX_CURVE_PROFILE
        const auto t3=Clock::now();
        if (++frames>1) {
            prepareMs+=std::chrono::duration<double,std::milli>(t1-t0).count();
            edgeMs+=std::chrono::duration<double,std::milli>(t2-t1).count();
            indexMs+=std::chrono::duration<double,std::milli>(t3-t2).count();
        }
#endif
        return true;
    }
};
using Mesh=CurveMesh<false>;
using StaticMesh=CurveMesh<true>;
}
