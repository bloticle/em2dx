#include "costume_registry.hpp"
#include "../core/flight_recorder.hpp"

namespace em2dx {

CostumeRegistry& CostumeRegistry::instance() {
    static CostumeRegistry inst;
    return inst;
}

void CostumeRegistry::register_defaults() {
    if (!costumes_.empty()) return;
    // Names match subclasses verified in em2wiiu.c & PC packfiles/.
    const CostumeEntry defaults[] = {
        {"default_mickey", "Default", "", "packfiles/default_mickey_costume.pak", "", 0, true, true},
        {"brave_little_tailor", "Brave Little Tailor", "brave_little_tailor", "packfiles/brave_little_tailor_costume.pak", "", 0, true, false},
        {"building_a_building", "Builder", "builder", "packfiles/building_a_building_costume.pak", "", 0, true, false},
        {"fire_fighter", "Fire Fighter", "fire_fighter", "packfiles/fire_fighter_costume.pak", "", 0, true, false},
        {"knight", "Knight", "knight", "", "", 0, true, false},
        {"mad_doctor", "Mad Doctor", "mad_doctor", "", "", 0, true, false},
        {"sorcerers_apprentice", "Sorcerer's Apprentice", "sorcerers_apprentice", "", "", 0, true, false},
        {"track_runner", "Track Runner", "track_runner", "", "", 0, true, false},
        {"touchdown_mickey", "Touchdown", "touchdown_mickey", "", "", 0, true, false},
        {"tron", "Tron", "tron", "", "", 0, true, false},
        {"default_oswald", "Default", "", "packfiles/default_oswald_costume.pak", "", 1, true, true},
    };
    for (const auto& c : defaults) {
        costumes_.push_back(c);
    }
    log_line("CostumeRegistry: registered %zu default costumes (dynamic, unbounded).", costumes_.size());
}

bool CostumeRegistry::register_costume(const CostumeEntry& entry) {
    if (entry.id.empty() || find(entry.id) != nullptr) return false;
    costumes_.push_back(entry);
    return true;
}

const CostumeEntry* CostumeRegistry::find(const std::string& id) const {
    for (const auto& c : costumes_) {
        if (c.id == id) return &c;
    }
    return nullptr;
}

std::string CostumeRegistry::resolve_or_default(const std::string& id, uint32_t character) const {
    if (const auto* c = find(id); c && c->character == character) {
        return c->id;
    }
    return (character == 1) ? "default_oswald" : "default_mickey";
}

void CostumeRegistry::set_unlocked(const std::string& id, bool unlocked) {
    for (auto& c : costumes_) {
        if (c.id == id) {
            c.unlocked = unlocked;
            return;
        }
    }
}

bool CostumeRegistry::is_unlocked(const std::string& id) const {
    const auto* c = find(id);
    return c ? c->unlocked : false;
}

} // namespace em2dx
