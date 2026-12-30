#pragma once
#include <cstdint>
#include <array>
#include "campaign_travel.hpp"

namespace em2dx::arcade {
using net::travel::key;
inline constexpr uint64_t north=key("meanstreet_north");
struct Cabinet {
    const char *title,*entry,*pinA,*pinB,*model;
    uint64_t level;
};
inline constexpr Cabinet games[]={
    {"Blotworx Dragon","FTL_BlotworxDragon.Arcade","Friendly_Dragon","Ring_of_fire",
     "MSN_ArcadeMachine_Dragon",key("ftl_blotworxdragon")},
    {"Prescott's Mech","FTL_PrescottsArena.ArcadeStart","Second_Chance","Napoleon_Complex",
     "MSN_ArcadeMachine_Arena",key("ftl_prescottsarena")},
    {"Mad Doctor's Ride","MST_NewRide.ArcadeUpper","Trust_the_Mad_Doctor","Down_with_the_Mad_Doctor",
     "MSN_ArcadeMachine_DocRide",key("mst_newride")}
};
template<class Has> unsigned unlocked(Has has) {
    unsigned mask=0;
    for (unsigned i=0;i<3;++i) if (has(games[i].pinA) && has(games[i].pinB)) mask|=1u<<i;
    return mask;
}
enum Mode : unsigned { Solo, Split, Online };
inline constexpr const char* modes[]={"Solo","Split Screen","Online"};
inline constexpr unsigned maxMs=3600000;
constexpr unsigned board(unsigned game,unsigned mode) {return game*3+mode;}
struct Times {
    uint32_t ms[3]{};
    bool add(unsigned value) {
        if (!value || value>maxMs || (ms[2] && value>=ms[2])) return false;
        for(auto& t:ms) {
            if(value==t) return false;
            if(!t || value<t) {auto old=t;t=value;value=old;}
            if(!value) return true;
        }
        return true;
    }
};
struct Records {
    uint32_t magic=0x31435241;
    Times best[9]{};
    bool valid() const {
        if(magic!=0x31435241) return false;
        for(auto& list:best) for(unsigned i=0;i<3;++i)
            if(list.ms[i]>maxMs || (i && list.ms[i] && (!list.ms[i-1] || list.ms[i]<=list.ms[i-1]))) return false;
        return true;
    }
};

// Reliable transport, independent of the motion sequence. Each side checks
// its own arcade and checkpoint before either requests a native transition.
enum class Op:uint32_t { Nothing, Offer, Ready, Go, Finish, Cancel };
struct Signal {
    Op op{};
    uint32_t round{}, game{},ms{};
    bool valid(bool fromHost) const {
        if(!round || game>=3 || (op==Op::Finish ? !ms || ms>maxMs : ms!=0)) return false;
        return op==Op::Cancel || (fromHost ?
            op==Op::Offer || op==Op::Go || op==Op::Finish : op==Op::Ready);
    }
};
struct Pair {
    enum Phase { Idle, Offered, Accepted, Started } phase{};
    uint32_t round{},game{};
    uint64_t since{};
    Signal send(Op op,unsigned ms=0) const {return {op,round,game,ms};}
    Signal offer(unsigned choice,uint64_t now) {
        if(phase!=Idle || choice>=3) return {};
        phase=Offered; game=choice; since=now;
        if(!++round) ++round;
        return send(Op::Offer);
    }
    void reset() {phase=Idle;since=0;}
    Signal cancel() {
        if(phase==Idle) return {};
        reset();
        return send(Op::Cancel);
    }
    // Only the host can award a time. A mismatched, repeated or old
    // packet has no side effects, including after returning to the hub.
    Signal receive(Signal s,bool host,bool eligible,uint64_t now) {
        if(!s.valid(!host)) return {};
        if(s.op==Op::Offer) {
            if(phase!=Idle || (round && int32_t(s.round-round)<=0)) return {};
            round=s.round;game=s.game;since=now;phase=Accepted;
            return eligible?send(Op::Ready):cancel();
        }
        if(phase==Idle || s.round!=round || s.game!=game) return {};
        if(s.op==Op::Cancel || (phase==Started && s.op==Op::Finish)) {reset();return {};}
        if((s.op==Op::Ready && phase==Offered) || (s.op==Op::Go && phase==Accepted)) {
            if(!eligible || now-since>=15000) return cancel();
            phase=Started;since=now;
            if(host) return send(Op::Go);
        }
        return {};
    }
};
struct TurretStart {
    enum Action { Wait, Lower, Resume };
    uint64_t readyAt{};
    bool done{};
    Action step(uint64_t now,int current,int next,int count,int cursor,bool film,bool pending) {
        if(done || film || count<=0) return Wait;
        if(current!=1 && current!=17) {
            if(readyAt || current==15) done=true;
            return Wait;
        }
        if(!pending || next!=15 || cursor!=0) return Wait;
        if(!readyAt && current==1) {
            readyAt=now+1600;
            return Lower;
        }
        if(readyAt && now>=readyAt && current==17) {
            done=true;
            return Resume;
        }
        return Wait;
    }
};

struct Run {
    unsigned game{},mode{};
    uint64_t launched{},started{};
    bool active{},won{},returning{},invalid{};
    void start(unsigned which,unsigned party,uint64_t now) {
        *this={which,party,now,0,true};
    }
    // A checkpoint can briefly expose a different map, a street spawn
    // or the interior door. None of those are multiplayer destinations.
    bool staging() const {return active && mode==Online && (returning || invalid);}
    unsigned result(uint64_t now) const {
        if(!active || returning || invalid || !won || !started || now<=started ||
           now-started>maxMs) return 0;
        return unsigned(now-started);
    }
};
}
