#include "pak_reader.hpp"
#include <cstdio>
#include <cstring>

namespace em2dx {

namespace {

std::string read_cstr_bounded(const std::vector<uint8_t>& data, uint64_t off) {
    if (off >= data.size()) return {};
    const char* s = reinterpret_cast<const char*>(data.data() + off);
    const void* nul = memchr(s, '\0', data.size() - static_cast<size_t>(off));
    if (!nul) return {};
    return std::string(s, static_cast<size_t>(static_cast<const char*>(nul) - s));
}

std::string decode_reversed_fourcc(const uint8_t tag[4]) {
    std::string out;
    for (int i = 3; i >= 0; --i) {
        if (tag[i] != 0) out.push_back(static_cast<char>(tag[i]));
    }
    return out;
}

} // namespace

bool PakReader::load_index(const wchar_t* path) {
    path_.clear();
    entries_.clear();

    FILE* f = _wfopen(path, L"rb");
    if (!f) return false;

    uint8_t hdr[0x24]{};
    if (fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr)) {
        fclose(f);
        return false;
    }
    if (memcmp(hdr, "PAK ", 4) != 0) {
        fclose(f);
        return false;
    }

    uint32_t data_off = 0;
    uint32_t count = 0;
    memcpy(&data_off, hdr + 0x10, 4);
    memcpy(&count, hdr + 0x20, 4);

    if (data_off > 64u * 1024u * 1024u || count > 200000u) {
        fclose(f);
        return false;
    }

    // The table size excludes the fixed 32-byte archive prefix.
    data_off += 32;
    if (0x24ull + uint64_t(count)*24 > data_off) { fclose(f); return false; }
    // Read the complete entry and string tables.
    std::vector<uint8_t> table(data_off);
    fseek(f, 0, SEEK_SET);
    if (fread(table.data(), 1, table.size(), f) != table.size()) {
        fclose(f);
        return false;
    }
    fclose(f);

    const uint64_t str_base = 0x24ull + static_cast<uint64_t>(count) * 24ull;
    if (str_base > table.size()) return false;

    entries_.reserve(count);
    uint64_t cur_off = data_off;
    for (uint32_t i = 0; i < count; ++i) {
        size_t pos = 0x24u + static_cast<size_t>(i) * 24u;
        PakEntry e{};
        uint32_t dir_off = 0, name_off = 0;
        uint8_t tag_raw[4]{};
        memcpy(&e.uncomp_size, table.data() + pos + 0, 4);
        memcpy(&e.comp_size, table.data() + pos + 4, 4);
        memcpy(&e.aligned_size, table.data() + pos + 8, 4);
        memcpy(&dir_off, table.data() + pos + 12, 4);
        memcpy(tag_raw, table.data() + pos + 16, 4);
        memcpy(&name_off, table.data() + pos + 20, 4);

        if (cur_off > UINT32_MAX || e.comp_size > e.aligned_size) {
            entries_.clear();
            return false;
        }
        e.data_offset = static_cast<uint32_t>(cur_off);
        e.tag = decode_reversed_fourcc(tag_raw);
        e.dir_name = read_cstr_bounded(table, str_base + dir_off);
        e.file_name = read_cstr_bounded(table, str_base + name_off);
        entries_.push_back(std::move(e));
        cur_off += e.aligned_size;
    }

    path_ = path;
    return true;
}

const PakEntry* PakReader::find(const std::string& file_name) const {
    for (const auto& e : entries_) {
        if (e.file_name == file_name) return &e;
    }
    return nullptr;
}

bool PakReader::read_raw_entry(const PakEntry& entry, std::vector<uint8_t>& out) const {
    out.clear();
    if (path_.empty() || entry.comp_size == 0) return false;
    FILE* f = _wfopen(path_.c_str(), L"rb");
    if (!f) return false;
    if (_fseeki64(f, entry.data_offset, SEEK_SET) != 0) {
        fclose(f);
        return false;
    }
    out.resize(entry.comp_size);
    size_t got = fread(out.data(), 1, out.size(), f);
    fclose(f);
    return got == out.size();
}

} // namespace em2dx
