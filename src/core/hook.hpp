#pragma once
#include <cstddef>
#include <cstdint>

namespace em2dx {

// Minimal x86 5-byte relative JMP inline detour (zero external dependencies).
// Callers supply exact prologue length (>= 5 bytes, aligned on instruction boundary).
class InlineHook {
public:
    InlineHook() = default;
    ~InlineHook();

    InlineHook(const InlineHook&) = delete;
    InlineHook& operator=(const InlineHook&) = delete;

    bool install(void* target, void* detour, size_t prologue_len);
    void uninstall();

    bool is_installed() const { return installed_; }
    void* trampoline() const { return trampoline_; }

    template <typename Fn>
    Fn original() const { return reinterpret_cast<Fn>(trampoline_); }

private:
    uint8_t* target_ = nullptr;
    uint8_t* trampoline_ = nullptr;
    uint8_t saved_bytes_[32]{};
    size_t prologue_len_ = 0;
    bool installed_ = false;
};

} // namespace em2dx
