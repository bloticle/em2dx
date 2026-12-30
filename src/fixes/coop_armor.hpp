#pragma once
#include "coop_players.hpp"
#include "../net/dragon_armor.hpp"
#include <string_view>

namespace em2dx::coop::armor {
using players::Object;
using players::field;
using net::DragonArmor;

// The group assignment swaps several left/right meshes. Match the actual
// model rather than group order, entity creation order or a peer-supplied ID.
inline constexpr const char* models[]={
    "leftbelly","righttbelly","lefthead","righthead","leftjaw","rightjaw",
    "lefttail1","righttail1","lefttail2","righttail2","lefttail3","righttail3",
    "leftforearm","rightforearm","lefttorso","righttorso","lefttorsoflap","righttorsoflap"
};
static_assert(sizeof(models)/sizeof(*models)==DragonArmor::count);
inline uint32_t piece(std::string_view path) {
    constexpr std::string_view prefix="ftl_blotworxdragon_01a_dragonboss",suffix="_toon.nif";
    path.remove_prefix(path.find_last_of("/\\")+1);
    if (path.size()<=prefix.size()+suffix.size() ||
        _strnicmp(path.data(),prefix.data(),prefix.size()) ||
        _strnicmp(path.data()+path.size()-suffix.size(),suffix.data(),suffix.size())) return 0;
    path.remove_prefix(prefix.size());path.remove_suffix(suffix.size());
    for (unsigned i=0;i<DragonArmor::count;i++)
        if (path.size()==strlen(models[i]) && !_strnicmp(path.data(),models[i],path.size())) return 1u<<i;
    return 0;
}

inline bool verified(const players::Game& g) {
    return g.base && g.match(0x956718,"\x8b\x0d") && g.get<uintptr_t>(0x95671a)==g.at(0x14159dc) &&
        g.match(0x956733,"\x8d\x54\x24\x10\x52\xe8\x03\x18\x01\x00") &&
        g.match(0x95678d,"\x8b\x44\x24\x14\x85\xc0\x74\x0b\x8b\x40\x04") &&
        g.match(0x967f40,"\x8b\x44\x24\x08\x83\xec\x10\x56\x8d\xb1\x70\x03\x00\x00") &&
        g.match(0x47ac30,"\x53\x8b\x5c\x24\x08\x85\xdb\x75\x04\x33\xc0\x5b\xc3\x56\x8b\x35") &&
        g.get<uintptr_t>(0x47ac40)==g.at(0x13f81dc) &&
        g.match(0x401050,"\x53\x8b\x5c\x24\x08\x8b\x03\x3b\x05") &&
        g.get<uintptr_t>(0x401059)==g.at(0x11fce7c) &&
        g.match(0x9a090e,"\xa3") && g.get<uintptr_t>(0x9a090f)==g.at(0x1415dc4) &&
        g.match(0x9d4b10,"\xa3") && g.get<uintptr_t>(0x9d4b11)==g.at(0x14179a4) &&
        g.match(0x100db3a,"\x8b\x92\xbc\x00\x00\x00\x89\x44\x24\x14\x8b\x44\x24\x1c") &&
        g.match(0x100d408,"\x8b\x90\xd0\x00\x00\x00\x8d\x4c\x24\x14\x51\x8b\xce\xff\xd2") &&
        g.match(0xb692c9,"\x6a\x00\x6a\x01\x8d\x4c\x24\x08\x51\x50\xe8\xf8\xfd\xff\xff") &&
        g.match(0xb69369,"\x6a\x00\x6a\x00\x8d\x4c\x24\x08\x51\x50\xe8\x58\xfd\xff\xff") &&
        g.match(0xb690d0,"\x55\x8b\xec\x83\xe4\xf0\x83\xec\x24\x53\x56\x8b\x75\x08\x57");
}

struct Node {uint32_t id;Node* next;};
struct Engine {
    const players::Game& g;
    Object groups,entities,pathKey,paintKey;
    static bool key(Object prop,const char* expected) {
        auto name=prop?field<const char*>(prop,4):nullptr;
        return name && !strcmp(name,expected);
    }
    bool models_ready() const {
        return entities && key(pathKey,"NIF File Path");
    }
    bool ready() const {
        return groups && models_ready() && key(paintKey,"Is Painted");
    }
    const char* intern(const char* name) const {
        return reinterpret_cast<const char*(__cdecl*)(const char*)>(g.at(0x47ac30))(name);
    }
    void release(const char*& key) const {
        reinterpret_cast<void(__cdecl*)(const char**)>(g.at(0x401050))(&key);
    }
    // ForEachEntityInGroup returns a two-word iterator. Its second word
    // points to the current list node, whose first word is the entity ID.
    Node* first(const char* name) const {
        auto key=intern(name);
        if (!key) return nullptr;
        struct Iterator {Node** head;Node* current;} it{};
        using Find=Iterator*(__thiscall*)(Object,Iterator*,const char**);
        reinterpret_cast<Find>(g.at(0x967f40))(groups,&it,&key);
        release(key);
        return it.current;
    }
    Object resolve(uint32_t id) const {
        using Resolve=Object(__thiscall*)(Object,const uint32_t*);
        return reinterpret_cast<Resolve>(g.at(0x90dfa0))(entities,&id);
    }
    template<class Match>
    uint32_t model(Object actor,Match match) const {
        using Read=void(__thiscall*)(Object,Object,const char**,unsigned);
        auto path=g.get<const char*>(0x11fce7c);
        field<Read>(field<Object>(actor,0),0xbc)(actor,pathKey+4,&path,0);
        if (!path) return 0;
        auto bit=match(std::string_view(path,strnlen(path,512)));
        release(path);
        return bit;
    }
    uint32_t identify(Object actor) const {return model(actor,piece);}
    int painted(Object actor) const {
        using Read=void(__thiscall*)(Object,Object,int*,unsigned);
        int value=0xff; // tolerate both byte and word-sized boolean getters
        field<Read>(field<Object>(actor,0),0xd0)(actor,paintKey+4,&value,0);
        return value;
    }
    void force(Object actor,bool paint) const {
        // Same local call as ForcePainted / ForceSketched with no instigator.
        using Force=void(__cdecl*)(Object,const uint32_t*,int,int);
        uint32_t source=0;
        reinterpret_cast<Force>(g.at(0xb690d0))(actor,&source,paint?1:0,0);
    }
};

struct Roster {
    DragonArmor state{};
    uint32_t ids[DragonArmor::count]{};
    template<class Game>
    bool collect(const Game& game,uint32_t mask) {
        *this={};
        if (!mask) return false;
        for (auto group:{"BlotworxDragonArmorPiecesLeft","BlotworxDragonArmorPiecesRight"}) {
            auto node=game.first(group);
            for (unsigned n=0;node;++n,node=node->next) {
                if (n>=DragonArmor::count || !node->id) return false;
                auto actor=game.resolve(node->id);
                if (!actor) return false;
                auto bit=game.identify(actor);
                if (!bit || (state.known&bit)) return false;
                if (!(mask&bit)) continue;
                auto value=game.painted(actor);
                if (value!=0 && value!=1) return false;
                state.known|=bit;
                if (value) state.painted|=bit;
                for (unsigned i=0;i<DragonArmor::count;++i)
                    if (bit==(1u<<i)) ids[i]=node->id;
            }
        }
        return state.known==mask;
    }
    template<class Game>
    bool apply(const Game& game,uint32_t bit,bool paint) const {
        if (!(bit&state.known) || (bit&(bit-1))) return false;
        for (unsigned i=0;i<DragonArmor::count;++i) if (bit==(1u<<i)) {
            auto actor=game.resolve(ids[i]);
            if (!actor || game.identify(actor)!=bit || game.painted(actor)!=int(!paint)) return false;
            game.force(actor,paint);
            return true; // dispatch may immediately invalidate the roster
        }
        return false;
    }
};
}
