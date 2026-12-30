#pragma once
#if defined(_M_IX86)
#include "frame_timing.hpp"
#include <cstring>
namespace em2dx::ground_x86 {
static void* resume=nullptr;
static const float tick=1.f/30.f;
static const float minimum=.001f;

struct SpeedWatch {
    const float* input;
    GroundRamp ramp;
    bool seen{},adjusted{};
};
static thread_local SpeedWatch* current=nullptr;
static void* speedResume=nullptr;

// Steam A6B699 has just read the per-actor acceleration and stopping
// rates. Only adjust the local copies before the original direction,
// top-speed clamp, slope projection and moving surface addition.
static void __cdecl prepare_speed(const float* input,float* slots) {
    if (!current || current->input!=input || current->seen) return;
    current->seen=true;
    unsigned support;
    std::memcpy(&support,input+0x40/4,sizeof(support));
    if (support!=2) {current->ramp={};return;}
    current->adjusted=current->ramp.adjust(input[0x88/4],slots[1],slots[8],slots[0],slots[2]);
}

__declspec(naked) static void accelerate() {
    __asm {
        pushfd
        pushad
        lea eax,[esp+38h]  // original esp+14h
        push eax
        push esi
        call prepare_speed
        add esp,8
        popad
        popfd
        fld dword ptr [esp+34h]
        fld st(0)
        jmp dword ptr [speedResume]
    }
}

// A6C64E accumulates -abs(vy)*coefficient into the rising ground
// state's correction. Only scale the increment. Preserve the authored
// limit and the subsequent addition to the projected movement vector.
static void* riseResume=nullptr;
static const float rate=30.f;
__declspec(naked) static void rise() {
    __asm {
        fld dword ptr [esp+24h]
        pushfd
        push eax
        mov eax,[edi+88h]
        cmp eax,dword ptr [minimum]
        jb done
        cmp eax,dword ptr [tick]
        jae done
        fmul dword ptr [edi+88h]
        fmul dword ptr [rate]
    done:
        pop eax
        popfd
        fadd dword ptr [ebx+70h]
        jmp dword ptr [riseResume]
    }
}

// Steam OnGroundCharacterState::update +0x7d2. When excess > .0001
// the controller has projected the preceding velocity onto the tangent
// plane. Its normal bias is replaced, not accumulated, on every step.
// Only change that bias. Keep the up vector, support motion, and horizontal
// acceleration on the engine clock. ST(0) and [esp+1c] hold dot(g,n).
__declspec(naked) static void settle() {
    __asm {
        pushfd
        cmp dword ptr [edi+40h],2
        jne originalStep
        cmp dword ptr [esp+20h],0
        jge originalStep
        push eax
        mov eax,[edi+88h]
        cmp eax,dword ptr [minimum]
        jb popOriginal
        cmp eax,dword ptr [tick]
        jae popOriginal
        pop eax
        fmul dword ptr [tick]
        popfd
        jmp dword ptr [resume]
    popOriginal:
        pop eax
    originalStep:
        fmul dword ptr [edi+88h]
        popfd
        jmp dword ptr [resume]
    }
}
}
#endif
