#pragma once
#include <cmath>
#include <cstdint>

namespace em2dx::net {
struct Point { float x,y,z; };
struct Positions { Point player[2]; };
inline bool sane(const Point& p) {
    return std::abs(p.x)<100000 && std::abs(p.y)<100000 && std::abs(p.z)<100000;
}
inline float distance2(Point a,Point b) {
    const auto x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;
    return x*x+y*y+z*z;
}
inline bool validSpawn(const Positions& p) {
    return sane(p.player[0]) && sane(p.player[1]) &&
        (distance2(p.player[0],{})>1e-8f || distance2(p.player[1],{})>1e-8f);
}

// Per-room counters outlive the socket. Only the game can advance the local
// counter. A remote report alone can never authorize ordinary movement.
struct PartyState {
    uint32_t run{},arrived{};
    Positions spawn{};
    uint64_t checkpoint{};
    bool valid() const {
        if (!run || arrived>1) return false;
        if (arrived) return validSpawn(spawn);
        return distance2(spawn.player[0],{})==0 && distance2(spawn.player[1],{})==0;
    }
};
struct PartySync {
    uint32_t run{},other{},firstSpawn{};
    uint64_t checkpoint{},remoteCheckpoint{};
    bool sameCheckpoint() const {return checkpoint && remoteCheckpoint==checkpoint;}
    bool pending{},sentSpawn{},remoteReady{},settled{},reported{};
    Positions here{},there{};
    uint64_t began{},stable{},lastPoll{},since{},lastEvidence{};
    uint32_t evidence{},sample{};
    bool sampled{};
    unsigned requested{};
    uint64_t nativeSince{};
    // The first fall can be cancelled by a boss script, leaving both
    // actors up with requested==1. Give a normal wipe time to start, then
    // permit the verified visitor reload. Never issue repeated falls.
    bool nativePending(uint64_t now) {
        if (!requested || !localBehind()) {nativeSince=0;return false;}
        if (!nativeSince) nativeSince=now;
        return now-nativeSince<(requested==3?8000u:2500u);
    }
    bool localBehind() const {return pending && other>run;}
    bool localAhead() const {return pending && run>other;}
    bool holding(uint64_t now) const {return pending && settled && now-stable<15000;}
    void interrupt() {since=lastEvidence=0;sampled=false;}
    void reconnect() {
        sentSpawn=remoteReady=reported=false;
        remoteCheckpoint=0;
        interrupt();
        evidence=lastPoll=0;
        if (!settled) stable=0;
    }
    bool compatible(uint32_t remote,bool waiting) const {
        if ((!run && !remote && waiting) || remote<other || (remote>run && remote-run!=1) || (run>remote && run-remote!=1)) return false;
        return remote==run || pending || waiting;
    }
    void resumed(uint32_t remote,bool waiting) {
        other=remote;
        pending=pending || waiting || run!=other;
    }
    // The native wipe callback can fire again just after the first host
    // report. A visitor's local checkpoint belongs to another world. Only
    // followVisit can bind the host checkpoint and authorize its new run.
    bool beginLocal(bool host,bool visiting) {
        // A visitor may mirror native defeat only after a verified match,
        // both native falls, and the host's settled report for this run.
        return (host || !visiting || (localBehind() && remoteReady &&
                sameCheckpoint() && requested==3)) && begin();
    }
    bool nativeVisit(uint64_t verified,uint64_t localEntry,uint64_t hostEntry) const {
        return localBehind() && remoteReady && sameCheckpoint() &&
            verified==remoteCheckpoint && localEntry && localEntry==hostEntry;
    }
    bool begin() {
        if (localAhead() || (pending && !localBehind()) || run==UINT32_MAX) return false;
        ++run;
        pending=true;
        stable=lastPoll=0;
        settled=sentSpawn=false;
        interrupt();
        return true;
    }
    bool receive(const PartyState& state,uint32_t seq) {
        if (!state.valid() || state.run<other || (state.run>run && state.run-run!=1)) return false;
        if (state.run<=run && !pending) return true; // delayed final packet
        if (state.run<run) return true;
        if (remoteCheckpoint && state.checkpoint!=remoteCheckpoint) return false;
        if (remoteReady && !state.arrived) return false;
        if (remoteReady) for (unsigned i=0;i<2;i++)
            if (distance2(state.spawn.player[i],there.player[i])!=0) return false;
        remoteCheckpoint=state.checkpoint;
        other=state.run;
        pending=true;
        reported=true;
        evidence=seq;
        remoteReady=state.arrived!=0;
        there=state.spawn;
        return true;
    }
    // A visitor cannot reload the host's save. Wait for the native host
    // respawn and a continuous stream of reports before re-entering locally.
    // checkpoint identifies this attempt only, never a local save to load.
    bool followVisit(uint64_t now,bool host,bool eligible) {
        if (host || !localBehind() || !remoteReady || !remoteCheckpoint) {
            interrupt();return false;
        }
        checkpoint=remoteCheckpoint;
        return follow(now,host,eligible);
    }
    // A delayed packet, a single frame or a gap cannot drive the controller.
    bool follow(uint64_t now,bool host,bool eligible) {
        if (host || !eligible || !reported || !localBehind() || !sameCheckpoint()) {
            interrupt();return false;
        }
        if (sampled && sample==evidence) return false;
        if (!sampled || now-lastEvidence>250) since=now;
        lastEvidence=now;
        sample=evidence;sampled=true;
        return now-since>=400;
    }
    // During the evidence window an autosave can move the local marker,
    // or the original copy can disappear. A lagging peer has sent only
    // Standby, so it can still withdraw that unadvertised marker.
    bool confirmFollow(uint64_t verified) {
        if (!localBehind() || !sameCheckpoint()) return false;
        if (checkpoint==verified) return true;
        checkpoint=verified;
        interrupt();
        return false;
    }
    void observe(uint64_t now,bool ready,Positions p) {
        if (!began) began=now;
        if (settled || localBehind()) return;
        if (!ready || !validSpawn(p)) {stable=0;return;}
        if (!stable || now-lastPoll>220) stable=now;
        lastPoll=now;
        if (now-stable>=350) {settled=true;here=p;}
    }
    PartyState report(uint32_t seq) {
        if (settled && !sentSpawn) {firstSpawn=seq;sentSpawn=true;}
        return {run,unsigned(settled),settled?here:Positions{},checkpoint};
    }
    bool mismatch() const {
        if (pending && checkpoint && remoteCheckpoint && !sameCheckpoint()) return true;
        if (!pending || !settled || !remoteReady || other!=run) return false;
        for (unsigned i=0;i<2;++i)
            if (distance2(here.player[i],there.player[i])>100.f) return true;
        return false;
    }
    bool finish(uint32_t seen) {
        if (!pending || !settled || !remoteReady || other!=run || !sentSpawn ||
            seen-firstSpawn>=0x80000000u || mismatch()) return false;
        pending=sentSpawn=remoteReady=settled=reported=false;
        requested=0;
        nativeSince=0;
        checkpoint=remoteCheckpoint=0;
        began=stable=lastPoll=0;
        interrupt();
        return true;
    }
};
}
