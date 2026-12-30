#pragma once
#include <cstdint>
#include "encounter.hpp"

namespace em2dx::net {
// One serial per down, shared by that fall and its outcome. Keep the last
// outcome in ordinary snapshots so a lost packet cannot swallow the revive.
enum class LifePhase:uint8_t {
    Unknown, Up, Down, Helping, Returning, Wipe, Leaving, Revived, Respawned
};
struct Life {
    uint8_t serial{};
    LifePhase phase{};
    bool valid() const {
        return phase==LifePhase::Unknown ? !serial :
            phase<=LifePhase::Respawned && (serial || phase==LifePhase::Up);
    }
    bool busy() const {return phase>=LifePhase::Down && phase<=LifePhase::Leaving;}
    bool up() const {return phase!=LifePhase::Unknown && !busy();}
};
struct Lives {
    Life player[2]{};
    bool valid() const {return player[0].valid() && player[1].valid();}
};
static_assert(sizeof(Lives)==4);

inline LifePhase puddlePhase(unsigned state,bool active,unsigned sub) {
    if (state!=21) return state<21?LifePhase::Up:LifePhase::Unknown;
    if (!active && !sub) return LifePhase::Leaving;
    if (!active || !sub || sub>7) return LifePhase::Unknown;
    if (sub<=2) return LifePhase::Down;
    if (sub<=4) return LifePhase::Returning;
    if (sub<=6) return LifePhase::Helping;
    return LifePhase::Wipe;
}
struct HostLife {
    Life last{};
    LifePhase outcome{};
    Life observe(LifePhase phase) {
        if (phase==LifePhase::Unknown) return {};
        if (phase==LifePhase::Up) {
            last.phase=outcome==LifePhase::Unknown?phase:outcome;
        } else {
            if (!last.busy()) {
                if (!++last.serial) ++last.serial;
                outcome={};
            }
            if (phase==LifePhase::Returning) outcome=LifePhase::Respawned;
            if (phase==LifePhase::Helping) outcome=LifePhase::Revived;
            if (phase==LifePhase::Wipe) outcome={};
            last.phase=phase;
        }
        return last;
    }
};

inline bool fallAllowed(Health host,Health local,Health hostPartner,Health localPartner) {
    return host.valid() && local.valid() && hostPartner.valid() && localPartner.valid() &&
        host.maximum && !host.current && host.maximum==local.maximum &&
        hostPartner.current && localPartner.current;
}

enum class LifeAction:uint8_t { None, Fall, Help, Return };
struct GuestLife {
    uint8_t serial{};
    bool entered{},matched{},resolved{},sampled{};
    LifeAction candidate{};
    uint64_t since{},last{};
    uint32_t sequence{};

    void interrupt() { candidate={};last=0; }
    LifeAction poll(uint64_t now,uint32_t seq,Life host,LifePhase local,bool eligible) {
        if (!host.valid() || !host.serial) {interrupt();return {};}
        if (serial!=host.serial) { *this={};serial=host.serial; }
        // Record native outcomes even if the partner is down or the socket
        // is waiting. Neither a retry nor a stale sample can restart them.
        if (local==LifePhase::Wipe || host.phase==LifePhase::Wipe ||
            local==LifePhase::Leaving || local==LifePhase::Returning || local==LifePhase::Helping ||
            (local==LifePhase::Up && matched)) resolved=true;
        if (!eligible || resolved || local==LifePhase::Unknown) {interrupt();return {};}
        if (sampled && sequence==seq) return {};
        if (now-last>180) interrupt();
        last=now;sequence=seq;sampled=true;
        if (local==LifePhase::Down && host.busy()) matched=true;
        LifeAction request{};
        if (host.phase==LifePhase::Down && local==LifePhase::Up && !entered)
            request=LifeAction::Fall;
        if (local==LifePhase::Down && matched) {
            if (host.phase==LifePhase::Helping || host.phase==LifePhase::Revived)
                request=LifeAction::Help;
            if (host.phase==LifePhase::Returning || host.phase==LifePhase::Respawned)
                request=LifeAction::Return;
        }
        if (candidate!=request) {candidate=request;since=now;return {};}
        if (request==LifeAction::None || now-since<(request==LifeAction::Fall?350u:100u)) return {};
        return request;
    }
    void dispatched(LifeAction action) {
        // Dispatch confirms state 21 synchronously. The next packet might
        // already be a completed revive, with no intermediate down sample.
        if (action==LifeAction::Fall) entered=matched=true;
        else if (action!=LifeAction::None) resolved=true;
        interrupt();
    }
};

struct LifeSync {
    uint64_t session{},level{};
    HostLife host[2]{};
    GuestLife guest[2]{};
    unsigned blocked{};
    void bind(uint64_t id,uint64_t room) {
        if (id!=session || room!=level) { *this={};session=id;level=room; }
    }
    void interrupt() { for (auto& g:guest) g.interrupt(); }
};
}
