#pragma once
#include "coop_players.hpp"
#include "../core/hook.hpp"

namespace em2dx::coop {
namespace prompt_glyph {
// UsableFX_PlayerTwo is the game component's effect name. Spawned scene
// instances append the owning pointer, e.g. usablefx_playertwo_0x1905eac0.
inline bool secondOwner(const char* name) {
    constexpr char owner[]="UsableFX_PlayerTwo";
    if (!name || _strnicmp(name,owner,sizeof(owner)-1)) return false;
    name+=sizeof(owner)-1;
    if (!*name) return true;
    if (_strnicmp(name,"_0x",3)) return false;
    name+=3;
    const auto count=std::strspn(name,"0123456789abcdefABCDEF");
    return count && count<=8 && !name[count];
}

#if defined(_M_IX86)
inline InlineHook hook;
inline bool (*eligible)()=nullptr;
inline void* resume=nullptr;
inline bool __fastcall useController(players::Object mesh) {
    if (!mesh || !eligible || !eligible()) return false;
    // This site is inside the PlatformPromptU extra-data match. The
    // billboard and scale nodes between the mesh and owner vary by model.
    for (unsigned depth=0; mesh && depth<8; ++depth) {
        if (secondOwner(players::field<const char*>(mesh,0xc))) return true;
        mesh=players::field<players::Object>(mesh,0x34);
    }
    return false;
}

// DrawAfterPPPAccumulator chooses a single U offset from the global last
// input device. Player two is always on a controller, even with a keyboard
// on player one. Use the native gamepad offset (1/8) on that mesh only.
// Replace only the float argument push for NiFloatsExtraData::SetAt(0,U).
// The caller reloads ECX and preserves ESI. Width, scale, alpha, animation,
// sampler state and all other extra-data writes stay with the game.
__declspec(naked) inline void selectOffset() {
    __asm {
        mov ecx,dword ptr [esp+18h]
        call useController
        test al,al
        jz originalOffset
        push 03e000000h
        jmp dword ptr [resume]
    originalOffset:
        push dword ptr [esp+10h]
        jmp dword ptr [resume]
    }
}

inline bool verified(const players::Game& g) {
    return g.base &&
        g.match(0x114704a,"\x80\x7e\x34\x00\x74\x08\xd9\x05") &&
        g.get<uintptr_t>(0x1147052)==g.at(0x121bbec) && g.get<float>(0x121bbec)==0.125f &&
        g.match(0x11470bf,"\x8b\x4c\x24\x18\x0f\xb7\x51\x18\x33\xc0\x85\xd2\x76\x51\x8b\x71\x14\x8d\x4e\x04\x39\x39") &&
        g.match(0x11470e0,"\x8b\x34\xc6\x85\xf6\x74\x33\xd9\x44\x24\x10\x51\xd9\x1c\x24"
                          "\x6a\x00\x8b\xce\xe8\xe8\x12\x38\xff\xd9\x05") &&
        g.get<uintptr_t>(0x11470fa)==g.at(0x121bbec) &&
        g.match(0x11470fe,"\x51\xd9\x1c\x24\x6a\x01\x8b\xce\xe8\xd5\x12\x38\xff\xd9\xe8\x51"
                          "\xd9\x1c\x24\x6a\x02\x8b\xce\xe8\xc6\x12\x38\xff");
}
#endif
} // namespace prompt_glyph

#if defined(_M_IX86)
inline bool installPromptGlyph(bool (*eligible)()) {
    if (prompt_glyph::hook.is_installed()) return true;
    const auto& g=players::game();
    if (!eligible || !prompt_glyph::verified(g)) return false;
    prompt_glyph::eligible=eligible;
    prompt_glyph::resume=reinterpret_cast<void*>(g.at(0x11470ef));
    return prompt_glyph::hook.install(reinterpret_cast<void*>(g.at(0x11470e7)),
                                     prompt_glyph::selectOffset,8);
}
inline void uninstallPromptGlyph() {
    prompt_glyph::hook.uninstall();
    prompt_glyph::eligible=nullptr;
}
#endif
} // namespace em2dx::coop
