#pragma once
#include <cstdint>

namespace em2dx::net {
// Identifies a showing, including replays of the same clip. The engine's
// movie name is hashed locally. No asset names or game handles on the wire.
struct Showing {
    uint64_t film{};
    uint32_t run{},partner{},vote{},grant{};
    bool valid(bool senderIsHost) const {
        return film && run && vote<=1 && grant<=1 &&
            (!grant || (senderIsHost && vote && partner));
    }
};

struct MovieSync {
    Showing local{},remote{};
    uint32_t serial{},firstGrant{};
    bool paired{},published{},done{},holding{};
    uint64_t since{};

    void finish() {
        done=paired;
        local.vote=local.grant=0;
        published=false;
        if (!done) local={};
    }
    void clear() {
        auto counter=serial;
        *this={};
        serial=counter;
    }
    bool watching() const {return local.film && !done;}
    bool same() const {
        return local.film && local.film==remote.film && local.partner==remote.run;
    }
    // Called after the original movie update. The player can release the
    // button after completing the native hold, even before the peer votes.
    bool observe(uint64_t film,bool vote,bool host,uint32_t echoed) {
        if (!film) return false;
        if (!watching() || local.film!=film) {
            if (!++serial) ++serial;
            local={film,serial};
            done=paired=published=holding=false;
            since=0;
        }
        if (vote) local.vote=1;
        // The guest can leave immediately on a grant. Its next standby
        // echoes that packet even if intervening datagrams were lost.
        if (host && published && uint32_t(echoed-firstGrant)<0x80000000u &&
            (!remote.film || (same() && remote.partner==local.run && remote.vote))) return true;
        if (remote.film!=film || local.partner!=remote.run) {
            // A replay on one PC cannot borrow consent from the previous
            // pairing. A vote cast before the first pairing remains valid.
            if (paired) local.vote=0;
            local.partner=remote.film==film?remote.run:0;
            local.grant=0;
            paired=published=false;
        }
        if (!same() || remote.partner!=local.run) return false;
        paired=true;
        if (!local.vote || !remote.vote) return false;
        if (!host) return remote.grant!=0;
        local.grant=1;
        return false;
    }
    void sent(uint32_t sequence) {
        if (local.grant && !published) {
            firstGrant=sequence;
            published=true;
        }
    }
    // Never freeze a decoder or loader. Only hold returning gameplay after
    // both peers identified this exact showing, and bound the wait.
    bool wait(uint64_t now,bool playable) {
        holding=false;
        if (!done) return false;
        if (!same() || remote.partner!=local.run) {
            done=paired=false;
            local={};
            since=0;
        } else if (playable) {
            if (!since) since=now;
            holding=now-since<15000;
        }
        return holding;
    }
};
}
