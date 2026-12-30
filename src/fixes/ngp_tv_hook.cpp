#include "ngp_tv_hook.hpp"
#include "../core/flight_recorder.hpp"
#include "../core/ngp_state.hpp"
#include "../core/save_sidecar.hpp"

namespace em2dx {

const NgpTvPromptSpec& ngp_tv_spec() {
    static const NgpTvPromptSpec kSpec{};
    return kSpec;
}

void trigger_ngp_from_tv(int32_t slot_index) {
    ngp_prepare_new_game_plus(slot_index);

    SidecarSave save{};
    load_sidecar(save);
    if (save.num_playthroughs < ngp_state().num_playthroughs) {
        save.num_playthroughs = ngp_state().num_playthroughs;
    }
    if (!save.ngp_achievement_unlocked) {
        save.ngp_achievement_unlocked = true;
        log_line("NG+: Unlocked restored achievement challenge_1_1_shortdesc (0x%08X)",
                 ngp_tv_spec().achievement_string_hash);
    }
    save_sidecar(save);
}

} // namespace em2dx
