#include "timing/knockback_x86.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <initializer_list>
using namespace em2dx;
#if defined(_M_IX86)
using namespace em2dx::knockback_x86;
// Enter the production detours with the retail register layout. Test both
// support branches, the controller clock and all four pending x87 values.
static unsigned input[49],config[13];
static float sampled[6],sentinel[4]={1.5f,-2.f,3.f,4.f};
static unsigned branch,registerOK;
__declspec(naked) static void exercise() {
    __asm {
        pushad
        sub esp,30h
        lea esi,input
        lea edi,config
        lea ecx,sampled
        mov eax,offset afterDrag
        mov dragResume,eax
        mov eax,offset afterGravity
        mov gravityResume,eax
        jmp drag
    afterDrag:
        fstp dword ptr [esp+1ch]
        mov eax,[esp+1ch]
        mov [ecx],eax
        fld dword ptr [sentinel]
        fld dword ptr [sentinel+4]
        fld dword ptr [sentinel+8]
        fld dword ptr [sentinel+12]
        cmp dword ptr [esi+40h],0
        jmp gravity
    afterGravity:
        mov edx,[esi+0c0h]
        fstp dword ptr [esp+18h]
        jne supported
        mov branch,0
        jmp finish
    supported:
        mov branch,1
    finish:
        mov registerOK,edx
        mov eax,[esp+18h]
        mov [ecx+4],eax
        fstp dword ptr [ecx+20]
        fstp dword ptr [ecx+16]
        fstp dword ptr [ecx+12]
        fstp dword ptr [ecx+8]
        add esp,30h
        popad
        ret
    }
}
static bool observed;
static void verify(float loss,float dt,KnockStep step,bool support,const float* state,const float* velocity) {
    observed=state==reinterpret_cast<float*>(input) && velocity==sampled &&
             support==(input[16]!=0) && !memcmp(&dt,input+34,4) && !memcmp(&loss,config+12,4) &&
             step.retained==knock_step_30hz(loss,dt).retained;
}
static bool abi(float loss,float dt) {
    observe=verify;
    const auto step=knock_step_30hz(loss,dt);
    for (unsigned support:{0u,1u}) {
        input[16]=support;input[48]=0x12345678;
        memcpy(config+12,&loss,4);
        memcpy(input+34,&dt,4);
        observed=false;
        exercise();
        if (!observed || sampled[0]!=step.retained || sampled[1]!=(support?dt:step.gravityTime) ||
            branch!=support || registerOK!=input[48] || memcmp(input+34,&dt,4) ||
            memcmp(sampled+2,sentinel,sizeof(sentinel))) return false;
    }
    return true;
}
#endif

// tools/check_knock_flight.py feeds the original x86 state's outputs here.
static int flight_stream() {
    KnockRise history;
    unsigned phase,next,support;
    float dt,up,down,initial,y,raw;
    while (scanf("%u%u%u%f%f%f%f%f%f",&phase,&next,&support,&dt,&up,&down,&initial,&y,&raw)==9) {
        const bool changed=history.flight(phase,next,support,dt,up,down,initial,y,raw);
        printf("%u %.9g\n",unsigned(changed),raw);
        fflush(stdout);
    }
    return feof(stdin)?0:1;
}

static bool flight_tests() {
    constexpr float dt=1.f/120;
    KnockRise h;
    float y=0,vy=8;
    for (unsigned i=0;i<8;++i) {
        float out=i?vy-24*dt:vy;
        const bool changed=h.flight(i?2:1,2,i%2,dt,-24,-38,vy,y,out);
        if (changed!=(i!=0) || std::abs(out-(i<4?8.f:7.2f))>.00001f) return false;
        y+=out*dt;
        vy=out;
    }
    // Landing, invalid support, cancellation, a filtered velocity or invalid clock
    // must discard any residual time, even at the launch position.
    for (unsigned i=0;i<5;++i) {
        float out=8;
        h.flight(1,2,0,dt,-24,-38,0,0,out);
        if (!h.left) return false;
        float raw=i==3?0.f:8-24*dt;
        out=raw;
        if (h.flight(2,i==0?3:i==2?4:2,i==0?2:i==1?3:0,i==4?0:dt,
                     -24,-38,8,8*dt,out) || h.left || raw!=out) return false;
    }
    return true;
}

