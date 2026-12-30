#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace em2dx {

enum class DeltaTargetKind : uint8_t {
    NifProperty,   // keyed by scenegraph path / node name + property
    BsqEvent,      // keyed by bsq name + event/node ID
    DctString,     // keyed by StringID hash
    IniKey,        // keyed by [Section] + Key
    LuaHook,       // keyed by script path + function name
    EntityField,   // keyed by entity GUID/name + component field
    BinaryBlob,    // SHA-256-guarded bsdiff fallback
};

struct KeyedDelta {
    std::string mod_id;
    DeltaTargetKind kind = DeltaTargetKind::IniKey;
    std::string target_key;   // Unique canonical key, e.g. "ini::[General]::LockedFrameRate"
    std::string value;        // New value or hook payload
    std::string expected_sha; // Used only for BinaryBlob fallback
};

struct DeltaConflict {
    std::string target_key;
    std::string first_mod;
    std::string second_mod;
};

struct ModManifest {
    std::string id;
    std::string name;
    std::string version;
    int32_t load_order = 0;
    std::vector<std::string> deps;
    std::vector<KeyedDelta> patches;
    std::vector<std::string> new_assets; // Loose files for genuinely new content only
};

class DeltaVFS {
public:
    void clear();
    void register_mod(const ModManifest& manifest);
    void resolve();

    const std::vector<DeltaConflict>& conflicts() const { return conflicts_; }
    const KeyedDelta* lookup(const std::string& target_key) const;
    size_t resolved_patch_count() const { return resolved_.size(); }
    size_t mod_count() const { return mods_.size(); }

private:
    std::vector<ModManifest> mods_;
    std::unordered_map<std::string, KeyedDelta> resolved_;
    std::vector<DeltaConflict> conflicts_;
};

} // namespace em2dx
