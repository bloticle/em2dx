#include "timing/ground_x86.hpp"
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <cstring>
#if defined(_M_IX86)
using namespace em2dx::ground_x86;
static float input[49],gravity,result,canary=2.25f,restored;
static unsigned flagsBefore,flagsAfter,accumulator;

// Match the actual FMUL stack slot and live registers. Return to the
// game's FSTP, checking the extra x87 value and condition codes too.
__declspec(naked) static void exercise() {
    __asm {
        pushad
        sub esp,24h
        lea edi,input
        mov eax,offset done
        mov resume,eax
        mov eax,012345678h
        cmp eax,5678h
        pushfd
        pop flagsBefore
        fld canary
        fld gravity
        fst dword ptr [esp+1ch]
        jmp settle
    done:
        fstp dword ptr [esp+1ch]
        mov accumulator,eax
        pushfd
        pop flagsAfter
        fld dword ptr [esp+1ch]
        fstp result
        fstp restored
        add esp,24h
        popad
        ret
    }
}
static float bias[30];
__declspec(naked) static void climb() {
    __asm {
        pushad
        sub esp,28h
        lea ebx,bias
        lea edi,input
        mov eax,offset nextStep
        mov riseResume,eax
        fld canary
        fld gravity
        fstp dword ptr [esp+24h]
        jmp rise
    nextStep:
        fstp dword ptr [ebx+70h]
        fstp restored
        add esp,28h
        popad
        ret
    }
}
static float sample(unsigned support,float g,float dt) {
    memcpy(input+16,&support,4);
    input[34]=dt;
    gravity=g;
    exercise();
    return result;
}
static float slots[9],echo[2];
__declspec(naked) static void ramp_step() {
    __asm {
        pushad
        sub esp,38h
        lea esi,input
        mov eax,offset done
        mov speedResume,eax
        mov eax,[slots]
        mov [esp+14h],eax
        mov eax,[slots+4]
        mov [esp+18h],eax
        mov eax,[slots+8]
        mov [esp+1ch],eax
        mov eax,[slots+32]
        mov [esp+34h],eax
        mov eax,12345678h
        jmp accelerate
    done:
        mov accumulator,eax
        fstp dword ptr [echo]
        fstp dword ptr [echo+4]
        mov eax,[esp+14h]
        mov [slots],eax
        mov eax,[esp+1ch]
        mov [slots+8],eax
        add esp,38h
        popad
        ret
    }
}

static bool run_ramp(SpeedWatch& watch,unsigned support,float dt,float v,float goal,float a,float b) {
    watch.seen=watch.adjusted=false;
    current=&watch;
    memcpy(input+16,&support,4);
    input[34]=dt;
    slots[0]=a;slots[1]=v;slots[2]=b;slots[8]=goal;
    ramp_step();
    current=nullptr;
    return accumulator==0x12345678 && echo[0]==goal && echo[1]==goal && input[34]==dt &&
        watch.seen && (goal>v?slots[2]==b:slots[0]==a);
}

