#include "gremlin_names.hpp"
#include "../core/settings.hpp"
#include <cstring>
#include <algorithm>
#include <iterator>
#include <string_view>

namespace em2dx {

namespace {

bool is_stripped_gremlin_color(const char* label) {
    if (!label) return false;
    return strcmp(label, "Blue Gremlin") == 0 ||
           strcmp(label, "Green Gremlin") == 0 ||
           strcmp(label, "Purple Gremlin") == 0 ||
           strcmp(label, "Yellow Gremlin") == 0;
}

// Verified voice-line overrides from d:\Repos\em2++\docs\gremlin_color_map.json.
const char* lookup_fallback_by_filename(const char* bsq_filename) {
    if (!bsq_filename) return nullptr;
    if (strcmp(bsq_filename, "MSS_PurpleGremlin_OswaldReact.bsq") == 0) return "Gremlin Herman";
    if (strcmp(bsq_filename, "MSS_PurpleGremlin_ShortCut_MSN.bsq") == 0) return "Gremlin Herman";
    if (strcmp(bsq_filename, "NOS_BlotAlley_Petetronic_BlotworxAttack4.bsq") == 0) return "Gremlin Ditto";
    return nullptr;
}

} // namespace

const char* resolve_bsq_speaker_name(const char* bsq_header_name, const char* retail_label,
                                     const char* bsq_filename) {
    if (!originalNames()) return nullptr;
    if (!is_stripped_gremlin_color(retail_label)) return nullptr;
    if (bsq_header_name && bsq_header_name[0] != '\0' && !is_stripped_gremlin_color(bsq_header_name) &&
        strcmp(bsq_header_name, "Petetronic") != 0) {
        return bsq_header_name;
    }
    return lookup_fallback_by_filename(bsq_filename);
}

namespace {
struct SpeakerLine { uint64_t label, line; const char* name; };
#include "gremlin_lines.inc"
uint64_t fingerprint(const char* s) {
    uint64_t h = 14695981039346656037ULL;
    for (; *s; ++s) h = (h ^ static_cast<unsigned char>(*s)) * 1099511628211ULL;
    return h;
}
}

const char* resolve_dialog_speaker(const char* label, const char* text, const char* sequence) {
    if (!originalNames() || !label || !*label) return nullptr;
    const auto speaker = fingerprint(label);
    auto start = std::lower_bound(std::begin(dialogue), std::end(dialogue), speaker,
        [](const SpeakerLine& e, uint64_t id) { return e.label < id; });
    if (start == std::end(dialogue) || start->label != speaker) return nullptr;
    if (sequence && *sequence) {
        // The sequence table is keyed by stem, while a BSQ reference may
        // carry its directory and extension. Keep localized text verbatim.
        std::string_view stem(sequence);
        const auto slash=stem.find_last_of("/\\");
        if (slash!=stem.npos) stem.remove_prefix(slash+1);
        auto lower=[](unsigned char c) { return c>='A' && c<='Z' ? c+32 : int(c); };
        if (stem.size()>=4 && std::equal(stem.end()-4,stem.end(),".bsq",
                [&](char a,char b){ return lower(a)==b; })) stem.remove_suffix(4);
        uint64_t id=14695981039346656037ULL;
        for (unsigned char c:stem) id=(id^lower(c))*1099511628211ULL;
        for (auto& e:sequences) if (e.label==speaker && e.line==id) return e.name;
    }
    if (!text || !*text) return nullptr;
    // Voice keys are ASCII identifiers. Fold only this grammar, leaving
    // actual dialogue (including localized text) byte-for-byte intact.
    uint64_t line = fingerprint(text);
    const std::string_view value(text);
    if (value.find('_')!=value.npos && std::all_of(value.begin(),value.end(),[](unsigned char c){
            return (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_';
        })) {
        line=14695981039346656037ULL;
        for (unsigned char c:value) line=(line^(c>='A' && c<='Z' ? c+32 : c))*1099511628211ULL;
    }
    auto match = std::lower_bound(start, std::end(dialogue), line,
        [speaker](const SpeakerLine& e, uint64_t id) { return e.label == speaker && e.line < id; });
    return match != std::end(dialogue) && match->label == speaker && match->line == line ? match->name : nullptr;
}

} // namespace em2dx
