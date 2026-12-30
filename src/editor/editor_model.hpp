#pragma once
#include "../core/delta_vfs.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace em2dx::editor {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct SceneEntity {
    std::string guid;
    std::string name;
    std::string prefab;
    Vec3 position{};
    Vec3 rotation_deg{};
    Vec3 scale{1.0f, 1.0f, 1.0f};
    uint8_t toon_state = 1; // 0 = thinned, 1 = painted
    bool dirty = false;
};

struct TransformEditCmd {
    std::string guid;
    Vec3 old_pos{};
    Vec3 new_pos{};
};

// Minimal live-editor state driving Gamebryo/MouseTrap entities with Undo/Redo & keyed delta export.
class EditorModel {
public:
    void add_entity(const SceneEntity& entity);
    SceneEntity* find(const std::string& guid);
    bool move_entity(const std::string& guid, const Vec3& new_pos);

    bool undo();
    bool redo();

    size_t undo_depth() const { return undo_.size(); }
    size_t redo_depth() const { return redo_.size(); }
    size_t entity_count() const { return entities_.size(); }

    // Exports only modified entities as keyed structural deltas (.em2mod).
    std::vector<KeyedDelta> export_dirty_deltas(const std::string& mod_id) const;

private:
    std::vector<SceneEntity> entities_;
    std::vector<TransformEditCmd> undo_;
    std::vector<TransformEditCmd> redo_;
};

} // namespace em2dx::editor
