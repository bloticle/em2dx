#pragma once
#include "coop_encounter.hpp"
#include "arcade_runtime.hpp"

namespace em2dx::coop::online {
// All accesses are on the game thread. Reacquire both table and nodes
// across loads. The wire can only select values in the local schema.
struct StorySync {
    using Get=bool(__thiscall*)(Object,const char*,short*);
    struct It {unsigned a,b;Object node;unsigned c;};
    using Lookup=It*(__thiscall*)(Object,It*,const char*);
    uint64_t next{},phasePoll{},phaseWait{};
    bool phasePending{},afterLoad{};
    IntroReplay replay{};
    uint64_t hostWait{},setupUntil{};
    // The camera may leave before the script installs its first stage.
    // Both PCs keep advancing native scripts and exchanging standby packets.
    // Some encounters need a player action to start, so this extra wait
    // is bounded. A verified active host still requires the real stage.
    bool setupReady(uint64_t now,Fight fight) {
        if (!setupUntil) return true;
        if (fight==Fight::None || now>=setupUntil) {
            setupUntil=0;
            return true;
        }
        if (now<phasePoll) return false;
        phasePoll=now+100;
        if (!started(fight)) return false;
        setupUntil=0;
        log_line("ONLINE: cinematic encounter initialized");
        return true;
    }
    StoryState candidate{};
    StoryMask pending{};

    static Object table() {
        const auto& g=players::game();
        if (!g.base || !cabinet::supported ||
            !g.match(0xa0c1c0,"\x8b\x44\x24\x04\x83\xec\x10\x56\x8b\xf1\x50\x8d\x4c\x24\x08\x51") ||
            !g.match(0xa0c0e0,"\x8b\x44\x24\x08\x83\xec\x10\x33\xd2") ||
            !g.match(0xa0c1f8,"\x66\x8b\x50\x04")) return nullptr;
        return g.get<Object>(0x1418260);
    }
    static bool started(Fight fight) {
        if (fight==Fight::None) return false;
        Encounter current{};
        current.fight=fight;
        bool armor{};
        ride::Gate gate{};
        readFight(current,armor,gate);
        return current.started();
    }
    bool load(Replication& peer,Object app,uint64_t entry) {
        if (peer.host || !cabinet::visiting || !apply(peer,app,true,true)) return false;
        phasePending=peer.story.phaseStarted!=0;
        phaseWait=phasePoll=0;
        if (!loadGuest(app,peer.level,entry)) return false;
        afterLoad=true;
        replay={phasePending?peer.level:0};
        return true;
    }
    static StoryState capture(Fight fight) {
        StoryState values{};
        auto globals=table();
        if (!globals || cabinet::run.active) return values;
        auto get=reinterpret_cast<Get>(players::game().at(0xa0c1c0));
        unsigned found=0;
        for (unsigned i=0;i<storyCount;i++) {
            short value{};
            if (!get(globals,storyKeys[i].name,&value)) continue;
            // One-shot selectors are consumed by native entrance scripts.
            // A negative sentinel cannot be replayed as an entrance.
            if (storyKeys[i].entranceOnly && value<0) value=0;
            values.record(i,value);
            found+=values.present.has(i);
        }
        unsigned scenes=0;
        for (unsigned i=0;i<sceneCount;i++) {
            short v{};
            if (get(globals,sceneFlags[i],&v) && values.scenes.record(i,v)) ++scenes;
        }
        static unsigned previous=~0u;
        if (previous!=found) {
            log_line("ONLINE: sampled %u/%u campaign markers and %u/%u scene flags",found,storyCount,scenes,sceneCount);
            previous=found;
        }
        values.phaseStarted=started(fight);
        return values;
    }
    bool apply(Replication& peer,Object app,bool immediate,bool entering=false) {
        const auto& state=peer.story;
        if (peer.host || !peer.hosted || !state.present || cabinet::run.active) return true;
        auto globals=table();
        if (!globals || !app || app[0x106c4] || !state.valid(true)) return false;
        auto get=reinterpret_cast<Get>(players::game().at(0xa0c1c0));
        auto lookup=reinterpret_cast<Lookup>(players::game().at(0xa0c0e0));
        constexpr auto count=storyCount+sceneCount;
        It nodes[count]{};
        short prior[count]{},next[count]{};
        auto keyAt=[](unsigned i){return i<storyCount?storyKeys[i].name:sceneFlags[i-storyCount];};
        StoryMask changed{},observe{};
        unsigned corrections=0;
        for (unsigned i=0;i<(entering?count:storyCount);i++) {
            if (i<storyCount) {
                if (!state.present.has(i) || (storyKeys[i].entranceOnly && !entering)) continue;
                next[i]=state.value[i];
            } else {
                // Never change a cutscene flag under an active coroutine.
                next[i]=short(state.scenes.read(i-storyCount));
                if (next[i]==-2) continue;
            }
            auto key=keyAt(i);
            if (!get(globals,key,&prior[i])) return false;
            if (prior[i]==next[i]) continue;
            // Give normal local triggers time to finish. A one-sample
            // difference in a live room should never undo a puzzle.
            if (i<storyCount && !immediate && (!pending.has(i) || candidate.value[i]!=state.value[i])) {
                observe.set(i);
                continue;
            }
            lookup(globals,&nodes[i],key);
            if (!nodes[i].node || field<short>(nodes[i].node,4)!=prior[i]) return false;
            if (i<storyCount) changed.set(i);
            ++corrections;
        }
        pending=observe;
        candidate=state;
        if (!corrections) return true;
        // A matching checkpoint can still have divergent unsaved progress.
        // Suppress writes BEFORE changing even the first guest value.
        if (!cabinet::visiting && !cabinet::checkpoint(app)) return false;
        cabinet::visiting=peer.borrowed=true;
        for (unsigned i=0;i<count;i++) if (nodes[i].node) {
            std::memcpy(nodes[i].node+4,&next[i],sizeof(short));
        }
        for (unsigned i=0;i<count;i++) if (nodes[i].node) {
            short result{};
            if (!get(globals,keyAt(i),&result) || result!=next[i]) {
                for (unsigned j=0;j<count;j++) if (nodes[j].node)
                    std::memcpy(nodes[j].node+4,&prior[j],sizeof(short));
                return false;
            }
        }
        log_line("ONLINE: verified guest story correction mask=%08x count=%u",changed.word[0],corrections);
        return true;
    }
    // Camera release can precede native encounter setup. Keep local time running.
    bool introReady(uint64_t now,Fight fight) {
        if (!phasePending || fight==Fight::None) return true;
        if (now<phasePoll) return false;
        phasePoll=now+100;
        if (!phaseWait) phaseWait=now;
        if (started(fight)) {
            log_line("ONLINE: native encounter ready after %llu ms",now-phaseWait);
            phasePending=false;
            replay={};
            return true;
        }
        return false;
    }
};
}
