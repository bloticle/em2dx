#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>

namespace em2dx {

// Verified EM2 PC/Vita DCT dictionary reader (offset formula: base + rel_off + 5).
class DctReader {
public:
    bool load_file(const wchar_t* path);
    const std::string* find_by_hash(uint32_t hash) const;
    size_t count() const { return entries_.size(); }
    uint32_t table_seed() const { return table_seed_; }

private:
    uint32_t table_seed_ = 0;
    std::unordered_map<uint32_t, std::string> entries_;
};

} // namespace em2dx
