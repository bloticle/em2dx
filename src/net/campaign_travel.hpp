#pragma once
#include <cstdint>
#include <string_view>

namespace em2dx::net::travel {
using Text=std::string_view;
// Map and state names come from the Steam scripts. Only named
// transitions are eligible. Do not infer a destination from a zone, marker,
// main menu entry, debug load, or an arbitrary string from the network.
enum class Exit { Follow, Native, Race };
struct Route { Text from,entry; Exit mode=Exit::Follow; };
inline constexpr Route routes[]={
    {"darkbeautycastle_v1","MeanStreet_South.Visit1"},
    {"meanstreet_north","OST_Center.Main"},
    {"meanstreet_north","NOS_BogEasy.ShantyTown_V2"},
    {"meanstreet_north","VTL_Oasis.Main_EpilogueLoadin"},
    {"rbc_falls","FTL_Gulch.Canyon_v1"},
    {"rbc_falls","FTL_Gulch.Canyon_v2"},
    {"ftl_gulch","FTL_BlotworxDragon.Main"},
    {"ftl_gulch","FTL_BlotworxDragon.SecondVisit"},
    {"ftl_blotworxdragon","FTL_Gulch.TRAN_OldMill"},
    {"ftl_blotworxdragon","FTL_Gulch.TRAN_OldMill2"},
    {"ftl_blotworxdragon","MeanStreet_North.Visit_2"},
    {"ftl_blotworxdragon","MeanStreet_South.Visit1"},
    {"nos_bogeasy","NOS_BlotAlley_Main.Section1_Visit2_Ian"},
    {"nos_bogeasy","NOS_BlotAlley_Main.Section1_Visit2_NoIan"},
    {"nos_blotalley_main","TRT_TrainTunnels.ClockV1"},
    {"nos_blotalley_main","TRT_TrainTunnels.ClockV2"},
    {"trt_traintunnels","FTL_fort01a.V1_Docks_ALTrees"},
    {"trt_traintunnels","FTL_fort01a.V2_Docks_ALTrees"},
    {"ftl_fort01a","FTL_FloatGraveyard.A1_v1"},
    {"ftl_fort01a","FTL_FloatGraveyard.A1_v2"},
    {"ftl_fort01a","FTL_FloatGraveyard.A2_v1"},
    {"ftl_fort01a","FTL_FloatGraveyard.A2_v2"},
    {"ftl_floatgraveyard","FTL_PrescottsArena.Paint"},
    {"ftl_floatgraveyard","FTL_PrescottsArena.Thinner"},
    {"ftl_floatgraveyard","FTL_PrescottsArena.OutsideV2"},
    {"ftl_prescottsarena","MeanStreet_North.Visit_2"},
    {"ftl_prescottsarena","MeanStreet_South.Visit1"},
    {"vtl_oasis","TCY_autotopia_visit1.SectionA_first"},
    {"vtl_oasis","TCY_autotopia_visit1.SectionA_derby"},
    {"vtl_oasis","TCY_autotopia_visit1.SectionA_trial"},
    {"vtl_oasis","TCY_autotopia_visit1.Main_Visit2"},
    {"tcy_autotopia_visit1","LMR_MadDoctorAttic.Visit_1"},
    {"tcy_autotopia_visit1","LMR_MadDoctorAttic.Visit_2"},
    {"lmr_maddoctorattic","MST_NewRide.SecVLower"},
    {"lmr_maddoctorattic","MST_NewRide.upper"},
    // Native departures can write quest flags or checkpoints first. Hold
    // the destination and compare arrivals without bypassing those scripts.
    {"yensidslab","DarkBeautyCastle_V1.Stream_1",Exit::Native},
    {"meanstreet_north","MeanStreet_South.Visit1",Exit::Native},
    {"meanstreet_north","MeanStreetsUtilidors.TransitionEp1",Exit::Native},
    {"meanstreet_north","MeanStreetsUtilidors.TransitionEp2",Exit::Native},
    {"meanstreet_north","MeanStreetsUtilidors.TransitionEp3",Exit::Native},
    {"meanstreet_south","MeanStreetsUtilidors.TransitionEp1",Exit::Native},
    {"meanstreet_south","MeanStreetsUtilidors.TransitionEp2",Exit::Native},
    {"meanstreet_south","MeanStreetsUtilidors.TransitionEp3",Exit::Native},
    {"meanstreet_south","MeanStreet_North.Visit_1",Exit::Native},
    {"meanstreet_south","MeanStreet_North.HardLoadUndermill_V1",Exit::Native},
    {"meanstreet_south","MeanStreet_North.HardLoadUndermill",Exit::Native},
    {"meanstreetsutilidors","MeanStreet_South.Visit1",Exit::Native},
    {"meanstreetsutilidors","MeanStreet_North.Visit_1",Exit::Native},
    {"meanstreetsutilidors","MeanStreet_North.HardLoadUndermill_V1",Exit::Native},
    {"meanstreetsutilidors","MeanStreet_North.HardLoadUndermill",Exit::Native},
    {"meanstreet_south","OST_Center.Main_Visit1",Exit::Native},
    {"meanstreet_south","OST_Center.Main_Visit2",Exit::Native},
    {"meanstreet_south","NOS_BogEasy.LouisShack_V2",Exit::Native},
    {"meanstreet_south","VTL_Oasis.Main_EpilogueLoadin",Exit::Native},
    {"meanstreet_south","VTL_Oasis.Main_MainStoryLoadIn",Exit::Native},
    {"nos_bogeasy","MeanStreet_South.Visit1",Exit::Native},
    {"nos_bogeasy","OST_Center.Main_Visit1",Exit::Native},
    {"nos_bogeasy","OST_Center.Main_Visit2",Exit::Native},
    {"nos_bogeasy","VTL_Oasis.Main_EpilogueLoadin",Exit::Native},
    {"nos_bogeasy","VTL_Oasis.Main_MainStoryLoadIn",Exit::Native},
    {"ost_center","NOS_BogEasy.LouisShack_V2",Exit::Native},
    {"ost_center","VTL_Oasis.Main_EpilogueLoadin",Exit::Native},
    {"ost_center","VTL_Oasis.Main_MainStoryLoadIn",Exit::Native},
    {"ost_center","MeanStreet_South.Visit1",Exit::Native},
    {"vtl_oasis","NOS_BogEasy.LouisShack_V2",Exit::Native},
    {"vtl_oasis","OST_Center.Main_Visit1",Exit::Native},
    {"vtl_oasis","OST_Center.Main_Visit2",Exit::Native},
    {"vtl_oasis","MeanStreet_South.Visit1",Exit::Native},
    {"lmr_maddoctorattic","MeanStreet_North.HardLoadUndermill",Exit::Native},
    {"lmr_maddoctorattic","TCY_autotopia_visit1.SectionG_first"},
    {"lmr_maddoctorattic","TCY_autotopia_visit1.Main_Visit2"},
    // AUT_LoadRace and AUT_GetOut_Confirm reload the same level with a
    // different set of entities. Never skip Stuffus's local payment path.
    {"tcy_autotopia_visit1","TCY_autotopia_visit1.Visit2_DerbyActive",Exit::Race},
    {"tcy_autotopia_visit1","TCY_autotopia_visit1.Visit2_TrialActive",Exit::Race},
    {"tcy_autotopia_visit1.visit2_derbyactive","TCY_autotopia_visit1.SectionA_derby",Exit::Race},
    {"tcy_autotopia_visit1.visit2_trialactive","TCY_autotopia_visit1.SectionA_trial",Exit::Race},
};
inline constexpr uint64_t key(Text text,uint64_t h=14695981039346656037ull) {
    for (auto c:text) {
        if (c>='A' && c<='Z') c=char(c+32);
        h=(h^uint8_t(c))*1099511628211ull;
    }
    return h;
}
inline constexpr auto town=key("tcy_autotopia_visit1");
inline constexpr auto derby=key("tcy_autotopia_visit1.visit2_derbyactive");
inline constexpr auto trial=key("tcy_autotopia_visit1.visit2_trialactive");
inline constexpr bool racing(uint64_t room) {return room==derby || room==trial;}
inline constexpr bool inAutotopia(uint64_t room) {return room==town || racing(room);}
inline constexpr Text entries[]={
#include "campaign_entries.inc"
};
// A peer can select only a known state of the advertised map. There is
// no wire path for filenames, raw save data or script callbacks.
inline Text joinEntry(uint64_t room,uint64_t code) {
    if (room && code) for (auto s:entries)
        if (key(s)==code && key(s.substr(0,s.find('.')))==room) return s;
    return {};
}
inline constexpr uint64_t roomKey(uint64_t map,Text state) {
    if (map!=town) return map;
    if (state.empty()) return 0;
    const auto code=key(state);
    if (racing(code)) return code;
    // A loader can publish the new level before it has a valid state.
    auto dot=state.find('.');
    return dot!=Text::npos && dot+1<state.size() && key(state.substr(0,dot))==town ? town : 0;
}
inline constexpr uint64_t destination(const Route& r) {
    return roomKey(key(r.entry.substr(0,r.entry.find('.'))),r.entry);
}
inline constexpr uint64_t id(const Route& r) {return key(r.entry,key(">",key(r.from)));}
// Both campaign PostIGC_0295 callbacks call Mech_Powerhouse. The North
// exit in Mech_CogsArePainted and Mech_ThinnerEnd is the arcade branch.
inline constexpr uint64_t prescottExit=id({"ftl_prescottsarena","MeanStreet_South.Visit1"});
inline constexpr uint64_t prescottRoom=key("ftl_prescottsarena");
// An engine-directed load may not cross a projector. Only use a campaign
// stream if the two rooms have no authored route at all. Do not bypass
// a race choice, paid entrance, boss result or an ambiguous branch.
inline bool directStream(uint64_t source,uint64_t target,uint64_t code) {
    if (!source || source==target || racing(source) || racing(target) ||
        joinEntry(target,code).empty()) return false;
    for (auto& route:routes)
        if (key(route.from)==source && destination(route)==target) return false;
    return true;
}
inline const Route* lookup(uint64_t code,uint64_t target) {
    if (code) for (auto& r:routes) if (id(r)==code && destination(r)==target) return &r;
    return nullptr;
}
inline uint64_t identify(uint64_t source,uint64_t target,Text request) {
    for (auto& r:routes) if (source==key(r.from) && target==destination(r) &&
        key(r.entry)==key(request)) return id(r);
    return 0;
}
// The guest may only retry a race load that its own game actually
// requested. This local record never travels over the network.
struct RaceRequest {
    uint64_t source{},target{},route{},when{};
    bool matches(uint64_t now,uint64_t from,uint64_t to,uint64_t code) const {
        return route && route==code && source==from && target==to && now-when<60000;
    }
};
// LevelManager may expose a destination before its state is final. Sample
// the same branch through an uninterrupted window, including on reconnect.
// Give an unrecognized state on a known crossing extra time to settle.
struct Landing {
    uint64_t map{},entry{},since{},last{},initial{};
    bool observe(uint64_t now,uint64_t source,uint64_t target,uint64_t code,uint64_t stream=0) {
        if (!target || source==target) {*this={};return false;}
        // An entrance script may immediately replace its own state (e.g.
        // Prescott Paint -> Inside). Keep both the load and settled keys.
        if (map!=target) initial=0;
        if (!initial && stream && !joinEntry(target,stream).empty()) initial=stream;
        // A known entrance can also settle into an internal state with no
        // route of its own. Only retain the observed, uninterrupted route
        // for a verified state of the same room. A new branch always wins.
        if (!code && entry && map==target && now-last<=220 &&
            stream && !joinEntry(target,stream).empty()) {
            auto r=lookup(entry,target);
            if (r && r->mode==Exit::Follow && key(r->from)==source && key(r->entry)==initial)
                code=entry;
        }
        if (target!=map || entry!=code || now-last>220) {
            map=target;entry=code;since=now;
        }
        last=now;
        if (now-since<350) return false;
        if (!entry && now-since<1000) {
            for (auto& r:routes)
                if (key(r.from)==source && destination(r)==target) return false;
        }
        return true;
    }
};
// Before matchmaking the stream that starts an entrance film may already
// have changed. Only associate the initial stream with the first film of
// this load. Later movies and unrelated branches must use the live state.
struct OpeningStream {
    uint64_t map{},initial{},since{},film{};
    bool expired{};
    void observe(uint64_t now,uint64_t room,uint64_t stream,uint64_t playing) {
        if (!room) {*this={};return;}
        if (room!=map) *this={room};
        if (expired) return;
        if (!initial) {
            if (!stream || racing(room) || joinEntry(room,stream).empty()) return;
            initial=stream; since=now;
        }
        if (film ? playing!=film : now-since>8000) expired=true;
        else if (playing) film=playing;
    }
    uint64_t entrance(uint64_t room,uint64_t settled,uint64_t playing) const {
        return !expired && room==map && film && film==playing && initial!=settled &&
            !joinEntry(room,settled).empty()?initial:0;
    }
};
// Hold the first player at a recognized entrance. Only the destination
// waits. The player in the source room must still be able to use the exit,
// play a movie or follow the host. The budget is per crossing, even if the
// connection drops and the two players repeat their handshake.
struct Entrance {
    static constexpr uint64_t limitMs=15000;
    uint64_t shared{},ahead{},began{};
    bool pending(uint64_t now) const {return ahead && now-began<limitMs;}
    bool observe(uint64_t now,uint64_t local,uint64_t remote,uint64_t route,bool paired) {
        if (local && local==remote) {
            shared=local;
            ahead=began=0;
            return false;
        }
        if (!paired || !shared || remote!=shared || local==shared) return false;
        auto r=lookup(route,local);
        if (!r || key(r->from)!=shared) return false;
        if (ahead!=local) {ahead=local;began=now;}
        return pending(now);
    }
};
// Give normal projector/exit logic priority. Only follow once per trip,
// even after a transport reconnect. A paused or loading client must get
// a fresh grace interval once it is back in ordinary gameplay.
struct Follow {
    uint64_t pending{},since{},issued{},confirmed{},last{};
    uint32_t echo{};
    // A socket or local control interruption invalidates the grace period,
    // never a request already dispatched for this crossing.
    void interrupt() {pending=since=last=0;echo=0;}
    // Remember the last shared map across reconnects. If the guest
    // crosses a reverse exit first, the host's old entry is stale.
    const Route* poll(uint64_t now,uint64_t source,uint64_t target,uint64_t route,bool eligible,
                      uint32_t acknowledged,const RaceRequest& local={}) {
        if (source==target) { *this={};confirmed=source;return nullptr; }
        auto* r=lookup(route,target);
        if (!eligible || confirmed!=source || !r || r->mode==Exit::Native ||
            (r->mode==Exit::Race && !local.matches(now,source,target,route)) ||
            key(r->from)!=source || issued) {
            interrupt();
            return nullptr;
        }
        // Standby is emitted every 100 ms. Require continued proof that
        // our partner can hear us, even when its packets keep arriving.
        if (pending!=route) {
            pending=route;since=last=now;echo=acknowledged;return nullptr;
        }
        if (int32_t(acknowledged-echo)<=0) return nullptr;
        // When the return path is silent, only a new acknowledgment
        // can start the next window. Repeated polls must not start it.
        if (now-last>500) since=now;
        echo=acknowledged;last=now;
        // Give the native victory movie and its LoadLevel callback time
        // to take over. A movie or lost control resets this whole window.
        if (now-since<(route==prescottExit?15000u:1200u)) return nullptr;
        issued=route;
        return r;
    }
};
}
