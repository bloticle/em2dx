#pragma once
#include <cstdint>
#include <bit>
#include <cmath>

namespace em2dx::net {
// A bit identifies a shipped model, never a runtime entity handle. A missing
// mask means the stage is changing or the local roster could not be verified.
struct DragonArmor {
    static constexpr unsigned count=18;
    static constexpr uint32_t all=(1u<<count)-1;
    static constexpr uint32_t bellyAndTail=0xfc3; // bits 0-1 and 6-11
    uint32_t known{},painted{};
    static uint32_t mask(float stage,float route) {
        if (route!=1 && route!=2) return 0;
        if (stage==1 || stage==5) return all;
        if (stage==2) return bellyAndTail;
        return 0;
    }
    bool valid(uint32_t allowed) const {
        return (!known || known==allowed) && !(painted&~known);
    }
    uint32_t difference(DragonArmor other) const {
        return known & other.known & (painted^other.painted);
    }
};

// The force call, the model property and OnArmorPieceFully* need not
// finish on the same tick. Only the controller owns this reservation. It
// survives holds and new sockets, but never a new room or a party wipe.
struct DragonPending {
    unsigned phase{},bit{},before{};
    float counter{};
    bool acknowledged(DragonArmor local,float value) const {
        return ((local.painted^before)&bit) &&
            value-counter==std::popcount(local.painted)-std::popcount(before);
    }
};

struct DragonRepair {
    unsigned phase{},sequence{},target{},observed{};
    uint64_t last{},since{};
    float count{};
    // These checks match the PC script's exact equality comparisons.
    static bool trigger(unsigned stage,float n) {
        return stage==1 ? n==9 || n==-9 :
               stage==2 ? n==5 || n==-7 : n==13 || n==-25;
    }
    unsigned poll(DragonPending& pending,uint64_t now,unsigned seq,unsigned context,
                  DragonArmor host,DragonArmor local,float goal,float here) {
        if (!context || !host.known || host.known!=local.known) {
            *this={};return 0;
        }
        if (phase==context && int32_t(seq-sequence)<=0) return 0;
        if (pending.phase!=context) pending={};
        // A callback changes the count by exactly one. Do not use a mesh
        // change alone as proof, or repair a lagging script by changing
        // a different piece. Include independent local hits in the delta.
        if (std::trunc(here)!=here || goal-here!=std::popcount(host.painted)-std::popcount(local.painted)) {
            *this={};return 0;
        }
        bool ack=pending.bit && pending.acknowledged(local,here);
        bool follow=ack && pending.before==observed && local.painted==(observed^pending.bit);
        if (ack) pending={};
        if (phase!=context || now-last>250 || target!=host.painted ||
            (!follow && (observed!=local.painted || here!=count))) since=now;
        phase=context;sequence=seq;last=now;count=here;
        target=host.painted;observed=local.painted;
        auto diff=host.difference(local);
        if (!diff || pending.bit || now-since<400) return 0;
        // Never open a spatter phase on an intermediate swap. If the goal
        // itself triggers the phase, leave that callback until the last bit.
        auto paint=diff&target,thin=diff&observed;
        if (!std::has_single_bit(diff)) {
            if (trigger(context/4,here+1)) paint=0;
            if (trigger(context/4,here-1)) thin=0;
        }
        bool preferPaint=goal>here || (goal==here && here<0);
        auto choices=(preferPaint && paint) || !thin ? paint : thin;
        auto bit=choices&(0u-choices);
        if (bit) pending={context,bit,observed,here};
        return bit;
    }
};

struct ArmorRepair {
    uint64_t last{},since[DragonArmor::count]{};
    uint32_t sequence{},previous{},target{},phase{},issued{};
    // Sample on the guest simulation thread. Let replicated input resolve a
    // late impact first. Never issue a batch of changes across a script event.
    template<class Parts>
    uint32_t poll(uint64_t now,uint32_t seq,uint32_t context,Parts host,Parts local,
                  float hostCounter,float localCounter) {
        if (!context || !host.known || host.known!=local.known) {
            *this={};return 0;
        }
        if (context!=phase || now-last>250) *this={};
        if (phase && seq==sequence) return 0;
        auto diff=host.difference(local);
        auto stable=diff & previous & ~(target^host.painted);
        issued&=stable; // one dispatch until evidence changes or the link resets
        previous=diff;target=host.painted;last=now;phase=context;sequence=seq;
        uint32_t ready=0;
        static_assert(Parts::count<=DragonArmor::count);
        for (unsigned i=0;i<Parts::count;++i) {
            auto bit=1u<<i;
            if (!(stable&bit)) since[i]=now;
            else if (now-since[i]>=400) ready|=bit;
        }
        ready&=~issued;
        // Favor the change that closes the counter gap. For a swap at equal
        // totals move toward zero first to avoid crossing a chain threshold.
        bool paint=hostCounter>localCounter || (hostCounter==localCounter && localCounter<0);
        auto preferred=ready & (paint ? host.painted : ~host.painted);
        if (preferred) ready=preferred;
        uint32_t bit=ready & (0u-ready);
        issued|=bit;
        return bit;
    }
};
}
