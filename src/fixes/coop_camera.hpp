#pragma once
namespace em2dx::coop {
// Presentation is independent of ownership. Both modes keep the two
// players assigned while the script owns the main camera.
struct CameraMode {
    bool shared{};
    bool update(bool multiplayer,bool cutSceneActive,bool storyState,bool sideScroll=false,bool sequence=false) {
        const bool next=multiplayer && (cutSceneActive || storyState || sideScroll || sequence);
        if (next==shared) return false;
        shared=next;
        return true;
    }
    bool overrideView(bool local,bool guest) const {
        return !shared && (local || guest);
    }
};
}
