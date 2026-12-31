#pragma once
#include "net_session.hpp"
#include "story_state.hpp"
#include "encounter.hpp"
#include "life.hpp"
#include "paint_surfaces.hpp"
#include "party_sync.hpp"
#include "campaign_travel.hpp"
#include "world_sync.hpp"
#include "movie_sync.hpp"
#include "movement_heading.hpp"
#include "vehicle_sync.hpp"
#include "race_sync.hpp"
#include "derby_hits.hpp"
#include "dialog_sync.hpp"
#include "arcade.hpp"
#include "pins.hpp"
#include "../render64/guardian_ink.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <type_traits>

namespace em2dx::net {
struct Pad {
    uint16_t buttons;
    uint8_t left,right;
    int16_t lx,ly,rx,ry;
};
// Build every sample from scratch. Unplugging a controller releases its
// buttons immediately without interrupting either player's desktop input.
inline Pad localControls(const Pad* device,Pad keys) {
    if (!device) return keys;
    Pad out=*device;
    out.buttons|=keys.buttons;
    if (keys.left) out.left=keys.left;
    if (keys.right) out.right=keys.right;
    if (keys.lx || keys.ly) {out.lx=keys.lx;out.ly=keys.ly;}
    if (keys.rx || keys.ry) {out.rx=keys.rx;out.ry=keys.ry;}
    return out;
}
// Fixed-width little-endian wire records on Win32. No pointers, variable
// arrays, engine handles or guest-selected entity IDs cross the connection.
enum class Kind:uint16_t { Hello=1, Ready, Input, Snapshot, Hold, Standby, Arrival, Movie, Party, Dialog, Arcade, Pins, Scene, World, Mechanisms };
struct Header {
    uint32_t magic=0x324d454e;
    uint16_t version=kProtocolVersion;
    Kind kind{};
    // Last accepted transport sequence, independent of the guest's input
    // tick. Standby traffic can prove both directions even without motion.
    uint32_t sequence{},seen{};
    uint64_t level{};
};
// Independent sequencing: clock packets never acknowledge player inputs.
struct SceneTime {
    uint64_t film{};
    uint32_t shot{},ms{};
    bool valid() const {return film && shot<20 && ms<=3600000;}
    // Only advance the native shot player. Its own end events still select
    // the next shot, and all intermediate camera and animation cues run.
    float step(SceneTime guest,float dt,uint64_t age) const {
        if (!valid() || !guest.valid() || film!=guest.film || age>250 ||
            !(dt>0 && dt<=.20f)) return dt;
        if (shot>guest.shot) return .2f;
        if (shot<guest.shot) return 0;
        int delta=int(ms)-int(guest.ms);
        if (delta < -60) return 0;
        if (delta > 70) return std::min(.2f,dt+float(delta-25)*.001f);
        return dt;
    }
};
struct ScenePacket {Header h;uint64_t session;SceneTime time;};
struct WorldPacket {Header h;uint64_t session;WorldSignal signal;};
static_assert(sizeof(WorldPacket)==88 && std::is_trivially_copyable_v<WorldPacket>);
struct MechanismPacket {
    static constexpr unsigned capacity=32;
    Header h{};
    uint64_t session{};
    uint32_t generation{},count{};
    Mechanism objects[capacity]{};
    unsigned bytes() const {return 40+sizeof(Mechanism)*count;}
    bool valid(unsigned size) const {
        if (!generation || !count || count>capacity || bytes()!=size) return false;
        for (unsigned i=0;i<count;++i) {
            if (!objects[i].valid()) return false;
            for (unsigned j=0;j<i;++j)
                if (objects[i].name==objects[j].name && bool(objects[i].segment)==bool(objects[j].segment))
                    return false;
        }
        return true;
    }
};
static_assert(sizeof(MechanismPacket)==1064 && std::is_trivially_copyable_v<MechanismPacket>);
static_assert(sizeof(ScenePacket)==48 && std::is_trivially_copyable_v<ScenePacket>);
struct PinPacket {Header h; uint64_t session; pins::Signal signal;};
static_assert(sizeof(PinPacket)==48 && std::is_trivially_copyable_v<PinPacket>);
struct ArcadePacket {Header h; arcade::Signal signal;};
static_assert(sizeof(ArcadePacket)==40 && std::is_trivially_copyable_v<ArcadePacket>);
struct DialogPacket {Header h; Choice choice;};
static_assert(sizeof(DialogPacket)==48 && std::is_trivially_copyable_v<DialogPacket>);
struct PartyPacket {Header h; PartyState state; StoryState story;};
// When only the visitor is loading the host sends no movement snapshots.
// Keep the authoritative quest values current across that boundary.
struct StoryStandby {Header h;StoryState story;};
struct WorldTime {uint32_t simulated{},wall{};};
struct ScriptHold {Header h;uint32_t time{},reserved{};WorldTime clock{};};
static_assert(sizeof(ScriptHold)==40);
static_assert(sizeof(StoryStandby)==480 && std::is_trivially_copyable_v<StoryStandby>);
struct MoviePacket {Header h; Showing showing;};
static_assert(sizeof(MoviePacket)==48 && std::is_trivially_copyable_v<MoviePacket>);
struct Introduction {
    Header h;
    uint64_t manifest;
    uint32_t hz,host;
    Positions start;
    uint64_t checkpoint{},session{},route{};
    uint32_t run{},pending{};
    MechExit prescott{};
    uint64_t entry{};
    StoryState story{};
    uint64_t introFilm{};
    uint64_t entrance{}; // Host's initial state for Arrival or a cinematic Hello.
};
// Repeat recent action transitions. Analog sticks are never queued.
// A single UDP loss or several receives in one poll must not swallow a tap.
struct Buttons {
    uint16_t buttons;
    uint8_t left,right;
    static Buttons read(Pad p) {return {uint16_t(p.buttons&0xf3cf),p.left,p.right};}
    // Steam's two XInput setters (110F166, 110F174) compare the
    // calibrated byte against the Gamebryo threshold at 13DD230.
    // Classify transitions here only. Keep raw analog values on the wire.
    static constexpr uint8_t triggerPress=32;
    static constexpr uint32_t lt=1u<<16,rt=1u<<17;
    uint32_t held() const {
        return (buttons&0xf3cfu)|(left>=triggerPress?lt:0u)|(right>=triggerPress?rt:0u);
    }
};
// Cursor3D resolves its screen coordinates to a world ray before querying
// the local physics scene. Send that ray relative to the aiming player.
// Never accept a remote hit, world-space teleport or target handle.
struct Aim {
    Point offset{},direction{};
    bool present() const {
        return std::abs(distance2(direction,{})-1.f)<.001f &&
               distance2(offset,{})<=24.f*24.f;
    }
    bool valid() const {
        return present() || (!offset.x && !offset.y && !offset.z &&
                              !direction.x && !direction.y && !direction.z);
    }
    static Aim from(Point actor,Point eye,Point dir) {
        Aim ray{{eye.x-actor.x,eye.y-actor.y,eye.z-actor.z},dir};
        return ray.present()?ray:Aim{};
    }
    bool resolve(Point actor,Point& eye,Point& dir) const {
        if (!present() || !sane(actor)) return false;
        Point origin{actor.x+offset.x,actor.y+offset.y,actor.z+offset.z};
        if (!sane(origin)) return false;
        eye=origin;dir=direction;
        return true;
    }
};
struct ActionSample { Buttons buttons; Aim aim; };
// D7D260 integrates at most 1/30 s per update on the retail build.
// Send cumulative *unscaled* simulation time and wall time, in microseconds.
// Dividing their deltas factors out delivery jitter, clock origins, dropped
// packets and the script's own time scale. Unsigned subtraction handles wrap.
struct GuestClock {
    WorldTime host{},local{};
    uint32_t step{};
    float speed{1.f},error{};
    bool tracking{};
    void observe(uint32_t sequence,WorldTime remote,WorldTime here) {
        if (tracking && sequence==step) return;
        const unsigned span=remote.wall-host.wall,delta=remote.simulated-host.simulated;
        const unsigned elapsed=here.simulated-local.simulated;
        if (!tracking || !span || span>500000 || delta>span+2 || !delta ||
            elapsed>500000 || sequence-step>=0x80000000u) {
            speed=1.f; error=0;
        } else {
            const float ratio=std::clamp(float(delta)/span,.1f,1.f);
            // Fast attack when a slow host first appears, smoother release.
            // Pay back only a bounded phase error, never replay a stall.
            speed+=(ratio-speed)*(ratio<speed?.8f:.35f);
            error=std::clamp(error+(float(delta)-float(elapsed))*1.e-6f,-.1f,.1f);
        }
        step=sequence;host=remote;local=here;tracking=true;
    }
    float scale() const {
        if (!tracking || speed>.995f) return 1.f;
        return std::clamp(speed+error*2.f,.1f,1.f);
    }
    float sceneScale(uint32_t guestMs,uint32_t hostMs,uint64_t age) const {
        if (!tracking || !guestMs || !hostMs || age>220) return 1.f;
        // Only estimate between reports. Avoid penalizing 100 ms spacing at
        // 10 FPS, while still stopping at ScriptClock's hard lead limit.
        const float lead=float(guestMs)-float(hostMs)-speed*float((std::min)(age,uint64_t(100)));
        return std::clamp(speed-.004f*lead,.1f,1.f);
    }
    static unsigned cap(unsigned native,float factor,double seconds) {
        if (!native || factor>=1.f || factor<.1f || !(seconds>0 && seconds<.25)) return native;
        const double hz=1./(seconds*factor);
        return (std::max)(native,unsigned((std::min)(2000.,hz+.5)));
    }
};
struct CastleState {
    static constexpr auto room=travel::key("darkbeautycastle_v1");
    enum : uint8_t { Tool=1, Turning=2, Released=4 };
    uint8_t flags{},stage{};
    int16_t rotation{}; // milliradians since both players grabbed the wheel
    bool valid(uint64_t map,bool fromHost) const {
        if (!flags && !rotation && !stage) return true;
        if (map!=room) return false;
        if (!fromHost) return flags==Tool && !rotation && !stage;
        return flags<=7 && !(flags&Turning && flags&Released) &&
            (stage==0 || stage==2 || stage==3) && (!rotation || (flags&Turning));
    }
};
struct InputFrame {
    Header h; Pad pad; uint32_t tick;
    // Newest first. Age is a transport sequence distance, zero ends the list.
    static constexpr unsigned history=4;
    ActionSample previous[history]{};
    uint16_t age[history]{};
    Aim aim{};
    Heading heading{};
    uint32_t step{};
    CastleState castle{};
    bool validHistory(unsigned window) const {
        for (unsigned i=0;i<history;++i) {
            if (!previous[i].aim.valid() || age[i]>window) return false;
            if (age[i] && i && (!age[i-1] || age[i]<=age[i-1])) return false;
        }
        return true;
    }
};
struct Edges {
    // A single update can recover press / release / press. Keep complete
    // transitions so opposite triggers never get fused into one shot and
    // each new shot retains its own ray. Repeated holds cost no queue space.
    static constexpr unsigned capacity=InputFrame::history;
    ActionSample pending[capacity]{};
    unsigned head{},count{};
    uint32_t last{},presented{};
    bool ignoreHistory{};
    Aim emittedAim{};
    void discard() {
        *this={};
        ignoreHistory=true;
    }
    void push(Buttons sample,Aim aim={}) {
        auto bits=sample.held();
        if (bits==last) return;
        last=bits;
        // Bound catch-up to three delayed ticks even under sustained jitter.
        if (count==capacity) {
            head=(head+1)%capacity;
            --count;
        }
        pending[(head+count)%capacity]={sample,aim};
        ++count;
    }
    Pad poll(Pad p,bool fresh) {
        if (!fresh) { discard();return {}; }
        emittedAim={};
        if (count) {
            const auto& next=pending[head];
            head=(head+1)%capacity;
            --count;
            const auto rising=next.buttons.held()&~presented;
            if (rising & (Buttons::lt|Buttons::rt)) emittedAim=next.aim;
            p.buttons=next.buttons.buttons;
            p.left=next.buttons.left;
            p.right=next.buttons.right;
        }
        p.buttons&=0xf3cf;
        presented=Buttons::read(p).held();
        return p;
    }
};
struct Snapshot {InputFrame input;Positions actors;Encounter world{};uint32_t ink{},jump{};Lives lives{};Surfaces surfaces{};uint32_t driving{},sketch{};StoryState story{};WorldTime clock{};};
struct TrackInput {InputFrame frame; uint32_t oswaldDriving,reserved; cars::Race progress;};
static_assert(sizeof(TrackInput)==232 && std::is_trivially_copyable_v<TrackInput>);
struct TrackSnapshot {Snapshot frame; cars::Pair vehicles; cars::Race progress; cars::DerbyHits hits;};
static_assert(sizeof(TrackSnapshot)==1184 && std::is_trivially_copyable_v<TrackSnapshot>);
static_assert(sizeof(Header)==24 && sizeof(PartyPacket)==520 && sizeof(Introduction)==584 && sizeof(InputFrame)==200 &&
              sizeof(Snapshot)==960 && std::is_trivially_copyable_v<Snapshot>);
inline bool newer(uint32_t a,uint32_t b) {return a!=b && a-b<0x80000000u;}
inline uint64_t fingerprint(const char* bytes,size_t size,uint64_t seed=14695981039346656037ull) {
    for (size_t i=0;i<size;++i) seed=(seed^uint8_t(bytes[i]))*1099511628211ull;
    return seed;
}
struct Replication {
    WorldSync scripts{};
    MechanismPacket mechanisms{};
    uint32_t mechanismSequence{};
    void stamp(MechanismPacket& packet) {
        packet.h.kind=Kind::Mechanisms;packet.h.level=level;
        if (!++mechanismSequence) ++mechanismSequence;
        packet.h.sequence=mechanismSequence;
        packet.session=session;packet.generation=scripts.generation;
    }
    uint32_t worldSent{},worldReceived{};
    WorldPacket worldPacket(WorldSignal s) {
        Header h{};h.kind=Kind::World;h.level=level;
        if (!++worldSent) ++worldSent;
        h.sequence=worldSent;
        return {h,session,s};
    }
    pins::Signal pinInbox[8]{};
    unsigned pinCount{},pinReceived{},pinSent{};
    uint32_t sceneReceived{},sceneSent{};
    SceneTime scene{};
    ScenePacket scenePacket(SceneTime time) {
        Header h{};
        h.kind=Kind::Scene;h.level=level;
        if (!++sceneSent) ++sceneSent;
        h.sequence=sceneSent;
        return {h,session,time};
    }
    PinPacket pinPacket(pins::Signal s) {
        Header h{};h.kind=Kind::Pins;h.level=level;h.sequence=++pinSent;
        return {h,session,s};
    }
    arcade::Signal arcadeInbox[4]{};
    unsigned arcadeCount{};
    ArcadePacket cabinet(arcade::Signal signal) const {
        Header h{};
        h.kind=Kind::Arcade;h.level=level;h.sequence=signal.round;
        return {h,signal};
    }
    DialogSync dialog{};
    uint32_t dialogReceived{},dialogSent{};
    DialogPacket question(Choice c) {
        Header h{};
        h.kind=Kind::Dialog;h.level=level;h.sequence=++dialogSent;
        return {h,c};
    }
    PartySync party{};
    PartyPacket resetting() {
        clearMotion();
        auto h=header(Kind::Party);
        return {h,party.report(h.sequence),host && hosted && party.settled?story:StoryState{}};
    }
    MovieSync movie{};
    MoviePacket screening() {
        clearMotion();
        auto h=header(Kind::Movie);
        movie.sent(h.sequence);
        return {h,movie.local};
    }
    bool host{},introduced{},ready{};
    uint64_t entry{},joinTarget{},joinEntrance{},respawnEntry{},respawnCheckpoint{},loadEntrance{};
    bool matchingRespawn(uint64_t verified) const {
        return !host && hosted && respawnEntry && verified && respawnCheckpoint==verified;
    }
    bool hosted{},borrowed{};
    StoryState story{};
    uint64_t level{},manifest{},checkpoint{},session{};
    bool resuming{},pairedCheckpoint{},openingRetry{},guestConfirmed{};
    uint64_t route{},remoteRoute{};
    // A reliable arrival can outlive the last in-arena snapshot. Keep
    // outcome evidence scoped to this crossing and the same checkpoint.
    MechExit mechExit{},remoteExit{};
    void noteMech(const Encounter& sample) {
        if (level!=travel::prescottRoom || !pairedCheckpoint || party.pending) return;
        auto result=sample.victory();
        if (result.result && !mechExit.result) mechExit=result;
    }
    bool matchedMechExit() const {
        return !host && pairedCheckpoint && level==travel::prescottRoom &&
            remoteRoute==travel::prescottExit && mechExit.result && mechExit==remoteExit;
    }
    MechExit exitReport() const {
        return pairedCheckpoint && route==travel::prescottExit ? mechExit : MechExit{};
    }
    bool acceptsExit(const Introduction& offer) const {
        return offer.prescott.valid() && (!offer.prescott.result ||
            (offer.route==travel::prescottExit && pairedCheckpoint && checkpoint && checkpoint==offer.checkpoint));
    }
    // Preserve the original session across a transport replacement.
    void resume(uint64_t map,Positions here,uint64_t entry=0) {
        auto conversation=dialog;
        if (map!=level) conversation.cancel();
        const bool paired=pairedCheckpoint,wasHosted=hosted,wasBorrowed=borrowed;
        auto oldEntry=map==level?this->entry:0;
        auto id=session,key=checkpoint,trip=map==level?route:entry;
        auto reset=map==level?party:PartySync{};
        auto finish=map==level || (level==travel::prescottRoom && entry==travel::prescottExit)
            ? mechExit : MechExit{};
        auto previous=scripts;
        begin(host,map,manifest,frameHz(),here);
        scripts=previous;scripts.retry();
        hosted=wasHosted;borrowed=wasBorrowed;
        this->entry=oldEntry;
        mechExit=finish;
        party=reset;
        party.reconnect();
        dialog=conversation;
        dialog.reconnect();
        session=id;checkpoint=key;resuming=true;route=trip;pairedCheckpoint=paired;
    }
    // A transport can fail before both Ready messages cross. Either side
    // may have received Hello alone. Keep any learned session ID, but do
    // not grant a half-open pair the cross-room or wipe resume exceptions.
    bool reopen(uint64_t map,Positions here,uint64_t entry=0) {
        if (!validSpawn(here)) return false;
        if (ready || resuming) {
            resume(map,here,entry);
            return true;
        }
        if (!map || map!=level || entry) return false;
        const auto id=session,key=checkpoint;
        const bool paired=pairedCheckpoint,confirmed=guestConfirmed;
        auto stage=this->entry;
        bool visiting=borrowed,authority=hosted;
        begin(host,map,manifest,frameHz(),here);
        this->entry=stage;borrowed=visiting;hosted=authority;
        session=id;
        guestConfirmed=confirmed;
        checkpoint=key;
        pairedCheckpoint=paired;
        openingRetry=true;
        return true;
    }
    uint32_t rate{},sent{},received{},echoed{},tick{},ack{},lastInput{};
    // Arrival uses the agreed sync rate. Frame ticks and input history are
    // counted by their producer, including after a transport replacement.
    uint32_t localRate{},remoteRate{};
    unsigned frameHz() const {return localRate?localRate:rate;}
    uint32_t simulationStep{};
    WorldTime worldTime{};
    CastleState localCastle{},remoteCastle{};
    Positions start{},authoritative{};
    Pad remote{};
    Aim localAim{},remoteAim{};
    Aim heldRay{};
    uint32_t heldTrigger{};
    Aim shotRay(Pad pad,Aim sampled) {
        // A camera update may skip a simulation tick. Bridge one missing
        // ray only within the same uninterrupted spray, never a new shot.
        auto trigger=Buttons::read(pad).held()&(Buttons::lt|Buttons::rt);
        auto result=sampled;
        if (!sampled.present() && trigger && trigger==heldTrigger) result=heldRay;
        heldTrigger=trigger;
        heldRay=trigger?sampled:Aim{};
        return result;
    }
    Heading localHeading{},remoteHeading{};
    uint32_t ink{},jump{};
    ActionSample prior[InputFrame::history]{};
    uint32_t priorSequence[InputFrame::history]{};
    unsigned priorCount{};
    uint32_t localHeld{};
    unsigned actionWindow() const { return frameHz()/10; }
    void clearActions() {
        heldRay={};heldTrigger=0;
        priorCount=localHeld=0;
        for (auto& sample:prior) sample={};
    }
    // Physical pad polling continues while another window or a conversation
    // owns input. Keep transmitting actor state, but retire any earlier tap
    // before packet loss recovery can turn a menu choice into an attack.
    bool gameplayInput(Pad& pad,bool foreground) {
        if (foreground && !dialog.current.turn) return true;
        pad={};
        localHeading={};
        localAim={};
        clearActions();
        return false;
    }
    void recordActions(InputFrame& input) {
        const auto seq=input.h.sequence;
        for (unsigned i=0;i<priorCount;++i) {
            auto age=seq-priorSequence[i];
            if (age>actionWindow()) {priorCount=i;break;}
            input.age[i]=uint16_t(age);
            input.previous[i]=prior[i];
        }
        const auto buttons=Buttons::read(input.pad);
        // Do not synthesize a new press when a held shot ages out.
        if (buttons.held()==localHeld) return;
        localHeld=buttons.held();
        priorCount=std::min(priorCount+1,InputFrame::history);
        for (unsigned i=priorCount-1;i>0;--i) {
            prior[i]=prior[i-1];
            priorSequence[i]=priorSequence[i-1];
        }
        prior[0]={buttons,input.aim};
        priorSequence[0]=seq;
    }
    Edges edges{};
    void suppress(unsigned blocked) {
        if (blocked&1) sketch=previousSketch=0;
        if (blocked&(host?2u:1u)) {remote={};remoteAim={};remoteHeading={};edges.discard();}
        if (blocked&(host?1u:2u)) {localAim={};localHeading={};clearActions();}
    }
    // Only the host sends Mickey's mode. A delayed gas pedal is also a
    // paint trigger, so never replay actions across a change of driver.
    cars::Pair vehicles{};
    cars::Race localRace{},remoteRace{};
    cars::DerbyHits derbyHits{};
    uint32_t priorRun{};
    void acceptRace(cars::Race progress) {
        if (progress.run!=remoteRace.run) edges.discard();
        remoteRace=progress;
    }
    bool driving{},oswaldDriving{};
    uint32_t sketch{},previousSketch{};
    bool canSelectSketch() const {
        // A native RB tap can still be waiting to cycle the local ability.
        // Let the queued press/release finish before comparing selections.
        return !host && !driving && correction && sketch && sketch<=4 &&
            previousSketch==sketch && !(edges.presented&0x200) && !edges.count;
    }
    bool raceReady() const {
        return (!localRace.run && !remoteRace.run) || localRace.paired(remoteRace);
    }
    Pad consume(bool fresh,bool localDriver=false) {
        if (travel::inAutotopia(level) && !raceReady()) fresh=false;
        if (!host && driving!=localDriver) fresh=false;
        if (host && travel::inAutotopia(level) && oswaldDriving!=bool(vehicles.slot[1].phase)) fresh=false;
        if (!fresh && !host) sketch=previousSketch=0;
        if (!fresh) {remote={};remoteAim={};remoteHeading={};}
        return edges.poll(remote,fresh);
    }
    const Aim& activeAim() const {
        return edges.emittedAim.present()?edges.emittedAim:remoteAim;
    }
    bool correction{},remoteHold{},incompatible{};
    uint32_t remoteScriptTime{};
    uint64_t remoteLevel{};
    Positions remoteStart{};
    Encounter world{};
    Lives lives{};
    Surfaces surfaces{};
    // A guest death can become a shared wipe in the same tick. Neither
    // path may announce the visitor's personal respawn as a new room.
    bool redirectRespawn(bool visiting,bool localWipe,bool playable,uint64_t map,uint64_t liveEntry) const {
        return !host && hosted && visiting && (localWipe || party.pending) && playable &&
            map && map!=level && liveEntry && !travel::joinEntry(level,liveEntry).empty();
    }
    bool together() const {
        return level && level==remoteLevel && !incompatible;
    }
    // A host may acknowledge a confirmed route while an entrance script
    // owns its actors. Switch to Hold as soon as the guest arrives.
    bool storyOpening(uint64_t loaded) const {
        return host && route && pairedCheckpoint && loaded==level && !together() && !incompatible;
    }
    void compareStarts() {
        incompatible=travel::racing(level) && travel::racing(remoteLevel) && level!=remoteLevel;
        if (level==remoteLevel) {
            // A missing entry must not match a known campaign branch
            // just because both spawn points happen to overlap.
            if (route!=remoteRoute) incompatible=true;
            if (route==travel::prescottExit && remoteRoute==route &&
                mechExit.result && remoteExit.result && mechExit!=remoteExit) incompatible=true;
            for (unsigned i=0;i<2;i++)
                if (distance2(start.player[i],remoteStart.player[i])>100.f) incompatible=true;
        }
    }
    Introduction arrive(uint64_t map,Positions here,uint64_t entry=0,uint64_t checkpointEntry=0) {
        const bool direct=host && hosted && !entry && remoteLevel==level &&
            travel::directStream(level,map,checkpointEntry);
        const bool stream=direct || (host && hosted && party.pending && !entry &&
            !travel::joinEntry(map,checkpointEntry).empty());
        // A direct campaign load spawns at the room entrance. The host can
        // instead be at an in-room save point. Confirm the loaded stream
        // before adopting its host anchor, as on the initial guest join.
        if (!host && hosted && !entry && !remoteRoute && map==remoteLevel &&
            checkpointEntry && checkpointEntry==respawnEntry && validSpawn(remoteStart) &&
            !travel::joinEntry(map,checkpointEntry).empty()) {
            here=remoteStart;
            respawnEntry=respawnCheckpoint=loadEntrance=0;
        }
        if (level!=travel::prescottRoom || entry!=travel::prescottExit) mechExit={};
        dialog.cancel();
        party={};movie.clear();clearMotion();level=map;start=here;route=entry;
        compareStarts();
        return {header(Kind::Arrival),manifest,rate,host?1u:0u,here,checkpoint,session,route,0,0,exitReport(),
            stream?checkpointEntry:0,host?story:StoryState{}};
    }
    bool resumeReady() const {
        return host || (correction && validSpawn(authoritative));
    }
    void clearMotion() {
        localCastle=remoteCastle={};
        sketch=previousSketch=0;
        derbyHits={};
        localRace=remoteRace={};vehicles={};oswaldDriving=driving=false; edges={}; remote={}; world={}; lives={}; surfaces={}; correction=false;
        localAim=remoteAim={};
        localHeading=remoteHeading={};
        ink=jump=0;
        clearActions();
    }
    // A same-map movie temporarily takes the actors away. Exchange
    // readiness without reading transforms or repeating the last action.
    Header idle(bool playable) {
        clearMotion();
        return header(playable?Kind::Standby:Kind::Hold);
    }
    // A single socket drain can contain both an old press and the
    // reply that releases the clock. Keep this boundary across clearMotion.
    uint32_t firstMotionProbe{};
    bool awaitingMotion{};
    Header probe(uint32_t first) {
        firstMotionProbe=first;
        awaitingMotion=true;
        return idle(true);
    }
    void begin(bool isHost,uint64_t map,uint64_t mods,unsigned hz,Positions here) {
        *this={};
        host=isHost;level=map;manifest=mods;rate=std::clamp(hz,30u,120u);start=here;
        localRate=rate;
    }
    Header header(Kind kind) {
        Header h{};
        h.kind=kind;h.sequence=++sent;h.seen=received;h.level=level;
        return h;
    }
    Introduction hello() {
        return {header(Kind::Hello),manifest,frameHz(),host?1u:0u,start,checkpoint,(host || resuming || openingRetry)?session:0,route,party.run,unsigned(party.pending),exitReport(),entry,host?story:StoryState{}};
    }
    template<class Send> bool sendFrame(Pad pad,Positions positions,Send send,bool localDriver=false,bool localOswald=false) {
        if (!ready || !together() || remoteHold || party.pending) return false;
        // Never recover a missed input from a previous race or retry.
        if (travel::inAutotopia(level) && priorRun!=localRace.run) {
            priorRun=localRace.run;
            clearActions();
        }
        if (host && driving!=localDriver) {
            driving=localDriver;
            clearActions();
            localHeading={};
            localAim={};
        }
        if (!host && travel::inAutotopia(level) && oswaldDriving!=localOswald) {
            oswaldDriving=localOswald;
            clearActions();
            localHeading={};
            localAim={};
        }
        // Only gameplay buttons. Never drive the other machine's Start,
        // Back or dashboard controls.
        pad.buttons&=0xf3cf;
        InputFrame input{header(host?Kind::Snapshot:Kind::Input),pad,host?lastInput:++tick};
        if (host) input.step=++simulationStep;
        if (level==CastleState::room) input.castle=localCastle;
        input.heading=localHeading;
        localHeading={};
        input.aim=shotRay(pad,localAim);
        localAim={}; // Each simulation tick must sample the camera again.
        recordActions(input);
        if (!host && travel::inAutotopia(level)) {
            if (!localRace.valid(true,false)) return false;
            TrackInput controls{input,unsigned(oswaldDriving),0,localRace};
            return send(&controls,sizeof(controls));
        }
        if (!host) return send(&input,sizeof(input));
        Snapshot frame{input,positions,world,ink,jump,lives,surfaces,unsigned(driving),driving?0u:sketch};
        frame.story=story;
        frame.clock=worldTime;
        sketch=0;
        if (travel::inAutotopia(level)) {
            TrackSnapshot race{frame,vehicles,localRace,{}};
            if (derbyHits.run && derbyHits.valid(level,localRace)) race.hits=derbyHits;
            if (!localRace.valid(vehicles.slot[0].phase==2,true)) return false;
            if (!race.vehicles.valid(driving)) return false;
            return send(&race,sizeof(race));
        }
        return send(&frame,sizeof(frame));
    }
    bool receive(const void* bytes,int count) {
        Header h{};
        if (!bytes || count<int(sizeof(h))) return false;
        std::memcpy(&h,bytes,sizeof(h));
        if (h.magic!=Header{}.magic || h.version!=kProtocolVersion || !level || !h.level) return false;
        if (h.kind==Kind::Mechanisms) {
            if (host || !h.sequence || h.seen || count<40 || count>int(sizeof(MechanismPacket))) return false;
            MechanismPacket p{};
            std::memcpy(&p,bytes,count);
            if (!p.valid(count)) return false;
            if (!session || !introduced || !hosted || !ready || !together() || party.pending ||
                p.session!=session || h.level!=level || scripts.room!=level ||
                scripts.generation!=p.generation || (mechanismSequence && !newer(h.sequence,mechanismSequence)))
                return true;
            mechanisms=p;
            mechanismSequence=h.sequence;
            return true;
        }
        if (h.kind==Kind::World) {
            if (!h.sequence || h.seen || count!=sizeof(WorldPacket)) return false;
            WorldPacket p{};std::memcpy(&p,bytes,sizeof p);
            if (!session || !introduced || p.session!=session || !hosted || !ready ||
                h.level!=level || !together() || (worldReceived && !newer(h.sequence,worldReceived))) return true;
            if (!scripts.accept(host,h.level,p.signal)) return false;
            worldReceived=h.sequence;
            return true;
        }
        // A question can share a tick with input, a movie or an arrival.
        // Its retransmissions cannot consume another channel's watermark
        // or make the receiver replay the previous button samples.
        if (h.kind==Kind::Scene) {
            if (host || h.seen || !h.sequence || count!=sizeof(ScenePacket)) return false;
            ScenePacket p{};
            std::memcpy(&p,bytes,sizeof(p));
            if (!p.time.valid() || !p.session) return false;
            if (!introduced || !hosted || p.session!=session || h.level!=level ||
                !together() || (sceneReceived && !newer(h.sequence,sceneReceived))) return true;
            sceneReceived=h.sequence;
            scene=p.time;
            return true;
        }
        if (h.kind==Kind::Pins) {
            if(h.seen || !h.sequence || count!=sizeof(PinPacket)) return false;
            PinPacket p{};
            std::memcpy(&p,bytes,sizeof(p));
            if(!p.signal.valid()) return false;
            if(!introduced || !session || p.session!=session || h.level!=level ||
                !newer(h.sequence,pinReceived)) return true;
            if(pinCount>=8) return false;
            pinReceived=h.sequence;
            pinInbox[pinCount++]=p.signal;
            return true;
        }
        if (h.kind==Kind::Arcade) {
            if (h.seen || !introduced || count!=sizeof(ArcadePacket)) return false;
            ArcadePacket packet{};
            std::memcpy(&packet,bytes,sizeof(packet));
            const auto s=packet.signal;
            if (!s.valid(!host) || s.round!=h.sequence) return false;
            const bool opening=s.op==arcade::Op::Offer || s.op==arcade::Op::Ready || s.op==arcade::Op::Go;
            if (!ready || !pairedCheckpoint || party.pending ||
                (opening && (h.level!=arcade::north || level!=arcade::north)) ||
                (s.op==arcade::Op::Finish && h.level!=arcade::games[s.game].level)) return true;
            if (arcadeCount>=4) return false;
            arcadeInbox[arcadeCount++]=s;
            return true;
        }
        if (h.kind==Kind::Dialog) {
            if (h.seen || !introduced || count!=sizeof(DialogPacket)) return false;
            if (!ready || h.level!=remoteLevel || party.pending ||
                (dialogReceived && !newer(h.sequence,dialogReceived))) return true;
            DialogPacket packet{};
            std::memcpy(&packet,bytes,sizeof(packet));
            if (!dialog.receive(host,packet.choice,level,together())) return false;
            dialogReceived=h.sequence;
            return true;
        }
        if (!newer(h.sequence,received)) return true;
        // The window can cross UINT32_MAX. Only acknowledge packets we
        // actually sent and only advance after accepting the entire packet.
        if (h.seen-echoed>sent-echoed) return false;
        // Arrival is reliable. A newer unreliable frame for its destination
        // can arrive first. Never let it advance the receive watermark.
        if (h.kind==Kind::Arrival) {
            if (!ready || count!=sizeof(Introduction)) return false;
            Introduction offer{};
            std::memcpy(&offer,bytes,sizeof(offer));
            if (offer.host!=unsigned(!host) || offer.manifest!=manifest || offer.hz!=rate ||
                offer.session!=session || (checkpoint && (pairedCheckpoint || offer.checkpoint) && offer.checkpoint!=checkpoint)) return false;
            if (offer.introFilm || !validSpawn(offer.start) || offer.run || offer.pending || !acceptsExit(offer) || !offer.story.valid(!host)) return false;
            if (offer.route) {
                auto* r=travel::lookup(offer.route,h.level);
                if (!r || travel::key(r->from)!=remoteLevel) return false;
            }
            // A host wipe or scripted load can change rooms without taking
            // a projector. Never interpret a client's checkpoint as travel.
            if (offer.entry && (host || !hosted || offer.route || h.level==remoteLevel ||
                travel::joinEntry(h.level,offer.entry).empty())) return false;
            if (offer.entrance && (!offer.entry ||
                !travel::directStream(remoteLevel,h.level,offer.entrance))) return false;
            if (!host) {
                story=offer.story;
                // If the native transition won the race, compare its own
                // arrival normally. Never start a second load of that map.
                respawnEntry=level==h.level?0:offer.entry;
                loadEntrance=respawnEntry?offer.entrance:0;
                respawnCheckpoint=respawnEntry && party.localBehind()?party.remoteCheckpoint:0;
                if (respawnEntry) {party={};dialog.cancel();}
            }
            clearMotion();
            movie.clear();
            remoteLevel=h.level;remoteStart=offer.start;remoteRoute=offer.route;remoteExit=offer.prescott;
            remoteHold=false;
            compareStarts();
        } else if (h.kind==Kind::Hello) {
            if (introduced || count!=sizeof(Introduction)) return false;
            Introduction offer{};
            std::memcpy(&offer,bytes,sizeof(offer));
            if (offer.introFilm && (host || !offer.entry || !offer.session || resuming)) return false;
            if (offer.entrance && (!offer.introFilm || travel::racing(h.level) ||
                travel::joinEntry(h.level,offer.entrance).empty())) return false;
            if (!offer.story.valid(!host) || (offer.entry && travel::joinEntry(h.level,offer.entry).empty())) return false;
            const bool adopt=!resuming && entry && offer.entry && (host?session:offer.session) &&
                (host?checkpoint:offer.checkpoint) && validSpawn(offer.start) && validSpawn(start);
            if (h.level!=level && ((!resuming && !adopt) || (travel::racing(level) && travel::racing(h.level)))) return false;
            if (offer.host!=unsigned(!host) || offer.hz<30 || offer.hz>120) return false;
            if (!adopt && checkpoint && (pairedCheckpoint || offer.checkpoint) && offer.checkpoint!=checkpoint) return false;
            if (resuming && (!session || offer.session!=session)) return false;
            if (openingRetry) {
                // Only a guest that missed Hello can still be unassigned.
                // Once Ready arrived, reopen() always uses strict resume.
                if ((!host || guestConfirmed) && !offer.session) return false;
                if (session && offer.session && offer.session!=session) return false;
            } else if (!resuming && host && offer.session) return false;
            if (offer.route && (!resuming || !travel::lookup(offer.route,h.level))) return false;
            if (!acceptsExit(offer)) return false;
            if (level==h.level && route==travel::prescottExit && offer.route==route &&
                mechExit.result && offer.prescott.result && mechExit!=offer.prescott) return false;
            if (level==h.level && offer.route!=route) return false;
            if (offer.pending>1 || (!resuming && (offer.pending || offer.run))) return false;
            const bool sameRoom=level==h.level;
            // A replacement socket gives the guest no new restart authority.
            if (host && hosted && sameRoom && offer.run>party.run) return false;
            if (sameRoom && !party.compatible(offer.run,offer.pending!=0)) return false;
            const bool staggered=sameRoom && resuming && pairedCheckpoint && (offer.pending || party.pending);
            for (int i=0;i<2;++i) if (!sane(offer.start.player[i]) ||
                (sameRoom && !staggered && !adopt && !hosted && distance2(offer.start.player[i],start.player[i])>100.f)) return false;
            NetSession handshake;
            handshake.configure_host(frameHz(),manifest,0);
            HelloPayload peer{};
            peer.preferred_sync_hz=offer.hz; peer.mod_manifest_hash=offer.manifest;
            if (handshake.accept_peer(peer)!=HandshakeResult::Accepted) return false;
            rate=handshake.agreed_sync_hz();
            remoteRate=std::clamp(offer.hz,30u,120u);
            if (!host) {session=offer.session;story=offer.story;}
            else if (offer.session) guestConfirmed=true;
            if (sameRoom) party.resumed(offer.run,offer.pending!=0);
            introduced=true;
            pairedCheckpoint=checkpoint && checkpoint==offer.checkpoint;
            remoteLevel=h.level;remoteStart=offer.start;remoteRoute=offer.route;remoteExit=offer.prescott;
            if (adopt) {
                hosted=true;
                // Even identical files can diverge on the next quest trigger.
                borrowed=!host || borrowed || !pairedCheckpoint || !sameRoom || entry!=offer.entry;
                if (host) {
                    // Ready will only be sent once the guest is in our room.
                    remoteLevel=level;remoteStart=start;
                } else {
                    // A guest at the very same entrance may already have
                    // finished the scene. Re-enter under save protection.
                    if (entry!=offer.entry || offer.introFilm) {
                        borrowed=true;
                        joinTarget=offer.entry;
                        joinEntrance=offer.entrance;
                    }
                    entry=offer.entry;
                    level=remoteLevel;checkpoint=offer.checkpoint;
                }
                pairedCheckpoint=true;
            }
        } else if (h.kind==Kind::Ready) {
            if (h.level!=remoteLevel) return false;
            if (!introduced || ready || count!=sizeof(Header)) return false;
            ready=true;
        } else if (h.kind==Kind::Party) {
            if (!introduced || count!=sizeof(PartyPacket)) return false;
            if (!ready || !together() || h.level!=level) return true;
            PartyPacket packet{};
            std::memcpy(&packet,bytes,sizeof(packet));
            if (host && hosted && packet.state.run>party.run) return false;
            const bool restored=!host && hosted && packet.state.arrived;
            if (!packet.story.valid(restored)) return false;
            if (!party.receive(packet.state,h.sequence)) return false;
            if (restored && party.pending && party.evidence==h.sequence) story=packet.story;
            if (party.pending) {clearMotion();movie.clear();remoteHold=false;}
        } else if (h.kind==Kind::Movie) {
            if (!introduced || count!=sizeof(MoviePacket)) return false;
            if (!ready || h.level!=remoteLevel || !together()) return true;
            MoviePacket packet{};
            std::memcpy(&packet,bytes,sizeof(packet));
            if (!packet.showing.valid(!host)) return false;
            clearMotion();
            movie.remote=packet.showing;
            remoteHold=true;
        } else if (h.kind==Kind::Hold || h.kind==Kind::Standby) {
            const bool progress=count==sizeof(StoryStandby);
            const bool timed=count==sizeof(ScriptHold);
            if (!introduced || (progress?(host || !hosted || h.kind!=Kind::Standby):
                timed?(host || !hosted || h.kind!=Kind::Hold):count!=sizeof(Header)))
                return false;
            if (!ready || h.level!=remoteLevel) return true;
            remoteScriptTime=0;
            if (timed) {
                ScriptHold packet{};
                std::memcpy(&packet,bytes,sizeof packet);
                if (!packet.time || packet.time>ScriptClock::limit || packet.reserved) return false;
                if (together() && !party.pending) {
                    remoteScriptTime=packet.time;
                    worldTime=packet.clock;
                }
            }
            if (progress) {
                if (!together() || party.pending) return true;
                StoryStandby packet{};
                std::memcpy(&packet,bytes,sizeof(packet));
                if (!packet.story.valid(true)) return false;
                story=packet.story;
            }
            clearMotion();
            remoteHold=h.kind==Kind::Hold;
        } else {
            const bool race=travel::inAutotopia(h.level);
            const auto size=host?(race?sizeof(TrackInput):sizeof(InputFrame)):
                                 (race?sizeof(TrackSnapshot):sizeof(Snapshot));
            if (!introduced || h.kind!=(host?Kind::Input:Kind::Snapshot) || count!=int(size)) return false;
            // An unreliable movement update may pass the reliable ready
            // message. Do not advance the sequence until both ends are ready.
            if (!ready || !together() || h.level!=level) return true;
            TrackSnapshot packet{};
            TrackInput controls{};
            if (host) {
                std::memcpy(&controls,bytes,size);
                if (controls.oswaldDriving>1 || controls.reserved) return false;
                packet.frame.input=controls.frame;
            } else std::memcpy(&packet,bytes,size);
            auto& state=packet.frame;
            if ((host && state.input.step) || !state.input.castle.valid(level,!host)) return false;
            if (!state.input.heading.valid() || !state.input.aim.valid()) return false;
            if (!state.input.validHistory((remoteRate?remoteRate:rate)/10)) return false;
            if (!host) {
                if (newer(state.input.tick,tick) || newer(ack,state.input.tick)) return false;
                for (Point p:state.actors.player) if (!sane(p)) return false;
                if (!state.story.valid(true) || !state.world.valid() || (state.ink && state.ink-guardian::guardianTag>6u)) return false;
                if (!state.lives.valid() || (state.jump && state.jump>>16!=0x4a53u)) return false;
                if (!state.surfaces.valid(surfacesFor(level))) return false;
                if (state.driving>1 || state.sketch>4 || (state.driving && state.sketch)) return false;
                if (!packet.vehicles.valid(state.driving!=0)) return false;
                if (!packet.progress.valid(packet.vehicles.slot[0].phase==2,true)) return false;
                if (!packet.hits.valid(level,packet.progress)) return false;
            } else if (!newer(state.input.tick,lastInput) || !controls.progress.valid(true,false)) return false;
            if (awaitingMotion) {
                if (h.seen-firstMotionProbe>=0x80000000u) {
                    // Accept the transport sequence, but skip pre-probe
                    // movement, race progress, actions and actor state.
                    received=h.sequence;
                    echoed=h.seen;
                    return true;
                }
                awaitingMotion=false;
            }
            remoteCastle=state.input.castle;
            if (!host) {
                simulationStep=state.input.step;
                worldTime=state.clock;
                derbyHits=packet.hits;
                acceptRace(packet.progress);
                vehicles=packet.vehicles;
                previousSketch=sketch;
                sketch=state.sketch;
                if (driving!=bool(state.driving)) {
                    driving=bool(state.driving);
                    // The sender clears its two samples on transition.
                    // Recover a dropped first press unless input was muted.
                    if (!edges.ignoreHistory) edges={};
                }
                surfaces=state.surfaces;
                lives=state.lives;
                jump=state.jump;
                ink=state.ink;
                world=state.world;
                story=state.story;
                ack=state.input.tick;
                authoritative=state.actors;
                correction=true;
            } else {
                acceptRace(controls.progress);
                if (oswaldDriving!=bool(controls.oswaldDriving)) {
                    oswaldDriving=bool(controls.oswaldDriving);
                    if (!edges.ignoreHistory) edges={};
                }
                lastInput=state.input.tick;
            }
            remoteHold=false;
            const auto distance=h.sequence-received;
            // A downed player, dialog or silent link can end with a gap.
            // The first packet across it must not resurrect a blocked tap.
            if (!edges.ignoreHistory) {
                for (unsigned i=InputFrame::history;i--;) {
                    const auto age=state.input.age[i];
                    if (age && age<distance) {
                        const auto& sample=state.input.previous[i];
                        edges.push(sample.buttons,sample.aim);
                    }
                }
            }
            edges.ignoreHistory=false;
            remoteHeading=state.input.heading;
            remoteAim=state.input.aim;
            remote=state.input.pad;
            edges.push(Buttons::read(remote),remoteAim);
            remote.buttons&=0xf3cf;
        }
        if (party.pending) {
            // Accept transport acknowledgments while both PCs finish their
            // native wipe. Never carry buffered input or old boss state over.
            clearMotion();
            movie.clear();
        }
        if (h.kind!=Kind::Movie) movie.remote={};
        if (h.kind!=Kind::Hold) remoteScriptTime=0;
        received=h.sequence;
        echoed=h.seen;
        return true;
    }
};

// Preserve the former 60 Hz decay in wall time at every negotiated rate.
inline float correction_weight(unsigned hz,unsigned actor) {
    return 1.f-std::pow(actor?.76f:.52f,60.f/std::clamp(hz,30u,120u));
}

// Compare Oswald against his predicted position when the acknowledged
// input was sampled. Correct the error on top of unacknowledged movement.
struct Prediction {
    cars::History carHistory{};
    cars::RaceHistory race{};
    struct Entry {uint32_t tick;Point pos;};
    Entry history[64]{};
    uint32_t firstAckTick{};
    struct Contact {
        Point anchor{};
        uint32_t since{},ack{};
        bool tracking{},resolved{};
    } contact;
    struct Motion {
        float y{},after{},hostY{};
        uint32_t tick{},jump{},sequence{},ack{};
        bool valid{},descending{},following{};
    } motion[2]{};

