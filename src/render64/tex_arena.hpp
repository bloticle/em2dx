#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>
#include "arena_commit.hpp"

namespace em2dx::render_ipc {

constexpr wchar_t kTexArenaName[] = L"Local\\EM2DX_TexArena_v2";
constexpr uint32_t kTexArenaMagic = 0x31544D45; // "EMT1"
constexpr uint32_t kTexArenaVersion = 2;
constexpr uint32_t kMaxTexAssets = 1024;
constexpr uint32_t kTexDataBytes = 128u * 1024u * 1024u; // 128 MB real EM2 albedo textures

// Values match DXGI_FORMAT for zero-branch upload in em2dx_render64.
enum class TexFormat : uint32_t {
    Unknown = 0,
    R32F = 41, // DXGI_FORMAT_R32_FLOAT for soft-particle depth
    BGRA8 = 87,  // DXGI_FORMAT_B8G8R8A8_UNORM (D3DFMT_A8R8G8B8 / X8R8G8B8)
    RGBA8 = 28,  // DXGI_FORMAT_R8G8B8A8_UNORM
    BC1 = 71,    // DXGI_FORMAT_BC1_UNORM (DXT1)
    BC2 = 74,    // DXGI_FORMAT_BC2_UNORM (DXT3)
    BC3 = 77,    // DXGI_FORMAT_BC3_UNORM (DXT5)
};

struct alignas(16) TexAssetEntry {
    volatile uint32_t ready = 0; // 0 = empty, 1 = writing, 2 = ready
    uint32_t tex_id = 0;         // 1-based slot ID (stored in SceneDrawCmd::material_hash)
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t row_pitch = 0;      // Bytes per row (or block-row for BC1/2/3)
    uint32_t data_bytes = 0;
    TexFormat format = TexFormat::Unknown;
    uint32_t mip_count = 1;
    uint32_t data_offset = 0;    // Offset into TexArena::data
};

struct alignas(16) TexArena {
    uint32_t magic = kTexArenaMagic;
    uint32_t version = kTexArenaVersion;
    volatile uint32_t tex_count = 0;
    volatile uint32_t data_write_cursor = 0;
    TexAssetEntry textures[kMaxTexAssets]{};
    uint8_t data[kTexDataBytes]{};
};

class TexArenaHandle {
public:
    ~TexArenaHandle() { close(); }

    bool open_or_create(const wchar_t* name = kTexArenaName,bool demand=false) {
        close();
        DWORD total_sz = static_cast<DWORD>(sizeof(TexArena));
        mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE | (demand?SEC_RESERVE:0), 0, total_sz, name);
        if (!mapping_) return false;
        bool created = (GetLastError() != ERROR_ALREADY_EXISTS);
        void* p = MapViewOfFile(mapping_, FILE_MAP_ALL_ACCESS, 0, 0, total_sz);
        if (!p) {
            CloseHandle(mapping_);
            mapping_ = nullptr;
            return false;
        }
        arena_ = static_cast<TexArena*>(p);
        if (!pages_.begin(arena_,offsetof(TexArena,data),demand)) {
            close();
            return false;
        }
        if (created) {
            arena_->magic = kTexArenaMagic;
            arena_->version = kTexArenaVersion;
            arena_->tex_count = 0;
            arena_->data_write_cursor = 0;
        } else if (arena_->magic != kTexArenaMagic || arena_->version != kTexArenaVersion) {
            close();
            return false;
        }
        return true;
    }

    void close() {
        if (arena_) {
            UnmapViewOfFile(arena_);
            arena_ = nullptr;
        }
        if (mapping_) {
            CloseHandle(mapping_);
            mapping_ = nullptr;
        }
    }

    bool is_open() const { return arena_ != nullptr; }
    TexArena* get() const { return arena_; }

    bool ensure_data(uint32_t end) {
        return arena_ && pages_.ensure(arena_->data,end,kTexDataBytes);
    }
    bool alloc_slice(uint32_t bytes, uint32_t& out_offset) {
        if (!arena_ || bytes == 0 || bytes > kTexDataBytes) return false;
        uint32_t aligned = (bytes + 15u) & ~15u;
        uint32_t cur = arena_->data_write_cursor;
        if (cur > kTexDataBytes-aligned || !ensure_data(cur+aligned)) return false;
        out_offset = cur;
        arena_->data_write_cursor = cur + aligned;
        return true;
    }

private:
    ArenaCommit pages_;
    HANDLE mapping_ = nullptr;
    TexArena* arena_ = nullptr;
};

} // namespace em2dx::render_ipc
