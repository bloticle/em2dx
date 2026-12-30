#pragma once
#include <d3d9.h>
#include <algorithm>
#include <cstring>
#include <string_view>

namespace em2dx::scene {
struct DrawReadAudit {
    unsigned spans{}, scalars{}, blend{}, alpha{}, failed{}, mismatches{};
};

// Stack-local to one DrawIndexedPrimitive. On a trace, issue the original
// query at the original site and use its result even if the values differ.
template<D3DRENDERSTATETYPE State>
struct DrawFlag {
    static_assert(State==D3DRS_ALPHABLENDENABLE || State==D3DRS_ALPHATESTENABLE);
    DWORD value{};
    bool valid{};

    template<class Device>
    void sample(Device* dev) {
        valid=SUCCEEDED(dev->GetRenderState(State,&value));
    }
    template<class Device>
    bool again(Device* dev,bool reuse,DrawReadAudit* check,bool rejectFailure=false) const {
        if (valid && reuse && !check) return value!=0;
        DWORD fresh=0;
        const bool ok=SUCCEEDED(dev->GetRenderState(State,&fresh));
        if (valid && reuse && check) {
            ++(State==D3DRS_ALPHABLENDENABLE?check->blend:check->alpha);
            if (!ok) ++check->failed;
            else if (value!=fresh) ++check->mismatches;
        }
        return (!ok && rejectFailure) || fresh!=0;
    }
};

// Only the immutable CTAB register layout belongs in ShaderInfo. Every draw
// reads fresh values. Shader constants can have different register order.
struct SpecularRegisters {
    int minimum=-1,direction=-1,power=-1,strength=-1;
    static constexpr int limit=16;
    unsigned char first{},count{};
    bool fixed{},active{};

    void prepare(bool scenery,std::string_view file) {
        fixed=strength<0 && (file=="Gen3_StaticEnv_Blend.fx" || file=="Gen3_StaticEnv_Blend_2UV.fx");
        active=scenery && direction>=0 && power>=0 && (strength>=0 || fixed);
        count=0;
        if (!active) return;
        int lo=(std::min)(direction,power),hi=(std::max)(direction,power);
        for (int index:{strength,minimum}) if (index>=0) {
            lo=(std::min)(lo,index);
            hi=(std::max)(hi,index);
        }
        if (hi<224 && hi-lo<limit) {
            first=static_cast<unsigned char>(lo);
            count=static_cast<unsigned char>(hi-lo+1);
        }
    }

    template<class Device>
    void single(Device* dev,float (*out)[4]) const {
        if (active) {
            dev->GetPixelShaderConstantF(direction,out[1],1);
            dev->GetPixelShaderConstantF(power,out[2],1);
            // Non-DL blends use vertex RGB for specular, twice that for diffuse.
            if (fixed) out[3][0]=.5f;
            else dev->GetPixelShaderConstantF(strength,out[3],1);
        }
        if (minimum>=0) dev->GetPixelShaderConstantF(minimum,out[0],1);
    }

    template<class Device>
    void read(Device* dev,float (*out)[4],bool merge,DrawReadAudit* check) const {
        if (!count || !merge) return single(dev,out);
        float registers[limit][4];
        if (FAILED(dev->GetPixelShaderConstantF(first,registers[0],count))) {
            if (check) ++check->failed;
            return single(dev,out);
        }
        float candidate[4][4];
        if (check) std::memcpy(candidate,out,sizeof(candidate));
        auto rows=check?candidate:out;
        std::memcpy(rows[1],registers[direction-first],16);
        std::memcpy(rows[2],registers[power-first],16);
        if (fixed) rows[3][0]=.5f;
        else std::memcpy(rows[3],registers[strength-first],16);
        if (minimum>=0) std::memcpy(rows[0],registers[minimum-first],16);
        if (check) {
            single(dev,out);
            ++check->spans;
            check->scalars+=2+unsigned(!fixed)+unsigned(minimum>=0);
            if (std::memcmp(candidate,out,sizeof(candidate))) ++check->mismatches;
        }
    }
};
} // namespace em2dx::scene