    // Retail SetPosition interrupts the jump controller even on a small
    // adjustment. Allow a tick of vertical phase error while in motion.
    // A stationary discrepancy must still converge at the ordinary rate.
    void forget(unsigned blocked) {
        if (blocked&1) motion[0]={};
        if (blocked&2) {
            motion[1]={};
            firstAckTick=0;
            contact={};
            for (auto& e:history) e={};
        }
    }
    bool plan(const Replication& r,const Positions& here,Positions& next,unsigned blocked=0) {
        next=here;
        for (unsigned i=0;i<2;++i) {
            if (blocked&(1u<<i)) continue;
            auto p=target(r,i,here.player[i]);
            if (!sane(p) || !sane(here.player[i]) || distance2(here.player[i],p)>1600) return false;
            next.player[i]=p;
        }
        for (unsigned i=0;i<2;++i) {
            if (blocked&(1u<<i)) continue;
            auto a=here.player[i];
            auto& p=next.player[i];
            auto& m=motion[i];
            const unsigned hz=std::clamp(r.frameHz(),30u,120u);
            // The host continues integrating held input between deliveries.
            // Only its first sample for an input is time-aligned with the
            // history entry. Later samples would count that travel twice.
            // Keep vertical contacts, large corrections and timeout recovery.
            if (i && r.ack) {
                if (!m.valid || r.ack!=m.ack) firstAckTick=r.tick;
                else if (r.tick-firstAckTick<hz/4 && r.tick-r.ack<64 &&
                         history[r.ack%64].tick==r.ack && distance2(a,p)<4.f) {
                    p.x=a.x;
                    p.z=a.z;
                }
            }
            const unsigned ticks=r.tick-m.tick;
            const bool recent=m.valid && ticks<=hz/5;
            const float dy=recent ? std::abs(p.y-m.y)/(std::max)(ticks,1u) : 0.f;
            const bool launch=recent && !i && r.jump && m.jump && r.jump!=m.jump;
            const float hostY=r.authoritative.player[i].y;
            const bool consecutive=recent && ticks==1 && r.received-m.sequence==1 &&
                !launch && (!i || (m.ack && r.ack-m.ack==1 && r.tick-r.ack<64));
            const float fall=m.y-p.y, speed=fall*hz;
            const float hostSpeed=(m.hostY-hostY)*hz;
            const bool descending=consecutive && speed>3 && speed<22 &&
                hostSpeed>3 && hostSpeed<22;
            // SetPosition can stop the controller's descent. Once the guest
            // loses ground on successive falling samples, blending again
            // leaves it suspended above each new target. Follow only the
            // observed height, never extrapolate through the landing surface.
            const float behind=a.y-p.y;
            const float progress=m.after-a.y;
            const bool lagging=behind>(std::max)(.16f,fall+.015f) && progress<fall*.7f;
            const bool interrupted=m.following && progress<fall*.5f;
            const bool recover=descending && m.descending && progress>=-.01f &&
                behind>0 && behind<.75f && (lagging || interrupted);
            const bool touchDown=consecutive && m.following && std::abs(hostSpeed)<.5f &&
                std::abs(speed)<.5f && behind>0 && behind<.44f && progress>=-.01f;
            float tolerance=i?.22f:.08f;
            if (launch || dy*hz>.45f) {
                tolerance=(std::max)(tolerance,(std::min)(.44f,.16f+1.25f*dy));
            }
            const float d=distance2(a,p);
            const float horizontal2=(p.x-a.x)*(p.x-a.x)+(p.z-a.z)*(p.z-a.z);
            const float height=p.y;
            // Even a lateral SetPosition cancels native jump velocity.
            // A delayed report can differ by several vertical steps while
            // both controllers are still on the same arc. Compare at the
            // acknowledged input, including a short window across the apex.
            bool nativeArc=false;
            // At terminal speed a few ticks of phase error exceed the
            // ordinary jump tolerance. A SetPosition back up the arc also
            // resets the follow camera. Require descent on BOTH peers,
            // including when the relay delivers several ticks at once.
            float arcLimit=.9f;
            if (i && recent && ticks && r.received!=m.sequence && behind<0 &&
                progress*hz>2.f*ticks && hostSpeed>2.f*ticks) {
                const float slower=(std::min)(progress*hz,hostSpeed)/ticks;
                arcLimit=(std::min)(1.8f,.9f+.06f*slower);
            }
            m={p.y,a.y,hostY,r.tick,r.jump,r.received,r.ack,true,descending,false};
            if (i && recent && r.ack && r.tick-r.ack<(std::min)(hz/2,63u) &&
                horizontal2<.25f && std::abs(behind)<arcLimit && !recover && !touchDown &&
                history[r.ack%64].tick==r.ack && std::abs(hostY-history[r.ack%64].pos.y)<arcLimit) {
                float y=a.y;
                for (unsigned j=0;j<hz/8;++j) {
                    const auto& e=history[(r.tick-j)%64];
                    if (!e.tick || e.tick!=r.tick-j) break;
                    // Look back for ascent across the apex, but never
                    // carry a previous descent onto a stationary floor.
                    const float velocity=(y-e.pos.y)*hz;
                    if (velocity>2.f || (!j && velocity< -2.f)) {nativeArc=true;break;}
                    if (velocity< -2.f) break;
                    y=e.pos.y;
                }
            }
            if (nativeArc) p=a;
            else if ((recover || touchDown) && d<4) {
                // Keep ordinary horizontal smoothing. A stalled fall does
                // not authorize a snap sideways or a large vertical jump.
                const float w=correction_weight(hz,i);
                p={a.x+(p.x-a.x)*w,(std::max)(height,a.y-.44f),a.z+(p.z-a.z)*w};
            } else if (d<tolerance*tolerance) p=a;
            else if (d<4) {
                const float w=correction_weight(hz,i);
                p={a.x+(p.x-a.x)*w,a.y+(p.y-a.y)*w,a.z+(p.z-a.z)*w};
            }
            // An advancing ack can also jump across a burst. Limit a
            // small horizontal correction against the actual local step,
            // retaining convergence when stationary or blocked by a wall.
            if (i && d<4 && r.ack && r.tick && history[r.tick%64].tick==r.tick) {
                const auto prev=history[r.tick%64].pos;
                const float x=a.x-prev.x,z=a.z-prev.z,step2=x*x+z*z;
                const float dx=p.x-a.x,dz=p.z-a.z,len2=dx*dx+dz*dz;
                if (len2>0) {
                    // A sideways or forward correction can be several
                    // strides long too, particularly while steering.
                    const bool opposing=dx*x+dz*z<0;
                    // Fade the limit out for sustained divergence (e.g.
                    // host collision) before reaching hard snap distance.
                    const float limit=(std::max)((opposing?.15f:1.5f)/hz,.35f*std::sqrt(step2))+
                        (std::max)(0.f,std::sqrt(horizontal2)-1.25f);
                    if (len2>limit*limit) {
                        const float scale=limit/std::sqrt(len2);
                        p.x=a.x+dx*scale;
                        p.z=a.z+dz*scale;
                    }
                }
            }
            // If collision repeatedly undoes the blend at a stationary
            // host contact, settle onto the confirmed surface once. Never
            // infer a stop from a frozen input stream or chase a moving pose.
            if (i) {
                const Point host=r.authoritative.player[1];
                const float gap=distance2(host,a);
                if (!recent || !r.ack || gap<.09f || gap>=4.f ||
                    distance2(contact.anchor,host)>.0025f) contact={};
                if (r.ack && gap>=.09f && gap<4.f && recent) {
                    if (!contact.tracking) contact={host,r.tick,r.ack,true,false};
                    else if (!contact.resolved && r.tick-contact.since>=hz/3 &&
                             r.ack-contact.ack>=hz/5 && r.tick-r.ack<hz/5 &&
                             history[r.ack%64].tick==r.ack &&
                             distance2(history[r.ack%64].pos,host)>.09f) {
                        p=host;
                        contact.resolved=true;
                    }
                }
            }
            m.after=p.y;
            m.following=descending && p.y<a.y;
        }
        return true;
    }
    void remember(uint32_t tick,Point pos) {history[tick%64]={tick,pos};}
    // The host reconstructs the cursor from its own Oswald. Account for
    // residual prediction error at the same input, not the whole distance
    // travelled since the last snapshot. The host still raycasts locally.
    Aim guestRay(const Replication& r,Point feet,Point eye,Point dir) const {
        const auto raw=Aim::from(feet,eye,dir);
        if (!raw.present() || r.host || !r.ack || r.tick-r.ack>=64 ||
            r.tick-r.ack>r.frameHz()/4) return raw;
        const auto& sample=history[r.ack%64];
        const auto host=r.authoritative.player[1];
        if (sample.tick!=r.ack || !sane(host) || !sane(sample.pos) ||
            distance2(sample.pos,host)>.75f*.75f) return raw;
        const Point base{feet.x+(host.x-sample.pos.x),feet.y+(host.y-sample.pos.y),
                         feet.z+(host.z-sample.pos.z)};
        const auto adjusted=Aim::from(base,eye,dir);
        return adjusted.present()?adjusted:raw;
    }
    // An acknowledged airborne error is not a displacement through the
    // landing surface. Once the local descent stops, wait for an ack from
    // the new phase before applying small height offsets from the old one.
    bool landedSince(const Replication& r,Point here) const {
        const float hz=float(std::clamp(r.frameHz(),30u,120u));
        bool falling=false;
        for (uint32_t n=r.ack;n!=r.tick;++n) {
            auto& a=history[n%64];
            auto& b=history[(n+1)%64];
            if (a.tick!=n || b.tick!=n+1) return false;
            float speed=(a.pos.y-b.pos.y)*hz;
            if (falling && speed<.5f) return true;
            falling=speed>3.f;
        }
        return falling && (history[r.tick%64].pos.y-here.y)*hz<.5f;
    }

    Point target(const Replication& r,unsigned index,Point here) const {
        Point p=r.authoritative.player[index];
        if (index==1 && r.ack && r.tick-r.ack<64) {
            auto e=history[r.ack%64];
            if (e.tick==r.ack && distance2(e.pos,here)<16.f) {
                p.x+=here.x-e.pos.x;p.y+=here.y-e.pos.y;p.z+=here.z-e.pos.z;
                if (std::abs(p.y-here.y)<.75f && landedSince(r,here)) p.y=here.y;
            }
        }
        return p;
    }
    void applied(uint32_t ack,Point from,Point to) {
        for (auto& e:history) if (e.tick && (e.tick==ack || newer(e.tick,ack))) {
            e.pos.x+=to.x-from.x;e.pos.y+=to.y-from.y;e.pos.z+=to.z-from.z;
        }
    }
};
} // namespace em2dx::net
