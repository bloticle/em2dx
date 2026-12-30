#include "hook.hpp"
#include "flight_recorder.hpp"
#include <windows.h>
#include <cstring>

namespace em2dx {

InlineHook::~InlineHook() {
    uninstall();
}

bool InlineHook::install(void* target, void* detour, size_t prologue_len) {
    if (installed_ || !target || !detour || prologue_len < 5 || prologue_len > sizeof(saved_bytes_)) {
        return false;
    }

    target_ = static_cast<uint8_t*>(target);
    prologue_len_ = prologue_len;
    memcpy(saved_bytes_, target_, prologue_len_);

    trampoline_ = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, prologue_len_ + 5, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!trampoline_) {
        target_ = nullptr;
        prologue_len_ = 0;
        return false;
    }

    memcpy(trampoline_, saved_bytes_, prologue_len_);
    if (saved_bytes_[0] == 0xE9 && prologue_len_ == 5) {
        // Relocate existing JMP rel32 (e.g. Steam GameOverlayRenderer.dll hook chain).
        int32_t orig_rel = 0;
        memcpy(&orig_rel, saved_bytes_ + 1, sizeof(orig_rel));
        uint8_t* abs_target = target_ + 5 + orig_rel;
        intptr_t new_rel = reinterpret_cast<intptr_t>(abs_target) -
                           reinterpret_cast<intptr_t>(trampoline_ + 5);
        int32_t new_rel32 = static_cast<int32_t>(new_rel);
        trampoline_[0] = 0xE9;
        memcpy(trampoline_ + 1, &new_rel32, sizeof(new_rel32));
    } else {
        trampoline_[prologue_len_] = 0xE9; // JMP rel32 back to target + prologue_len
        intptr_t back_rel = reinterpret_cast<intptr_t>(target_ + prologue_len_) -
                            reinterpret_cast<intptr_t>(trampoline_ + prologue_len_ + 5);
        int32_t back_rel32 = static_cast<int32_t>(back_rel);
        memcpy(trampoline_ + prologue_len_ + 1, &back_rel32, sizeof(back_rel32));
    }

    DWORD old_prot = 0;
    if (!VirtualProtect(target_, prologue_len_, PAGE_EXECUTE_READWRITE, &old_prot)) {
        VirtualFree(trampoline_, 0, MEM_RELEASE);
        trampoline_ = nullptr;
        target_ = nullptr;
        prologue_len_ = 0;
        return false;
    }

    target_[0] = 0xE9; // JMP rel32 to detour
    intptr_t rel = reinterpret_cast<intptr_t>(detour) - reinterpret_cast<intptr_t>(target_ + 5);
    int32_t rel32 = static_cast<int32_t>(rel);
    memcpy(target_ + 1, &rel32, sizeof(rel32));
    for (size_t i = 5; i < prologue_len_; ++i) {
        target_[i] = 0x90; // NOP sled
    }

    DWORD dummy = 0;
    VirtualProtect(target_, prologue_len_, old_prot, &dummy);
    FlushInstructionCache(GetCurrentProcess(), target_, prologue_len_);
    installed_ = true;
    log_line("InlineHook installed: target=%p detour=%p len=%zu", target, detour, prologue_len);
    return true;
}

void InlineHook::uninstall() {
    if (!installed_) return;
    DWORD old_prot = 0;
    if (VirtualProtect(target_, prologue_len_, PAGE_EXECUTE_READWRITE, &old_prot)) {
        memcpy(target_, saved_bytes_, prologue_len_);
        DWORD dummy = 0;
        VirtualProtect(target_, prologue_len_, old_prot, &dummy);
        FlushInstructionCache(GetCurrentProcess(), target_, prologue_len_);
    }
    if (trampoline_) {
        VirtualFree(trampoline_, 0, MEM_RELEASE);
        trampoline_ = nullptr;
    }
    target_ = nullptr;
    prologue_len_ = 0;
    installed_ = false;
}

} // namespace em2dx
