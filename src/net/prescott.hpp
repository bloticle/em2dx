#pragma once
#include "encounter.hpp"
#include "campaign_travel.hpp"
#include <bit>

namespace em2dx::net {
// Kept by the controller across holds and same-room reconnects. A contact
// must not spawn a second set of pickups if its callback is delayed.
struct MechHits {
    uint64_t session{},room{};
    unsigned issued{},pendingPlate{},pendingHit{},awaitingRepaint{};
    unsigned pendingGear{};
    MechExit::Result finalIssued{};
    // Routine armor changes can still be in flight when an impact or
    // victory arrives. Keep them through the same holds as head hits.
    unsigned surface{},surfaceDamage{};
    bool surfacePaint{};
    void enter(uint64_t id,uint64_t level) {
        if (id!=session || room!=level) *this={id,level,0};
    }
};

struct MechRepair {
    struct Request {
        unsigned bit{},hit{};bool paint{};unsigned beforeHit{};
        MechExit::Result finish{};
    };
    ArmorRepair surfaces{};
    uint64_t last{},since{};
    unsigned candidate{},sequence{},path{},observed{},expected{};
    MechExit goal{};

    static bool faceReady(const Encounter& state) {
        return (state.mech.known&MechParts::faces)==MechParts::faces &&
            state.values[thinned]==float(5-std::popcount(state.mech.painted&MechParts::faces));
    }

    // Call only when the final local entity checks failed before dispatch.
    // A delayed game callback is never a reason to cancel a reservation.
    void cancel(MechHits& history,Request request) {
        if (request.finish) history.finalIssued={};
        if (request.bit==history.surface) history.surface=0;
        if (request.bit==history.pendingGear && request.bit) {
            history.pendingGear=0;
            candidate=0;
        }
        if (request.beforeHit) {
            history.pendingPlate=history.pendingHit=0;
            candidate=0;
        }
        if (request.hit && request.hit<=3) {
            history.issued&=~(1u<<request.hit);
            history.awaitingRepaint=0;
            candidate=0;
        }
        surfaces.issued&=~request.bit;
        surfaces.previous&=~request.bit;
    }

