#pragma once
#include "../render64/render_ipc.hpp"

namespace em2dx::scene {
// Present-thread only. The bridge subtracts nested DIP time from the
// original Gamebryo method so its own work is not counted a second time.
struct SubmissionTimes {
    long long snapshot{}, native{}, indexed{}, depthNative{}, depthIndexed{};
    unsigned meshes{}, depthMeshes{};
};
const SubmissionTimes& submission_times();
void measure_submissions(const long long* indexedTicks);
void mark_depth_pass();
struct ReplayProbe {
    uintptr_t caller,properties,lights;
    uintptr_t bindings[10]{};
    bool complete{};
    unsigned before,owned,draws;
    bool begin(const render_ipc::SceneDrawCmd& cmd);
    void finish(const render_ipc::SceneDrawCmd& cmd);
};
void capture_meshes(bool enabled);
bool install();
void uninstall();
// Only valid during the original Gamebryo mesh submission on this thread.
const render_ipc::SceneDrawCmd* current(void* device);
// Identity only, never retained beyond the frame or sent to the helper.
bool current_bound(void* device,float (&sphere)[4]);
uintptr_t current_mesh(void* device);
}
