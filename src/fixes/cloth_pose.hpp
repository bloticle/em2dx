#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include "shoulder_pose.hpp"
#include "joint_frame.hpp"

namespace em2dx::skin {
// A position-only solve shared by the prepass and the color upload. The
// animated normal/tangent stream is not always available at depth time.
struct ClothPose {
    static constexpr unsigned count=5169, indices=8448*3;
    struct Point {
        float x,y,z;
        Point operator+(Point b) const {return {x+b.x,y+b.y,z+b.z};}
        Point operator-(Point b) const {return {x-b.x,y-b.y,z-b.z};}
        Point operator*(float s) const {return {x*s,y*s,z*s};}
        void operator+=(Point b) {*this=*this+b;}
    };
    static float dot(Point a,Point b){return a.x*b.x+a.y*b.y+a.z*b.z;}
    static Point cross(Point a,Point b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
    static float squared(Point a){return dot(a,a);}
    static float length(Point a){return std::sqrt(squared(a));}
    static Point unit(Point a){return a*(1.f/(std::max)(length(a),1.e-8f));}
    static float sat(float a){return std::clamp(a,0.f,1.f);}
    static float positive(float a){return (std::max)(a,0.f);}
    static Point rotate(Point from,Point to,Point v){
        Point axis=cross(from,to);
        return v+cross(axis,v)+cross(axis,cross(axis,v))*(1.f/(std::max)(1.f+dot(from,to),.001f));
    }

    // The two shell charts and two linings contain 419 render vertices.
    // Join coincident points for the solve only. Keep separate UVs and the
    // hard edges of the rolled hem in the render stream.
    static constexpr int points=344, copies=419, faces=664;
    struct Face {unsigned short v[3];};
    struct Node {
        unsigned short source,degree,link[14];
        unsigned char distance[2],row;
        bool connect(unsigned short k) {
            if (std::find(link,link+degree,k)!=link+degree) return true;
            if (degree==14) return false;
            link[degree++]=k;
            return true;
        }
    };
    struct Edge {unsigned short a,b;};
    struct Leg {
        unsigned short ring[14][13],rim[14],cap;
        Edge opening[14];
    };
    Face panel[faces]{};
    unsigned short source[copies]{},weld[copies]{};
    Node nodes[points]{};
    Leg leg[2]{};
    Edge belt[22]{};
    bool bound{},mapped{};
    ShoulderPose<ClothPose> shoulder;

    template<class Index>
    bool bind(const Index* ib,unsigned size) {
        bound=mapped=fittedPose=false;
        if (!ib || size!=indices) return false;
        uint32_t signature=2166136261u;
        for (unsigned i=0;i<size;++i) {
            if (ib[i]>=count) return false;
            signature=(signature^ib[i])*16777619u;
        }
        if (signature!=0x05b2f37fu) return false;
        // Grow only from the verified panel, lining and thigh seeds.
        unsigned char group[count]{};
        group[4264]=group[3292]=group[4450]=group[3481]=1;
        for (int i=0;i<12;++i) group[2477+i]=group[3048+i]=2;
        group[2502]=group[3072]=2;
        group[3482]=group[4490]=group[3192]=group[4161]=32;
        for (int step=0;step<20;++step) {
            unsigned char next[count];
            memcpy(next,group,count);
            for (unsigned i=0;i<size;i+=3) {
                unsigned char label=0;
                for (int j=0;j<3;++j) label=(std::max)(label,group[ib[i+j]]);
                if (!label) continue;
                for (int j=0;j<3;++j) if (!group[ib[i+j]])
                    next[ib[i+j]]=(label==1 || label==32)?label:label+1;
            }
            if (!memcmp(next,group,count)) break;
            memcpy(group,next,count);
        }
        int n=0,totals[2][14]{};
        for (int i=0;i<int(count);++i) {
            if (group[i]==1) {
                if (n==copies) return false;
                source[n++]=static_cast<unsigned short>(i);
            } else if (group[i]>=2 && group[i]<32) {
                int s=i>=2904,r=group[i]-2;
                if (r>=14 || totals[s][r]>=13) return false;
                leg[s].ring[r][totals[s][r]++]=static_cast<unsigned short>(i);
            }
        }
        for (auto& side:totals) for (int r:side) if (r!=13) return false;
        if (n!=copies) return false;
        int f=0;
        for (unsigned i=0;i<size;i+=3) if (group[ib[i]]==1) {
            if (f==faces) return false;
            for (int k=0;k<3;++k) panel[f].v[k]=static_cast<unsigned short>(ib[i+k]);
            ++f;
        }
        shoulder.bind(ib,group);
        return bound=f==faces;
    }

    bool map(const Point* p) {
        unsigned short index[count]{};
        int used=0;
        for (int i=0;i<copies;++i) {
            int j=0;
            for (;j<used;++j) if (squared(p[source[i]]-p[nodes[j].source])<1.e-9f) break;
            if (j==used) {
                if (used==points) return false;
                auto& node=nodes[used++];
                node.source=source[i];node.degree=0;
                node.distance[0]=node.distance[1]=255;
            }
            index[source[i]]=weld[i]=static_cast<unsigned short>(j);
        }
        if (used!=points) return false;
        for (auto& f:panel) for (int j=0;j<3;++j) {
            auto a=index[f.v[j]],b=index[f.v[(j+1)%3]];
            if (a==b || !nodes[a].connect(b) || !nodes[b].connect(a)) return false;
        }
        for (int s=0;s<2;++s) {
            auto& l=leg[s];
            l.cap=index[s?4450:3481];
            nodes[l.cap].distance[s]=0;
            for (int r=0;r<28;++r) for (auto& node:nodes) if (node.distance[s]==r)
                for (int k=0;k<node.degree;++k) {
                    auto& d=nodes[node.link[k]].distance[s];
                    if (d==255) d=static_cast<unsigned char>(r+1);
                }
        }
        int rims[2]{},openings[2]{},waist=0;
        for (unsigned short i=0;i<points;++i) {
            auto& node=nodes[i];
            node.row=(std::min)(node.distance[0],node.distance[1]);
            if (node.row>13 || !node.degree) return false;
            for (int s=0;s<2;++s) if (node.distance[s]==3) {
                if (rims[s]>=14) return false;
                leg[s].rim[rims[s]++]=i;
            }
        }
        // The direction of each boundary follows the indexed winding.
        for (auto& f:panel) for (int j=0;j<3;++j) {
            auto a=index[f.v[j]], b=index[f.v[(j+1)%3]], c=index[f.v[(j+2)%3]];
            if (nodes[a].row==13 && nodes[b].row==13 && nodes[c].row==12) {
                if (waist==22) return false;
                belt[waist++]={b,a};
            }
            for (int s=0;s<2;++s) if (nodes[a].distance[s]==3 &&
                nodes[b].distance[s]==3 && nodes[c].distance[s]==2) {
                if (openings[s]==14) return false;
                leg[s].opening[openings[s]++]={a,b};
            }
        }
        for (int i=0;i<faces;++i) for (int j=0;j<3;++j)
            panelIndex[i][j]=index[panel[i].v[j]];
        mapHinges();
        return mapped=waist==22 && rims[0]==14 && rims[1]==14 &&
                      openings[0]==14 && openings[1]==14;
    }
    template<int N>
    static Point axis(const Edge (&edges)[N],const Point* p,Point center) {
        Point n{};
        for (auto e:edges) n+=cross(p[e.a]-center,p[e.b]-center);
        return unit(n);
    }

    // The last entry on each thigh loop is the duplicated UV seam.
    // Retarget the hidden end to the cuff, then reconnect to the original
    // knee with a cubic. No edits to the knee, shin, shoe or skeleton.
    bool fit(int s,Point* p,Point* x,Point origin,Point up,Point rim,Point opposite) {
        const auto& l=leg[s];
        Point q[14]{};
        for (int r=0;r<14;++r) {
            for (int j=0;j<12;++j) q[r]+=p[l.ring[r][j]];
            q[r]=q[r]*(1.f/12);
        }
        Point oldAxis=axis(l.opening,x,x[l.cap]),tan=unit(q[3]-q[0]);
        if (squared(tan)<.9f || squared(oldAxis)<.9f) return false;
        // Constrain pitch and keep the two openings below the waistband.
        Point normal=unit(oldAxis-up*positive(dot(oldAxis,up)-.20f));
        Point offset=q[2]-rim;
        float along=dot(offset,normal);
        Point center=rim+(offset-normal*along)*.10f+
            normal*(std::clamp(along,-.55f,0.f)*.84f*sat((length(rim-origin)-2)*2));
        center+=up*(-positive(dot(center-origin,up)+.76f));
        Point side=unit(rim-opposite);
        center+=side*positive(.90f-.50f*length(rim-opposite));
        Point outward=unit(center-origin);
        const float reach=length(center-origin);
        center+=outward*positive(1.80f-reach);
        normal=unit(normal+outward*(1.25f*sat((.87f-dot(normal,outward))*4)));
        center+=outward*(-positive(reach-1.91f)*sat((1.35f-length(q[13]-center))/.6f));
        const float scale=1-.095f*sat((1.25f-length(q[13]-center))/.53f);
        // Tucked jumps bring the ankle back across the hem. Move the
        // opening away from the approaching shin before fitting the thigh.
        for (int j=13;j>=11;--j) {
            Point rel=q[j]-center;
            float h=dot(rel,normal);
            Point lateral=rel-normal*h;
            float r=length(lateral);
            Point away=unit(lateral+normal*(std::max)(h+.1f,.03f));
            float overlap=std::clamp(.68f*scale+.4f-r,0.f,.38f)*sat((.47f-h)*4)*sat((r-.12f)*3);
            center+=away*(-overlap*.31f*sat((reach-1.79f)*3));
        }
        // Leave room for the lining between the returning shin and the
        // root of the thigh. Moving the opening as a whole avoids crushing
        // the rolled edge when per-vertex projection runs out of space.
        Point shin=q[13]-q[10];
        Point nearShin=q[10]+shin*sat(dot(center-q[10],shin)/(std::max)(squared(shin),.0001f));
        Point space=center-nearShin;
        // A shin below the opening is free to pivot. Only release a
        // lateral pinch, and bound the shift by the available thigh length.
        float lateral=sat((.60f-std::abs(dot(unit(space),normal)))*4.f);
        center+=unit(space)*(std::clamp(.82f-length(space),0.f,.22f)*lateral);
        float travel=length(q[6]-center);
        Point direct=unit(q[6]-center);
        normal=unit(normal+direct*std::clamp((.71f-dot(direct,normal))*1.1f,0.f,.6f));
        if (travel<.01f || dot(normal,oldAxis)<-.8f || dot(normal,tan)<-.85f) return false;
        for (int i=0;i<points;++i) {
            int d=nodes[i].distance[s];
            if (d>6) continue;
            Point target=rotate(oldAxis,normal,x[i]-rim)*scale+center;
            x[i]+=(target-x[i])*(d==6?.5f:1.f);
        }
        cuffAxis[s]=oldAxis;
        thighAxis[s]=tan;
        Point start=unit(normal+direct*.26f)*(std::max)(travel,.66f);
        Point end=tan*(std::min)(travel,.75f);
        for (int r=0;r<6;++r) {
            Point dest=center+normal*((r-2)*.25f*scale+(r==0?.07f:0.f));
            Point local=normal;
            if (r>=2) {
                float t=(r-2)*.25f,u=1-t;
                dest=center+(q[6]-center)*(t*t*(3-2*t))+(start*u-end*t)*(t*u);
                local=unit(normal*(u*u)+direct*(2*t*u)+tan*(t*t));
            }
            rowAxis[s][r]=local;
            float radius=r==0?.53f:r==1?.90f:1.f;
            for (auto j:l.ring[r]) p[j]=dest+rotate(tan,local,p[j]-q[r])*radius;
        }

        // Project against the lower leg capsule. Propagate the contact
        // smoothly through the rolled edge so its lining stays inside.
        Point stem=q[13]-q[10];
        float inv=1.f/(std::max)(squared(stem),.0001f);
        auto contact=[&](Point a,float distance) {
            Point v=a-q[10];
            Point sep=v-stem*sat(dot(v,stem)*inv);
            float d=length(sep);
            return sep*(positive(distance-d)/(std::max)(.0001f,d));
        };
        Point displace[14],edge[14];
        bool hasContact=false;
        for (int k=0;k<14;++k) {
            edge[k]=x[l.rim[k]];
            displace[k]=contact(edge[k],.433f);
            hasContact|=squared(displace[k])>0;
        }
        cuffContact[s]=hasContact;
        for (int i=0;i<points;++i) {
            int d=nodes[i].distance[s];
            if (d>6) continue;
            Point pull{};float sum=0;
            if (hasContact) for (int k=0;k<14;++k) {
                float weight=positive(1-squared(x[i]-edge[k])/(.54f*.54f));
                weight*=weight;
                pull+=displace[k]*weight;sum+=weight;
            }
            const float weight=d==6?.5f:1.f;
            Point correction=contact(x[i],.433f);
            cuffContact[s]|=d<=3 && squared(correction)>0;
            x[i]+=(pull*(.88f/(std::max)(sum,.1f))+correction*.27f)*weight;
            x[i]+=contact(x[i],.408f)*weight;
        }
        return true;
    }
    // Recover volume on broad panels. Use signed tetrahedra about the
    // waist center, so the open belt needs no synthetic cap. Reject
    // pressure on folded, tightly curved or near-contact patches.
    Point fitted[points]{},smooth[points]{};
    Point cuffAxis[2]{},thighAxis[2]{},rowAxis[2][6]{};
    bool cuffContact[2]{};
    unsigned short panelIndex[faces][3]{};
    bool fittedPose{};

    void recover(Point* x,const Point* original,Point origin,Point up,const Point* direction) {
        Point forces[points]{},work[points]{},guide[faces];
        float strain[points]{},blur[points]{};
        float before=0,after=0;
        for (int i=0;i<faces;++i) {
            auto ids=panelIndex[i];
            auto a=ids[0],b=ids[1],c=ids[2];
            Point v=x[a],area=cross(x[b]-v,x[c]-v);
            after+=dot(area,v-origin);
            Point o=original[nodes[a].source];
            before+=dot(cross(original[nodes[b].source]-o,original[nodes[c].source]-o),o-origin);
            guide[i]=unit(area);
            for (int j=0;j<3;++j) forces[ids[j]]+=area;
        }
        for (int i=0;i<points;++i) smooth[i]=unit(forces[i]);
        for (int i=0;i<faces;++i) {
            auto ids=panelIndex[i];
            float bend=positive(.55f-dot(guide[i],smooth[ids[0]]+smooth[ids[1]]+smooth[ids[2]])/3);
            for (int j=0;j<3;++j) strain[ids[j]]+=bend;
        }
        for (int i=0;i<points;++i) {
            const auto& n=nodes[i];
            for (int j=0;j<n.degree;++j) blur[i]+=strain[n.link[j]];
            blur[i]/=n.degree;
            constexpr float weight[]={0,0,0,0,0,0,0,.425f,.85f,.925f,1,.625f,.25f,0};
            Point outward=unit(x[i]-origin+up*.72f);
            work[i]=unit(smooth[i]+outward*.5f)*(weight[n.row]*sat(dot(smooth[i],outward)*1.5f));
        }
        Point delta[points];
        for (int iteration=0;iteration<2;++iteration) {
            for (int i=0;i<points;++i) {
                const auto& n=nodes[i]; Point sum{};
                for (int j=0;j<n.degree;++j) sum+=work[n.link[j]];
                delta[i]=(work[i]+sum*(1.f/n.degree))*.5f;
            }
            memcpy(work,delta,sizeof(work));
        }
        float change=0;
        for (int i=0;i<points;++i) {
            const auto& n=nodes[i];
            if (n.row<5 || n.row==13) continue;
            float sum=0;
            for (int j=0;j<n.degree;++j) sum+=blur[n.link[j]];
            float keep=sat(1-strain[i]-3*blur[i]-2*sum/n.degree);
            for (int s=0;s<2;++s) {
                Point r=x[i]-x[leg[s].cap];
                float h=dot(r,direction[s]);
                float d=length(r-direction[s]*h);
                keep*=(std::max)(sat((-h-.05f)/.38f),sat((d-.59f)/.4f));
            }
            delta[i]=work[i]*keep;
            change+=dot(forces[i],delta[i]);
        }
        float gain=std::clamp((before*.97f-after)/(std::max)(1.e-6f,change),0.f,.155f);
        for (int i=0;i<points;++i) {
            if (nodes[i].row>=5 && nodes[i].row<13) x[i]+=delta[i]*gain;
            smooth[i]={};
        }
        for (auto& ids:panelIndex) {
            Point a=x[ids[0]],area=cross(x[ids[1]]-a,x[ids[2]]-a);
            for (auto j:ids) smooth[j]+=area;
        }
        for (auto& n:smooth) n=unit(n);
    }

    // Use the relaxed shell only where the skinned surface is folding
    // or the opening has to move to clear the leg. Preserve the original
    // pattern, center panel and belt in relaxed poses.
    float blend[points]{};
    // A contact-free shell can still double back along a short diagonal.
    // Limit the bend between incident triangles on the welded pattern,
    // keeping the deliberately sharp hem and the two belt loops pinned.
    struct Hinge { unsigned short a,b,c,d; };
    Hinge hinges[3*faces/2]{};
    int hingeCount{};

    void mapHinges() {
        unsigned short opposite[points][14]{};
        hingeCount=0;
        for (auto& f:panelIndex) {
            if (nodes[f[0]].row<4 || nodes[f[1]].row<4 || nodes[f[2]].row<4) continue;
            for (int k=0;k<3;++k) {
                auto a=f[k], b=f[(k+1)%3], c=f[(k+2)%3];
                auto& node=nodes[(std::min)(a,b)];
                for (int j=0;j<node.degree;++j) if (node.link[j]==(std::max)(a,b)) {
                    auto& prev=opposite[(std::min)(a,b)][j];
                    if (prev) {
                        hinges[hingeCount++]={a,b,c,static_cast<unsigned short>(prev-1)};
                        prev=0;
                    } else prev=c+1;
                    break;
                }
            }
        }
    }

    bool easeFolds(Point* x,Point lateral) const {
        // Mark both the current and next sweep. A correction can affect
        // neighbors already visited earlier in this pass. The initial zeroes
        // force a complete first sweep, with no cross-frame state.
        unsigned char dirty[points]{};
        bool moved=false;
        auto mobility=[&](int k){
            auto row=nodes[k].row;
            return row<=4 || row>=12?0.f:row==11?.15f:row==10?.55f:1.f;
        };
        // Dampen sideways movement close to the buttons, retaining
        // enough freedom to open a fold against the pinned upper loops.
        auto constrain=[&](Point g,int k){
            return nodes[k].row<10 ? g : g-lateral*(dot(g,lateral)*.80f);
        };
        for (int it=0;it<6;++it) {
            bool done=true;
            for (int i=0;i<hingeCount;++i) {
                auto [a,b,c,d]=hinges[i];
                if (dirty[a]<it && dirty[b]<it && dirty[c]<it && dirty[d]<it) continue;
                Point e=x[b]-x[a], v=x[c]-x[a], w=x[d]-x[a];
                Point p=cross(e,v), q=cross(w,e);
                float pq=dot(p,q), pp=squared(p), qq=squared(q);
                constexpr float limit=.4f;
                if (pq>=0 && pq*pq>=limit*limit*pp*qq) continue;
                float ee=squared(e);
                if (ee<1.e-10f || pp<1.e-12f || qq<1.e-12f) continue;
                // Derivative of the signed angle at the common edge.
                // Scale by inverse altitude so the thinner face moves first.
                Point gc=p*(1.f/pp), gd=q*(1.f/qq);
                Point gb=(gc*dot(e,v)+gd*dot(e,w))*(-1.f/ee);
                Point ga=(gb+gc+gd)*-1.f;
                ga=constrain(ga,a)*mobility(a); gb=constrain(gb,b)*mobility(b);
                gc=constrain(gc,c)*mobility(c); gd=constrain(gd,d)*mobility(d);
                float denom=squared(ga)+squared(gb)+squared(gc)+squared(gd);
                if (denom<1.e-9f) continue;
                float angle=std::acos(std::clamp(pq/std::sqrt(pp*qq),-1.f,1.f));
                float step=(angle-std::acos(limit))*.85f/(std::sqrt(ee)*denom);
                step=(std::min)(step,.052f/std::sqrt(denom));
                if (dot(p,w)>0) step=-step;
                x[a]+=ga*(step*mobility(a)); x[b]+=gb*(step*mobility(b));
                x[c]+=gc*(step*mobility(c)); x[d]+=gd*(step*mobility(d));
                dirty[a]=dirty[b]=dirty[c]=dirty[d]=static_cast<unsigned char>(it+1);
                moved=true; done=false;
            }
            // Opening a tight crease can collapse a narrow triangle.
            // Restore altitude in its own plane without inflating the shell.
            for (const auto& f:panelIndex) {
                auto a=f[0], b=f[1], c=f[2];
                if (nodes[a].row<4 || nodes[b].row<4 || nodes[c].row<4) continue;
                if (dirty[a]<it && dirty[b]<it && dirty[c]<it) continue;
                Point ab=x[b]-x[a], ac=x[c]-x[a], bc=x[c]-x[b];
                Point p=cross(ab,ac);
                float target=.055f*(squared(ab)+squared(ac)+squared(bc));
                if (squared(p)>=target*target) continue;
                float area=length(p);
                if (area<1.e-8f) continue;
                Point n=p*(1.f/area);
                Point ga=constrain(cross(n,bc),a)*mobility(a);
                Point gb=constrain(cross(ac,n),b)*mobility(b);
                Point gc=constrain(cross(n,ab),c)*mobility(c);
                float denom=squared(ga)+squared(gb)+squared(gc);
                if (denom<1.e-9f) continue;
                float step=(std::min)((target-area)*.8f/denom,.023f/std::sqrt(denom));
                x[a]+=ga*(step*mobility(a)); x[b]+=gb*(step*mobility(b)); x[c]+=gc*(step*mobility(c));
                dirty[a]=dirty[b]=dirty[c]=static_cast<unsigned char>(it+1);
                done=false; moved=true;
            }
            if (done) break;
        }
        return moved;
    }

    void tailor(Point* x,const Point* p,Point origin,Point up) {
        float risk[points],opening[2]{},release[points]{};
        for (int i=0;i<points;++i) {
            float move=length(x[i]-p[nodes[i].source]);
            risk[i]=sat((move-.19f)/.20f);
            for (int s=0;s<2;++s) if (nodes[i].distance[s]==3)
                opening[s]=(std::max)(opening[s],move);
        }
        for (auto& f:panelIndex) {
            if (nodes[f[0]].row<4 || nodes[f[1]].row<4 || nodes[f[2]].row<4) continue;
            Point a=p[nodes[f[0]].source],b=p[nodes[f[1]].source],c=p[nodes[f[2]].source];
            Point actual=unit(cross(b-a,c-a));
            Point expected=unit(smooth[f[0]]+smooth[f[1]]+smooth[f[2]]);
            float fold=sat((.44f-dot(actual,expected))/.54f);
            for (auto j:f) {
                risk[j]=(std::max)(risk[j],fold);
                release[j]=(std::max)(release[j],fold);
            }
        }
        // A moving cuff needs clearance on the lower shell. On the upper
        // panel only an actual fold should release the authored shape.
        // Spread the two signals separately so an extreme angle at one
        // leg cannot inflate the entire panel above it.
        for (int k=0;k<3;++k) {
            float prev[points],fold[points];
            memcpy(prev,risk,sizeof(prev));
            memcpy(fold,release,sizeof(fold));
            for (int i=0;i<points;++i) {
                auto& n=nodes[i];
                float sum=0;
                for (int j=0;j<n.degree;++j) {
                    sum+=prev[n.link[j]];
                    release[i]=(std::max)(release[i],fold[n.link[j]]*.66f);
                }
                risk[i]=(std::max)(risk[i],1.36f*sum/n.degree);
            }
        }
        // The belt tracks the pelvis even when the legs cross. Use the
        // two graph distances to orient its width axis in the belt plane.
        Point lateral{};
        for (auto e:belt) {
            const auto& n=nodes[e.a];
            lateral+=(x[e.a]-origin)*float(n.distance[0]-n.distance[1]);
        }
        lateral=unit(lateral-up*dot(lateral,up));
        const Point cap[]={x[leg[0].cap],x[leg[1].cap]};
        float extreme=sat(((std::max)(opening[0],opening[1])-.35f)/.16f);
        for (int i=0;i<points;++i) {
            auto& n=nodes[i];float r=sat(risk[i]);
            if (n.row>=12) {
                blend[i]=0;
                x[i]=p[n.source];
                smooth[i]={};
                continue;
            }
            float amount=n.row<=4?1.f:r*r*(3-2*r);
            for (int s=0;s<2;++s) {
                int d=n.distance[s];
                float w=d<=7?1.f:d==8?.85f:d==9?.39f:0.f;
                amount=(std::max)(amount,w*sat((opening[s]-.04f)/.11f));
            }
            constexpr float support[]={1,1,1,1,1,1,1,.92f,.65f,.22f,.04f,0,0,0};
            float flex=sat(release[i]*1.54f)*sat((12-n.row)*.38f);
            // Deep tucks can push the original upper loops above the
            // waistband. Gradually release them before they cross it.
            if (n.row>=9) {
                float h=dot(p[n.source]-origin,up);
                flex=(std::max)(flex,sat((h+.14f+.16f*(11-n.row))/.14f));
            }
            blend[i]=(support[n.row]+(1-support[n.row])*flex)*(.02f+.98f*(std::max)(extreme,amount));
            Point original=p[n.source];
            Point shift=(x[i]-original)*blend[i];
            // Limit only outward widening. Keep full clearance near
            // the lining and leave the contact rings and hem alone.
            constexpr float taper[]={0,0,0,0,0,0,0,0,.38f,.82f,.9f,.80f,0,0};
            if (n.row>=8) {
                float clearance2=(std::min)(squared(x[i]-cap[0]),squared(x[i]-cap[1]));
                float across=dot(original-origin,lateral);
                float outward=dot(shift,lateral);
                if (outward*across>0)
                    shift=shift-lateral*(outward*taper[n.row]*sat((clearance2-.415f)*2.6f)*sat(std::abs(across)*4));
            }
            x[i]=original+shift;
            smooth[i]={};
        }
        // Relax pinches where the two legs join the body. A small
        // reverse step preserves the cut. Do not move either cuff or belt.
        constexpr float fair[]={0,0,0,0,0,0,.18f,.32f,.4f,.4f,.33f,.15f,0,0};
        Point prev[points];
        for (int step=0;step<4;++step) {
            memcpy(prev,x,sizeof(prev));
            for (int i=0;i<points;++i) {
                auto& n=nodes[i];
                if (!fair[n.row]) continue;
                Point sum{};
                for (int j=0;j<n.degree;++j) sum+=prev[n.link[j]];
                x[i]+=(sum*(1.f/n.degree)-prev[i])*(fair[n.row]*(step%2?-.55f:1.f));
            }
        }
        for (auto& ids:panelIndex) {
            Point a=x[ids[0]],area=cross(x[ids[1]]-a,x[ids[2]]-a);
            for (auto j:ids) smooth[j]+=area;
        }
        for (auto& n:smooth) n=unit(n);
        // Some highly compressed hip triangles have almost no projected
        // area even without a crossing. Separate their edges along the
        // gradient of signed area in the local tangent plane. The belt
        // and contact rings remain pinned.
        bool changed=false;
        for (auto& f:panelIndex) {
            int a=f[0],b=f[1],c=f[2];
            if (nodes[a].row<7 || nodes[b].row<7 || nodes[c].row<7 ||
                nodes[a].row>11 || nodes[b].row>11 || nodes[c].row>11) continue;
            Point normal=unit(smooth[a]+smooth[b]+smooth[c]);
            float area=dot(cross(x[b]-x[a],x[c]-x[a]),normal);
            if (area>=.0045f) continue;
            Point ga=cross(x[b]-x[c],normal),gb=cross(x[c]-x[a],normal),gc=cross(x[a]-x[b],normal);
            float gain=(std::min)(.12f,(.0045f-area)/(squared(ga)+squared(gb)+squared(gc)+.0001f));
            x[a]+=ga*gain;x[b]+=gb*gain;x[c]+=gc*gain;
            changed=true;
        }
        if (easeFolds(x,lateral) || changed) {
            for (auto& n:smooth) n={};
            for (auto& f:panelIndex) {
                Point a=x[f[0]],area=cross(x[f[1]]-a,x[f[2]]-a);
                for (auto j:f) smooth[j]+=area;
            }
            for (auto& n:smooth) n=unit(n);
        }
        memcpy(fitted,x,sizeof(fitted));
    }
    // Parallel-transport the signed authored tangent with the normal.
    // Never write UVs, handedness, ear selection, or the original game VB.
    static void transport(float* v,Point from,Point to) {
        if (dot(from,to)<-.98f || squared(to)<.9f || squared(from)<.9f) return;
        Point n=rotate(from,to,{v[3],v[4],v[5]});
        v[3]=n.x;v[4]=n.y;v[5]=n.z;
        if (v[13]==2.f) {
            Point t=rotate(from,to,{v[8],v[10],v[11]});
            v[8]=t.x;v[10]=t.y;v[11]=t.z;
        }
    }
    void orientJoints(float* stream) const {
        orientJoint<ClothPose>(stream,nodes,source,weld,panel,
            [](const auto& v){return v.row==6?2:int(v.row>=7 && v.row<=11);});
        if (shoulder.valid)
            orientJoint<ClothPose>(stream,shoulder.node,shoulder.source,shoulder.weld,shoulder.panel,
                [](const auto& v){return v.level<=4;});
    }
    // A tucked shin can push part of the lining past its rotated normal.
    // Correct only the grazing corners in contact, per authored chart.
    // The rolled crease intentionally has pairs more than 90 degrees apart.
    void orientLining(float* stream) const {
        if (!cuffContact[0] && !cuffContact[1]) return;
        for (int i=0;i<faces;++i) {
            const auto& ids=panelIndex[i];
            const auto& a=nodes[ids[0]];
            if (a.row>3 || nodes[ids[1]].row>3 || nodes[ids[2]].row>3 ||
                !cuffContact[a.distance[1]==a.row]) continue;
            Point p=fitted[ids[0]];
            Point n=unit(cross(fitted[ids[1]]-p,fitted[ids[2]]-p));
            if (squared(n)<.9f) continue;
            for (auto k:panel[i].v) {
                auto* v=stream+14*k;
                Point from=unit({v[3],v[4],v[5]});
                constexpr float limit=.14f;
                float c=dot(n,from);
                if (c>=limit || c<=-.9999f) continue;
                float t=limit*std::sqrt((1-c*c)/(1-limit*limit))-c;
                transport(v,from,unit(from+n*t));
            }
        }
    }
    bool updateBasis(float* stream) const {
        if (!fittedPose) return false;
        for (int i=0;i<points;++i)
            if (memcmp(stream+14*nodes[i].source,&fitted[i],sizeof(Point))) return false;
        for (int i=0;i<copies;++i) {
            int j=weld[i],r=nodes[j].row;
            if (r==13) continue;
            float* v=stream+14*source[i];
            // Fit rotates both the lining and rolled edge as one piece.
            // Carry every UV copy through the same rotation before the
            // outermost row blends into the smooth shell.
            if (r<=4) {
                int s=nodes[j].distance[1]==r;
                transport(v,cuffAxis[s],rowAxis[s][0]);
                if (r<4) continue;
            }
            Point normal=unit({v[3],v[4],v[5]});
            // Blend back toward the authored rolled hem and the tailored
            // waistband. The body of the fabric has a continuous frame.
            float mix=r==4 || r==12?.35f:r==5?.7f:.96f;
            mix*=.45f+.55f*blend[j];
            transport(v,normal,unit(normal*(1-mix)+smooth[j]*mix));
        }
        orientLining(stream);
        for (int s=0;s<2;++s) for (int r=0;r<6;++r)
            for (auto k:leg[s].ring[r]) transport(stream+14*k,thighAxis[s],rowAxis[s][r]);
        shoulder.updateBasis(stream);
        orientJoints(stream);
        return true;
    }
    bool apply(Point* p,unsigned size) {
        fittedPose=false;
        if (!p || size!=count || !bound || (!mapped && !map(p))) return false;
        Point x[points],previous[points],pressure[points]{};
        for (int i=0;i<points;++i) x[i]=p[nodes[i].source];
        for (int i=0;i<copies;++i)
            if (!(squared(p[source[i]]-x[weld[i]])<1.e-7f)) return false;
        Point origin{},rim[2]{},direction[2];
        for (auto e:belt) origin+=x[e.a];
        origin=origin*(1.f/22);
        Point up=axis(belt,x,origin);
        if (squared(up)<.9f) return false;
        for (int s=0;s<2;++s) {
            for (auto j:leg[s].rim) rim[s]+=x[j];
            rim[s]=rim[s]*(1.f/14);
            float r=length(rim[s]-origin);
            if (!(r>.65f && r<5.f)) return false;
        }
        for (int s=0;s<2;++s) {
            if (!fit(s,p,x,origin,up,rim[s],rim[1-s])) return false;
            direction[s]=axis(leg[s].opening,x,x[leg[s].cap]);
        }
        for (int i=0;i<points;++i) {
            int row=nodes[i].row;
            Point offset=x[i]-origin;
            if (row==11 || row==12)
                pressure[i]=unit(offset-up*dot(offset,up))*(row==12?.027f:.0182f);
            else if (row>=8) pressure[i]=unit(offset+up*.65f)*.026f;
        }
        // The lining stretches independently during an aerial spin.
        // Measure its actual radial extent before constraining the shell.
        float lining[2]{};
        for (int s=0;s<2;++s) {
            auto& cap=nodes[leg[s].cap];
            for (int k=0;k<cap.degree;++k) {
                Point r=x[cap.link[k]]-x[leg[s].cap];
                float width=length(r-direction[s]*dot(direction[s],r));
                lining[s]=(std::max)(lining[s],width);
            }
        }
        // Jacobi iterations keep the result independent of index order
        // and frame rate. Pin waist, hem and lining. Preserve clearance
        // around the two sockets and prevent folds rolling over the belt.
        for (int it=0;it<9;++it) {
            memcpy(previous,x,sizeof(x));
            for (int i=0;i<points;++i) {
                auto& n=nodes[i];
                if (n.row<5 || n.row==13) continue;
                Point average{};
                for (int j=0;j<n.degree;++j) average+=previous[n.link[j]];
                x[i]+=(average*(1.f/n.degree)-previous[i]+pressure[i])*.72f;
                if (n.row>=10)
                    x[i]+=up*(-positive(dot(x[i]-origin,up)+.015f+.1f*(12-n.row)));
                for (int s=0;s<2;++s) if (n.distance[s]<12) {
                    Point v=x[i]-x[leg[s].cap];
                    float h=dot(v,direction[s]);
                    Point radial=v-direction[s]*h;
                    float rr=squared(radial);
                    // Order compressed rings axially before projecting onto
                    // the lining. Otherwise several can occupy the same arc.
                    if (rr<.73f*.73f) {
                        float gap=(std::max)(.126f-(n.distance[s]-5)*.098f,-.19f);
                        float shift=sat((.73f-std::sqrt(rr))/.18f)*positive(h-gap);
                        x[i]+=direction[s]*(-shift);
                        h-=shift;
                    }
                    float back=positive(-h-.015f);
                    float support=n.distance[s]==5?positive(lining[s]-.517f):0.f;
                    float radius=.55f+support+.22f*h-2.8f*back*back;
                    if (radius>0 && rr<radius*radius && rr>1.e-10f)
                        x[i]+=radial*(radius/std::sqrt(rr)-1);
                }
            }
        }
        recover(x,p,origin,up,direction);
        tailor(x,p,origin,up);
        for (int i=0;i<points;++i)
            if (!(squared(x[i]-p[nodes[i].source])<3.f)) return false;
        // Preserve even rounding differences between the original UV
        // copies of the two pinned waistband loops.
        for (int i=0;i<copies;++i) if (nodes[weld[i]].row<12) p[source[i]]=x[weld[i]];
        shoulder.apply(p);
        fittedPose=true;
        return true;
    }
};
}
