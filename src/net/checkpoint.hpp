#pragma once
#include <cstdint>
#include <string_view>
#include <array>

namespace em2dx::net::checkpoint {
// Steam SAVEGAME v22 is an uncompressed stream of tagged chunks. Field
// offsets are relative to the chunk payload, not the individual record.
using View=std::string_view;
inline uint32_t word(View data,size_t offset) {
    return uint8_t(data[offset]) | (uint32_t(uint8_t(data[offset+1]))<<8);
}
inline uint32_t number(View data,size_t offset) {
    return word(data,offset)|(word(data,offset+2)<<16);
}
inline uint64_t identity(View data) {
    if (data.size()<16 || number(data,0) || data.substr(4,4)!="EMAG" ||
        number(data,8)!=22 || number(data,12)) return 0;
    data.remove_prefix(16);
    constexpr View names[]={"NumPlaythroughs","LoadState","LoadCallback","MapName",
                            "playerOnePos","playerTwoPos"};
    std::array<View,6> values{};
    bool first=false,scene=false;
    while (data.size()>=16) {
        auto tag=data.substr(0,4);
        auto version=number(data,4),size=number(data,8);
        if (size!=number(data,12) || size>data.size()-16) return 0;
        auto chunk=data.substr(16,size);
        data.remove_prefix(16+size);
        if (tag=="TSAL") {
            if (size || version!=1 || !data.empty() || !first || !scene ||
                values[0].size()!=4 || values[1].size()<2 || values[3].size()<2) return 0;
            uint64_t result=14695981039346656037ull;
            for (size_t i=0;i<values.size();++i) {
                const auto value=values[i];
                if (value.empty()) return 0;
                for (unsigned char ch:value) {
                    if (ch>='A' && ch<='Z' && i) ch+='a'-'A';
                    result=(result^ch)*1099511628211ull;
                }
            }
            return result;
        }
        if (tag!="TSRF" && tag!="SSML") continue;
        bool header=tag=="TSRF";
        if (version!=1 || (header?first:scene)) return 0;
        (header?first:scene)=true;
        for (size_t pos=0;pos<size;) {
            if (size-pos<4) return 0;
            auto len=word(chunk,pos),offset=word(chunk,pos+2);
            auto padded=(len+3u)&~3u;
            if (padded>size-pos || offset<=pos+4 || offset>pos+len) return 0;
            auto label=chunk.substr(pos+4,offset-pos-4);
            auto end=label.find('\0');
            if (end==View::npos || !end) return 0;
            for (unsigned i=header?0:1;i<(header?1:values.size());++i) {
                if (label.substr(0,end)!=names[i]) continue;
                auto value=chunk.substr(offset,pos+len-offset);
                if (!values[i].empty() || value.empty() ||
                    (i && value.find('\0')!=value.size()-1)) return 0;
                values[i]=value;
            }
            pos+=padded;
        }
    }
    return 0;
}
}
