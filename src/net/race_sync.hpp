#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace em2dx::net::cars {
// Indexed by the eight calls in AUT_LaunchRace. Different races can
// have the same duration, including both 60 second derbies.
inline constexpr unsigned durations[]={0,50,80,105,70,95,60,80,60};
struct Race {
    static constexpr unsigned scoreLimit=4096;
    float duration{},left{};
    uint8_t phase{},gate{},event{},go{};
    uint32_t score{},run{},partner{};
    bool valid(bool seated,bool host) const {
        if (!phase) return !gate && !score && !duration && !left && !event && !go && !run && !partner;
        return seated && event && event<=8 && duration==durations[event] && left>0 && left<=duration &&
            phase<=2 && gate>=1 && gate<=3 && score<=scoreLimit && run && go<=1 &&
            (!go || (host && partner)) && (!host || !partner || go);
    }
    bool paired(const Race& other) const {
        return run && other.run && partner==other.run && other.partner==run &&
            event==other.event && (go || other.go);
    }
    bool starting() const {return phase==1 && gate==1 && duration-left<=1.f;}
};
static_assert(sizeof(Race)==24);

// Each TimerStart gets a local number. Peers can have different histories
// before joining. Only the host can grant a start, in response to an echo
// of this exact attempt. Keep the grant across lost snapshots and reconnects.
struct RaceStart {
    uint32_t run{},partner{};
    uint64_t began{};
    bool released{},timedOut{},holding{};

    void poll(Race& here,const Race& other,bool host,uint64_t now,bool ready=true) {
        holding=false;
        if (!here.run) return;
        if (here.run!=run) {
            *this={};
            run=here.run;
            began=now;
        }
        if (!released && !timedOut) {
            if (!here.starting() || now-began>=4000) {
                timedOut=true;
                partner=0; // A delayed grant can no longer pair this attempt.
            }
            else if (!ready) partner=0;
            else if (other.run && other.event==here.event) {
                if (host) {
                    if (other.starting() && other.partner==run) {
                        partner=other.run;
                        released=true;
                    }
                } else if (!other.partner && other.starting()) partner=other.run;
                else if (other.go && other.partner==run && other.run==partner) released=true;
            }
        }
        here.partner=partner;
        here.go=host && released;
        holding=!released && !timedOut;
    }
};

// Require two advancing clocks and persistent error in the same direction.
// Always leave expiry, ticking sounds and the HUD update to the retail tick.
struct RaceHistory {
    Race previous{};
    float localLeft{},error{};
    uint32_t tick{};
    unsigned mismatch{};
    bool warning{};

    float observe(Race here,Race remote,uint32_t now,unsigned rate,bool guest,unsigned ageTicks) {
        if (!here.valid(true,!guest) || !remote.valid(true,guest) || !here.paired(remote) ||
            rate<30 || rate>120 || (guest && ageTicks>rate/5)) {
            *this={};
            return 0;
        }
        const auto elapsed=now-tick;
        const bool continuous=previous.paired(here) && elapsed && elapsed<=rate/5 &&
            previous.duration==remote.duration && previous.left>remote.left && localLeft>here.left &&
            previous.left-remote.left<.4f && localLeft-here.left<.4f;
        const bool same=here.duration==remote.duration && here.phase==remote.phase && here.gate==remote.gate;
        const float delta=remote.left-(guest?.5f*ageTicks/rate:0.f)-here.left;
        const bool different=!same || here.score!=remote.score || std::abs(delta)>2.f;
        mismatch=different && continuous?(std::min)(mismatch+elapsed,rate*2):0;
        warning=mismatch>=rate*2;
        const bool adjust=guest && continuous && same && previous.phase==remote.phase &&
            previous.gate==remote.gate && std::abs(delta)<=2.f && std::abs(delta)>.04f &&
            delta*error>0 && here.left>.25f && remote.left>.25f;
        previous=remote;
        localLeft=here.left;
        tick=now;
        error=same && std::abs(delta)<=2.f && std::abs(delta)>.04f?delta:0;
        if (!adjust) return 0;
        const float limit=.25f/rate;
        return std::clamp(delta,-limit,limit);
    }
};
} // namespace em2dx::net::cars
