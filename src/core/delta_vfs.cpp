#include "delta_vfs.hpp"
#include "flight_recorder.hpp"
#include <algorithm>

namespace em2dx {

void DeltaVFS::clear() {
    mods_.clear();
    resolved_.clear();
    conflicts_.clear();
}

void DeltaVFS::register_mod(const ModManifest& manifest) {
    mods_.push_back(manifest);
}

void DeltaVFS::resolve() {
    resolved_.clear();
    conflicts_.clear();

    std::stable_sort(mods_.begin(), mods_.end(), [](const ModManifest& a, const ModManifest& b) {
        if (a.load_order != b.load_order) return a.load_order < b.load_order;
        return a.id < b.id;
    });

    for (const auto& mod : mods_) {
        for (const auto& patch : mod.patches) {
            auto it = resolved_.find(patch.target_key);
            if (it != resolved_.end()) {
                conflicts_.push_back(DeltaConflict{patch.target_key, it->second.mod_id, mod.id});
                it->second = patch;
                it->second.mod_id = mod.id;
            } else {
                KeyedDelta copy = patch;
                copy.mod_id = mod.id;
                resolved_.emplace(copy.target_key, std::move(copy));
            }
        }
    }

    log_line("DeltaVFS: resolved %zu mods, %zu keyed patches, %zu conflicts.",
             mods_.size(), resolved_.size(), conflicts_.size());
}

const KeyedDelta* DeltaVFS::lookup(const std::string& target_key) const {
    auto it = resolved_.find(target_key);
    return (it != resolved_.end()) ? &it->second : nullptr;
}

} // namespace em2dx