static int ramps() {
    for (int hz:{30,60,90,120,144,165,240}) {
        for (bool stop:{false,true}) {
            SpeedWatch w{input,{}};
            float v=stop?5.f:0.f,goal=5-v;
            double distance=0;
            for (int i=0;i<hz;++i) {
                if (!run_ramp(w,2,1.f/hz,v,goal,20,30)) return 7;
                if (hz==30 && w.adjusted) return 8;
                v=stop?std::fmax(0.f,v-slots[2]/hz):std::fmin(5.f,v+slots[0]/hz);
                distance+=v/hz;
            }
            printf("hz=%d stop=%d distance %.8f\n",hz,int(stop),distance);
            if (std::abs(distance-(stop?1./3.:4.+41./90.))>.0001) return 9;
        }
    }
    SpeedWatch w{input,{}};
    if (!run_ramp(w,2,.01f,0,5,20,30) || !w.adjusted) return 10;
    SpeedWatch tap=w;
    if (!run_ramp(tap,2,.01f,slots[0]*.01f,0,20,30) || slots[2]<=0) return 13;
    // A wall removes the output on every step. Respect the new speed.
    for (int i=0;i<8;++i)
        if (!run_ramp(w,2,.01f,0,5,20,30) || w.adjusted || slots[0]!=20) return 11;
    for (unsigned support:{0u,1u})
        if (!run_ramp(w,support,.01f,2,5,20,30) || w.adjusted || w.ramp.valid) return 12;
    return 0;
}
int main(int argc,char** argv) {
    if (argc==2 && !strcmp(argv[1],"--ramp")) {
        SpeedWatch w{input,{}};
        unsigned reset,support;
        float dt,v,goal,a,b;
        while (scanf("%u%u%f%f%f%f%f",&reset,&support,&dt,&v,&goal,&a,&b)==7) {
            if (reset) w.ramp={};
            if (!run_ramp(w,support,dt,v,goal,a,b)) return 13;
            printf("%.9g %.9g %d\n",slots[0],slots[2],int(w.adjusted));
            fflush(stdout);
        }
        return feof(stdin)?0:14;
    }
    if (int failure=ramps()) return failure;
    if (argc==2 && !strcmp(argv[1],"--samples")) {
        float g,dt;
        unsigned support;
        while (scanf("%u %f %f",&support,&g,&dt)==3) {
            const float projected=sample(support,g,dt);
            if (((flagsBefore^flagsAfter)&0x8d5) || accumulator!=0x12345678 ||
                restored!=canary || input[34]!=dt) return 3;
            printf("%.9g\n",projected);
        }
        return feof(stdin)?0:4;
    }
    unsigned count=0;
    for (unsigned support:{0u,1u,2u}) for (float g:{-9.8f,-7.5f,0.f,3.f})
    for (float dt:{-.02f,0.f,.0005f,.001f,.006f,1.f/60,1.f/30,.045f}) {
        const float expected=g*(support==2 && g<0 && dt>=.001f && dt<tick?tick:dt);
        if (sample(support,g,dt)!=expected || accumulator!=0x12345678 ||
            ((flagsBefore^flagsAfter)&0x8d5) || restored!=canary || input[34]!=dt) return 1;
        ++count;
    }
    printf("%u support, clock and x87 checks passed\n",count);
    // Integrate the actual six-byte replacement for equal wall time.
    // Test a descending step and a banked surface with platform motion.
    for (int hz:{30,60,120,144,240,0}) {
        const int steps=hz?hz:120;
        bias[28]=0;
        gravity=-.05f;
        for (int i=0;i<steps;++i) {
            input[34]=hz?1.f/hz:(i%2?.65f:1.35f)/120;
            climb();
            if (restored!=canary) return 5;
        }
        printf("hz=%d climbing correction %.7f\n",hz,bias[28]);
        if (std::abs(bias[28]+1.5f)>.00001f) return 6;
        float oldGap=0,newGap=0,tangential=0;
        for (int i=0;i<steps;++i) {
            float dt=hz?1.f/hz:(i%2?.65f:1.35f)/120;
            float normal=sample(2,-9.8f*.8f,dt);
            float x=.6f*normal+.8f*3+1.25f,y=.8f*normal-.6f*3;
            newGap-=dt*(.6f*(x-1.25f)+.8f*y);
            tangential+=dt*(.8f*(x-1.25f)-.6f*y);
            oldGap+=dt*dt*9.8f*.8f;
        }
        printf("hz=%d normal travel old %.6f new %.6f tangent %.6f\n",hz,oldGap,newGap,tangential);
        if (std::abs(newGap-9.8f*.8f/30)>.00001f || std::abs(tangential-3)>.00002f) return 2;
    }
    return 0;
}
#else
int main(){return 77;}
#endif
