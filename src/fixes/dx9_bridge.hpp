#pragma once
#include <cstdint>

namespace em2dx {

struct Dx9FrameStats {
    uint64_t frame_index = 0;
    uint32_t draw_calls = 0;
    uint32_t triangles = 0;
    float last_dt_ms = 0.0f;
    bool shm_connected = false;
};

bool install_dx9_bridge();
void uninstall_dx9_bridge();
const Dx9FrameStats& dx9_frame_stats();

} // namespace em2dx
