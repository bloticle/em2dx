// Win32 standalone test for per-draw reads. Compile with /std:c++20 /DNOMINMAX.
#include "../src/fixes/draw_reads.hpp"
#include <cstdio>

using namespace em2dx::scene;
struct Probe {
    unsigned reads{},states{};
    bool failRange{},failState{},corrupt{};
    DWORD flag{};
    HRESULT GetPixelShaderConstantF(unsigned index,float* out,unsigned n) {
        ++reads;
        if (n>1 && failRange) return E_FAIL;
        if (index+n>224) return E_INVALIDARG;
        for (unsigned i=0;i<n*4;++i) out[i]=float(index*4+i);
        if (corrupt && n>1) out[0]=-0.f;
        return S_OK;
    }
    HRESULT GetRenderState(D3DRENDERSTATETYPE,DWORD* out) {
        ++states;
        if (failState) return E_FAIL;
        *out=flag;
        return S_OK;
    }
};

int main() {
    unsigned checks=0;
    for (const int min:{-1,0,7,223}) for (const int dir:{-1,0,1,8,15,16,222})
    for (const int power:{-1,0,3,11,17,223}) for (const int strength:{-1,0,4,12,222})
    for (const bool scenery:{false,true}) for (const bool blend:{false,true}) {
        SpecularRegisters regs{min,dir,power,strength};
        regs.prepare(scenery,blend?"Gen3_StaticEnv_Blend_2UV.fx":"Gen3_StaticEnv_DL.fx");
        const bool active=scenery && dir>=0 && power>=0 && (strength>=0 || blend);
        if (active!=regs.active) return 1;
        float ref[9][4];
        memset(ref,0x53,sizeof(ref));
        Probe orig;
        if (active) {
            orig.GetPixelShaderConstantF(dir,ref[1],1);
            orig.GetPixelShaderConstantF(power,ref[2],1);
            if (strength>=0) orig.GetPixelShaderConstantF(strength,ref[3],1);
            else ref[3][0]=.5f;
        }
        if (min>=0) orig.GetPixelShaderConstantF(min,ref[0],1);
        for (unsigned path=0;path<4;++path) {
            Probe p;
            p.failRange=path==2;
            float actual[9][4];
            memset(actual,0x53,sizeof(actual));
            DrawReadAudit audit{};
            regs.read(&p,actual,path!=0,path==3?&audit:nullptr);
            if (memcmp(actual,ref,sizeof(ref)) || audit.mismatches || audit.failed) return 2;
            if ((!path || !regs.count) && p.reads!=orig.reads) return 3;
            if (path==1 && regs.count && p.reads!=1) return 4;
            ++checks;
        }
    }

    Probe p;
    DrawReadAudit audit;
    SpecularRegisters regs{0,3,1,2};
    regs.prepare(true,"Gen3_StaticEnv_DL.fx");
    float rows[9][4]{};
    p.corrupt=true;
    regs.read(&p,rows,true,&audit);
    if (audit.mismatches!=1 || audit.spans!=1 || audit.scalars!=4 || rows[3][0]!=8) return 5;

    DrawFlag<D3DRS_ALPHATESTENABLE> alpha;
    alpha.sample(&p);
    if (alpha.again(&p,true,nullptr,true) || p.states!=1) return 6;
    p.flag=1;
    if (!alpha.again(&p,false,nullptr,true) || !alpha.again(&p,true,&audit,true) ||
        p.states!=3 || audit.alpha!=1 || audit.mismatches!=2) return 7;
    DrawFlag<D3DRS_ALPHABLENDENABLE> mix;
    p.failState=true;
    mix.sample(&p);
    if (!mix.again(&p,true,nullptr,true) || p.states!=5) return 8;
    p.failState=false;
    if (!mix.again(&p,true,nullptr) || p.states!=6) return 9;
    mix.sample(&p);
    if (!mix.again(&p,true,nullptr) || p.states!=7) return 10;
    if (!mix.again(&p,true,&audit) || audit.blend!=1 || audit.mismatches!=2) return 11;
    printf("%u constant path comparisons, signed zero corruption, alpha and blend checks passed\n",checks);
    return 0;
}
