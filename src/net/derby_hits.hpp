#pragma once
#include "race_sync.hpp"
#include "campaign_travel.hpp"

namespace em2dx::net::cars {
// A lap can make an obstacle visible again. A mask of broken targets
// cannot represent that. Index each window by the script score
// immediately BEFORE the hit. Never put engine IDs or callbacks on the wire.
struct DerbyHits {
    // The start index replaces four hit bytes, keeping the derby record the same size.
    static constexpr unsigned capacity=60;
    uint32_t run{},partner{},first{};
    uint8_t hit[capacity]{};
    static constexpr unsigned target(uint8_t code) {return code&127;}
    static constexpr unsigned driver(uint8_t code) {return 1+(code>>7);}
    static bool derby(uint64_t level,const Race& r) {
        return level==travel::derby && r.event && r.event<=8 && !(r.event&1) && r.run;
    }
    bool valid(uint64_t level,const Race& race) const {
        if ((!run && (partner || first)) || first>race.score || race.score>Race::scoreLimit) return false;
        if (run && (!partner || partner!=race.partner || run!=race.run || !derby(level,race) || !race.go)) return false;
        for (unsigned i=0;i<capacity;++i) {
            if (!run || i>=race.score-first) {
                if (hit[i]) return false;
            } else if (!target(hit[i]) || target(hit[i])>60) return false;
        }
        return true;
    }
};

// A collision is only evidence of a hit after AUT_Derby_SmashItem has
// incremented AUT_Derby_TotalScore. Do not publish speculative points.
struct DerbySource {
    uint32_t run{},partner{};
    unsigned count{};
    uint8_t hits[Race::scoreLimit]{};

    void record(unsigned target,unsigned driver) {
        if (!run || !target || target>60 || !driver || driver>2 || count>=Race::scoreLimit) return;
        hits[count++]=uint8_t(target|((driver-1)<<7));
    }

    // The guest's native score acknowledges a prefix, even when the latest
    // callback is still queued. Never move a shared send cursor on delivery.
    DerbyHits confirmed(const Race& host,const Race& guest) const {
        if (!run || host.run!=run || guest.run!=partner || !host.paired(guest) ||
            !host.go || host.score!=count || guest.score>count) return {};
        DerbyHits batch{run,partner,guest.score};
        std::copy_n(hits+batch.first,(std::min)(count-batch.first,DerbyHits::capacity),batch.hit);
        return batch;
    }
};

struct DerbyReceiver {
    uint32_t run{},partner{};
    unsigned dispatched{};

    // Keep the reservation during holds and reconnects. The next point
    // waits for local script progress, including a deferred Lua callback.
    template<class Fire>
    bool advance(uint64_t level,const Race& local,const Race& host,const DerbyHits& batch,
                 unsigned age,unsigned rate,Fire fire) {
        if (!local.valid(true,false) || !host.valid(true,true) || !local.paired(host) ||
            !batch.run || !batch.valid(level,host) || rate<30 || rate>120 || age>rate/5 ||
            local.phase!=host.phase || std::abs(local.left-host.left)>1.f) return false;
        if (run!=local.run || partner!=host.run) {
            *this={};
            run=local.run;
            partner=host.run;
        }
        // An old window can arrive after progress. A future one cannot
        // authorize skipping any points. Wait for a covering snapshot.
        if (local.score>=host.score || local.score<dispatched || local.score<batch.first ||
            local.score-batch.first>=DerbyHits::capacity) return false;
        const auto code=batch.hit[local.score-batch.first];
        if (!fire(DerbyHits::target(code),DerbyHits::driver(code))) return false;
        dispatched=local.score+1;
        return true;
    }
};
// The numbered roster is local to one race. Runtime IDs are never serialized.
struct DerbyRun {
    DerbySource source{};
    DerbyReceiver receiver{};
    uint32_t ids[60]{};
    uint32_t run{},partner{};
    uint64_t nextLookup{};
    bool ready{},host{},armed{};

    template<class Resolve>
    bool collect(Resolve resolve) {
        uint32_t found[60]{};
        for (unsigned j=0;j<60;++j) {
            found[j]=resolve(j+1);
            if (!found[j]) return false;
            for (unsigned k=0;k<j;++k) if (found[j]==found[k]) return false;
        }
        std::copy_n(found,60,ids);
        return true;
    }

    // An echo certifies the guest roster. A grant certifies the host roster.
    // Use the normal start timeout even when a sector never finishes loading.
    template<class Resolve>
    bool prepare(const Race& here,bool localHost,uint64_t now,Resolve resolve) {
        if (run!=here.run || host!=localHost) {
            *this={};
            run=here.run;
            host=localHost;
        }
        if (!ready && now>=nextLookup) {
            nextLookup=now+250;
            ready=collect(resolve);
        }
        return ready && (armed || !here.score);
    }

    // Runtime IDs may change when a sector streams back in. On a cache
    // miss rebind by name without dropping the score log or reservations.
    template<class Resolve>
    unsigned identify(uint32_t id,Resolve resolve) {
        for (unsigned i=0;i<60;++i)
            if (ids[i]==id && resolve(i+1)==id) return i+1;
        unsigned match=0;
        for (unsigned i=0;i<60;++i) {
            if (resolve(i+1)!=id) continue;
            if (match) return 0;
            match=i+1;
        }
        if (match) ids[match-1]=id;
        return match;
    }

    // Recheck the live identity before consuming a collision. An unrelated
    // event must always reach the original game, even if an ID was reused.
    template<class Resolve>
    bool passThrough(unsigned type,uint32_t id,Resolve resolve) {
        if (!armed || (type!=19 && type!=20) || !id) return true;
        const auto n=identify(id,resolve);
        if (!n) return true;
        if (!host) return false;
        source.record(n,type-18);
        return true;
    }

    template<class Peer,class Resolve,class Fire>
    void sync(Peer& peer,uint64_t now,Resolve resolve,Fire fire) {
        const auto& here=peer.localRace;
        const auto& other=peer.remoteRace;
        if (!peer.pairedCheckpoint || !DerbyHits::derby(peer.level,here) || !here.paired(other) ||
            !here.valid(true,peer.host) || !other.valid(true,!peer.host)) return;
        if (!prepare(here,peer.host,now,resolve) || (partner && partner!=other.run)) return;
        partner=other.run;
        if (host) {
            if (!armed && !here.score) {
                source.run=run;
                source.partner=partner;
                armed=true;
            }
            if (armed) peer.derbyHits=source.confirmed(here,other);
        } else {
            // A grant may arrive while an unconfirmed host hit leaves the
            // log empty. Suppress local collisions from the grant itself.
            armed=true;
            if (!peer.correction || !peer.ack || !peer.derbyHits.run ||
                !peer.derbyHits.valid(peer.level,other) || peer.tick-peer.ack>peer.frameHz()/5) return;
            receiver.advance(peer.level,here,other,peer.derbyHits,peer.tick-peer.ack,peer.frameHz(),
                [&](unsigned n,unsigned driver){
                    const auto live=resolve(n);
                    if (!live || (live!=ids[n-1] && identify(live,resolve)!=n)) return false;
                    return fire(n,driver,live);
                });
        }
    }
};
} // namespace em2dx::net::cars
