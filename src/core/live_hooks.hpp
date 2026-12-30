#pragma once
#include <cstdint>

namespace em2dx {

struct LiveHookStatus {
    bool save_initial_serialize = false;
    bool chf_loader = false;
    bool save_endgame = false;
    bool set_max_fps = false;
    bool dialog_speaker = false;
    bool igc_bone_guard = false;
    bool costume_unlock = false;
    bool costume_pack_name = false;
};

const LiveHookStatus& install_live_hooks();
void uninstall_live_hooks();
bool native_timing_probe();
uint32_t ink_launch(const float* position);
bool motion_roles_needed();
void set_motion_players(uintptr_t mickey,uintptr_t oswald,bool ai);
void motion_trace_frame(unsigned frame,bool finished);

} // namespace em2dx
