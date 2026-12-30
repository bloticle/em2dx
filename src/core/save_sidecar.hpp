#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace em2dx {

// Non-destructive EM2DX sidecar save (leaves retail Steam save slots intact).
struct SidecarSave {
    uint32_t schema = 1;
    int32_t num_playthroughs = 0;
    std::string equipped_mickey_costume = "default_mickey";
    std::string equipped_oswald_costume = "default_oswald";
    std::vector<std::string> unlocked_costumes;
    bool ngp_achievement_unlocked = false;
};

bool save_sidecar(const SidecarSave& save, const wchar_t* path = L"em2dx_save.json");
bool load_sidecar(SidecarSave& out, const wchar_t* path = L"em2dx_save.json");

} // namespace em2dx
