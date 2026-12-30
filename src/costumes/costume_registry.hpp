#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace em2dx {

struct CostumeEntry {
    std::string id;            // Stable string ID (e.g. "brave_little_tailor", "mod_steampunk_mickey")
    std::string display_name;  // Localized / fallback label
    std::string base_costume;  // Optional vanilla subclass ability inheritance
    std::string pak_or_path;   // VFS path to costume assets
    std::string icon_path;     // Scaleform icon path
    uint32_t character = 0;    // 0 = Mickey, 1 = Oswald
    bool is_vanilla = false;
    bool unlocked = false;
};

class CostumeRegistry {
public:
    static CostumeRegistry& instance();

    void register_defaults();
    bool register_costume(const CostumeEntry& entry);
    const CostumeEntry* find(const std::string& id) const;
    const std::vector<CostumeEntry>& all() const { return costumes_; }
    size_t count() const { return costumes_.size(); }

    // Safe fallback when a save or remote peer references an uninstalled costume.
    std::string resolve_or_default(const std::string& id, uint32_t character) const;

    void set_unlocked(const std::string& id, bool unlocked);
    bool is_unlocked(const std::string& id) const;

private:
    CostumeRegistry() = default;
    std::vector<CostumeEntry> costumes_;
};

} // namespace em2dx
