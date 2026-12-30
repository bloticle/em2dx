#pragma once
#include "online_game.hpp"
#include "coop_ride.hpp"
#include "coop_strokes.hpp"
#include "coop_life.hpp"
#include <string_view>

namespace em2dx::coop::online {
bool arenaGameplay();
inline Fight fightFor(std::string_view name) {
    auto prefix=[&](const char* p) {
        const auto count=strlen(p);
        return name.size()>=count && !_strnicmp(name.data(),p,count);
    };
    if (prefix("ftl_blotworxdragon")) return Fight::Dragon;
    if (prefix("ftl_prescottsarena")) return Fight::Prescott;
    if (prefix("mst_newride") || prefix("mst_maddoctornewride")) return Fight::Ride;
    return Fight::None;
}
// Steam GetHealth 9C5580 and SetHealth 9C54F0 use the integer property
// dispatch on the local actor. Never take an address or property from a peer.
inline Health syncHealth(unsigned i,Health authority) {
    const auto& g=players::game();
    if (i>=2 || !g.match(0x9c554d,"\x8b\x10\x8b\x92\x0c\x01\0\0\x6a\0\x51") ||
        !g.match(0x9c55d1,"\x8b\x10\x8b\x92\xcc\0\0\0\x6a\0\x8d\x4c") ||
        !g.match(0x9c63ae,"\xa3") || g.get<uintptr_t>(0x9c63af)!=g.at(0x1417740) ||
        !g.match(0x9c6447,"\xa3") || g.get<uintptr_t>(0x9c6448)!=g.at(0x1417744)) return {};
    auto health=g.get<Object>(0x1417740),maximum=g.get<Object>(0x1417744);
    if (!health || !maximum) return {};
    auto h=field<const char*>(health,4), m=field<const char*>(maximum,4);
    if (!h || !m || strcmp(h,"Health") || strcmp(m,"MaxHealth")) return {};
    using Read=void(__thiscall*)(Object,Object,int*,unsigned);
    using Write=void(__thiscall*)(Object,Object,int,unsigned);
    auto read=[&](Object key) {
        int value=-1;
        if (auto actor=entity(i))
            field<Read>(field<Object>(actor,0),0xcc)(actor,key+4,&value,0);
        return value;
    };
    int maxValue=read(maximum);
    if (maxValue<1 || maxValue>1024) return {};
    int current=read(health);
    if (current<0 || current>maxValue) return {};
    Health local{uint16_t(current),uint16_t(maxValue)};
    if (authority.reconcile(local)) {
        if (auto actor=entity(i))
            field<Write>(field<Object>(actor,0),0x10c)(actor,health+4,authority.current,0);
    }
    return local;
}

// Run before prediction. Preserve each actor's lifecycle over same-room
// retries, but require consecutive fresh snapshots for any game call.
inline unsigned syncLives(Replication& peer,LifeSync& life,uint64_t now,bool fresh) {
    static const bool supported=puddle::verified(players::game());
    if (!supported) return 0;
    life.bind(peer.session,peer.level);
    LifePhase local[2]{puddle::inspect(0).phase,puddle::inspect(1).phase};
    unsigned blocked=0;
    for (unsigned i=0;i<2;++i) {
        auto& remote=peer.lives.player[i];
        if (peer.host) remote=life.host[i].observe(local[i]);
        if (remote.busy() || Life{0,local[i]}.busy()) blocked|=1u<<i;
    }
    if (!peer.host) for (unsigned i=0;i<2;++i) {
        auto& guest=life.guest[i];
        const auto authority=peer.lives.player[i];
        bool eligible=fresh && peer.session && peer.together() &&
            peer.lives.player[1-i].up() && local[1-i]==LifePhase::Up;
        if (eligible && authority.phase==LifePhase::Down && local[i]==LifePhase::Up) {
            // The host must have actually run out of health. Let the game
            // enter its own state without synthesizing a lethal damage event.
            eligible=fallAllowed(peer.world.players[i],syncHealth(i,{}),
                                 peer.world.players[1-i],syncHealth(1-i,{}));
        }
        auto action=guest.poll(now,peer.received,authority,local[i],eligible);
        if (action!=LifeAction::None && puddle::dispatch(i,action)) {
            guest.dispatched(action);
            log_line("ONLINE: life transition player=%u serial=%u action=%u",i+1,
                     unsigned(authority.serial),unsigned(action));
        }
    }
    // One neutral boundary frame also flushes any pre-respawn action
    // history that arrived alongside the first living snapshot.
    auto previous=life.blocked;
    if (previous!=blocked)
        log_line("ONLINE: life lock=%u local=%u/%u host=%u/%u",blocked,unsigned(local[0]),
                 unsigned(local[1]),unsigned(peer.lives.player[0].phase),unsigned(peer.lives.player[1].phase));
    life.blocked=blocked;
    return blocked|previous;
}

// HKS global table read only. The host cannot run script, name a key or
// write quest, boss or save flags. A phase change needs the native events.
struct ScriptSlots { Object slots{}; unsigned n{}; };
inline ScriptSlots scriptSlots() {
    const auto& g=players::game();
    if (!g.match(0x90de90,"\xa1") ||
        g.get<uintptr_t>(0x90de91)!=g.at(0x1415700) || !g.match(0x90de95,"\x85\xc0") ||
        !g.match(0x90de20,"\x8b\x54\x24\x08\x53\x56\x8b\x74\x24\x0c\x8b\x5e\x3c\x57\x8b\x7e\x38") ||
        !g.match(0x914480,"\x8b\x41\x14\x53\x55\x56\x57\x85\xc0\x74\x46") ||
        !g.match(0x91ff81,"\x39\x58\x08\x75\x64\x8b\x50\x04\x81\xe2\xff\xff")) return {};
    auto script=g.get<Object>(0x1415700);
    auto vm=script?field<Object>(script,4):nullptr;
    if (!vm || field<unsigned>(vm,0x38)!=5) return {};
    auto table=field<Object>(vm,0x3c);
    if (!table) return {};
    auto slots=field<Object>(table,0x14);
    auto n=field<unsigned>(table,0x10)+1;
    if (!slots || !n || (n&(n-1)) || n>131072) return {};
    return {slots,n};
}
inline void readFight(Encounter& out,bool& armorReady,ride::Gate& gateState) {
    if (out.fight==Fight::None) return;
    const auto [slots,n]=scriptSlots();
    for (unsigned j=0;j<n;j++) {
        auto slot=slots+16*j;
        unsigned kind=field<unsigned>(slot,8);
        if ((kind!=3 && kind!=1 && !(kind==4 && out.fight==Fight::Ride)) || field<unsigned>(slot,0)!=4) continue;
        auto key=field<Object>(slot,4);
        if (!key) continue;
        unsigned size=field<unsigned>(key,4)&0x3fffffff;
        if (!size || size>64) continue;
        if (out.fight==Fight::Ride) {
            gateState.read({reinterpret_cast<const char*>(key+12),size},kind,slot+12);
            if (kind==4) continue;
        }
        constexpr char gate[]="blotworxDragonShouldNoticePaintStatusChange";
        if (out.fight==Fight::Dragon && kind==1 && size==sizeof(gate)-1 && !memcmp(key+12,gate,size))
            armorReady=field<unsigned>(slot,12)!=0;
        for (unsigned k=0;k<fieldCount;k++) {
            auto f=fields[k];
            if (f.fight!=out.fight || size!=strlen(f.name) || memcmp(key+12,f.name,size)) continue;
            float value=kind==3?field<float>(slot,12):float(field<unsigned>(slot,12)!=0);
            if (std::abs(value)<=100000.f) {out.present|=1u<<k;out.values[k]=value;}
            break;
        }
    }
}

struct EncounterMonitor {
    uint64_t next{},since{};
    uint32_t persistent{};
    bool warning{};
    SurfaceRepair scenery{};
    StrokeRepair strokesPending{};
    unsigned presentSurfaces{};
    void syncSurfaces(Replication& peer,uint64_t now,unsigned blocked) {
        const auto room=surfacesFor(peer.level);
        const auto& g=players::game();
        static const bool supported=surfaces::verified(g);
        if (!supported || !room.count || blocked || !g.get<Object>(0x13f81dc)) {
            scenery.tracking=strokesPending.tracking=false;
            if (peer.host) peer.surfaces={};
            return;
        }
        armor::Engine game{g,g.get<Object>(0x14159dc),g.get<Object>(0x1415928),
                           g.get<Object>(0x1415dc4),g.get<Object>(0x14179a4)};
        if (!game.ready()) {
            scenery.tracking=strokesPending.tracking=false;
            if (peer.host) peer.surfaces={};
            return;
        }
        surfaces::Engine scene{game};
        static const bool counters=strokes::verified(g);
        const auto local=surfaces::sample(scene,room,[](Object actor,Object body,int solid) {
            return counters?strokes::read(actor,body,solid).sample():uint8_t{};
        });
        if (presentSurfaces!=local.size()) {
            presentSurfaces=local.size();
            log_line("ONLINE: static paint level=%llx present=%u/%u",room.level,presentSurfaces,room.count);
        }
        if (peer.host) {
            peer.surfaces=local;
            return;
        }
        auto i=scenery.poll(now,peer.received,room.count,peer.surfaces,local);
        if (i==SurfaceRepair::none) {
            if (!counters) return;
            auto slot=strokesPending.poll(now,peer.received,room,peer.surfaces,local);
            if (slot==StrokeRepair::none) return;
            const auto& ref=surfaceRefs[room.first+slot];
            auto have=local.stroke[ref.stroke],want=peer.surfaces.stroke[ref.stroke];
            if (strokes::adjust(scene,ref,local.get(slot),have,want))
                log_line("ONLINE: stroke request slot=%u from=%u target=%u",slot,unsigned(have),unsigned(want));
            return;
        }
        strokesPending.tracking=false;
        auto want=peer.surfaces.get(i);
        bool confirmed=surfaces::apply(scene,room,i,want);
        log_line("ONLINE: static paint request slot=%u paint=%d confirmed=%u",i,want,unsigned(confirmed));
    }
    DragonRepair repair{};
    MechRepair prescott{};
    bool unavailable{};
    void syncArmor(Replication& peer,Encounter& local,uint64_t now,bool enabled,MechHits& hits,MechExit result,DragonPending* dragon=nullptr) {
        auto mask=enabled?local.armorMask():0;
        if (!local.activeMech()) prescott={};
        if (!mask && !local.activeMech()) {repair={};unavailable=false;return;}
        const auto& g=players::game();
        static const bool supported=armor::verified(g);
        if (!supported || !g.get<Object>(0x13f81dc)) {repair={};prescott={};return;}
        armor::Engine game{g,g.get<Object>(0x14159dc),g.get<Object>(0x1415928),
                           g.get<Object>(0x1415dc4),g.get<Object>(0x14179a4)};
        if (local.activeMech()) {
            static const bool mechSupported=mech::verified(g);
            if (!mechSupported || !game.ready() || !arenaGameplay()) {prescott={};return;}
            mech::Engine engine{game};
            mech::Roster parts;
            parts.collect(engine,local.power()>=0);
            local.mech=parts.state;
            if (peer.host) return;
            auto request=prescott.poll(hits,now,peer.received,peer.world,local,result);
            if (!request.bit && !request.hit) return;
            if (!parts.apply(engine,request)) {
                prescott.cancel(hits,request);
                return;
            }
            log_line("ONLINE: Prescott request piece=%x painted=%u hit=%u before_hit=%u outcome=%u",
                     request.bit,unsigned(request.paint),request.hit,request.beforeHit,unsigned(request.finish));
            return;
        }
        if (!dragon || !arenaGameplay()) {repair={};return;}
        armor::Roster roster;
        if (!game.ready() || !roster.collect(game,mask)) {
            if (!unavailable)
                log_line("ONLINE: Dragon armor incomplete stage=%.0f found=%x expected=%x",
                         local.values[0],roster.state.known,mask);
            unavailable=true;repair={};return;
        }
        if (unavailable) log_line("ONLINE: Dragon armor roster restored mask=%x",mask);
        unavailable=false;
        local.armor=roster.state;
        if (peer.host) return;
        const auto& source=peer.world;
        auto bit=repair.poll(*dragon,now,peer.received,source.armorContext(local),source.armor,
                             local.armor,source.values[3],local.values[3]);
        if (!bit) return;
        if (!roster.apply(game,bit,(source.armor.painted&bit)!=0)) {
            // The last identity/state check failed before force was called.
            *dragon={};repair={};
        } else
            log_line("ONLINE: Dragon armor request piece=%x painted=%u",bit,unsigned(!!(source.armor.painted&bit)));
    }
    void syncRide(Replication& peer,Encounter& local,const ride::Gate& gate,RideRepair& masks,uint64_t now) {
        const auto& g=players::game();
        static const bool supported=ride::verified(g);
        if (!supported || !gate.ready() || !g.get<Object>(0x13f81dc)) {masks.interrupt();return;}
        armor::Engine game{g,g.get<Object>(0x14159dc),g.get<Object>(0x1415928),
                           g.get<Object>(0x1415dc4),g.get<Object>(0x14179a4)};
        if (!game.ready()) {masks.interrupt();return;}
        mech::Engine lookup{game};
        ride::Engine scene{lookup};
        local.masks=ride::sample(scene,gate);
        if (peer.host) return;
        auto bit=masks.poll(now,peer.received,peer.world.masks,local.masks,peer.world.fight==Fight::Ride);
        if (bit && ride::apply(scene,gate,local.masks,bit)) {
            masks.dispatched(now,bit);
            log_line("ONLINE: Ride mask request piece=%x host=%x guest=%x",bit,
                     unsigned(peer.world.masks.painted),unsigned(local.masks.painted));
        }
    }
    // Arrival clears ordinary snapshots. The only action permitted across
    // rooms is finishing the local fight from the paired host's exit report.
    void finishArena(Replication& peer,uint64_t now,MechHits& hits) {
        if (now<next) return;
        next=now+100;
        Encounter local{};
        local.fight=Fight::Prescott;
        bool enabled=false;
        ride::Gate gate{};
        readFight(local,enabled,gate);
        peer.noteMech(local);
        if (peer.mechExit.result || !peer.remoteExit.result || peer.host ||
            puddle::inspect(0).phase!=LifePhase::Up || puddle::inspect(1).phase!=LifePhase::Up) {
            prescott={};return;
        }
        hits.enter(peer.session,peer.level);
        syncArmor(peer,local,now,false,hits,peer.remoteExit);
    }
    void step(Replication& peer,Fight fight,uint64_t now,MechHits& hits,RideRepair& masks,DragonPending& dragon,unsigned blocked) {
        if (now<next) return;
        next=now+100;
        Encounter local{};
        local.fight=fight;
        bool enabled=false;
        ride::Gate gate{};
        readFight(local,enabled,gate);
        peer.noteMech(local);
        for (unsigned i=0;i<2;i++)
            local.players[i]=syncHealth(i,peer.host || (blocked&(1u<<i)) ? Health{} : peer.world.players[i]);
#ifdef EM2DX_NET_TEST
        static uint64_t report{};
        if (now>=report) {
            report=now+3000;
            log_line("ONLINE: fixture health %u/%u %u/%u",local.players[0].current,local.players[0].maximum,
                     local.players[1].current,local.players[1].maximum);
        }
#endif
        syncSurfaces(peer,now,blocked);
        hits.enter(peer.session,peer.level);
        if (!blocked) syncArmor(peer,local,now,enabled,hits,
            peer.pairedCheckpoint && !peer.host ? peer.world.victory() : MechExit{},&dragon);
        else {repair={};prescott={};}
        if (fight==Fight::Ride && !blocked) syncRide(peer,local,gate,masks,now);
        else masks.interrupt();
#ifdef EM2DX_NET_TEST
        // Sample the actual script fields on each PC independently, including
        // missing fields that the latency-tolerant mismatch display ignores.
        static uint64_t sampleAt{};
        if (fight!=Fight::None && now>=sampleAt) {
            sampleAt=now+500;
            char values[512]{};
            for(unsigned k=0;k<fieldCount;k++) if(local.present&(1u<<k)) {
                auto used=strlen(values);
                sprintf_s(values+used,sizeof(values)-used," %u=%g",k,local.values[k]);
            }
            log_line("TWIN_STATE: boss=%u fields=%x armor=%x/%x masks=%x/%x blocked=%u%s",
                     unsigned(fight),local.present,local.armor.known,local.armor.painted,
                     unsigned(local.masks.known),unsigned(local.masks.painted),blocked,values);
        }
#endif
        if (peer.host) {
            if (peer.world.masks.known!=local.masks.known)
                log_line("ONLINE: Ride masks available=%x",unsigned(local.masks.known));
            if (peer.world.mech.known!=local.mech.known)
                log_line("ONLINE: Prescott available=%x",unsigned(local.mech.known));
            if (peer.world.armor.known!=local.armor.known)
                log_line("ONLINE: Dragon armor available=%x",local.armor.known);
            if (peer.world.present!=local.present || peer.world.fight!=fight)
                log_line("ONLINE: encounter=%u readable fields=%x",unsigned(fight),local.present);
            peer.world=local;
            return;
        }
        // Ignore normal latency. Only warn about a specific field that
        // remained different throughout the observation window.
        auto diff=peer.world.difference(local);
        persistent&=diff;
        if (!persistent) {
            if (warning) log_line("ONLINE: previous encounter mismatch cleared, remaining=%x",unsigned(diff));
            since=now;persistent=diff;warning=false;
        }
        if (!warning && persistent && now-since>=3000) {
            warning=true;
            if (persistent>>fieldCount&4)
                log_line("ONLINE: Ride mismatch host=%x/%u guest=%x/%u",unsigned(peer.world.masks.painted),
                         unsigned(peer.world.masks.platform),unsigned(local.masks.painted),unsigned(local.masks.platform));
            if (persistent>>fieldCount&2)
                log_line("ONLINE: Prescott mismatch mask=%x",peer.world.mech.difference(local.mech));
            if (persistent>>fieldCount&1)
                log_line("ONLINE: Dragon armor mismatch mask=%x",peer.world.armor.difference(local.armor));
            for (unsigned k=0;k<fieldCount;k++) if (persistent>>k&1)
                log_line("ONLINE: encounter mismatch %s host=%.3f local=%.3f",
                         fields[k].name,peer.world.values[k],local.values[k]);
        }
    }
};
}
