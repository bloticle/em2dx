#pragma once
#include <cstdint>
#include <string>
#include <atomic>

namespace em2dx {

enum class SplitScreenMode : uint8_t {
    Vertical = 0,     // Default
    Horizontal = 1,
    DynamicMerge = 2,
    DualMonitor = 3,
};

enum class RenderBackend : uint8_t {
    D3D12 = 0,        // Default
    Vulkan = 1,
    StockD3D9 = 2,    // Safe fallback
};

struct Settings {
    // Video
    uint32_t fps_limit = 0;               // 0 = Unlocked
    bool vsync = false;
    bool hdr = false;
    float fov = 60.0f;
    RenderBackend render_backend = RenderBackend::D3D12;

    // Game
    bool original_gremlin_names = true;   // Single On/Off toggle
    SplitScreenMode split_screen = SplitScreenMode::Vertical;
    bool raw_mouse = true;
    bool enhanced_oswald_ai = true;

    // Online
    uint32_t online_sync_hz = 60;         // Shared tick for 2P Steam Sockets co-op

    // Mods / Editor
    bool safe_mode = false;
};

Settings& settings();
// The menu publishes only committed values to gameplay and network threads.
// JSON stays the fallback until the native Options hooks have initialized.
struct RuntimeOptions {
    std::atomic<unsigned> fps{0}, syncHz{60};
    std::atomic<bool> inviteOnly{false},autoInvite{true},pauseStats{false};
    std::atomic<unsigned> retrySeconds{60};
    std::atomic<bool> joinCamera{true};
    std::atomic<bool> originals{true}, ready{false};
};
inline RuntimeOptions runtimeOptions;
inline unsigned frameLimit() { return runtimeOptions.ready?runtimeOptions.fps.load():settings().fps_limit; }
inline unsigned onlineHz() { return runtimeOptions.ready?runtimeOptions.syncHz.load():settings().online_sync_hz; }
inline bool originalNames() { return runtimeOptions.ready?runtimeOptions.originals.load():settings().original_gremlin_names; }
bool load_settings(const wchar_t* path = L"em2dx.json");
bool save_settings(const wchar_t* path = L"em2dx.json");

} // namespace em2dx
