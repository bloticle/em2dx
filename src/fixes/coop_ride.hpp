#pragma once
#include "coop_mech.hpp"
#include "../net/ride_masks.hpp"

namespace em2dx::coop::ride {
using players::Object;
using players::field;
using net::RideMasks;
using net::RidePhase;

// Accumulate only the five local script values that authorize the mask
// interaction. Missing, mistyped or transitional values leave it disabled.
struct Gate {
    RidePhase phase{};
    int first=-1,top=-1;
    bool accepting{},running{};
    void read(std::string_view name,unsigned kind,Object value) {
        if (kind==1) {
            bool flag=field<unsigned>(value,0)!=0;
            if (name=="spiderBoss_IgnoreHit") accepting=!flag;
            if (name=="spiderBoss_Complete") running=!flag;
            if (name=="spiderBoss_IsFirstStage") first=int(flag);
        } else if (kind==3 && name=="spiderBoss_HasReachedTopPlatform") {
            auto n=field<float>(value,0);
            if (n==0 || n==1) top=int(n);
        } else if (kind==4 && name=="spiderBoss_State") {
            if (auto str=field<Object>(value,0)) {
                auto size=field<unsigned>(str,4)&0x3fffffff;
                if (size==3 && !memcmp(str+12,"low",3)) phase=RidePhase::Active;
                if (size==7 && !memcmp(str+12,"stunned",7)) phase=RidePhase::Stunned;
            }
        }
    }
    bool ready() const {
        return accepting && running && first>=0 && top>=0 && phase!=RidePhase::Unknown;
    }
};

inline bool verified(const players::Game& g) {
    return mech::verified(g) &&
        g.match(0xf8717c,"\x8b\x48\x4c\x85\xc9\x74\x3a\x0f\xb6\x15") &&
        g.get<uintptr_t>(0xf87186)==g.at(0x1417b88) &&
        g.match(0xf87192,"\x8b\x50\x20\x0f\xb6\xc9\x8b\x04\x8a\x85\xc0\x74\x1e") &&
        g.match(0xf8719f,"\x83\xc0\xec\x74\x19\x8d\x88\xd8\x00\x00\x00\xe8\x21\x8e\xfe\xff") &&
        g.match(0xf871b3,"\x8b\xc8\xe8\x66\xba\xff\xff") &&
        g.match(0xf6ffd0,"\x56\x57\x8b\xf9\x33\xf6\x39\x77\x08") &&
        g.match(0xf6ffe8,"\x8b\x02\xff\xd0\x3d") && g.get<uintptr_t>(0xf6ffed)==g.at(0xf849f0) &&
        g.match(0xf827c0,"\x8b\x91\xf8\x00\x00\x00\x8b\x44\x24\x04\x56\x8b\x74\x24\x10\x8b\x36\x89\x34\x82") &&
        g.match(0xf82c2b,"\x39\x83\x1c\x01\x00\x00") &&
        g.match(0xf82c50,"\x8b\x83\xf8\x00\x00\x00\x8d\x04\xa8\x8b\x00") &&
        g.match(0xf82d14,"\xe8\x27\xf2\xa4\xff\x80\x38\x00\x74\x04") &&
        g.match(0x9d1f40,"\x8d\x41\x50\xc3");
}

struct Engine {
    const mech::Engine& game;
    // Same spider component and ordered IDs used by GetPaintedMaskCount.
    // Keep every pointer and entity ID local to this single observation.
    Object spider() const {
        auto id=game.named("SpiderBoss");
        if (!id) id=game.named("mst_maddoctornewride_01a_main_player.mst_maddoctorspider_v3 01.AI_MadDoctorSpider 01");
        auto actor=id?game.resolve(id):nullptr;
        if (!actor) return nullptr;
        auto indices=field<Object>(actor,0x4c);
        auto parts=field<Object*>(actor,0x20);
        auto kind=game.base.g.get<uint8_t>(0x1417b88);
        if (!indices || !parts || kind==255 || indices[kind]==255) return nullptr;
        auto part=parts[indices[kind]];
        if (!part) return nullptr;
        using Find=Object(__thiscall*)(Object);
        return reinterpret_cast<Find>(game.base.g.at(0xf6ffd0))(part+0xd8-0x14);
    }
    const uint32_t* rotators(Object ai) const {
        return ai && field<int>(ai,0x11c)==6?field<const uint32_t*>(ai,0xf8):nullptr;
    }
    int count(Object ai) const {
        using Count=int(__thiscall*)(Object);
        return reinterpret_cast<Count>(game.base.g.at(0xf82c20))(ai);
    }
    bool matches(Object actor,unsigned i) const {
        char expected[]="newrideboss_masktoon_01.nif";
        expected[sizeof(expected)-6]+=char(i);
        return game.base.model(actor,[&](std::string_view path) {
            path.remove_prefix(path.find_last_of("/\\")+1);
            return path.size()==sizeof(expected)-1 && !_strnicmp(path.data(),expected,path.size());
        })!=0;
    }
};

template<class Scene>
RideMasks sample(const Scene& scene,const Gate& gate) {
    if (!gate.ready()) return {};
    auto ai=scene.spider();
    auto ids=scene.rotators(ai);
    if (!ids) return {};
    RideMasks state{63,0,gate.phase,uint8_t(gate.first+2*gate.top)};
    int total=0;
    for (unsigned i=0;i<6;++i) {
        if (!ids[i]) return {};
        for (unsigned j=0;j<i;++j) if (ids[j]==ids[i]) return {};
        auto actor=scene.game.resolve(ids[i]);
        if (!actor || !scene.matches(actor,i)) return {};
        int painted=scene.game.painted(actor);
        if (painted!=0 && painted!=1) return {};
        total+=painted;
        if (painted) state.painted|=uint8_t(1u<<i);
    }
    if (!state.valid() || scene.count(ai)!=total) return {};
    return state;
}

template<class Scene>
bool apply(const Scene& scene,const Gate& gate,RideMasks local,unsigned bit) {
    if (!bit || bit>32 || (bit&(bit-1)) || local.phase!=RidePhase::Active ||
        sample(scene,gate)!=local) return false;
    auto ids=scene.rotators(scene.spider());
    if (!ids) return false;
    unsigned i=0;
    while ((1u<<i)!=bit) ++i;
    auto actor=ids[i]?scene.game.resolve(ids[i]):nullptr;
    bool paint=!(local.painted&bit);
    if (!actor || !scene.matches(actor,i) || scene.game.painted(actor)!=int(!paint)) return false;
    scene.game.force(actor,paint);
    return true;
}
}
