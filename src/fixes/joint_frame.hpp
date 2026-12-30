#pragma once
#include <cmath>

namespace em2dx::skin {
// The vertex shader normalizes each corner before interpolation. An average
// normal can pass a winding check while one corner points into the panel.
// Limit the angle across compressed rings, then keep each corrected corner
// on the visible side of the incident triangles.
template<class Math,int Copies,int Faces,class Node,class Face,class Active>
void orientJoint(float* stream,const Node* nodes,const unsigned short (&source)[Copies],
                 const unsigned short (&weld)[Copies],const Face (&faces)[Faces],Active active) {
    using V=typename Math::Point;
    using U=unsigned short;
    struct Sample { V pos,n; bool move,changed; };
    Sample samples[Copies];
    U index[Math::count];
    for (int i=0;i<Copies;++i) {
        const auto& node=nodes[weld[i]];
        const U k=source[i];
        // Level 2 is the exterior edge of the hem. Keep each hard-edge
        // copy separate. The smooth panel and socket are welded across UVs.
        int mode=active(node);
        U parent=mode==2?k:node.source;
        if (k!=parent) {index[k]=index[parent];continue;}
        auto* v=stream+k*14;
        index[k]=static_cast<U>(i);
        samples[i]={{v[0],v[1],v[2]},Math::unit({v[3],v[4],v[5]}),mode!=0,false};
    }
    struct Incident { U idx[3]; V n; };
    Incident surface[Faces];
    int count=0;
    for (auto& face:faces) {
        U i=index[face.v[0]],j=index[face.v[1]],k=index[face.v[2]];
        auto& a=samples[i];
        auto& b=samples[j];
        auto& c=samples[k];
        if (!(a.move || b.move || c.move)) continue;
        V n=Math::cross(b.pos-a.pos,c.pos-a.pos);
        if (Math::squared(n)>1.e-14f) surface[count++]={{i,j,k},Math::unit(n)};
    }
    constexpr float faceLimit=.14f,edgeLimit=.25f;
    for (int step=0;step<4;++step) {
        bool changed=false;
        for (int i=0;i<count;++i) {
            const auto& f=surface[i];
            for (int k=0;k<3;++k) {
                auto& a=samples[f.idx[k]];
                if (!a.move) continue;
                auto& b=samples[f.idx[(k+1)%3]];
                float c=Math::dot(a.n,b.n);
                if (b.move && c<edgeLimit-.0001f && c>-.9999f) {
                    // Rotate both sides equally toward the angular bisector.
                    float mix=.5f*(1-std::sqrt((1+c)*(1-edgeLimit)/((1-c)*(1+edgeLimit))));
                    V diff=(b.n-a.n)*mix;
                    a.n=Math::unit(a.n+diff);
                    b.n=Math::unit(b.n-diff);
                    a.changed=b.changed=changed=true;
                }
                c=Math::dot(a.n,f.n);
                if (c<faceLimit-.0001f && c>-.9999f) {
                    float t=faceLimit*std::sqrt((1-c*c)/(1-faceLimit*faceLimit))-c;
                    a.n=Math::unit(a.n+f.n*t);
                    a.changed=changed=true;
                }
            }
        }
        if (!changed) break;
    }
    // During a tight spin, the faces can be nearly opposed. The requested
    // margin may not fit. Find the smallest spherical cap containing the
    // incident normals when a corner is still on the wrong side.
    for (int i=0;i<count;++i) for (U k:surface[i].idx) {
        auto& a=samples[k];
        if (!a.move || Math::dot(a.n,surface[i].n)>.002f) continue;
        V normals[16];
        int used=0;
        for (int j=0;j<count;++j) {
            auto f=surface[j].idx;
            if (used<16 && (k==f[0] || k==f[1] || k==f[2])) normals[used++]=surface[j].n;
        }
        float best=-1;
        auto consider=[&](V n) {
            if (Math::squared(n)<1.e-12f) return;
            n=Math::unit(n);
            float margin=1;
            for (int j=0;j<used;++j) margin=(std::min)(margin,Math::dot(n,normals[j]));
            if (margin>best) {best=margin;a.n=n;a.changed=true;}
        };
        consider(a.n);
        for (int j=0;j<used;++j) for (int l=0;l<j;++l) {
            consider(normals[j]+normals[l]);
            for (int h=0;h<l;++h) {
                V axis=Math::cross(normals[j]-normals[l],normals[h]-normals[l]);
                consider(axis);consider(axis*(-1));
            }
        }
    }
    // If a pinched vertex had to spend its margin on a tight fan, give
    // any remaining excessive turn to the less constrained endpoint.
    for (int i=0;i<count;++i) for (int k=0;k<3;++k) {
        const auto* ids=surface[i].idx;
        U v=ids[k];
        auto& a=samples[v];
        auto& b=samples[ids[(k+1)%3]];
        if (!(a.move && b.move)) continue;
        float c=Math::dot(a.n,b.n);
        if (c>=.08f || c<=-.9999f) continue;
        float amount=.08f*std::sqrt((1-c*c)/(1-.08f*.08f))-c;
        for (int j=0;j<count;++j) {
            auto& f=surface[j];
            if (v!=f.idx[0] && v!=f.idx[1] && v!=f.idx[2]) continue;
            float z=Math::dot(b.n,f.n);
            if (z<0) amount=(std::min)(amount,(Math::dot(a.n,f.n)-.005f)/-z);
        }
        if (amount>0) {a.n=Math::unit(a.n+b.n*amount);a.changed=true;}
    }
    for (auto k:source) {
        const auto& p=samples[index[k]];
        if (!p.changed) continue;
        auto* v=stream+14*k;
        Math::transport(v,Math::unit({v[3],v[4],v[5]}),p.n);
    }
}
}
