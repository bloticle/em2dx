#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace em2dx {

struct PakEntry {
    uint32_t uncomp_size = 0;
    uint32_t comp_size = 0;
    uint32_t aligned_size = 0;
    uint32_t data_offset = 0; // Absolute file offset inside .pak
    std::string tag;          // e.g. "BSQ", "NIF", "HKX", "" (Lua)
    std::string dir_name;
    std::string file_name;
};

// Verified EM2 PC .pak reader (24-byte entry layout).
class PakReader {
public:
    bool load_index(const wchar_t* path);
    const std::vector<PakEntry>& entries() const { return entries_; }
    const PakEntry* find(const std::string& file_name) const;
    bool read_raw_entry(const PakEntry& entry, std::vector<uint8_t>& out) const;

private:
    std::wstring path_;
    std::vector<PakEntry> entries_;
};

} // namespace em2dx
