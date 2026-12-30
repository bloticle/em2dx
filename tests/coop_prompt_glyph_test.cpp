// Standalone x86 check. From the repository root in a VS x86 prompt:
// cl /EHsc /std:c++20 /O2 tests/coop_prompt_glyph_test.cpp src/core/hook.cpp
#include "../src/fixes/coop_prompt_glyph.hpp"
#include <cstdio>
#include <initializer_list>

namespace em2dx { void log_line(const char*,...) {} }

using namespace em2dx::coop::prompt_glyph;
namespace {
bool playing;
struct Node {
    unsigned base[3]{};
    const char* name{};
    unsigned rest[9]{};
    Node* parent{};
};
static_assert(offsetof(Node,name)==0xc && offsetof(Node,parent)==0x34);

// Give the real selector the accumulator's two stack slots and retrieve
// the one float it should push for the original NiFloatsExtraData setter.
__declspec(naked) void collect() {
    __asm {
        fld dword ptr [esp]
        add esp,20h
        ret
    }
}
__declspec(naked) float __cdecl sample(Node*,float) {
    __asm {
        sub esp,1ch
        mov eax,[esp+20h]
        mov edx,[esp+24h]
        mov [esp+18h],eax
        mov [esp+10h],edx
        jmp selectOffset
    }
}
} // namespace

int main() {
    resume=collect;
    eligible=[](){return playing;};
    Node root{},scale{},mesh{};
    scale.parent=&root;
    mesh.parent=&scale;
    scale.name="MayaToEngineScaleNode";
    mesh.name="A_button_Quad:pPlane1";
    for (auto owner:{"usablefx_playertwo_0x1905eac0","UsableFX_PlayerTwo"}) {
        root.name=owner;
        for (float u:{0.f,.5f,.625f,.75f,.125f}) {
            playing=false;
            if (sample(&mesh,u)!=u) return 1;
            playing=true;
            if (sample(&mesh,u)!=.125f || sample(nullptr,u)!=u) return 2;
        }
    }
    for (auto name:{"usablefx_playertwo_0x","usablefx_playertwo_0x110000233",
                    "usablefx_0x19004201","usablefx_playerTwoFake","usablefx_playertwo_0xDEAD!",""}) {
        root.name=name;
        if (sample(&mesh,.625f)!=.625f) return 3;
    }
    root.parent=&mesh;
    root.name=nullptr;
    if (sample(&mesh,.75f)!=.75f) return 4;
    std::puts("Co-op prompt owner and atlas selection passed");
    return 0;
}
