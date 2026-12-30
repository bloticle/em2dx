#include "ngp_state.hpp"
#include "flight_recorder.hpp"

namespace em2dx {

namespace {
NgpCarryover g_ngp{};
}

NgpCarryover& ngp_state() {
    return g_ngp;
}

void ngp_on_endgame_saved(int32_t slot_index) {
    g_ngp.num_playthroughs += 1;
    log_line("NG+: EndGame saved on slot %d -> NumPlaythroughs=%d", slot_index, g_ngp.num_playthroughs);
}

void ngp_prepare_new_game_plus(int32_t slot_index) {
    g_ngp.ngp_active = true;
    log_line("NG+: Prepared New Game Plus for slot %d (playthrough %d -> YensidsLab.HouseStart)",
             slot_index, g_ngp.num_playthroughs + 1);
}

} // namespace em2dx