int main(int argc,char** argv) {
    if (argc==2 && !strcmp(argv[1],"--flight")) return flight_stream();
    if (!flight_tests()) return 11;
    float worstY=0;
    for (float loss:{0.f,.001f,.06f,.3f,.65f,.9f})
    for (int hz:{30,60,90,120,144,165,240,0}) {
        KnockRise h;
        float y=0,vy=12,ref=0,v=vy,apex=0,top=0;
        for (int i=0;i<30;++i) {
            v*=1-loss;
            v+=(v>0?-24.f:-38.f)/30;
            ref+=v/30;
            top=std::max(top,ref);
        }
        for (int i=0;i<(hz?hz:120);++i) {
            const float dt=hz?1.f/hz:(i%2?.6f:1.4f)/120;
            auto step=knock_step_30hz(loss,dt);
            float out=vy*step.retained;
            out+=(out>0?-24.f:-38.f)*step.gravityTime;
            if (h.apply(dt,loss,-24,-38,vy,y,out)!=(hz!=30)) return 8;
            vy=out;
            y+=out*dt;
            apex=std::max(apex,y);
        }
        worstY=std::max(worstY,std::abs(y-ref));
        if (worstY>.00015f || std::abs(top-apex)>.006f) return 9;
        float blocked=0;
        if (h.apply(.01f,loss,-24,-38,vy,y,blocked) || h.left || blocked!=0) return 10;
    }
    printf("48 vertical trajectories, worst final height error %.9f\n",worstY);
    double maxTravel=0;
    unsigned paths=0;
    for (float loss:{.001f,.06f,.3f,.65f,.9f})
    for (unsigned contact:{0u,1u,2u})
    for (int hz:{30,60,90,120,144,165,240,0}) {
        KnockTravel history;
        float floor[3]={contact?1.25f:0,0,contact?-.75f:0};
        float pos[3]={},vel[3]={12+floor[0],4,-7+floor[2]};
        const int steps=hz?hz:120;
        for (int i=0;i<steps;++i) {
            float dt=hz?1.f/hz:(i%2?.6f:1.4f)/120.f;
            float init[3]={vel[0]-floor[0],4,vel[2]-floor[2]};
            auto step=knock_step_30hz(loss,dt);
            for (int j:{0,2}) vel[j]=init[j]*step.retained+floor[j];
            if (history.apply(dt,loss,contact,init,floor,pos,vel)!=(hz!=30) || vel[1]!=4) return 5;
            for (int j:{0,2}) pos[j]+=vel[j]*dt;
        }
        for (int j:{0,2}) {
            double v=j?-7:12,ref=floor[j];
            for (int i=0;i<30;++i) { v*=1.-loss;ref+=v/30; }
            maxTravel=std::max(maxTravel,std::abs(pos[j]-ref));
            if (maxTravel>.00015) return 6;
        }
        // Force an unmistakable contact response even after the original
        // impulse has decayed to zero. Leave filtered output untouched.
        const float impact[3]={9,0,-8};
        float filtered[3]={-2,0,0};
        if (history.apply(.01f,loss,0,impact,nullptr,pos,filtered) ||
            history.previousLoss || filtered[0]!=-2) return 7;
        ++paths;
    }
    printf("%u knockback trajectories, max horizontal error %.9f\n",paths,maxTravel);
    int cases=0;
    double worst=0;
    for (float loss:{0.f,.001f,.05f,.12f,.5f,.9f,1.f}) {
        for (int hz:{30,60,90,120,144,165,240}) {
            const float dt=1.f/hz;
            const auto step=knock_step_30hz(loss,dt);
#if defined(_M_IX86)
            if (!abi(loss,dt)) return 1;
#endif
            if (hz==30 && (step.retained!=1-loss || step.gravityTime!=dt)) return 2;
            for (float initial:{-7.f,0.f,12.f}) for (float g:{0.f,-30.f,-35.f}) {
                float v=initial,ref=initial,before=initial;
                for (int i=0;i<30;++i) ref=(1-loss)*ref+g*(1.f/30.f);
                for (int i=0;i<hz;++i) {
                    v=step.retained*v+g*step.gravityTime;
                    before=step.retained*before+g*dt;
                }
                double error=std::abs(v-ref)/std::max(1.f,std::abs(ref));
                worst=std::max(worst,error);
                if (error>.00005) return 3;
                if (initial==0 && g==-30 && loss==.9f)
                    printf("hz=%d retail=%.7f previous=%.7f corrected=%.7f\n",hz,ref,before,v);
                ++cases;
            }
        }
    }
    // dt and loss from eight NI_KNOCK samples. Acceleration and initial
    // velocity are controlled inputs, not recorded game trajectories.
    float v=0,previous=0;
    double elapsed=0;
    for (float dt:{.021597f,.024033f,.023568f,.020725f,.025197f,.022713f,.021356f,.022745f}) {
        const auto step=knock_step_30hz(.9f,dt);
        elapsed+=dt;
        v=step.retained*v-30*step.gravityTime;
        previous=step.retained*previous-30*dt;
        if (std::abs(v+(1-std::pow(.1,elapsed*30))/.9)>.00001) return 4;
    }
    printf("recorded cadence %.6f s previous=%.7f corrected=%.7f\n",elapsed,previous,v);
    printf("%d one-second velocity comparisons, worst normalized error %.9f\n",cases,worst);
    return 0;
}
