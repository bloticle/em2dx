#pragma once

namespace em2dx::skin {
// Operates only after the full body topology check in ClothPose. Arm UV
// seams share positions and shading on both sides of the shoulder socket.
template<class Math>
struct ShoulderPose {
    using Vec=typename Math::Point;
    using U=unsigned short;
    static constexpr int count=410,copies=488,faces=776;
    struct Node {
        U source,link[8],degree,level;
        bool add(U k) {
            for (int j=0;j<degree;++j) if (link[j]==k) return true;
            if (degree==8) return false;
            link[degree++]=k;
            return true;
        }
    };
    struct Tri {U v[3];};
    Node node[count]{};
    Tri panel[faces]{},tri[faces]{};
    U source[copies]{},weld[copies]{},ring[2][9][8]{};
    Vec normals[count]{};
    bool ready{},mapped{},valid{};

    template<class Index>
    bool bind(const Index* ib,const unsigned char* group) {
        ready=mapped=valid=false;
        int n=0,t=0;
        for (U i=0;i<Math::count;++i) if (group[i]==32) {
            if (n==copies) return false;
            source[n++]=i;
        }
        for (unsigned i=0;i<Math::indices;i+=3) if (group[ib[i]]==32) {
            if (t==faces) return false;
            for (int j=0;j<3;++j) panel[t].v[j]=static_cast<U>(ib[i+j]);
            ++t;
        }
        return ready=n==copies && t==faces;
    }

    bool map(const Vec* p) {
        U index[Math::count]{};
        int n=0;
        for (int i=0;i<copies;++i) {
            int j=0;
            for (;j<n;++j) if (Math::squared(p[source[i]]-p[node[j].source])<1.e-9f) break;
            if (n==j) {
                if (n>=count) return false;
                node[j]={};node[j].source=source[i];node[j].level=99;
                ++n;
            }
            index[source[i]]=weld[i]=static_cast<U>(j);
        }
        if (n!=count) return false;
        for (int i=0;i<faces;++i) for (int j=0;j<3;++j) {
            U a=index[panel[i].v[j]],b=index[panel[i].v[(j+1)%3]];
            tri[i].v[j]=a;
            if (a==b || !node[a].add(b) || !node[b].add(a)) return false;
        }
        // Circumferential order on the verified mesh. These are indices
        // only; all positions, radii, orientations and frames come from play.
        constexpr U rings[2][9][8]={
            {{3237,3239,3216,3198,3199,3200,3202,3206},
             {3483,3493,3491,3494,3496,3489,3487,3485},
             {3512,3503,3505,3528,3526,3523,3517,3513},
             {3510,3502,3504,3529,3527,3522,3516,3511},
             {3606,3605,3604,3603,3602,3609,3608,3607},
             {3507,3499,3501,3524,3520,3518,3514,3506},
             {3509,3498,3500,3525,3521,3519,3515,3508},
             {3563,3568,3567,3569,3565,3564,3566,3562},
             {3591,3589,3588,3586,3587,3593,3592,3590}},
            {{4206,4208,4185,4167,4165,4169,4170,4175},
             {4492,4501,4500,4503,4505,4497,4496,4493},
             {4520,4511,4510,4535,4534,4530,4524,4518},
             {4521,4513,4512,4537,4536,4531,4525,4519},
             {4615,4613,4612,4610,4611,4617,4616,4614},
             {4515,4508,4509,4533,4528,4529,4523,4517},
             {4514,4506,4507,4532,4526,4527,4522,4516},
             {4570,4576,4575,4577,4572,4573,4574,4571},
             {4598,4597,4596,4595,4594,4601,4600,4599}}
        };
        for (int s=0;s<2;++s) for (int r=0;r<9;++r) for (int i=0;i<8;++i) {
            U j=ring[s][r][i]=index[rings[s][r][i]];
            if (r==0) node[j].level=0;
        }
        for (int k=0;k<4;++k) for (auto& v:node) if (v.level==k) {
            for (int i=0;i<v.degree;++i) {
                auto& level=node[v.link[i]].level;
                if (level==99) level=static_cast<U>(k+1);
            }
        }
        for (auto& side:ring) for (int r=0;r<9;++r) for (auto j:side[r]) {
            if (r<=4 && node[j].level!=r) return false;
            node[j].level=static_cast<U>(r);
        }
        for (auto& v:node) if (v.level==4 &&
                !(v.source>=3482 && v.source<=3625) && !(v.source>=4490 && v.source<=4633))
            v.level=99;
        return mapped=true;
    }

