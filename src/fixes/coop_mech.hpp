#pragma once
#include "coop_armor.hpp"
#include "../net/prescott.hpp"

namespace em2dx::coop::mech {
using players::Object;
using players::field;
using net::MechParts;

inline constexpr const char* children[]={
    "PM_ToonFace","PM_ToonFaceLeft","PM_ToonFaceRight","PM_ToonFaceLeft2","PM_ToonFaceRight2"
};
inline constexpr const char* models[]={
    "ftl_prescottsarena_01a_mechfacem_toon.nif","ftl_prescottsarena_01a_mechfacel_toon.nif",
    "ftl_prescottsarena_01a_mechfacer_toon.nif","ftl_prescottsarena_01a_mechfacel2_toon.nif",
    "ftl_prescottsarena_01a_mechfacer2_toon.nif","ftl_cog_01a_toon.nif"
};
inline constexpr const char* gears[]={"CogGroup1","CogGroup3","CogGroup4"};

inline bool verified(const players::Game& g) {
    return armor::verified(g) &&
        g.match(0x90c94c,"\xe8\x7f\xb5\x05\x00") && g.match(0x90c969,"\xe8\x22\x16\x05\x00") &&
        g.match(0x95df90,"\x83\xec\x0c\x56\x57\x8b\x7c\x24\x1c\x8b\x07\x33\xd2") &&
        g.match(0x9b544e,"\x8b\x48\x4c\x85\xc9\x74\x53\x0f\xb6\x15") &&
        g.get<uintptr_t>(0x9b5458)==g.at(0x141749c) &&
        g.match(0x9b545c,"\x8a\x0c\x0a\x80\xf9\xff\x74\x44\x8b\x50\x20\x0f\xb6\xc9\x8b\x04\x8a") &&
        g.match(0x9b5471,"\x8d\x48\xf8\x85\xc9\x74\x30\x8d\x44\x24\x70\x50\xe8\x7e\xf7\xff\xff") &&
        g.match(0x9b5486,"\x83\xc0\x08\x75\x04\x33\xc0\xeb\x15\x50\x8d\x4c\x24\x0c\x51") &&
        g.match(0x9b549b,"\xe8\x20\x73\xfa\xff\x8b\x44\x24\x08") &&
        g.match(0x9b4c00,"\x51\x8b\x44\x24\x08\x53\x55\x56\x8b\x30\x8b\xd9") &&
        g.match(0x95c7c0,"\x83\xec\x0c\x8b\x44\x24\x14\x56\x8d\x71\x1c") &&
        g.match(0xb1d242,"\x6a\x02\xe8\x47\x0c\xdf\xff\x8b\xc8\xe8\x60\xe6\xde\xff\x6a\x00\x68") &&
        g.get<uintptr_t>(0xb1d253)==g.at(0x12bcec0) && g.match(0x12bcec0,"ST_PHYSICAL\0") &&
        g.match(0xb1be4b,"\x53\x56\x57\x8d\x54\x24\x30\x52\x89\x44\x24\x20\x8d\x44\x24\x54\x50") &&
        g.match(0xb1be65,"\xe8\xe6\xfd\xff\xff") &&
        g.match(0xb1bc50,"\x83\xec\x24\x56\x33\xf6\x8d\x44\x24\x2c\x50\x56\x8d\x4c\x24\x18") &&
        g.match(0xb1bc8c,"\x8b\x4c\x24\x40\x3b\xce\x74\x3c\x8b\x54\x24\x48\x8b\x44\x24\x44") &&
        g.match(0xb1bcc8,"\xe8\x93\xfc\xff\xff") && g.match(0xb1bb09,"\xe8\x92\xce\xe4\xff") &&
        g.match(0x96c480,"\x55\x8b\xec\x83\xe4\xf0\x8b\x45\x08\xd9\xee\x83\xec\x20");
}

struct Engine {
    const armor::Engine& base;

