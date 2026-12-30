#pragma once
#include <cstdint>

namespace em2dx::net {
enum class RidePhase:uint8_t {Unknown,Active,Stunned};
struct RideMasks {
    static constexpr unsigned all=63;
    uint8_t known{},painted{};
    RidePhase phase{};
    uint8_t platform{};
    bool terminal() const {return painted==0 || painted==all;}
    bool valid() const {
        if (!known) return !painted && !platform && phase==RidePhase::Unknown;
        return known==all && painted<=all && platform<4 &&
            (terminal()?phase==RidePhase::Stunned:phase==RidePhase::Active);
    }
    bool operator==(const RideMasks&) const = default;
};
static_assert(sizeof(RideMasks)==4);

// A stable host pattern can repair one missed mask at a time. The native
// script tests for 0 or 6 after EACH callback, even on an equal-count swap.
struct RideRepair {
    RideMasks target{},observed{};
    uint64_t since{},last{},cooldown{};
    uint32_t sequence{};
    unsigned pending{};
    bool tracking{};
    void interrupt() {tracking=false;}
    unsigned poll(uint64_t now,uint32_t seq,RideMasks host,RideMasks local,bool enabled=true) {
        if (!enabled || !host.valid() || !local.valid() || !host.known ||
            !local.known || host.platform!=local.platform) {
            interrupt();
            return 0;
        }
        if (tracking && int32_t(seq-sequence)<=0) return 0;
        bool changed=host!=target;
        if (host.platform!=target.platform || ((target.painted^host.painted)&pending) ||
            ((host.painted^local.painted)&pending)==0)
            pending=0;
        // Retire an acknowledged final request before the next attack.
        // Never try to reverse a locally completed phase.
        if (local.phase!=RidePhase::Active) {interrupt();return 0;}
        // A confirmed step toward an unchanged goal needs only the
        // per-action cooldown. Unrelated player activity starts over.
        if (!tracking || changed || now-last>300 || (local!=observed && local!=expected)) since=now;
        target=host;
        observed=local;
        tracking=true;
        sequence=seq;
        last=now;
        if (host==local || pending || now-since<600 || now<cooldown) return 0;
        unsigned diff=host.painted^local.painted;
        for (unsigned bit=1;bit<=RideMasks::all;bit<<=1) if (diff&bit) {
            auto next=local;
            next.painted^=uint8_t(bit);
            if (!next.terminal() || next.painted==host.painted) return bit;
        }
        return 0;
    }
    void dispatched(uint64_t now,unsigned bit) {
        pending=bit;
        expected=observed;
        expected.painted^=uint8_t(bit);
        cooldown=now+250;
    }
private:
    RideMasks expected{};
};
}
