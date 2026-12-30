#pragma once
#include <cstdint>
#include <cstring>
#include <string_view>

namespace em2dx::scene {
// D3D9 keeps debug information and the compiler's constant table in leading
// COMMENT tokens. Only those two metadata blocks may differ. Compare every
// executable byte including DEF, DCL, the output write masks and END.
inline std::string_view depthInstructions(std::string_view bytes) {
    auto word=[&](size_t offset) {
        uint32_t v;
        std::memcpy(&v,bytes.data()+offset,4);
        return v;
    };
    if (bytes.size()<8 || bytes.size()%4 || word(0)!=0xffff0300u) return {};
    bytes.remove_prefix(4);
    while (bytes.size()>=8 && (word(0)&65535u)==65534u) {
        const uint32_t count=word(0)>>16;
        if (!count || count>0x7fffu || count>(bytes.size()-4)/4) return {};
        if (word(4)!=0x47554244u && word(4)!=0x42415443u) return {}; // DBUG, CTAB
        bytes.remove_prefix(4+4*count);
    }
    // The verified ps_3_0 program has five instructions plus END.
    if (bytes.size()!=80 || word(76)!=65535u) return {};
    return bytes;
}

inline bool sameDepthProgram(std::string_view bound,std::string_view replacement) {
    const auto executable=depthInstructions(bound);
    return !executable.empty() && executable==depthInstructions(replacement);
}

inline bool depthCandidate(uint64_t id,std::string_view file,std::string_view kernel,bool paired) {
    // Several actors, spotlights and liquids share this instruction ID.
    return !paired && id==0x22244c27919ae8e6ull && file=="ZPrepass.fx" && kernel=="depthColor";
}

constexpr bool depthControlBlock(unsigned sample,bool compare,bool disabled) {
    const unsigned block=sample?((sample-1)/30)%4:0;
    return disabled || (compare && (block==1 || block==2));
}
} // namespace em2dx::scene
