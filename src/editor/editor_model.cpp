#include "editor_model.hpp"
#include <cstdio>

namespace em2dx::editor {

void EditorModel::add_entity(const SceneEntity& entity) {
    entities_.push_back(entity);
}

SceneEntity* EditorModel::find(const std::string& guid) {
    for (auto& e : entities_) {
        if (e.guid == guid) return &e;
    }
    return nullptr;
}

bool EditorModel::move_entity(const std::string& guid, const Vec3& new_pos) {
    auto* e = find(guid);
    if (!e) return false;
    undo_.push_back(TransformEditCmd{guid, e->position, new_pos});
    redo_.clear();
    e->position = new_pos;
    e->dirty = true;
    return true;
}

bool EditorModel::undo() {
    if (undo_.empty()) return false;
    TransformEditCmd cmd = undo_.back();
    undo_.pop_back();
    if (auto* e = find(cmd.guid)) {
        e->position = cmd.old_pos;
        redo_.push_back(cmd);
        return true;
    }
    return false;
}

bool EditorModel::redo() {
    if (redo_.empty()) return false;
    TransformEditCmd cmd = redo_.back();
    redo_.pop_back();
    if (auto* e = find(cmd.guid)) {
        e->position = cmd.new_pos;
        e->dirty = true;
        undo_.push_back(cmd);
        return true;
    }
    return false;
}

std::vector<KeyedDelta> EditorModel::export_dirty_deltas(const std::string& mod_id) const {
    std::vector<KeyedDelta> out;
    for (const auto& e : entities_) {
        if (!e.dirty) continue;
        char val[96]{};
        snprintf(val, sizeof(val), "%.4f,%.4f,%.4f", e.position.x, e.position.y, e.position.z);
        out.push_back(KeyedDelta{
            mod_id,
            DeltaTargetKind::EntityField,
            "entity::" + e.guid + "::position",
            val,
            "",
        });
    }
    return out;
}

} // namespace em2dx::editor
