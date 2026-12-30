#pragma once
#include "coop_armor.hpp"
#include <type_traits>
#include "../net/paint_surfaces.hpp"

namespace em2dx::coop::surfaces {
using players::Object;
using players::field;
using net::SurfaceRef;
using net::SurfaceRoom;
using net::Surfaces;

inline bool verified(const players::Game& g) {
    return armor::verified(g) &&
        g.match(0x95dfad,"\x8d\x71\x60\x57\x8d\x44\x24\x0c\x50\x8b\xce\xe8\xc3\xfc\x04\x00") &&
        g.match(0x95dfef,"\x8b\x51\x04") &&
        g.match(0x9adc80,"\x57\x8b\xf9\x33\xc9\x39\x4f\x0c\x75\x10") &&
        g.match(0x9adca0,"\x8b\x45\x00\x56\x50\xe8\x16\xe4\xfa\xff") &&
        g.match(0x9add09,"\x8b\x44\x24\x14\x89\x70\x08") &&
        g.match(0x1012f9b,"\x8d\x46\x14\xc7\x06") && g.get<uintptr_t>(0x1012fa0)==g.at(0x12b6358) &&
        g.get<uintptr_t>(0x1012fbb)==g.at(0x12b6158) &&
        g.get<uintptr_t>(0x12b635c)==g.at(0x9d38a0) &&
        g.get<uintptr_t>(0x12b63c0)==g.at(0x9d26c0) &&
        g.match(0x9d26c0,"\x33\xc0\x38\x41\x58\x0f\x94\xc0\xc3") &&
        g.match(0xb690f2,"\x0f\xb6\x0d") && g.get<uintptr_t>(0xb690f5)==g.at(0x14260fc) &&
        g.match(0xb69187,"\x0f\xb6\x0d") && g.get<uintptr_t>(0xb6918a)==g.at(0x1417994) &&
        g.match(0xb691a2,"\x8d\x78\xec\x85\xff") &&
        g.match(0xb69201,"\x8b\x50\x04\x53\x51\x8b\xcf\xff\xd2") &&
        g.match(0x9d38a6,"\x8a\x46\x50\x8b\x16") &&
        g.match(0x9d38cb,"\x6a\x00\x6a\xff\x53\x8b\xce\xe8\x99\xec\xff\xff\x84\xc0") &&
        g.match(0x9d2570,"\xa1") && g.get<uintptr_t>(0x9d2571)==g.at(0x1417958) &&
        g.match(0x9d25c9,"\x80\x7c\x24\x20\x01\x0f\x85\xd4\x00\x00\x00") &&
        g.match(0x9d26a8,"\x5f\x5e\x5d\x32\xc0\x5b\x83\xc4\x0c\xc2\x0c\x00") &&
        g.match(0x9d26b4,"\x5f\x5e\x5d\xb0\x01\x5b\x83\xc4\x0c\xc2\x0c\x00") &&
        g.match(0xb69211,"\x0f\xb6\x0d") && g.get<uintptr_t>(0xb69214)==g.at(0x1415dc0) &&
        g.match(0x99f1f6,"\x8a\x44\x24\x0c\x88\x86\x86\x00\x00\x00") &&
        g.match(0x9d3a17,"\x88\x5e\x50\xff\xd2");
}

inline uint64_t modelKey(std::string_view path) {
    uint64_t h=14695981039346656037ull;
    for (char c:path) {
        if (c=='\\') c='/';
        if (c>='A' && c<='Z') c=char(c+32);
        h=(h^uint8_t(c))*1099511628211ull;
    }
    return h;
}

struct Engine {
    const armor::Engine& base;
    Object lookup(const SurfaceRef& ref,uint32_t* resolvedId=nullptr) const {
        // Use the exact entity-name index from 95DF90. Stop before the
        // fallback to a group, which may refer to an unrelated instance.
        struct Iterator {Object map;uint32_t bucket;Object node;} it{};
        using Find=Iterator*(__thiscall*)(Object,Iterator*,const char**);
        const char* name=ref.name;
        reinterpret_cast<Find>(base.g.at(0x9adc80))(base.entities+0x60,&it,&name);
        if (!it.node || it.map!=base.entities+0x60) return nullptr;
        auto key=field<const char*>(it.node,0);
        auto id=field<uint32_t>(it.node,4);
        if (!id || !key || _stricmp(key,name)) return nullptr;
        if (resolvedId) *resolvedId=id;
        return base.resolve(id);
    }
    int value(Object actor,const SurfaceRef& ref,bool restoring=false,Object* checkedBody=nullptr) const {
        if (!actor) return -1;
        auto indices=field<Object>(actor,0x4c);
        auto parts=field<Object*>(actor,0x20);
        auto rigid=base.g.get<uint8_t>(0x1417994);
        auto jigsaw=base.g.get<uint8_t>(0x14260fc);
        if (!indices || !parts || rigid==255 || jigsaw==255 ||
            indices[jigsaw]!=255 || indices[rigid]==255) return -1;
        auto entry=parts[indices[rigid]];
        if (!entry || field<uintptr_t>(entry,0)!=base.g.at(0x12b6158)) return -1;
        auto body=entry-0x14;
        if (field<uintptr_t>(body,0)!=base.g.at(0x12b6358) || field<uint8_t>(body,0x58)) return -1;
        if (!base.model(actor,[&](std::string_view path){return modelKey(path)==ref.model;})) return -1;
        // B6920A still submits the requested state to the scene graph
        // after the rigid body refuses an overlap. Preflight that same
        // native test before asking the game to restore a missing floor.
        if (restoring && !field<uint8_t>(body,0x50)) {
            using Overlap=uint8_t(__thiscall*)(Object,int,int,int);
            if (reinterpret_cast<Overlap>(base.g.at(0x9d2570))(body,1,-1,0)) return -1;
        }
        int paint=base.painted(actor);
        if ((paint!=0 && paint!=1) || paint!=field<uint8_t>(body,0x50)) return -1;
        if (checkedBody) *checkedBody=body;
        return paint;
    }
    void force(Object actor,bool paint) const {base.force(actor,paint);}
};

template<class Scene,class Read=std::nullptr_t>
Surfaces sample(const Scene& scene,SurfaceRoom room,Read read=nullptr) {
    Surfaces out{};
    for (unsigned i=0;i<room.count;++i) {
        const auto& ref=net::surfaceRefs[room.first+i];
        auto actor=scene.lookup(ref);
        Object body=nullptr;
        int solid=scene.value(actor,ref,false,&body);
        out.record(i,solid);
        if constexpr (!std::is_same_v<Read,std::nullptr_t>) {
            if (body && ref.stroke<room.strokes)
                out.stroke[ref.stroke]=read(actor,body,solid);
        }
    }
    return out;
}

template<class Scene>
bool apply(const Scene& scene,SurfaceRoom room,unsigned slot,int wanted) {
    if (slot>=room.count || (wanted!=0 && wanted!=1)) return false;
    const auto& ref=net::surfaceRefs[room.first+slot];
    auto actor=scene.lookup(ref);
    if (!actor || scene.value(actor,ref,wanted==1)!=1-wanted) return false;
    // Resolve again after dispatch since a callback can remove the original actor.
    scene.force(actor,wanted!=0);
    return scene.value(scene.lookup(ref),ref)==wanted;
}
}
