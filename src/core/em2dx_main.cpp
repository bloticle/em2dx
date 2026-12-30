#include "delta_vfs.hpp"
#include "flight_recorder.hpp"
#include "live_hooks.hpp"
#include "memory_pools.hpp"
#include "mod_manifest.hpp"
#include "pattern_scan.hpp"
#include "settings.hpp"
#include "../costumes/costume_registry.hpp"
#include "../fixes/dx9_bridge.hpp"
#include <windows.h>

namespace em2dx::coop { bool install(); }
namespace em2dx::ui { bool installOptions(); }

namespace {

em2dx::DeltaVFS g_vfs;

bool verify_dem2_image() {
    const char* ngp_str = em2dx::find_ascii_in_module(nullptr, "NumPlaythroughs");
    const char* sng_str = em2dx::find_ascii_in_module(nullptr, "StartNewGame");
    const char* peg_str = em2dx::find_ascii_in_module(nullptr, "PostEndGame");
    em2dx::log_line("Image probe: NumPlaythroughs=%p StartNewGame=%p PostEndGame=%p",
                    static_cast<const void*>(ngp_str),
                    static_cast<const void*>(sng_str),
                    static_cast<const void*>(peg_str));
    return (ngp_str != nullptr && sng_str != nullptr);
}

} // namespace

extern "C" __declspec(dllexport) bool __cdecl em2dx_bootstrap() {
    em2dx::FlightRecorder::instance().install_exception_handler();
    em2dx::log_line("EM2DX bootstrap started (post-OEP).");
    em2dx::load_settings();
    em2dx::CostumeRegistry::instance().register_defaults();
    em2dx::discover_mods(L"mods", g_vfs, em2dx::CostumeRegistry::instance());

    if (!verify_dem2_image()) {
        em2dx::log_line("EM2DX WARNING: image signature mismatch; skipping unsafe hooks.");
        return false;
    }

    const auto& pools = em2dx::memory_pool_targets();
    em2dx::log_line("Target pools (KB): DEFAULT=%u BUCKET=%u LEVEL=%u HAVOK=%u LUA=%u SCALEFORM=%u DECOMP=%u",
                    pools.default_kb, pools.bucket_kb, pools.level_kb,
                    pools.havok_kb, pools.lua_kb, pools.scaleform_kb, pools.decompression_kb);
    em2dx::install_live_hooks();
    em2dx::log_line("NI_OPTIONS: hooks=%d",em2dx::ui::installOptions());
    em2dx::log_line("COOP: hooks=%d",em2dx::coop::install());
    em2dx::install_dx9_bridge();
    em2dx::FlightRecorder::instance().record(0, "BOOT", "em2dx_bootstrap complete");
    return true;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
    }
    return TRUE;
}