    void apply(Vec* p) {
        valid=false;
        if (!ready || (!mapped && !map(p))) return;
        Vec x[count],prev[count],root[2],mid[2];
        for (int j=0;j<count;++j) x[j]=p[node[j].source];
        for (int i=0;i<copies;++i) if (!(Math::squared(p[source[i]]-x[weld[i]])<1.e-7f)) return;
        auto center=[&](int s,int r) {
            Vec sum{};
            for (auto i:ring[s][r]) sum+=x[i];
            return sum*.125f;
        };
        for (int s=0;s<2;++s) root[s]=center(s,0);
        // Allow the upper arm to slide over the ribs in vertical poses.
        // Taper this offset to zero before the lower arm and glove.
        for (int s=0;s<2;++s) {
            Vec outward=Math::unit(root[s]-root[1-s]);
            float gap=Math::dot(center(s,4)-root[s],outward);
            float shift=std::clamp(.32f-gap,0.f,.30f);
            constexpr float weights[]={0,.28f,.59f,.83f,1,.93f,.80f,.58f,.32f};
            for (int r=1;r<9;++r) for (auto i:ring[s][r]) x[i]+=outward*(shift*weights[r]);
            mid[s]=center(s,4);
        }
        // Relax only the three rows to either side of the socket.
        // Fit the first circular harmonic on each loop to retain twist
        // without pinching the outside of the upper arm.
        for (int it=0;it<6;++it) {
            memcpy(prev,x,sizeof(x));
            for (int j=0;j<count;++j) {
                auto& v=node[j];
                if (v.level>=4) continue;
                constexpr float rate[]={.78f,.60f,.38f,.12f};
                Vec sum{};
                for (int k=0;k<v.degree;++k) sum+=prev[v.link[k]];
                x[j]+=(sum*(1.f/v.degree)-prev[j])*rate[v.level];
            }
            for (int s=0;s<2;++s) {
                Vec correction=(root[s]-center(s,0))*.45f;
                for (auto i:ring[s][0]) x[i]+=correction;
                Vec a=center(s,0),axis=Math::unit(mid[s]-a);
                Vec outward=Math::unit(a-center(1-s,0));
                for (int r=0;r<4;++r) {
                    constexpr float w[]={.1f,.55f,.75f,.50f};
                    float along=Math::dot(mid[s]-a,axis)*(.25f*r);
                    for (auto i:ring[s][r])
                        x[i]+=axis*((along-Math::dot(x[i]-a,axis))*w[r]*.66f);
                    Vec c=center(s,r),u{};
                    constexpr float q=.70710678f;
                    constexpr float cs[]={1,q,0,-q,-1,-q,0,q};
                    auto sn=[&](int j){return cs[(j+6)%8]*(s?-1.f:1.f);};
                    for (int j=0;j<8;++j) {
                        Vec v=x[ring[s][r][j]]-c;
                        u+=v*cs[j]+Math::cross(v,axis)*sn(j);
                    }
                    u=Math::unit(u-axis*Math::dot(u,axis));
                    Vec b=Math::cross(axis,u);
                    for (int j=0;j<8;++j) {
                        auto i=ring[s][r][j];
                        Vec guide=u*cs[j]+b*sn(j),v=x[i]-c;
                        float expose=Math::sat(.5f+.85f*Math::dot(guide,outward));
                        float pressure=.27f*expose*Math::positive(.31f-Math::dot(guide,v));
                        x[i]+=(guide*.29f-v)*(.15f*w[r])+guide*pressure;
                    }
                }
            }
        }
        // Spin can wind the first two loops through more than 150 degrees.
        // Share that twist along the upper arm, keeping the cuff-side ring
        // fixed. Sum adjacent signed angles to preserve the turn direction.
        for (int s=0;s<2;++s) {
            Vec c[5],u[5];
            for (int r=0;r<5;++r) c[r]=center(s,r);
            Vec axis=Math::unit(c[4]-c[0]);
            float angle=0,weight=0;
            constexpr float q=.70710678f;
            constexpr float cs[]={1,q,0,-q,-1,-q,0,q};
            auto sn=[&](int j){return cs[(j+6)%8]*(s?-1.f:1.f);};
            for (int r=0;r<5;++r) {
                Vec dir{};
                for (int j=0;j<8;++j) {
                    Vec offset=x[ring[s][r][j]]-c[r];
                    dir+=offset*cs[j]+Math::cross(offset,axis)*sn(j);
                }
                u[r]=Math::unit(dir-axis*Math::dot(axis,dir));
                if (!r) continue;
                float turn=std::atan2(Math::dot(Math::cross(u[r-1],u[r]),axis),Math::dot(u[r-1],u[r]));
                angle+=turn;
                if (r==1) {
                    weight=Math::sat((std::abs(turn)*57.2957795f-30.f)/42.f);
                    if (!weight) break;
                }
            }
            if (!weight) continue;
            for (int r=0;r<4;++r) {
                constexpr float radius[]={.235f,.23f,.248f,.262f};
                constexpr float along[]={.15f,0,.4f,.85f},mix[]={.7f,.99f,.89f,.52f};
                float phi=angle*r*.25f;
                Vec a=u[0]*std::cos(phi)+Math::cross(axis,u[0])*std::sin(phi);
                Vec b=Math::cross(axis,a);
                for (int j=0;j<8;++j) {
                    auto& v=x[ring[s][r][j]];
                    Vec radial=a*cs[j]+b*sn(j);
                    Vec goal=c[r]+radial*radius[r]+axis*(Math::dot(v-c[r],axis)*along[r]);
                    v+=(goal-v)*(weight*mix[r]);
                }
            }
        }
        // Keep the socket behind the next loop when the arm swings
        // sharply down. Only the compressed side needs to move.
        for (int s=0;s<2;++s) {
            Vec start=center(s,0),axis=Math::unit(center(s,4)-start);
            for (int i=0;i<8;++i) {
                auto& a=x[ring[s][0][i]];
                Vec b=x[ring[s][1][i]];
                a+=axis*(-Math::positive(.025f-Math::dot(b-a,axis)));
            }
        }
        // Fair the transition into the untouched upper arm. The second
        // pass counteracts radial shrinkage. Leave the rest of the arm
        // and the vertices shared with the neck and waist unchanged.
        constexpr float fair[]={.38f,.33f,.32f,.46f,.43f,.20f};
        for (int step=0;step<4;++step) {
            memcpy(prev,x,sizeof(x));
            for (int j=0;j<count;++j) {
                auto& v=node[j];
                if (v.level>5) continue;
                Vec sum{};
                for (int k=0;k<v.degree;++k) sum+=prev[v.link[k]];
                x[j]+=(sum*(1.f/v.degree)-prev[j])*(fair[v.level]*(step%2?-.55f:1.f));
            }
        }
        for (int i=0;i<count;++i)
            if (!(Math::squared(x[i]-p[node[i].source])<1.69f)) return;
        for (auto& n:normals) n={};
        for (auto& f:tri) {
            Vec a=x[f.v[0]],area=Math::cross(x[f.v[1]]-a,x[f.v[2]]-a);
            for (auto j:f.v) normals[j]+=area;
        }
        for (int i=0;i<copies;++i) if (node[weld[i]].level<=8) p[source[i]]=x[weld[i]];
        valid=true;
    }
    void updateBasis(float* stream) const {
        if (!valid) return;
        for (int i=0;i<copies;++i) {
            int j=weld[i],r=node[j].level;
            if (r>8) continue;
            float* v=stream+14*source[i];
            Vec a=Math::unit({v[3],v[4],v[5]});
            float w=r<=3?.94f:r==4?.78f:r==5?.45f:.15f;
            Vec b=Math::unit(a*(1-w)+Math::unit(normals[j])*w);
            Math::transport(v,a,b);
        }
    }
};
}

