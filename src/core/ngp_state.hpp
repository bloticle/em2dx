#pragma once
#include <cstdint>

namespace em2dx {

// Verified against DEM2_unpacked.exe (0xe850e8/0xe850fd) and em2wiiu.c
// MouseTrap::SaveGameManager::SaveGame_InitialModule::Serialize
struct InitialSaveSlotHeader {
    bool is_empty = true;      // +0x00
    bool start_new_game = false; // +0x01 ("StartNewGame")
    uint8_t pad[2]{};
    int32_t num_playthroughs = 0; // +0x04 ("NumPlaythroughs")
};

struct NgpCarryover {
    int32_t num_playthroughs = 0;
    bool ngp_active = false;
    bool carry_costumes = true;
    bool carry_pins = true;
    bool carry_concept_art = true;
    bool carry_upgrades = true;
    bool carry_tickets = true;
};

NgpCarryover& ngp_state();
void ngp_on_endgame_saved(int32_t slot_index);
void ngp_prepare_new_game_plus(int32_t slot_index);

} // namespace em2dx
