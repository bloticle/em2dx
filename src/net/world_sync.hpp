#pragma once
#include "campaign_travel.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>

namespace em2dx::net {
// Script-only cinematics have no native movie playhead. GetElapsedTime
// measures the world's progress including slow frames, unlike wall time.
struct ScriptClock {
    uint64_t room{};
    float origin{};
    static constexpr uint32_t limit=600000;
    uint32_t sample(uint64_t map,float now) {
        if (!map || !std::isfinite(now) || now<0) {*this={};return 0;}
        if (map!=room || now<origin) {room=map;origin=now;}
        const float seconds=now-origin;
        return seconds<600.f?1+uint32_t(seconds*1000.f):0;
    }
    static bool ahead(uint32_t local,uint32_t host,uint64_t age) {
        // Leave room for the next 30 Hz report. Never hold a guest if
        // the leader has stopped supplying this clock.
        return host && host<=limit && age<=450 && local>host+75;
    }
};
// Reliable traffic has its own sequence space. Movement samples may pass a
// stream checkpoint or an action, but can never acknowledge or cancel it.
// Vita 0xCC. A rotator has a wrapped angle, accumulated travel and a
// direction flag. A spline instead has an ordered knot pair and phase.
struct Mechanism {
    uint64_t name{},segment{};
    float position{},motion{};
    uint32_t reversed{};
    float stop{-1.f};
    bool valid() const {
        if (name<=2 || reversed>1 || !std::isfinite(motion) || !std::isfinite(position)) return false;
        if (!segment) return std::abs(position)<=100 && std::abs(motion)<=1000000 && stop==-1.f;
        return position>=0 && position<=1 && std::abs(motion)<=1000 &&
            (stop==-1.f || (stop>=0 && stop<=1));
    }
    bool matches(const Mechanism& other) const {
        return name==other.name && segment==other.segment;
    }
    float phaseCorrection(const Mechanism& here) const {
        if (!segment || !matches(here) || !valid() || !here.valid()) return 0;
        const float difference=position-here.position;
        // Keep endpoints and callbacks under local collision control.
        if (std::abs(difference)<.008f) return 0;
        return std::clamp(difference*.5f,-.04f,.04f);
    }
};
// A streamed object can arrive several snapshots after its controller.
// Require sustained disagreement on the same named follower, never a
// single missing sample or a gap in transport.
struct PathDrift {
    uint64_t name{},since{},last{};
    unsigned samples{};
    bool observe(uint64_t key,bool wrong,uint64_t now) {
        if (!wrong) {
            if (name==key) *this={};
            return false;
        }
        if (!name || now<last || now-last>1500) *this={key,now,now,0};
        if (name!=key) return false;
        last=now;
        return ++samples>=8 && now-since>=4500;
    }
};
struct ScriptAction {
    uint64_t self{},activator{};
    uint32_t id{};
    float value{};
    float travel{};
    uint32_t reversed{};
    bool valid() const {
        if (id==508) return !activator && Mechanism{self,0,value,travel,reversed}.valid();
        if (travel!=0 || reversed) return false;
        if (!std::isfinite(value)) return false;
        if ((id>=1 && id<=80) || (id>=509 && id<=536)) return value==0;
        return id>=501 && id<=507 && std::abs(value)<=1000000.f;
    }
};
struct WorldSignal {
    enum Type:uint32_t { Baseline=1, Waiting, Release, Action, Applied };
    uint32_t type{},generation{},number{},gate{};
    uint64_t entry{};
    ScriptAction action{};
    bool valid(bool fromHost,uint64_t map) const {
        if (!generation) return false;
        if (type==Action) return fromHost && number && !gate && !entry && action.valid();
        if (action.id || action.self || action.activator || action.value!=0 || action.travel!=0 || action.reversed) return false;
        switch(type) {
        case Baseline: return fromHost && !gate && !number && !travel::joinEntry(map,entry).empty();
        case Applied: return !fromHost && !entry && !gate && number;
        case Waiting: return !entry && gate && number;
        case Release: return fromHost && !entry && gate && number;
        default: return false;
        }
    }
};
static_assert(sizeof(WorldSignal)==56);

struct WorldSync {
    using S=WorldSignal;
    static constexpr unsigned capacity=64;
    uint64_t room{},entry{};
    uint32_t generation{},queued{},ack{},transmitted{},applied{},reported{};
    bool dirty{};
    std::array<ScriptAction,capacity> events{};
    struct Barrier {
        uint32_t site{},ticket{};
        uint64_t since{};
        bool remote{},announced{},released{},complete{};
    } gate{},nextGate{};
    uint32_t releasedTicket{},releasedSite{};
    bool replayRelease{};
    uint64_t mismatchSince{};
    uint32_t lastTicket{};
    bool failed{};
    void begin(uint64_t map,uint32_t gen,uint64_t state) {
        *this={};room=map;generation=gen;entry=state;dirty=true;
    }
    void publish(uint64_t map,uint64_t state,bool reset=false) {
        if (!state || travel::joinEntry(map,state).empty()) return;
        if (!generation || room!=map || reset) {
            begin(map,generation+1,state);
        } else if (entry!=state) {
            entry=state;dirty=true;
        }
    }
    void retry() {
        dirty=true;transmitted=ack;reported=0;
        gate.announced=false;
        replayRelease=releasedTicket!=0;
    }
    bool submit(ScriptAction a) {
        if (!generation || !a.valid() || queued==UINT32_MAX || queued-ack>=capacity) return false;
        events[queued++%capacity]=a;
        return true;
    }
    const ScriptAction* pending() const {return applied<queued?&events[applied%capacity]:nullptr;}
    // Called only by the real game script after local streaming has finished.
    // A guest reaching the call first waits for the host's numbered ticket.
    bool poll(bool host,uint32_t site,uint64_t now) {
        if (!generation || !site) return true;
        if (gate.complete) {gate=nextGate;nextGate={};}
        if (gate.since && now-gate.since>20000) {failed=true;return false;}
        if (gate.site && gate.site!=site) {
            if (!mismatchSince) mismatchSince=now?now:1;
            if (now>mismatchSince+20000) failed=true;
            return false;
        }
        mismatchSince=0;
        if (!gate.since) {
            gate.site=site;gate.since=now?now:1;
            if (host) gate.ticket=++lastTicket;
        }
        if (gate.released) {gate.complete=true;return true;}
        return false;
    }
    bool accept(bool host,uint64_t map,const S& s) {
        if (!s.valid(!host,map)) return false;
        if (s.type==S::Baseline) {
            if (s.generation<generation) return true;
            if (s.generation>generation) begin(map,s.generation,s.entry);
            if (room!=map) return false;
            entry=s.entry;return true;
        }
        if (room!=map || s.generation!=generation) return true;
        switch(s.type) {
        case S::Waiting:
            if (host) {
                if (gate.ticket==s.number && gate.site==s.gate && gate.since) gate.remote=true;
                if (releasedTicket==s.number && releasedSite==s.gate) replayRelease=true;
            } else if (s.number>lastTicket) {
                // A second host call may arrive before the guest VM has
                // consumed the preceding release, even at the same site.
                auto& target=gate.ticket && !gate.complete?nextGate:gate;
                if (&target==&nextGate && target.ticket) return false;
                if (target.complete || target.site!=s.gate) target={};
                target.site=s.gate;target.ticket=lastTicket=s.number;
                target.remote=true;target.announced=false;
            }
            return true;
        case S::Release:
            if (gate.site==s.gate && gate.ticket==s.number && gate.since) gate.released=true;
            return true;
        case S::Action:
            if (s.number<=queued) {reported=0;return true;}
            if (s.number!=queued+1 || queued-applied>=capacity) return false;
            events[queued++%capacity]=s.action;
            return true;
        case S::Applied:
            if (s.number>queued) return false;
            if (s.number>ack) ack=s.number;
            return true;
        default:return false;
        }
    }
    template<class Emit> bool flush(bool host,Emit emit) {
        if (!generation) return true;
        if (host && dirty) {
            if (!emit(S{S::Baseline,generation,0,0,entry})) return false;
            dirty=false;
        }
        if (host) {
            while (transmitted<queued) {
                if (!emit(S{S::Action,generation,transmitted+1,0,0,events[transmitted%capacity]})) return false;
                ++transmitted;
            }
        } else if (reported<applied) {
            if (!emit(S{S::Applied,generation,applied})) return false;
            reported=applied;
        }
        if (host && replayRelease) {
            if (!emit(S{S::Release,generation,releasedTicket,releasedSite})) return false;
            replayRelease=false;
        }
        if (gate.ticket && gate.since && !gate.announced) {
            if (!emit(S{S::Waiting,generation,gate.ticket,gate.site})) return false;
            gate.announced=true;
        }
        if (host && gate.remote && !gate.released) {
            if (!emit(S{S::Release,generation,gate.ticket,gate.site})) return false;
            gate.released=true;
            releasedTicket=gate.ticket;releasedSite=gate.site;
        }
        return true;
    }
};
}
