#pragma once
#include "online_game.hpp"
#include "coop_surfaces.hpp"

namespace em2dx::coop::online::vehicles {
inline bool verified(const players::Game& g) {
    return surfaces::verified(g) && driverSupported(g) &&
        g.match(0xa11192,"\x8b\x48\x4c\x85\xc9\x74\x2c\x0f\xb6\x15") &&
        g.get<uintptr_t>(0xa1119c)==g.at(0x14242a8) &&
        g.match(0xa111b5,"\x8d\x48\xec\x85\xc9\x74\x09") &&
        g.get<uintptr_t>(0xa0dcf3)==g.at(0x12991b0) &&
        g.get<uintptr_t>(0xa0dd01)==g.at(0x1298fb0) &&
        g.match(0xa101cb,"\x8b\x86\x04\x01\x00\x00\x8b\x78\x18") &&
        g.match(0xa10284,"\x8d\x97\xf0\x00\x00\x00\x52") &&
        g.match(0xa10149,"\x89\x9e\x28\x02\x00\x00") &&
        g.match(0x801070,"\x8b\x54\x24\x04\x56\x8b\xf1\x8b\x86\xe0\x00\x00\x00") &&
        g.match(0x801089,"\x56\xe8\x61\xfe\xff\xff\x83\xc4\x04\x5e\xc2\x04") &&
        g.get<uintptr_t>(0x1299204)==g.at(0x9f80b0) &&
        g.get<uintptr_t>(0x1299224)==g.at(0x9f8200) &&
        g.match(0x9f81dd,"\x8b\x86\xe0\x00\x00\x00\x8b\x40\x40") &&
        g.match(0x9f832d,"\x8b\x86\xe0\x00\x00\x00\x8b\x40\x44");
}

// In the streamed race bin these are EntityGroups. Only use a unique
// local member. The exact name index remains available for town cars.
inline uint32_t uniqueMember(const armor::Engine& game,const char* name) {
    if (!game.groups || !game.entities) return 0;
    const auto node=game.first(name);
    return node && !node->next?node->id:0;
}
inline const char* motor(unsigned slot) {return slot?"PhysMotor02":"PhysMotor01";}

struct Body {
    Object component{},chassis{};
    unsigned phase{};
};
inline Body resolve(const surfaces::Engine& scene,unsigned slot) {
    // TCY_Autotopia_visit02.lua binds the cars in this order. Use the same
    // component index as Script_StartDriving, never a peer-selected entity.
    const auto name=motor(slot);
    auto actor=scene.lookup({name,0,0});
    if (!actor)
        if (auto id=uniqueMember(scene.base,name)) actor=scene.base.resolve(id);
    if (!actor) return {};
    const auto& g=scene.base.g;
    auto ids=field<Object>(actor,0x4c);
    auto list=field<Object*>(actor,0x20);
    auto tag=g.get<uint8_t>(0x14242a8);
    if (!ids || !list || tag==255 || ids[tag]==255) return {};
    auto entry=list[ids[tag]];
    if (!entry || field<uintptr_t>(entry,0)!=g.at(0x1298fb0)) return {};
    auto car=entry-0x14;
    if (field<uintptr_t>(car,0)!=g.at(0x12991b0) || field<unsigned>(car,0x228)!=slot) return {};
    auto phase=field<unsigned>(car,0x220);
    if (phase!=2) return phase==1?Body{car,nullptr,1}:Body{};
    // Vehicle update A101CB and the dynamic component velocity setters
    // must refer to exactly the same active physics body.
    auto vehicle=field<Object>(car,0x118), bodies=field<Object>(car,0x80);
    auto body=vehicle?field<Object>(vehicle,0x18):nullptr;
    auto data=bodies && field<int>(bodies,0xc)>0?field<Object*>(bodies,8):nullptr;
    if (!body || !data || data[0]!=body || !field<Object>(body,8)) return {car,nullptr,1};
    return {car,body,2};
}
inline cars::Car read(Body b) {
    if (!b.chassis) return {b.phase};
    auto p=[&](unsigned offset){return field<Point>(b.chassis,offset);};
    cars::Car c{2,p(0x120),p(0xf0),p(0x100),p(0x1b0),p(0x1c0)};
    if (!c.valid() || !(distance2(cars::cross(c.x,c.y),p(0x110))<.001f)) return {1};
    return c;
}
inline void apply(const surfaces::Engine& scene,unsigned slot,const cars::Correction& change) {
    const auto& g=scene.base.g;
    const auto& c=change.next;
    if (change.pose) {
        auto body=resolve(scene,slot);
        if (!body.chassis) return;
        // Same aligned hkTransform and hkpRigidBody::setTransform as 9D33FF.
        // SetPosition on the attached player moves the child. Teleporting the
        // vehicle entity instead also resets its pedal/steering timers.
        Vector transform[]={{c.x,0},{c.y,0},{cars::cross(c.x,c.y),0},{c.pos,0}};
        using Set=void(__thiscall*)(Object,const Vector*);
        reinterpret_cast<Set>(g.at(0x801070))(body.chassis,transform);
    }
    auto speed=[&](uintptr_t fn,Point v) {
        auto body=resolve(scene,slot);
        if (!body.chassis) return;
        Vector value{v,0};
        using Set=void(__thiscall*)(Object,const Vector*);
        reinterpret_cast<Set>(g.at(fn))(body.component,&value);
    };
    if (change.linear) speed(0x9f80b0,c.velocity);
    if (change.angular) speed(0x9f8200,c.spin);
}

// The return mask suppresses walking correction only. The pads still drive.
template<class BeforeCorrection>
inline unsigned sync(Replication& peer,cars::History& history,bool driving,unsigned blocked,bool fresh,
                     bool& localOswald,BeforeCorrection race) {
    if (!travel::inAutotopia(peer.level)) return 0;
    const auto& g=players::game();
    armor::Engine game{g,g.get<Object>(0x14159dc),g.get<Object>(0x1415928),nullptr,nullptr};
    surfaces::Engine scene{game};
    cars::Pair here{};
    if (game.entities)
        for (unsigned i=0;i<2;++i) here.slot[i]=read(resolve(scene,i));
    localOswald=here.slot[1].phase!=0;
    unsigned riders=here.riders() | unsigned(driving);
    race(here,game);
    if (peer.host) {
        peer.vehicles=here;
        if (!driving) peer.vehicles.slot[0]={};
        for (unsigned i=0;i<2;++i)
            if ((!fresh || (blocked&(1u<<i))) && peer.vehicles.slot[i].phase) peer.vehicles.slot[i]={1};
        return riders;
    }
    riders|=peer.vehicles.riders() | unsigned(peer.driving);
    if (!peer.raceReady()) {history={};return riders;}
    for (unsigned i=0;i<2;++i) {
        const auto& local=here.slot[i];
        const auto& host=peer.vehicles.slot[i];
        if (!fresh || (blocked&(1u<<i)) || local.phase!=2 || host.phase!=2 || (!i && !driving)) {
            if (i) history={};
            continue;
        }
        auto pos=local.pos;
        if (peer.correction) {
            auto target=i?history.target(local,host,peer.tick,peer.ack,peer.frameHz()):host.pos;
            auto change=cars::plan(local,host,target,peer.frameHz());
            apply(scene,i,change);
            if (i && change.pose) {
                pos=change.next.pos;
                history.applied(peer.ack,cars::sub(pos,local.pos));
            }
        }
        if (i) history.remember(peer.tick+1,{2,pos,local.x,local.y,local.velocity,local.spin});
    }
    return riders;
}
} // namespace em2dx::coop::online::vehicles
