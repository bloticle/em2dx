#include "dct_reader.hpp"
#include <cstdio>
#include <cstring>
#include <vector>

namespace em2dx {

bool DctReader::load_file(const wchar_t* path) {
    entries_.clear();
    table_seed_ = 0;

    FILE* f = _wfopen(path, L"rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0x20) {
        fclose(f);
        return false;
    }

    std::vector<uint8_t> data(static_cast<size_t>(sz));
    if (fread(data.data(), 1, data.size(), f) != data.size()) {
        fclose(f);
        return false;
    }
    fclose(f);

    if (memcmp(data.data(), "DICT", 4) != 0) return false;

    memcpy(&table_seed_, data.data() + 0x08, sizeof(uint32_t));
    uint32_t slot_count = 0;
    memcpy(&slot_count, data.data() + 0x10, sizeof(uint32_t));

    if (0x20ull + static_cast<uint64_t>(slot_count) * 12ull > data.size()) return false;

    entries_.reserve(slot_count);
    for (uint32_t i = 0; i < slot_count; ++i) {
        uint32_t base = 0x20u + i * 12u;
        uint32_t ehash = 0, eoff = 0;
        memcpy(&ehash, data.data() + base, 4);
        memcpy(&eoff, data.data() + base + 4, 4);
        if (ehash == 0) continue;

        uint64_t pos = static_cast<uint64_t>(base) + static_cast<uint64_t>(eoff) + 5ull;
        if (pos >= data.size()) continue;
        const char* start = reinterpret_cast<const char*>(data.data() + pos);
        const void* nul = memchr(start, '\0', data.size() - static_cast<size_t>(pos));
        if (!nul) continue;
        size_t len = static_cast<size_t>(static_cast<const char*>(nul) - start);
        entries_.emplace(ehash, std::string(start, len));
    }
    return !entries_.empty();
}

const std::string* DctReader::find_by_hash(uint32_t hash) const {
    auto it = entries_.find(hash);
    return (it != entries_.end()) ? &it->second : nullptr;
}

} // namespace em2dx
