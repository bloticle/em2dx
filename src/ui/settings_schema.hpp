#pragma once
#include <cstdint>

namespace em2dx::ui {

enum class SettingControl : uint8_t {
    Toggle = 0,
    Enum = 1,
    Slider = 2,
};

struct SettingDef {
    const char* key;
    const char* label;
    const char* section;
    SettingControl control;
    const char* const* options;
    uint32_t option_count;
};

inline constexpr const char* kFpsOptions[] = {"30", "60", "90", "120", "144", "165", "240", "Unlocked"};
inline constexpr const char* kRendererOptions[] = {"D3D12", "Vulkan"};
inline constexpr const char* kSplitOptions[] = {"Vertical", "Horizontal", "Dynamic", "Dual Monitor"};
inline constexpr const char* kAaOptions[] = {"Off", "TAA", "FXAA"};
inline constexpr const char* kOnOff[] = {"Off", "On"};

// Short native-style labels only. No flavor text.
inline constexpr SettingDef kSettingsMenu[] = {
    {"fps_limit",              "Frame Rate",             "Video",    SettingControl::Enum,   kFpsOptions,      8},
    {"vsync",                  "V-Sync",                 "Video",    SettingControl::Toggle, kOnOff,           2},
    {"renderer_backend",       "Renderer",               "Video",    SettingControl::Enum,   kRendererOptions, 2},
    {"bloom",                  "Bloom",                  "Graphics", SettingControl::Toggle, kOnOff,        2},
    {"fog",                    "Atmospheric Fog",        "Graphics", SettingControl::Toggle, kOnOff,        2},
    {"anti_aliasing",          "Anti-Aliasing",          "Graphics", SettingControl::Enum,   kAaOptions,    3},
    {"original_gremlin_names", "Original Gremlin Names", "Gameplay", SettingControl::Toggle, kOnOff,        2},
    {"split_screen_layout",    "Split-Screen",           "Co-Op",    SettingControl::Enum,   kSplitOptions, 4},
    {"skip_intro_movies",      "Skip Intro",             "System",   SettingControl::Toggle, kOnOff,        2},
};

} // namespace em2dx::ui
