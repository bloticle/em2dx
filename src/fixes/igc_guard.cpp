#include "igc_guard.hpp"
#include "../core/flight_recorder.hpp"
#include <cmath>
#include <cstring>

namespace em2dx {

bool sanitize_bone_matrix(Mat4& mat, const Mat4& fallback, uint32_t frame_index,
                          const char* clip_name, uint32_t bone_index) {
    bool bad = false;
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(mat.m[i])) {
            bad = true;
            break;
        }
    }
    if (bad) {
        memcpy(mat.m, fallback.m, sizeof(mat.m));
        FlightRecorder::instance().record(
            frame_index, "IGC_NAN_BONE",
            clip_name ? clip_name : "unknown_clip",
            static_cast<float>(bone_index), 0.0f, 0.0f, 0.0f);
        log_line("IGC_GUARD: sanitized NaN/Inf bone matrix clip=%s bone=%u frame=%u",
                 clip_name ? clip_name : "unknown_clip", bone_index, frame_index);
    }
    return bad;
}

DeferredReleaseQueue& DeferredReleaseQueue::instance() {
    static DeferredReleaseQueue inst;
    return inst;
}

void DeferredReleaseQueue::enqueue(void* ptr, ReleaseFn fn, uint32_t current_frame) {
    if (!ptr || !fn) return;
    if (count_ >= kMaxEntries) {
        // Release oldest immediately to avoid leaking.
        entries_[0].fn(entries_[0].ptr);
        memmove(&entries_[0], &entries_[1], (count_ - 1) * sizeof(Entry));
        --count_;
    }
    entries_[count_++] = Entry{ptr, fn, current_frame + kDelayFrames};
}

void DeferredReleaseQueue::flush_ready(uint32_t current_frame) {
    uint32_t w = 0;
    for (uint32_t i = 0; i < count_; ++i) {
        if (static_cast<int32_t>(current_frame - entries_[i].ready_frame) >= 0) {
            entries_[i].fn(entries_[i].ptr);
        } else {
            entries_[w++] = entries_[i];
        }
    }
    count_ = w;
}

void DeferredReleaseQueue::flush_all() {
    for (uint32_t i = 0; i < count_; ++i) {
        entries_[i].fn(entries_[i].ptr);
    }
    count_ = 0;
}

} // namespace em2dx
