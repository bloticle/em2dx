#pragma once
#include <cstdint>
#include <cstring>
#include <cstddef>

namespace em2dx::chf {
struct Entry { int32_t hash; uint32_t offset, size; };
static_assert(sizeof(Entry)==12);

// The native binary search orders hashes as signed integers. Validate once
// before publishing the immutable backing store to animation workers.
struct Archive {
    const uint8_t* bytes{};
    uint32_t count{};
    Entry entry(uint32_t i) const {
        Entry e{};
        std::memcpy(&e,bytes+32+i*sizeof(e),sizeof(e));
        return e;
    }
    bool open(const uint8_t* data,size_t size,const void* index,uint32_t n) {
        *this={};
        if (!data || !index || size<32 || !n || n>65535 || n>(size-32)/sizeof(Entry)) return false;
        const uint32_t header[]={0xd67a5f51,n,2,32};
        if (std::memcmp(data,header,sizeof(header)) ||
            std::memcmp(data+32,index,n*sizeof(Entry))) return false;
        Archive candidate{data,n};
        int32_t previous{};
        constexpr uint8_t magic[]={0x57,0xe0,0xe0,0x57,0x10,0xc0,0xc0,0x10};
        for (uint32_t i=0;i<n;++i) {
            const Entry e=candidate.entry(i);
            if ((i && e.hash<=previous) || e.offset<32+n*sizeof(Entry) || e.offset%32 ||
                e.offset>size || e.size<sizeof(magic) || e.size>size-e.offset ||
                e.size>256*1024 || std::memcmp(data+e.offset,magic,sizeof(magic))) return false;
            previous=e.hash;
        }
        *this=candidate;
        return true;
    }
    Entry find(int32_t hash) const {
        uint32_t lo=0,hi=count;
        while (lo<hi) {
            const uint32_t mid=(lo+hi)/2;
            const auto e=entry(mid);
            if (hash==e.hash) return e;
            if (hash<e.hash) hi=mid;
            else lo=mid+1;
        }
        return {};
    }
};
}
