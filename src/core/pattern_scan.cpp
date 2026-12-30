#include "pattern_scan.hpp"
#include <windows.h>
#include <cstring>
#include <vector>

namespace em2dx {

namespace {

bool parse_pattern(const char* pattern, std::vector<int>& out) {
    out.clear();
    const char* p = pattern;
    while (*p) {
        while (*p == ' ' || *p == '\t') ++p;
        if (!*p) break;
        if (*p == '?') {
            out.push_back(-1);
            ++p;
            if (*p == '?') ++p;
            continue;
        }
        char* end = nullptr;
        unsigned long val = strtoul(p, &end, 16);
        if (end == p || val > 0xFF) return false;
        out.push_back(static_cast<int>(val));
        p = end;
    }
    return !out.empty();
}

} // namespace

uint8_t* find_pattern(uint8_t* base, size_t size, const char* pattern) {
    std::vector<int> sig;
    if (!base || !parse_pattern(pattern, sig) || sig.size() > size) return nullptr;
    const size_t limit = size - sig.size();
    for (size_t i = 0; i <= limit; ++i) {
        bool ok = true;
        for (size_t j = 0; j < sig.size(); ++j) {
            if (sig[j] != -1 && base[i + j] != static_cast<uint8_t>(sig[j])) {
                ok = false;
                break;
            }
        }
        if (ok) return base + i;
    }
    return nullptr;
}

uint8_t* find_pattern_in_module(const wchar_t* module_name, const char* pattern) {
    HMODULE mod = GetModuleHandleW(module_name);
    if (!mod) return nullptr;
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(mod);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(reinterpret_cast<uint8_t*>(mod) + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return nullptr;
    return find_pattern(reinterpret_cast<uint8_t*>(mod), nt->OptionalHeader.SizeOfImage, pattern);
}

const char* find_ascii_in_module(const wchar_t* module_name, const char* needle) {
    if (!needle || !*needle) return nullptr;
    HMODULE mod = GetModuleHandleW(module_name);
    if (!mod) return nullptr;
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(mod);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(reinterpret_cast<uint8_t*>(mod) + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return nullptr;
    auto* base = reinterpret_cast<const uint8_t*>(mod);
    size_t size = nt->OptionalHeader.SizeOfImage;
    size_t nlen = strlen(needle);
    if (nlen > size) return nullptr;
    for (size_t i = 0; i <= size - nlen; ++i) {
        if (memcmp(base + i, needle, nlen) == 0) {
            return reinterpret_cast<const char*>(base + i);
        }
    }
    return nullptr;
}

} // namespace em2dx
