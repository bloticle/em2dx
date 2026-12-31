#pragma once
#include <windows.h>
#include <cstdint>
#include <cstddef>

namespace em2dx::render_ipc {
// The single producer commits before publication. Section commitment is
// visible to every process mapping the same SEC_RESERVE section. Keep
// committed pages on level changes, so revisiting a level has no cost.
class ArenaCommit {
    uint32_t end_{};
public:
    bool begin(void* base,size_t header,bool demand) {
        end_=demand ? 0 : UINT32_MAX;
        return !demand || VirtualAlloc(base,header,MEM_COMMIT,PAGE_READWRITE)!=nullptr;
    }
    bool ensure(uint8_t* data,uint32_t bytes,uint32_t capacity) {
        if(bytes>capacity) return false;
        if(bytes<=end_) return true;
        constexpr uint32_t chunk=4u<<20;
        const auto high=(bytes+chunk-1)&~(chunk-1);
        const auto next=high>capacity?capacity:high;
        if(!VirtualAlloc(data+end_,next-end_,MEM_COMMIT,PAGE_READWRITE)) return false;
        end_=next;
        return true;
    }
};
}
