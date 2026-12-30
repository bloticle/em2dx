#pragma once
#include <cstdint>

namespace em2dx::net {
// Match the local question fingerprint or train ticket set. Never send
// script names, text, quest flags, entity handles or a level load string.
struct Choice {
    uint64_t room{},question{};
    uint32_t turn{};
    uint16_t answer{}; // 0 ready, 1..5 local action, +8 guest receipt
    uint16_t attempt{}; // guest opening of this prompt within a turn
    bool prompt(const Choice& other) const {
        return room==other.room && question==other.question && turn==other.turn;
    }
    bool same(const Choice& other) const {return prompt(other) && attempt==other.attempt;}
};

struct DialogSync {
    Choice current{},receipt{};
    uint32_t turn=1;
    uint16_t attempt{};
    bool partnerReady{},offered{},applied{},repeat{},reselect{};
    uint64_t next{},since{},missing{};
    static bool station(uint64_t key) {return key>>24==0x545241494eull;}
    static unsigned limit(uint64_t key) {
        return station(key)?5u:2u;
    }

    void reconnect() {
        if (!current.answer) {partnerReady=false;since=0;}
        missing=0;
        next=0;
        repeat=receipt.turn!=0;
    }
    void cancel() {
        if (current.turn && offered) ++attempt;
        current={};
        partnerReady=offered=applied=reselect=false;
        missing=since=next=0;
    }
    // A temporary overlay can hide the HUD. Stop advertising readiness
    // until the prompt is visible again. Never leave gameplay input
    // disabled forever if the movie was removed without calling close.
    bool absent(uint64_t now) {
        if (!current.turn) return true;
        if (!missing) missing=now;
        return now-missing<8000;
    }
    bool observe(bool host,uint64_t now,uint64_t room,uint64_t question,unsigned pressed) {
        if (!room || !question || pressed>limit(question)) return false;
        Choice local{room,question,turn,0};
        if (!current.turn) {
            current=local;
            if (!host) current.attempt=attempt;
            next=0;since=now;
        }
        if (!current.prompt(local)) return false;
        missing=0;
        if (!since) since=now;
        if (host && !pressed) reselect=false;
        if (host && pressed && !current.answer && !reselect) {
            current.answer=uint16_t(pressed);
            since=now;
            next=0;
        }
        // Once both prompts match there is no deadline to think. A
        // pending answer gets the same loading allowance as travel.
        return applied || (!host && current.answer) || (partnerReady && !current.answer) ||
               now-since<(current.answer?180000u:30000u);
    }
    bool receive(bool host,const Choice& c,uint64_t room,bool together) {
        if (!c.room || !c.question || !c.turn ||
            (host ? c.answer && (c.answer<=8 || c.answer>8+limit(c.question)) : c.answer>limit(c.question))) return false;
        // The guest may already be in the next map or at the next question.
        // Re-acknowledge the last dispatch without re-entering its handler.
        if (!host && receipt.same(c)) {
            if (!c.answer) return true;
            if (receipt.answer!=c.answer+8) return false;
            repeat=true;
            return true;
        }
        if (room!=c.room || !current.prompt(c)) return true;
        if (current.attempt!=c.attempt) {
            // Only a newer guest ready can reopen the same turn. Discard
            // the already offered choice and clear the latched UI value
            // before sampling a new press. Never undo an applied callback.
            if (!host || !together || c.answer || applied ||
                uint16_t(c.attempt-current.attempt)>=0x8000u) return true;
            current.attempt=c.attempt;
            if (offered) {
                current.answer=0;
                offered=false;
                reselect=true;
            }
            next=0;
        }
        if (host) {
            if (!c.answer) {
                if (together && !partnerReady) {partnerReady=true;next=0;}
            } else {
                if (!offered || !current.answer || c.answer!=current.answer+8) return false;
                applied=true;
            }
        } else if (together) {
            partnerReady=true;
            if (c.answer) {
                if (!offered || (current.answer && current.answer!=c.answer)) return false;
                current.answer=c.answer;
            }
        }
        return true;
    }
    Choice poll(bool host,uint64_t now) {
        if (now<next) return {};
        if (!host && repeat) {repeat=false;next=now+50;return receipt;}
        if (!current.turn || missing) return {};
        next=now+80;
        auto report=current;
        if (!host || !partnerReady) report.answer=0;
        if (!host || report.answer) offered=true;
        return report;
    }
    unsigned dispatch(bool host) const {
        return host && !applied ? 0 : current.answer;
    }
    void finish(bool host) {
        if (!host) {receipt=current;receipt.answer+=8;repeat=true;}
        if (!++turn) ++turn;
        cancel();
        attempt=0;
    }
};
}
