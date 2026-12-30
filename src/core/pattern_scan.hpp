#pragma once
#include <cstddef>
#include <cstdint>

namespace em2dx {

// Pattern syntax: space-separated hex bytes with "?" or "??" wildcards.
uint8_t* find_pattern(uint8_t* base, size_t size, const char* pattern);
uint8_t* find_pattern_in_module(const wchar_t* module_name, const char* pattern);
const char* find_ascii_in_module(const wchar_t* module_name, const char* needle);

} // namespace em2dx
