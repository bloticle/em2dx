#pragma once
#include "delta_vfs.hpp"
#include "../costumes/costume_registry.hpp"
#include <cstdint>
#include <string>

namespace em2dx {

struct ModDiscoveryStats {
    size_t mods_loaded = 0;
    size_t patches_loaded = 0;
    size_t costumes_loaded = 0;
};

// Scans <mods_root>/*/mod.json and <mods_root>/*/costume.json without modifying retail .paks.
ModDiscoveryStats discover_mods(const wchar_t* mods_root, DeltaVFS& vfs, CostumeRegistry& costumes);

} // namespace em2dx
