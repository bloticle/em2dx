#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace em2dx::render64 {
// Rotation from UV0 to UV1 expressed in the model's signed tangent plane.
// Accumulate per indexed corner so splits in the model remain independent.
struct LayerFrame {
    float cosine=0, sine=0, parity=0, reserved=0;
};
struct LayerGeometry {
    std::vector<LayerFrame> frames;
    // Only populated where incompatible charts share an index.
    std::vector<uint32_t> indices, duplicates;
};
inline LayerGeometry layer_frames(const uint8_t* vb, unsigned count,
        const uint8_t* ib, unsigned capacity, bool wide, unsigned first, unsigned length, int base) {
    struct Sum { float c{},s{},weight{}; };
    struct Pair { Sum sides[2]; };
    if (!length || length%3 || first>capacity || length>capacity-first) return {};
    std::vector<Pair> acc(count);
    LayerGeometry out;
    out.frames.resize(count);
    std::vector<uint8_t> chart(length/3,2);
    auto index=[&](unsigned corner) {
        uint32_t raw=0;
        const size_t i=size_t(first)+corner;
        if (wide) memcpy(&raw,ib+i*4,4);
        else memcpy(&raw,ib+i*2,2);
        return int64_t(raw)+base;
    };
    for (unsigned i=0;i<length;i+=3) {
        unsigned ids[3]{};
        float v[3][14];
        bool valid=true;
        for (int k=0;k<3;++k) {
            const auto id=index(i+k);
            if (id<0 || id>=count) return {};
            ids[k]=unsigned(id);
            memcpy(v[k],vb+size_t(id)*72,sizeof(v[k]));
        }
        auto dot=[](const float* a,const float* b) {
            return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
        };
        float u[2][3],b[3];
        float det[2];
        for (int l=0;l<2;++l) {
            const int j=l?12:6;
            float x=v[1][j]-v[0][j], y=v[1][j+1]-v[0][j+1];
            float z=v[2][j]-v[0][j], w=v[2][j+1]-v[0][j+1];
            det[l]=x*w-y*z;
            if (!(std::abs(det[l])>1e-10f)) { valid=false; break; }
            for (int k=0;k<3;++k) {
                float e=v[1][k]-v[0][k],f=v[2][k]-v[0][k];
                u[l][k]=(w*e-y*f)/det[l];
                if (!l) b[k]=(x*f-z*e)/det[l];
            }
        }
        if (!valid) continue;
        const float uu=dot(u[0],u[0]), vv=dot(u[1],u[1]);
        if (!(uu>0 && vv>0)) continue;
        const float projection=dot(b,u[0])/uu;
        for (int k=0;k<3;++k) b[k]-=projection*u[0][k];
        const float bb=dot(b,b);
        if (!(bb>0)) continue;
        const float c=dot(u[0],u[1])/std::sqrt(uu*vv);
        const float s=dot(b,u[1])/std::sqrt(bb*vv);
        if (!(std::abs(c*c+s*s-1)<.01f)) continue;
        const bool mirror=(det[0]<0)!=(det[1]<0);
        chart[i/3]=uint8_t(mirror);
        for (int j=0;j<3;++j) {
            float e[3],f[3];
            for (int k=0;k<3;++k) {
                e[k]=v[(j+1)%3][k]-v[j][k];
                f[k]=v[(j+2)%3][k]-v[j][k];
            }
            const float denom=std::sqrt(dot(e,e)*dot(f,f));
            if (!(denom>0)) continue;
            const float angle=std::acos(std::fmax(-1.f,std::fmin(1.f,dot(e,f)/denom)));
            auto& sum=acc[ids[j]].sides[mirror];
            sum.c+=angle*c; sum.s+=angle*s; sum.weight+=angle;
        }
    }
    auto frame=[](const Sum& a,bool flip) {
        const float len=std::sqrt(a.c*a.c+a.s*a.s);
        if (!(len>1e-6f)) return LayerFrame{};
        return LayerFrame{a.c/len,a.s/len,flip?-1.f:1.f,0};
    };
    std::vector<uint32_t> mirrored;
    for (unsigned i=0;i<count;++i) {
        const auto& pair=acc[i].sides;
        const bool positive=pair[0].weight>0;
        out.frames[i]=frame(pair[!positive],!positive);
        if (positive && pair[1].weight>0) {
            if (mirrored.empty()) mirrored.resize(count);
            mirrored[i]=uint32_t(out.frames.size());
            out.duplicates.push_back(i);
            out.frames.push_back(frame(pair[1],true));
        }
    }
    // A collapsed chart has no tangent direction. Reusing a valid neighbor's
    // vertex would interpolate its normal map across this entire triangle.
    // Give just those shared corners a neutral secondary frame. Keep the
    // original position, normal, primary tangent and all material inputs.
    std::vector<uint32_t> collapsed;
    for (unsigned i=0;i<length;i+=3) {
        if (chart[i/3]!=2) continue;
        for (unsigned j=i;j<i+3;++j) {
            const auto vertex=index(j);
            if (vertex<0 || vertex>=count) return {};
            const auto id=unsigned(vertex);
            if (!out.frames[id].parity || (!collapsed.empty() && collapsed[id])) continue;
            if (collapsed.empty()) collapsed.resize(count);
            collapsed[id]=uint32_t(out.frames.size());
            out.duplicates.push_back(id);
            out.frames.emplace_back();
        }
    }
    if (!mirrored.empty() || !collapsed.empty()) {
        out.indices.resize(length);
        for (unsigned j=0;j<length;++j) {
            const auto vertex=index(j);
            if (vertex<0 || vertex>=count) return {};
            const unsigned id=unsigned(vertex);
            out.indices[j]=id;
            if (chart[j/3]==1 && !mirrored.empty() && mirrored[id]) out.indices[j]=mirrored[id];
            if (chart[j/3]==2 && !collapsed.empty() && collapsed[id]) out.indices[j]=collapsed[id];
        }
    }
    return out;
}
}
