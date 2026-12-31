#pragma once

#include "coop_players.hpp"
#include "dx9_bridge.hpp"
#include "../core/hook.hpp"
#include <algorithm>

namespace em2dx::coop {

// Cursor3DComponent's PC input listener compares two interned names. Both
// actors inherit MouseCursor and MouseCursorPush, even when PlayerController
// is 1. The camera rotation listener already handles the suffix itself.
class Mouse {
    inline static InlineHook listener_;
    using Object = players::Object;
    using Handler = bool(__thiscall*)(Object, const void*, const char* const*, float, float);
    using Index = int(__thiscall*)(Object, Object);

    static bool __fastcall dispatch(Object self, void*, const void* context,
                                    const char* const* action, float x, float y) {
        auto original = listener_.original<Handler>();
        const char* name = *action;
        if (name && *name=='M') {
            const auto route = for_oswald(name);
            if (route!=Route::Pass) {
                auto pm = players::manager();
                // The listener is the subobject at +0x34, the actor at +0x24.
                // Use the same NiEntityInterface pointer as 0xF08158.
                auto owner = players::field<Object>(self-0x10, 0);
                if (pm && owner && players::read(pm).playable() &&
                    reinterpret_cast<Index>(players::game().at(0x9788A0))(pm, owner+8)==1) {
                    if (route==Route::Ignore) return false;
                    // Borrow this listener's NiFixedString. Neither the shared
                    // event nor the reference counts change during dispatch.
                    action = reinterpret_cast<const char* const*>(self+static_cast<unsigned>(route));
                }
            }
            // Unlocked-cursor edge push (MouseCursorPush / MouseCursorPush2) rotates
            // the camera per frame at 30 Hz in retail. Scale by dt*30 above 30 FPS so
            // camera speed stays identical at 60/90/120/144/240+ FPS.
            if (is_push(name)) {
                const float scale = push_scale(dx9_frame_stats().last_dt_ms);
                x *= scale;
                y *= scale;
            }
        }
        return original(self, context, action, x, y);
    }

public:
    enum class Route { Pass, Ignore, Cursor=0xA0, Push=0xA4 };
    static bool is_push(const char* name) {
        return name && (!std::strcmp(name,"MouseCursorPush") || !std::strcmp(name,"MouseCursorPush2"));
    }
    static float push_scale(float dt_ms) {
        if (!(dt_ms > 0.0f) || dt_ms >= (1000.0f / 30.0f)) return 1.0f;
        return std::clamp(dt_ms * 0.03f, 0.04f, 1.0f);
    }
    static Route for_oswald(const char* name) {
        if (!std::strcmp(name,"MouseCursor") || !std::strcmp(name,"MouseCursorPush"))
            return Route::Ignore;
        if (!std::strcmp(name,"MouseCursor2")) return Route::Cursor;
        if (!std::strcmp(name,"MouseCursorPush2")) return Route::Push;
        return Route::Pass;
    }

    static bool verified(const players::Game& g) {
        return g.base && g.get<uintptr_t>(0x1307060)==g.at(0xF08150) &&
            g.match(0xF08150,"\x83\xEC\x14\x53\x55\x56\x8B\xF1\x8B\x46\xF0") &&
            g.match(0xF08170,"\xE8\x2B\x07\xA7\xFF\x8B\x7C\x24\x2C\x8B\xE8\x8B\x07\x3B\x86\xA0\x00\x00\x00") &&
            g.match(0xF08394,"\x8B\x0F\x3B\x8E\xA4\x00\x00\x00") &&
            g.match(0x9788A0,"\x83\xEC\x0C\x53\x55\x8B\x6C\x24\x18\x56\x8B\x35") &&
            g.get<uintptr_t>(0x9788AC)==g.at(0x1415928) &&
            g.match(0x9788EF,"\x3B\xC5\x74\x19\x47\x81\xC3\x10\x01\x00\x00\x83\xFF\x02");
    }
    static bool install() {
        const auto& g = players::game();
        return verified(g) && listener_.install(reinterpret_cast<void*>(g.at(0xF08150)),
                                                  reinterpret_cast<void*>(&dispatch), 6);
    }
    static void uninstall() { listener_.uninstall(); }
};
} // namespace em2dx::coop
