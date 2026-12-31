#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>
#include "arena_commit.hpp"

namespace em2dx::render_ipc {

constexpr wchar_t kAssetArenaName[] = L"Local\\EM2DX_AssetArena_v3";
constexpr uint32_t kAssetArenaMagic = 0x31414D45; // "EMA1"
constexpr uint32_t kAssetArenaVersion = 3;
constexpr uint32_t kMaxMeshAssets = 4096;
constexpr uint32_t kAssetDataBytes = 128u * 1024u * 1024u; // 128 MB real EM2 geometry/texture staging

struct alignas(16) MeshAssetEntry {
    volatile uint32_t ready = 0; // 0 = empty, 1 = writing, 2 = ready
    uint32_t mesh_id = 0;        // 1-based slot ID (matches SceneDrawCmd::mesh_hash)
    uint32_t vb_stride = 0;
    uint32_t vb_bytes = 0;
    uint32_t ib_bytes = 0;
    uint32_t ib_is_32bit = 0;
    int32_t pos_offset = -1;
    int32_t nrm_offset = -1;
    int32_t uv_offset = -1;
    uint32_t pos_type = 0;       // D3DDECLTYPE_FLOAT3 = 2
    uint32_t vb_data_offset = 0; // Offset into AssetArena::data
    uint32_t ib_data_offset = 0; // Offset into AssetArena::data
    volatile uint32_t update_seq = 0; // Bumped when CPU-skinned/dynamic VB updates in place
    uint32_t flags = 0;               // Bit 0 = dynamic VB, bit 1 = paint hose, bit 2 = dynamic IB
    uint32_t _pad0 = 0;
    uint32_t _pad1 = 0;
};

struct alignas(16) AssetArena {
    uint32_t magic = kAssetArenaMagic;
    uint32_t version = kAssetArenaVersion;
    volatile uint32_t mesh_count = 0;
    volatile uint32_t data_write_cursor = 0;
    MeshAssetEntry meshes[kMaxMeshAssets]{};
    uint8_t data[kAssetDataBytes]{};
};

class AssetArenaHandle {
public:
    ~AssetArenaHandle() { close(); }

    bool open_or_create(const wchar_t* name = kAssetArenaName,bool demand=false) {
        close();
        DWORD total_sz = static_cast<DWORD>(sizeof(AssetArena));
        mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE | (demand?SEC_RESERVE:0), 0, total_sz, name);
        if (!mapping_) return false;
        bool created = (GetLastError() != ERROR_ALREADY_EXISTS);
        void* p = MapViewOfFile(mapping_, FILE_MAP_ALL_ACCESS, 0, 0, total_sz);
        if (!p) {
            CloseHandle(mapping_);
            mapping_ = nullptr;
            return false;
        }
        arena_ = static_cast<AssetArena*>(p);
        if (!pages_.begin(arena_,offsetof(AssetArena,data),demand)) {
            close();
            return false;
        }
        if (created) {
            arena_->magic = kAssetArenaMagic;
            arena_->version = kAssetArenaVersion;
            arena_->mesh_count = 0;
            arena_->data_write_cursor = 0;
        } else if (arena_->magic != kAssetArenaMagic || arena_->version != kAssetArenaVersion) {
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
    AssetArena* get() const { return arena_; }

    // Allocates an aligned slice inside data[] (bump allocator, lock-free safe for single producer).
    bool ensure_data(uint32_t end) {
        return arena_ && pages_.ensure(arena_->data,end,kAssetDataBytes);
    }
    bool alloc_slice(uint32_t bytes, uint32_t& out_offset) {
        if (!arena_ || bytes == 0 || bytes > kAssetDataBytes) return false;
        uint32_t aligned = (bytes + 15u) & ~15u;
        uint32_t cur = arena_->data_write_cursor;
        if (cur > kAssetDataBytes-aligned || !ensure_data(cur+aligned)) return false;
        out_offset = cur;
        arena_->data_write_cursor = cur + aligned;
        return true;
    }

private:
    ArenaCommit pages_;
    HANDLE mapping_ = nullptr;
    AssetArena* arena_ = nullptr;
};

} // namespace em2dx::render_ipc
