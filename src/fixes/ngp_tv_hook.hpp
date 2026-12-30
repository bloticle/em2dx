#pragma once
#include <cstdint>
#include <atomic>
#include <string>

namespace em2dx {

struct NgpTvPromptSpec {
    const char* bsq_node = "MSN_Gus_TVPrompt";
    const char* level = "MeanStreet_North";
    const char* anchor = "Walt_StatueShape:3";
    const char* trigger = "EM2_MSTN_GusConvoTrigger";
    // Center of the pedestal, derived from the scaled NiMesh bounds.
    float baseX=4.038f, baseY=-3.000f, baseZ=-110.844f;
    const char* lua_entry = "CreateNewGamePlus()";
    uint32_t achievement_string_hash = 0x265b1623; // challenge_1_1_shortdesc: "Start a New Game Plus"
    uint32_t line_leave = 0xd6172c4a;              // mss_gus_027
    uint32_t line_confirm = 0x98d1db53;            // misc_1400
    uint32_t line_keep = 0xca9bc2dd;               // misc_1401
    uint32_t line_sure = 0xd546704f;               // gen_gus_306
    uint32_t line_warn = 0x56b1c90f;               // misc_1399
};

namespace statue {
inline constexpr float x=4.038f, y=-3.921f, z=-104.8f;
inline std::atomic<bool> visible{};
inline std::atomic<unsigned> hint{}; // 0 off, 1 keyboard E, 2 Xbox B, 3 remapped
inline std::atomic<uint64_t> drawnAt{};
inline std::atomic<uint32_t> saveRequests{};

struct Confirmation {
    unsigned slot=~0u;
    int32_t count{};
    uint32_t requests{};
    uint64_t deadline{};
    bool requested{};

    void open(unsigned index,int32_t completed,uint32_t serial,uint64_t now) {
        *this={index,completed,serial,now+300000,false};
    }
    bool observe(unsigned index,int32_t completed,bool startNew,uint32_t serial,
                 bool inNorth,uint64_t now) {
        if (slot==~0u) return false;
        if (index!=slot || now>deadline || completed<count) { *this={}; return false; }
        if (!requested && serial!=requests) {
            requested=true;
            deadline=now+30000;
        }
        if (!requested && !inNorth) { *this={}; return false; }
        if (!requested || !startNew || int64_t(completed)!=int64_t(count)+1) return false;
        *this={};
        return true;
    }
};

// Disarm on every context change. A held Back press cannot trigger
// the interaction when resuming or walking into reach.
struct Use {
    bool armed{};
    uint64_t retry{};
    bool update(bool available,bool down,uint64_t now) {
        if (!available || now<retry) { armed=false; return false; }
        if (!down) { armed=true; return false; }
        if (!armed) return false;
        armed=false;
        retry=now+1500;
        return true;
    }
    static bool inReach(float px,float py,float pz) {
        const float dx=px-x, dz=pz-z;
        return py>=y-.8f && py<=y+1.2f && dx*dx+dz*dz<=2.4f*2.4f;
    }
};
}
const NgpTvPromptSpec& ngp_tv_spec();
// The last story battle writes both values. Arcade replays skip them.
// NumPlaythroughs can be zero on a first clear or positive on a fresh NG+.
constexpr bool should_spawn_walt_statue_tv(int episode,int outro) {
    return episode==4 && outro==1;
}
void trigger_ngp_from_tv(int32_t slot_index);

} // namespace em2dx
