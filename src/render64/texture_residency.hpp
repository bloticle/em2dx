#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

namespace em2dx::render64 {
// Called only after the graphics fence. A blocked 2048-square material
// needs space for its entire mip chain before the first tile can start.
// Keep recently drawn maps for both views, even when a level is streaming.
template<class Maps>
uint64_t reclaim_albedo(Maps& maps,uint64_t used,uint64_t budget,uint64_t requested,uint64_t view) {
    const bool pressure=requested && requested<=budget && requested>budget-used;
    if (pressure ? view%4!=0 : (view%60!=0 || used<=budget*3/4)) return used;
    std::vector<typename Maps::mapped_type*> cold;
    for (auto& [id,map]:maps) {
        if (!map.filteredMip || view-map.filteredMipUse<(pressure?8u:180u)) continue;
        cold.push_back(&map);
    }
    if (pressure) std::sort(cold.begin(),cold.end(),[](auto a,auto b) {
        return a->filteredMipUse<b->filteredMipUse;
    });
    for (auto map:cold) {
        used-=map->filteredMipSize;
        map->filteredMip.Reset();
        map->filteredMipRow=map->filteredMipLevel=0;
        map->filteredMipReady=false;
        if (pressure && requested<=budget-used) break;
    }
    return used;
}
}