    Request poll(MechHits& history,uint64_t now,unsigned seq,const Encounter& host,const Encounter& local,
                 MechExit confirmed={}) {
        if (!history.session || !history.room || history.finalIssued || !local.activeMech() ||
            !local.validMech() || !confirmed.valid() ||
            (confirmed.result ? history.room!=travel::prescottRoom || confirmed.path!=local.values[mechPath] :
             !host.activeMech() || !host.validMech() || host.values[mechPath]!=local.values[mechPath])) {
            *this={};return {};
        }
        if (now-last>250 || path!=unsigned(local.values[mechPath]) || goal!=confirmed) *this={};
        path=unsigned(local.values[mechPath]);goal=confirmed;
        if (last && int32_t(seq-sequence)<=0) return {};
        last=now;sequence=seq;
        if (history.surface) {
            auto bit=history.surface;
            bool plate=(bit&MechParts::faces)!=0;
            bool advanced=plate && history.surfaceDamage<unsigned(local.values[damage]);
            if (!advanced && (!(local.mech.known&bit) || (plate && !faceReady(local)) ||
                bool(local.mech.painted&bit)!=history.surfacePaint)) return {};
            history.surface=0;
        }
        if (confirmed.result==MechExit::Paint) {
            // Never power a switch from the network. The last cog can
            // award a collectible. Require the native intro and all three
            // local switches, and reserve the final callback across loss.
            if (local.power()!=7 || (local.mech.known&MechParts::cogs)!=MechParts::cogs) {
                candidate=0;return {};
            }
            unsigned missing=MechParts::cogs&~local.mech.painted;
            if (missing&history.pendingGear) return {};
            history.pendingGear=0;
            if (!missing || (std::has_single_bit(missing) && local.values[cogIntro]!=1)) {
                candidate=0;return {};
            }
            if (candidate!=missing) {candidate=missing;since=now;return {};}
            // Mech_CogsArePainted waits two seconds before setting MechDead.
            // Give a local success already in that window time to complete.
            if (now-since<(std::has_single_bit(missing)?2500u:1200u)) return {};
            history.pendingGear=missing&(0u-missing);
            if (std::has_single_bit(missing)) history.finalIssued=MechExit::Paint;
            return {history.pendingGear,0,true,0,history.finalIssued};
        }
        auto common=host.mech.known&local.mech.known;
        unsigned ahead=confirmed.result==MechExit::Thinner?3:unsigned(host.values[damage]);
        unsigned here=unsigned(local.values[damage]);
        const unsigned plates=local.mech.painted&MechParts::faces;
        // Damage increments before the five ForcePainted calls. A delayed
        // repaint must not let hit two reuse the opening for hit one.
        if (history.awaitingRepaint && here>=history.awaitingRepaint && plates && faceReady(local))
            history.awaitingRepaint=0;
        if (history.pendingPlate && faceReady(local) &&
            (history.pendingHit!=here+1 || !(plates&history.pendingPlate))) {
            history.pendingPlate=history.pendingHit=0;
        }
        if (ahead!=here) {
            // Mech_HitHead can only increment the counter after all five
            // plates were sketched. A newer snapshot may already show the
            // repaint or part of the next attack. Recover that prerequisite
            // locally and let the native callback advance one hit at a time.
            surfaces={};
            unsigned next=here+1;
            if (ahead<next || history.awaitingRepaint || (history.issued&(1u<<next)) ||
                !faceReady(local) || (!confirmed.result && !faceReady(host))) {
                candidate=0;return {};
            }
            if (history.pendingPlate) return {};
            if (candidate!=next || observed!=plates) {
                // Only an exact acknowledgment of our last sketch may
                // shorten the delay before the next plate. For the contact
                // always allow the original impact time to arrive first.
                bool follow=candidate==next && plates && plates==expected;
                candidate=next;observed=plates;expected=0;
                since=now;
                delay=follow?300:next==3?1200:800;
                return {};
            }
            if (now-since<delay) return {};
            if (plates) {
                auto bit=plates & (0u-plates);
                history.pendingPlate=bit;
                history.pendingHit=next;
                expected=plates^bit;
                return {bit,0,false,next};
            }
            history.issued|=1u<<next;
            history.awaitingRepaint=next;
            if (next==3) history.finalIssued=MechExit::Thinner;
            return {0,next,false,0,history.finalIssued};
        }
        candidate=0;
        if (history.pendingPlate || history.awaitingRepaint) {surfaces={};return {};}
        // Electrical state determines whether painting a gear starts an
        // ending. Wait for matching power and never fabricate the last step.
        int power=host.power();
        if (power<0 || power!=local.power()) common&=~MechParts::cogs;
        if (!faceReady(local) || !faceReady(host)) common&=~MechParts::faces;
        // When swapping two powered cogs, sketch the outgoing cog first.
        // Otherwise painting the incoming one briefly completes the boss.
        unsigned missing=MechParts::cogs&~local.mech.painted;
        if (power==7 && std::has_single_bit(missing)) common&=~missing;
        auto mask=[&](MechParts parts) {
            return MechParts{uint16_t(common),uint16_t(parts.painted&common)};
        };
        unsigned context=1+unsigned(host.values[mechPath])+2*here+8*unsigned(power+1);
        auto bit=surfaces.poll(now,seq,context,mask(host.mech),mask(local.mech),
                               -host.values[thinned],-local.values[thinned]);
        bool paint=(host.mech.painted&bit)!=0;
        if (bit) {
            history.surface=bit;
            history.surfaceDamage=here;
            history.surfacePaint=paint;
        }
        return {bit,0,paint};
    }
private:
    unsigned delay{800};
};
}
