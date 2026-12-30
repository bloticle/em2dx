#pragma once
#include <cstdint>

namespace em2dx::ui {

// Native Scaleform GFx panel IDs (reusing retail EM2 assets/fonts/styles).
enum class PanelId : uint8_t {
    Settings = 0,
    Lobby = 1,
    TextChat = 2,
    PingWheel = 3,
    CostumeSelect = 4,
    ModMarket = 5,
    OswaldCommandWheel = 6,
};

struct IScaleformBridge {
    virtual ~IScaleformBridge() = default;
    virtual bool show_panel(PanelId id) = 0;
    virtual void hide_panel(PanelId id) = 0;
    virtual bool invoke_str(const char* method, const char* arg) = 0;
    virtual bool invoke_num(const char* method, double arg) = 0;
};

} // namespace em2dx::ui
