#pragma once
#include <cstdint>

namespace em2dx {

// Resolves speaker display name from the active BSQ header (with verified fallback overrides
// for the 3 BSQs whose header omitted the real name).
// Returns nullptr to keep retail color label when disabled or not a stripped Gremlin label.
const char* resolve_bsq_speaker_name(const char* bsq_header_name, const char* retail_label,
                                     const char* bsq_filename = nullptr);

const char* resolve_dialog_speaker(const char* label, const char* text, const char* sequence=nullptr);

} // namespace em2dx
