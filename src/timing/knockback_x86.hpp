#pragma once
#include "frame_timing.hpp"
#include <cstring>
#if defined(_M_IX86)
namespace em2dx::knockback_x86 {
static void* dragResume=nullptr;
static void* gravityResume=nullptr;
static void (*observe)(float,float,KnockStep,bool,const float*,const float*)=nullptr;

static float __stdcall prepare(float loss,float dt,float* scratch,const float* input,const float* velocity) {
    unsigned supported=0;
    std::memcpy(&supported,input+0x40/4,sizeof(supported));
    const auto step=knock_step_30hz(loss,dt);
    *scratch=supported?dt:step.gravityTime;
    if (observe) observe(loss,dt,step,supported!=0,input,velocity);
    return step.retained;
}

// The original scratch slot [esp+18h] is dead here until the dt reload.
// Do not change the controller clock, gravity pointer or support velocity.
__declspec(naked) static void drag() {
    __asm {
        pushad
        lea eax,[esp+38h]
        push ecx
        push esi
        push eax
        push dword ptr [esi+88h]
        push dword ptr [edi+30h]
        call prepare
        popad
        jmp dword ptr [dragResume]
    }
}

// Keep the preceding CMP flags and the four live x87 velocity components.
// The retail MOV, FSTP and JNE consume this exactly as they did the raw dt.
__declspec(naked) static void gravity() {
    __asm {
        fld dword ptr [esp+18h]
        jmp dword ptr [gravityResume]
    }
}
}
#endif