    uint32_t named(const char* name) const {
        // Mirror the group-first lookup at 90C900. Never receive an entity
        // name, ID, event payload or instruction address from another PC.
        if (auto node=base.first(name)) return node->next?0:node->id;
        auto key=base.intern(name);
        if (!key) return 0;
        uint32_t id{};
        using Find=uint32_t*(__thiscall*)(Object,uint32_t*,const char**);
        reinterpret_cast<Find>(base.g.at(0x95df90))(base.entities,&id,&key);
        base.release(key);
        return id;
    }
    uint32_t child(uint32_t parent,const char* name) const {
        auto actor=parent?base.resolve(parent):nullptr;
        if (!actor) return 0;
        auto indices=field<Object>(actor,0x4c);
        auto components=field<Object*>(actor,0x20);
        auto kind=base.g.get<uint8_t>(0x141749c);
        if (!indices || !components || kind==255 || indices[kind]==255) return 0;
        auto component=components[indices[kind]];
        if (!component) return 0;
        auto key=base.intern(name);
        if (!key) return 0;
        using Child=Object(__thiscall*)(Object,const char**);
        auto object=reinterpret_cast<Child>(base.g.at(0x9b4c00))(component-8,&key);
        base.release(key);
        if (!object) return 0;
        uint32_t id{};
        using Id=uint32_t*(__thiscall*)(Object,uint32_t*,Object);
        reinterpret_cast<Id>(base.g.at(0x95c7c0))(base.entities,&id,object+8);
        return id;
    }
    Object resolve(uint32_t id) const {return base.resolve(id);}
    bool matches(Object actor,unsigned index) const {
        return base.model(actor,[&](std::string_view path) {
            path.remove_prefix(path.find_last_of("/\\")+1);
            auto expected=models[index<5?index:5];
            return path.size()==strlen(expected) && !_strnicmp(path.data(),expected,path.size());
        })!=0;
    }
    int painted(Object actor) const {return base.painted(actor);}
    void force(Object actor,bool paint) const {base.force(actor,paint);}
    void contact(Object face) const {
        // StimulusEntity, B1BD00. Use the local plate position, a neutral
        // amount, no source and no alias. The script rechecks all five
        // plates and runs its own hit reaction, pickups and repaint.
        struct alignas(16) Vec {float x,y,z,w;};
        Vec center{},direction{0,1,0,0};
        using Get=void(__cdecl*)(Object,Vec*);
        reinterpret_cast<Get>(base.g.at(0x96c480))(face,&center);
        auto alias=base.g.get<const char*>(0x11fce7c);
        using Send=void(__cdecl*)(unsigned,float,const Vec*,const Vec*,Object,Object,int,const char**);
        reinterpret_cast<Send>(base.g.at(0xb1bc50))(2,0.f,&center,&direction,nullptr,face,0,&alias);
    }
};

struct Roster {
    MechParts state{};
    uint32_t ids[MechParts::count]{};
    template<class Game>
    bool read(const Game& game,unsigned first,unsigned end) {
        auto parent=first==0?game.named("AI_Mech 01"):0;
        unsigned painted=0,known=0;
        for (unsigned i=first;i<end;i++) {
            auto id=i<5?game.child(parent,children[i]):game.named(gears[i-5]);
            if (!id) return false;
            for (unsigned j=0;j<i;++j) if (ids[j]==id) return false;
            auto actor=game.resolve(id);
            if (!actor || !game.matches(actor,i)) return false;
            int value=game.painted(actor);
            if (value!=0 && value!=1) return false;
            ids[i]=id;
            known|=1u<<i;
            if (value) painted|=1u<<i;
        }
        state.known|=uint16_t(known);
        state.painted|=uint16_t(painted);
        return true;
    }
    template<class Game>
    void collect(const Game& game,bool poweredKnown) {
        *this={};
        read(game,0,5);
        if (poweredKnown) read(game,5,8);
    }
    template<class Game>
    bool apply(const Game& game,net::MechRepair::Request request) const {
        if (request.finish==net::MechExit::Paint) {
            if (!request.paint || request.hit || request.beforeHit ||
                (state.known&MechParts::cogs)!=MechParts::cogs ||
                (MechParts::cogs&~state.painted)!=request.bit) return false;
        } else if (request.finish!=net::MechExit::None &&
                   (request.finish!=net::MechExit::Thinner || request.hit!=3)) return false;
        if (request.bit&MechParts::cogs) {
            for (unsigned i=5;i<8;++i) {
                auto cog=game.resolve(ids[i]);
                if (!cog || !game.matches(cog,i) || game.painted(cog)!=((state.painted>>i)&1)) return false;
            }
        }
        if (request.hit || request.beforeHit || (request.bit&MechParts::faces)) {
            if ((state.known&MechParts::faces)!=MechParts::faces ||
                ((request.hit || request.beforeHit) && request.paint) ||
                request.hit>3 || request.beforeHit>3 ||
                (request.hit==3 && request.finish!=net::MechExit::Thinner)) return false;
            if (request.hit && (request.bit || request.beforeHit || (state.painted&MechParts::faces))) return false;
            if (request.beforeHit && !(request.bit&state.painted&MechParts::faces)) return false;
            for (unsigned i=0;i<5;++i) {
                auto face=game.resolve(ids[i]);
                if (!face || !game.matches(face,i) || game.painted(face)!=((state.painted>>i)&1)) return false;
            }
        }
        if (request.hit) {
            auto face=game.resolve(ids[0]);
            if (!face) return false;
            game.contact(face);
            return true;
        }
        for (unsigned i=0;i<8;++i) if (request.bit==(1u<<i) && (state.known&request.bit)) {
            auto actor=game.resolve(ids[i]);
            if (!actor || !game.matches(actor,i) || game.painted(actor)!=int(!request.paint)) return false;
            game.force(actor,request.paint);
            return true;
        }
        return false;
    }
};
}
