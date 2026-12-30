#pragma once
#include <cstdint>

namespace em2dx::radio {
struct Show {
    static constexpr unsigned start[]={1,5,9,12,16,19};
    unsigned episode{},line{},next{};
    uint64_t due{};
    void tune(uint64_t now) {line=0;due=now+650;}
    void begin(unsigned played,bool postgame) {
        const unsigned count=postgame?5:4;
        episode=next%count;
        for(unsigned n=0;n<count;++n) {
            auto i=(next+n)%count;
            if(!(played&(1u<<i))) {episode=i;break;}
        }
        line=start[episode];
    }
    bool ended(uint64_t now) {
        if(!line) return false;
        if(++line<start[episode+1]) {due=now+140;return false;}
        next=episode+1;
        line=0;due=now+30000;
        return true;
    }
};
}
