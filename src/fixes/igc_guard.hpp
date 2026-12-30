#pragma once
#include <cstdint>

namespace em2dx {

struct Mat4 {
    float m[16];
};

// Returns true if matrix was sanitized (contained NaN/Inf).
bool sanitize_bone_matrix(Mat4& mat, const Mat4& fallback, uint32_t frame_index,
                          const char* clip_name, uint32_t bone_index);

// 3-frame deferred release queue for NiAVObject / skin buffers / CostumeAssetSwapTask.
using ReleaseFn = void(*)(void*);

class DeferredReleaseQueue {
public:
    static constexpr uint32_t kDelayFrames = 3;

    static DeferredReleaseQueue& instance();

    void enqueue(void* ptr, ReleaseFn fn, uint32_t current_frame);
    void flush_ready(uint32_t current_frame);
    void flush_all();

private:
    struct Entry {
        void* ptr;
        ReleaseFn fn;
        uint32_t ready_frame;
    };
    static constexpr uint32_t kMaxEntries = 4096;
    Entry entries_[kMaxEntries]{};
    uint32_t count_ = 0;
};

} // namespace em2dx
