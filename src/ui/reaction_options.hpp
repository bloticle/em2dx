#pragma once
#include <cstring>

namespace em2dx::ui::reaction {
enum Group : unsigned { Remarks, Combat, Travel, Magic, Recovery, Count };
inline constexpr unsigned all=(1u<<Count)-1;
inline constexpr const wchar_t* keys[Count]={
    L"OswaldRemarks", L"OswaldCombat", L"OswaldTravel", L"OswaldMagic", L"OswaldRecovery"
};

// Only optional Oswald BSQs shared by _Dynamic.pak and Steam's reaction
// component. "Mickey" in these names identifies the subject, not the speaker.
// Keep prompts, alerts, death, requests for help and unrecognized names.
struct Line { const char* name; Group group; };
inline constexpr Line lines[]={
    {"react_Mickeyidle",Remarks}, {"react_bunniesMickey",Remarks},
    {"react_bunniesOswald",Remarks}, {"react_MickeyhitNPC",Remarks},
    {"react_hitbyPlayer",Remarks}, {"react_attacking",Combat},
    {"react_shocking",Combat}, {"react_whilegliding",Travel},
    {"react_tossing",Travel}, {"react_invisible",Magic},
    {"react_indelible",Magic}, {"react_onrespawn",Recovery},
    {"react_onrevive",Recovery}
};
inline bool muted(unsigned enabled,const char* name) {
    if(enabled==all || !name) return false;
    for(const auto& line:lines)
        if(!(enabled&(1u<<line.group)) && !std::strcmp(name,line.name)) return true;
    return false;
}
}
