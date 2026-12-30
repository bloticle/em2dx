#pragma once
#include "campaign_travel.hpp"
#include <bit>

namespace em2dx::net {
struct SurfaceRef {const char* name; uint64_t model; uint8_t stroke;};
struct SurfaceRoom {uint64_t level; unsigned first,count,strokes;};
#include "paint_surfaces.inc"

constexpr SurfaceRoom surfacesFor(uint64_t level) {
    for (auto room:surfaceRooms) if (room.level==level) return room;
    return {};
}

inline uint64_t surfaceManifest(uint64_t h) {
    for (auto room:surfaceRooms) {
        h=(h^room.level)*1099511628211ull;
        for (unsigned i=0;i<room.count;++i) {
            const auto& ref=surfaceRefs[room.first+i];
            h=travel::key(ref.name,h^ref.model^ref.stroke);
        }
    }
    return h;
}

// Bit order is fixed by the local catalog, independent of streamed sectors,
// spawn order and process-local entity IDs. Unknown is never a sketch.
struct Surfaces {
    static constexpr unsigned capacity=96;
    uint32_t known[3]{},painted[3]{};
    // Dense per-room index for resistant surfaces only. Zero means unavailable,
    // 1 is clean and 2..254 encode progress towards the opposite endpoint.
    static constexpr unsigned maxStrokes=56;
    uint8_t stroke[maxStrokes]{};
    bool valid(SurfaceRoom room) const {
        if (!valid(room.count) || room.strokes>maxStrokes) return false;
        for (unsigned k=room.strokes;k<maxStrokes;++k) if (stroke[k]) return false;
        for (unsigned i=0;i<room.count;++i) {
            unsigned k=surfaceRefs[room.first+i].stroke;
            if (k<room.strokes && (stroke[k]==255 || (stroke[k] && get(i)<0))) return false;
        }
        return true;
    }
    bool valid(unsigned count) const {
        if (count>capacity) return false;
        for (unsigned w=0;w<3;++w) {
            if (painted[w]&~known[w]) return false;
            if (count<32 && (known[w]>>count)) return false;
            count=count<32?0:count-32;
        }
        return true;
    }
    unsigned size() const {
        return std::popcount(known[0])+std::popcount(known[1])+std::popcount(known[2]);
    }
    void record(unsigned i,int paint) {
        if (i>=capacity) return;
        auto bit=1u<<(i%32);
        auto w=i/32;
        if (paint==0 || paint==1) known[w]|=bit;
        else known[w]&=~bit;
        if (paint==1) painted[w]|=bit;
        else painted[w]&=~bit;
    }
    int get(unsigned i) const {
        if (i>=capacity || !(known[i/32]&(1u<<(i%32)))) return -1;
        return (painted[i/32]>>(i%32))&1;
    }
    bool operator==(const Surfaces&) const = default;
};
static_assert(sizeof(Surfaces)==80);

struct SurfaceRepair {
    static constexpr unsigned none=Surfaces::capacity;
    uint64_t since[none]{},last{};
    uint32_t sequence{};
    unsigned cursor{};
    bool tracking{};
    Surfaces previous{};

    // A rejected action (e.g. overlapping a player) gets a fresh wait.
    // Rotate candidates so a blocked platform cannot starve the whole room.
    unsigned poll(uint64_t now,uint32_t seq,unsigned count,const Surfaces& host,const Surfaces& local) {
        if (!count || !host.valid(count) || !local.valid(count)) {
            tracking=false;
            return none;
        }
        if (tracking && int32_t(seq-sequence)<=0) return none;
        unsigned selected=none;
        for (unsigned j=0;j<count;++j) {
            unsigned i=(cursor+j)%count;
            int want=host.get(i),have=local.get(i);
            if (want<0 || have<0 || want==have) {
                previous.record(i,-1);
                continue;
            }
            if (!tracking || now-last>300 || previous.get(i)!=want) {
                since[i]=now;
                previous.record(i,want);
            } else if (selected==none && now-since[i]>=600) {
                selected=i;
                since[i]=now;
            }
        }
        if (selected!=none) cursor=(selected+1)%count;
        tracking=true;
        sequence=seq;
        last=now;
        return selected;
    }
};
}
