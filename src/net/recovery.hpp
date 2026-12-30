#pragma once
#include <cstdint>
#include "party_sync.hpp"
namespace em2dx::net {
// Only the first screenplay at a host-directed entrance may be an
// already-completed intro. Never accelerate a later story event.
struct IntroReplay {
    uint64_t room{},arrived{},film{},last{};
    bool active(uint64_t now,uint64_t map,uint64_t name,bool camera,bool hostPlaying) {
        if (!room || map!=room) { *this={};return false; }
        if (!arrived) arrived=now;
        if ((!film && now-arrived>10000) || (film && (!camera || now-last>500 ||
            (name && film!=name))) || now-arrived>45000) {
            *this={};
            return false;
        }
        if (!camera || !name) return false;
        film=name;last=now;
        return hostPlaying;
    }
};
// Reposition only the guest, after independent post-hold snapshots agree.
// Never extend this permission to ordinary prediction or to another room.
struct Alignment {
    uint64_t room{},last{};
    uint32_t sequence{},samples{};
    Positions previous{};
    bool observe(uint64_t now,uint64_t map,uint32_t seq,const Positions& pose) {
        if (!map || !validSpawn(pose)) {*this={};return false;}
        if (room==map && samples && (seq==sequence || seq-sequence>=0x80000000u)) return false;
        if (room!=map || now-last>250 ||
            distance2(previous.player[0],pose.player[0])>25 ||
            distance2(previous.player[1],pose.player[1])>25) samples=0;
        previous=pose;room=map;sequence=seq;last=now;
        return ++samples>=3;
    }
};
// A stalled game thread resumes with a queue of old control samples.
// Consume reliable changes, but discard motion through the final partial
// batch. Otherwise the last few packets can replay a shot after a movie.
struct DrainBarrier {
    uint64_t lastPoll{};
    bool draining{};
    bool discard(uint64_t now,bool full) {
        bool stalled=lastPoll && now-lastPoll>220;
        lastPoll=now;
        bool old=draining || full || stalled;
        draining=full;
        return old;
    }
};
// An advancing incoming sequence alone does not prove our controls
// reached the other PC. If acknowledgment progress stops, the next packet
// we send is a neutral Standby. Reject queued progress until a packet sent
// after that boundary comes back. All timestamps are local monotonic ms.
struct RoundTrip {
    enum Action { Play, Probe, Wait, Reconnect };
    static constexpr uint64_t silenceMs=450, repeatMs=100, retryMs=8000, maxHoldMs=15000;
    uint64_t progress{},began{},probeTime{},nextProbe{};
    uint32_t seen{},firstProbe{};
    bool armed{},stalled{},probing{},deferred{};

    bool hold(uint64_t now) const {return stalled && now-began<maxHoldMs;}
    void lost(uint64_t now) {
        // Lose the old sequence space even if the link failed while a
        // loader owned the clock or before our first gameplay sample.
        if (!stalled && !deferred) began=now;
        if (armed) stalled=true;
        else deferred=true;
        probing=false;
    }
    void requireFresh(uint64_t now) {
        // Even a healthy socket can have inputs in flight when actors
        // disappear. Release the clock during the interruption and require
        // a new probe after it, preserving any previous hold deadline.
        const auto start=(stalled || deferred)?began:now;
        *this={};
        deferred=true;
        began=start;
    }
    bool reconnecting(uint64_t now) const {
        // A routine return to gameplay is a sync, not a socket failure.
        return stalled && probing && now-probeTime>=silenceMs;
    }
    Action poll(uint64_t now,uint32_t echo,uint32_t sent,bool resumeReady=true) {
        if (!armed) {
            armed=true;progress=now;seen=echo;
            if (deferred) {stalled=true;deferred=false;}
        }
        if (!stalled && now-progress>=silenceMs) {
            stalled=true;began=now;
        }
        if (stalled) {
            if (!probing) {
                probing=true;
                firstProbe=sent+1;
                probeTime=nextProbe=now;
            // The host can resume on a confirmed Standby. The guest
            // also needs fresh actor positions from a host snapshot.
            } else if (resumeReady && echo-firstProbe<0x80000000u) {
                stalled=probing=false;seen=echo;progress=now;
                return Play;
            }
            if (now-probeTime>=retryMs) return Reconnect;
            if (now<nextProbe) return Wait;
            nextProbe=now+repeatMs;
            return Probe;
        }
        if (seen!=echo) {seen=echo;progress=now;}
        return Play;
    }
};
// A confirmed standby can finish a socket retry even though one player
// is still loading. Keep this independent of that socket's lifetime.
struct TravelWait {
    static constexpr uint64_t limitMs=180000;
    uint64_t until{},lastMovie{},credited{};
    // A confirmed shared movie is progress. Charge packet gaps, loading,
    // one-sided playback and retries to the original travel deadline.
    // Limit the credit even if a decoder gets stuck sending callbacks.
    void movie(uint64_t now,bool matched) {
        constexpr uint64_t cap=600000;
        if (!until || !matched || now>=until) {lastMovie=0;return;}
        if (lastMovie && now>lastMovie && now-lastMovie<=250) {
            auto gap=now-lastMovie;
            if (gap>cap-credited) gap=cap-credited;
            until+=gap;
            credited+=gap;
        }
        lastMovie=now;
    }
    void begin(uint64_t now) {
        if (!until) until=now+limitMs;
    }
    bool expired(uint64_t now) const {return until && now>=until;}
};
// One deadline across all retries. Reset it only after both roles are
// re-established. A successful socket open alone does not imply recovery.
struct Recovery {
    static constexpr unsigned budgets[]={30,60,90,120,180};
    static constexpr unsigned seconds(unsigned value) {
        for (auto n:budgets) if (value==n) return n;
        return 60;
    }
    uint64_t until{}, next{};
    unsigned retries{};
    uint32_t firstStandby{};
    bool awaitingStandby{};
    bool active() const {return until!=0;}
    bool expired(uint64_t now) const {return active() && now>=until;}
    // On a connected replacement socket the original partner may still
    // need player transforms for Hello or a native handoff for Ready.
    // Keep the first outage deadline. Fresh joins retain their own limits.
    bool waitingForHello(uint64_t now,uint64_t openedAt) const {
        return active()?now<until:now-openedAt<60000;
    }
    bool waitingForReady(uint64_t now,uint64_t published) const {
        return active()?now<until:now-published<8000;
    }
    void lost(uint64_t now,bool host,unsigned budget=60) {
        awaitingStandby=false;
        // Sample once per outage. Retrying or changing the setting cannot
        // extend an existing deadline, including during a level transition.
        if (!active()) until=now+1000u*seconds(budget);
        unsigned backoff=retries<4?250u<<retries:4000u;
        next=now+backoff+(host?0:500);
        ++retries;
    }
    bool due(uint64_t now) const {return next && now>=next && !expired(now);}
    void opened() {next=0;awaitingStandby=false;}
    // Only record packets sent after both Ready messages. An acknowledged
    // hold proves this socket works even if a movie, controller or level
    // still prevents gameplay. No Ready or old-socket echo can end a retry.
    void sentStandby(uint32_t sequence) {
        if (!active() || next || awaitingStandby) return;
        firstStandby=sequence;
        awaitingStandby=true;
    }
    bool confirmStandby(uint32_t seen) {
        if (!awaitingStandby || seen-firstStandby>=0x80000000u) return false;
        done();
        return true;
    }
    void done() {*this={};}
};
}
