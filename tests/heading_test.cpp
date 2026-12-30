#include "../src/fixes/online_heading.hpp"
#include <cstdio>
#include <limits>
namespace em2dx {void log_line(const char*,...) {}}
#if defined(_M_IX86)
using namespace em2dx::coop::online::walking;
#define CHECK(x) do {if(!(x)) {std::fprintf(stderr,"heading failed at %d\n",__LINE__);return 1;}} while(0)
static uint8_t mickey,oswald,extra;
static Object component;
static float values[4],result[5];
static unsigned preserved;
// Reproduce the stack contents at 98AAD9, including two sentinel words
// around the target vector and the untouched matrix from GetProperty.
__declspec(naked) static void run() {
    __asm {
        pushad
        sub esp,50h
        mov ebx,component
        mov eax,offset afterCopy
        mov resume,eax
        mov eax,values
        mov [esp+30h],eax
        mov eax,[values+4]
        mov [esp+48h],eax
        mov dword ptr [esp+18h],781h
        mov dword ptr [esp+28h],782h
        jmp project
    afterCopy:
        fldz
        fstp dword ptr [esp+20h]
        mov eax,[esp+1ch]
        mov result,eax
        mov eax,[esp+20h]
        mov [result+4],eax
        mov eax,[esp+24h]
        mov [result+8],eax
        mov eax,[esp+30h]
        mov [result+12],eax
        mov eax,[esp+48h]
        mov [result+16],eax
        xor eax,eax
        cmp ebx,component
        jne done
        cmp dword ptr [esp+18h],781h
        jne done
        cmp dword ptr [esp+28h],782h
        jne done
        inc eax
    done:
        mov preserved,eax
        add esp,50h
        popad
        ret
    }
}
static bool invoke(Object actor,float x,float z,float expectedX,float expectedZ) {
    component=actor;
    values[0]=x;values[1]=z;
    run();
    return preserved && result[0]==expectedX && !result[1] && result[2]==expectedZ &&
        result[3]==x && result[4]==z;
}
int main() {
    for(int i=0;i<2;++i) {
        Object mine=i?&oswald:&mickey,partner=i?&mickey:&oswald;
        for(int order=0;order<2;++order) {
            frame.begin(mine,partner,{-1,0});
            if(order) CHECK(invoke(mine,.3f,.4f,.3f,.4f));
            CHECK(invoke(partner,.7f,0,-1,0));
            CHECK(invoke(&extra,0,.5f,0,.5f));
            if(!order) CHECK(invoke(mine,.3f,.4f,.3f,.4f));
            auto h=frame.finish();
            CHECK(h.present() && h.x==.6f && h.z==.8f);
            CHECK(invoke(partner,.7f,0,.7f,0));
            CHECK(!frame.finish().present());
        }
        frame.begin(mine,nullptr,{-1,0});
        CHECK(invoke(partner,0,1,0,1));
        CHECK(invoke(mine,0,0,0,0));
        CHECK(!frame.finish().present());
        frame.begin(nullptr,partner,{});
        CHECK(invoke(mine,0,1,0,1) && invoke(partner,1,0,1,0));
        CHECK(!frame.finish().present());
    }
    CHECK(!Heading::project(0,1.2f).present());
    CHECK(!Heading::project(std::numeric_limits<float>::quiet_NaN(),1).present());
    puts("Win32 movement bridge passed both roles, both task orders, opposite cameras, missing and unrelated actors, held registers and untouched camera matrices.");
}
#else
int main() {return 77;}
#endif
