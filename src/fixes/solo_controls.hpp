#pragma once
#include <atomic>
#include <cstdint>
#include <cstdlib>

namespace em2dx::coop::solo {
enum Action : unsigned { None, Jump, Shock, Spin, Recall, Switch };
inline std::atomic<uint64_t> warningAt{};
inline std::atomic<unsigned> display{}; // 0 hidden, 1 center, 2..5 sectors

// Explicit, cancellable restart. Never carry a held shortcut across
// a load, lost focus, multiplayer handoff or another room.
struct Restart {
    uint64_t began{},room{};
    bool held{},armed{};
    bool sample(uint64_t now,bool pressed,uint64_t eligible) {
        if(!pressed) {held=armed=false;return false;}
        if(!held) {began=now;room=eligible;armed=eligible!=0;held=true;}
        if(eligible!=room) armed=false;
        if(!armed || now-began<2500) return false;
        armed=false;
        return true;
    }
    unsigned picture(uint64_t now) const {
        return armed && now-began>200?32+unsigned((now-began)/250):0;
    }
};

struct Gesture {
    bool down{},armed{},open{};
    uint64_t began{};
    Action selected{};
    Action sample(uint64_t now,bool available,bool held,int x,int y,bool remote,bool returning=false) {
        const bool pressed=held && !down;
        down=held;
        if (!available) {armed=open=false;selected=None;return None;}
        if (pressed) {armed=true;began=now;selected=None;}
        if (!armed) return None;
        if (!held) {
            armed=false;
            const auto action=returning?Switch:open?selected:now-began<230?Switch:None;
            open=false;selected=None;
            return action==Shock && !remote?None:action;
        }
        if (!returning && now-began>=230) {
            open=true;
            const int ax=std::abs(x),ay=std::abs(y);
            if (ax<11000 && ay<11000) selected=None;
            else if (ax>ay+1800) selected=x>0?Shock:Recall;
            else if (ay>ax+1800) selected=y>0?Jump:Spin;
            if (selected==Shock && !remote) selected=None;
        }
        return None;
    }
    unsigned picture(bool remote) const {return open?1+unsigned(selected)+(remote?0:8):0;}
};

struct Pulse {
    Action action{};
    uint64_t began{};
    bool direct() const {return action==Switch;}
    bool driving(uint64_t now) const {
        return action!=None && (direct() || now-began<(action==Shock?1050u:action==Jump?650u:220u));
    }
    bool done(uint64_t now) const {
        return !direct() && now-began>=(action==Shock?1350u:action==Jump?1000u:650u);
    }
};
}
