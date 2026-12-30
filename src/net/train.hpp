#pragma once
#include "campaign_travel.hpp"

namespace em2dx::net {
// Station IDs are independent of the order of the three cards. Each PC
// must find its own enabled local card before invoking its shop callback.
struct Train {
    static constexpr unsigned back=5;
    static constexpr travel::Text names[]={"Train_MSS_Name","Train_OST_Name","Train_BOG_Name","Train_VTL_Name"};
    static constexpr travel::Text maps[]={"meanstreet_south","ost_center","nos_bogeasy","vtl_oasis"};
    unsigned source{},cards[3]{},shown{},available{};
    explicit Train(uint64_t room) {
        for (unsigned i=0;i<4;++i) if (travel::key(maps[i])==room) source=i+1;
    }
    bool add(unsigned index,travel::Text name,bool enabled) {
        if (!source || index>=3 || cards[index]) return false;
        for (unsigned i=0;i<4;++i) if (name==names[i]) {
            if (source==i+1 || (shown&(1u<<i))) return false;
            cards[index]=i+1;
            shown|=1u<<i;
            if (enabled) available|=1u<<i;
            return true;
        }
        return false;
    }
    uint64_t key() const {
        return shown ? 0x545241494e000000ull | (source<<8) | (shown<<4) | available : 0;
    }
    unsigned pick(unsigned button) const {
        if (button==4) return back;
        if (!button || button>3) return 0;
        auto station=cards[button-1];
        return station && (available&(1u<<(station-1))) ? station : 0;
    }
    int index(unsigned station) const {
        if (station && station<back)
            for (unsigned i=0;i<3;++i) if (pick(i+1)==station) return int(i);
        return -1;
    }
};
}
