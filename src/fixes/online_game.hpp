#pragma once
#include "coop_players.hpp"
#include "online_bindings.hpp"
#include "gamepad_samples.hpp"
#include "../core/hook.hpp"
#include <atomic>
#include "../net/replication.hpp"
#include <Xinput.h>
#include <filesystem>
#include <string_view>
#include <fstream>
#include <vector>

namespace em2dx::coop::online {
using namespace net;
using players::Object;
using players::field;
// PhysicsRigidBodyVehicleComponent::StartDriving sets this flag only for
// player index zero. StopDriving and destruction clear the same byte.
inline bool driverSupported(const players::Game& g) {
    constexpr uintptr_t address=0x14242a9;
    return g.base && g.match(0xa10065,"\x8b\x5c\x24\x10\xb8\x01\x00\x00\x00\x85\xdb\x75\x05\xA2") &&
        g.get<uintptr_t>(0xa10073)==g.at(address) &&
        g.match(0xa0eb0e,"\x39\x9e\x28\x02\x00\x00\x75\x06\x88\x1d") &&
        g.get<uintptr_t>(0xa0eb18)==g.at(address) &&
        g.match(0xa0dd12,"\x75\x07\xc6\x05") && g.get<uintptr_t>(0xa0dd16)==g.at(address) &&
        g.get<uint8_t>(0xa0dd1a)==0;
}
inline bool mickeyDriving() {return players::game().get<uint8_t>(0x14242a9)!=0;}
inline bool verified() {
    const auto& g=players::game();
    return g.base && g.match(0x998050,"\x8b\x41\x70\x85\xc0\x75\x06\x8d\x81\x98\0\0\0\xc3") &&
        g.match(0x96c480,"\x55\x8b\xec\x83\xe4\xf0\x8b\x45\x08\xd9\xee\x83\xec\x20") &&
        g.match(0x96ea90,"\x55\x8b\xec\x83\xe4\xf0\x83\xec\x24\x8b\x45\x0c\xd9\0") &&
        g.match(0x959703,"\x6a\x01\x6a\x01\x8d\x4c\x24\x18\x51\x50\xe8\x7e\x53\x01\0");
}
// Steam LevelManager_GetCurrentState at EC6537. The request string
// disappears during loading, so use only the manager's active state.
inline std::string_view currentState(Object mgr) {
    const auto& g=players::game();
    if (!mgr || !g.match(0x998080,"\x8b\x41\x70\x85\xc0\x74\x04\x83\xc0\x08\xc3")) return {};
    using Get=const char**(__thiscall*)(Object);
    auto state=reinterpret_cast<Get>(g.at(0x998080))(mgr);
    const auto n=state && *state?strnlen(*state,96):0;
    return n && n<96 ? std::string_view(*state,n) : std::string_view{};
}
inline uint64_t level(std::string_view* label=nullptr) {
    // LevelManager_GetCurrentLevelName, EC64DB. Never send paths.
    const auto& g=players::game();
    auto app=g.get<Object>(0x1431ef0);
    auto mgr=app?field<Object>(app,0xe0):nullptr;
    if (!mgr) return 0;
    using Get=const char**(__thiscall*)(Object);
    auto name=reinterpret_cast<Get>(g.at(0x998050))(mgr);
    const auto n=name && *name?strnlen(*name,256):0;
    if (!n || n>=256 || !_stricmp(*name,"unknown") || !_stricmp(*name,"mainmenu")) return 0;
    if (label) *label=std::string_view(*name,n);
    auto room=travel::key(std::string_view(*name,n));
    return room==travel::town ? travel::roomKey(room,currentState(mgr)) : room;
}
// EC9080 TransitionToLevel and EC9140 RestartCurrentLevel both enter
// EC7BA0. The debug CleanLoadLevel path also sets app+209e4. Never set
// this flag, a script callback, an override spawn, or a save slot here.
inline Object travelApp() {
    const auto& g=players::game();
    static const bool ok=g.base &&
        g.match(0xec7ba0,"\xd9\xee\x83\xec\x0c\x56\x6a\x00\x51\x8b\xf1") &&
        g.match(0xec7bbd,"\xc6\x86\xc4\x06\x01\x00\x01\x8b\x86\xc8\x06\x01\x00") &&
        g.match(0xec90ce,"\xe8\xcd\xea\xff\xff") &&
        g.match(0xed5eb2,"\x38\x86\xc4\x06\x01\x00");
    return ok?g.get<Object>(0x1431ef0):nullptr;
}
inline uint64_t arrivalRoute(uint64_t source,uint64_t target,const travel::Landing& prior) {
    auto app=travelApp();
    if (!app || source==target || app[0x106c4]) return 0;
    auto name=currentState(field<Object>(app,0xe0));
    if (name.empty()) return 0;
    auto entry=travel::identify(source,target,name);
    if (prior.map!=target || prior.entry!=entry)
        log_line("ONLINE: native travel state=%.*s",int(name.size()),name.data());
    return entry;
}
inline bool travelTo(const travel::Route& r) {
    if (r.mode==travel::Exit::Native) return false;
    auto app=travelApp();
    if (!app || app[0x106c4] || app[0x209e4] || level()!=travel::key(r.from)) return false;
    using Transition=bool(__thiscall*)(Object,const char*);
    return reinterpret_cast<Transition>(players::game().at(0xec7ba0))(app,r.entry.data());
}
inline uint64_t campaignEntry(Object app,uint64_t map) {
    if (!app || app[0x106c4]) return 0;
    auto id=travel::key(currentState(field<Object>(app,0xe0)));
    return travel::joinEntry(map,id).empty()?0:id;
}
inline bool loadGuest(Object app,uint64_t map,uint64_t id) {
    auto state=travel::joinEntry(map,id);
    if (state.empty() || !app || app[0x106c4] || app[0x209e4]) return false;
    using Transition=bool(__thiscall*)(Object,const char*);
    return reinterpret_cast<Transition>(players::game().at(0xec7ba0))(app,state.data());
}
inline uint64_t manifest() {
    namespace fs=std::filesystem;
    uint64_t h=fingerprint("em2dx-online-3",14);
    std::vector<fs::path> files;
    if (fs::exists("mods")) for (auto& dir:fs::directory_iterator("mods")) {
        if (!dir.is_directory()) continue;
        for (auto file:{"mod.json","costume.json"}) {
            auto p=dir.path()/file;
            if (fs::is_regular_file(p)) files.push_back(p);
        }
    }
    std::sort(files.begin(),files.end());
    for (auto& p:files) {
        auto name=p.generic_string();
        h=fingerprint(name.data(),name.size(),h);
        std::ifstream f(p,std::ios::binary);
        if (!f || fs::file_size(p)>4*1024*1024) return 0;
        char buf[4096];
        while (f.read(buf,sizeof(buf)) || f.gcount()) h=fingerprint(buf,f.gcount(),h);
        if (!f.eof()) return 0;
    }
    return h;
}
using players::entity;
struct alignas(16) Vector {Point point;float w;};
inline bool readPositions(Positions& out) {
    using Get=void(__cdecl*)(Object,Vector*);
    auto get=reinterpret_cast<Get>(players::game().at(0x96c480));
    for (unsigned i=0;i<2;++i) {
        auto actor=entity(i);
        if (!actor) return false;
        Vector v{};
        get(actor,&v);
        if (!sane(v.point)) return false;
        out.player[i]=v.point;
    }
    return true;
}
inline bool reconcile(Replication& peer,Prediction& predicted,Positions& here,unsigned blocked,bool align=false) {
    if (peer.host || !peer.correction) return true;
    peer.correction=false;
    Positions next{};
    if (align) {
        if (blocked || !peer.hosted || !peer.together() || !validSpawn(peer.authoritative)) return false;
        next=peer.authoritative;
    } else if (!predicted.plan(peer,here,next,blocked)) return false;
    if (!entity(0) || !entity(1)) return false;
    for (unsigned i=0;i<2;++i) {
        auto current=here.player[i],p=next.player[i];
        const float minDelta2=align?0.f:(i?0.0025f:0.0004f);
        if (distance2(current,p)<=minDelta2) continue;
        auto actor=entity(i);
        if (!actor) return false;
        Vector v{p,0};
        // Retail SetPosition binding, 959703. Resolve the local handle on
        // every call. The network can never specify an address or entity.
        using Set=void(__cdecl*)(Object,const Vector*,unsigned,unsigned);
        reinterpret_cast<Set>(players::game().at(0x96ea90))(actor,&v,1,1);
        here.player[i]=p;
        if (i) predicted.applied(peer.ack,current,p);
    }
    return true;
}
// DEM2 resolves a private poll function at 1109F16. Only its two gameplay
// ports are redirected, and only while both players have opted in.
struct Ports {
    using Scan=void(__thiscall*)(Object,const char* const*,float);
    using Lookup=bindings::Context*(__thiscall*)(Object,const char* const*);
    inline static InlineHook scanHook;
    inline static std::atomic<bindings::Role> role{bindings::Role::Offline};
    // The tuning stage polls both stick actions, including neutral samples.
    // Renew only from its own listener, never from the global MainGame scan.
    inline static InlineHook tuningHook;
    inline static std::atomic<bool> tuningPoll{false};
    using Tune=bool(__thiscall*)(Object,const char* const*,float,float);
    static bool __fastcall tune(Object self,void*,const char* const* action,float x,float y) {
        const auto current=role.load();
        if ((current==bindings::Role::Companion || current==bindings::Role::Guest) &&
            (*action==players::field<const char*>(self,0x80) ||
             *action==players::field<const char*>(self,0x84)))
            tuningPoll=true;
        return tuningHook.original<Tune>()(self,action,x,y);
    }
    static bool installTuning() {
        const auto& g=players::game();
        return g.base && g.get<uintptr_t>(0x131d800)==g.at(0xff7f50) &&
            g.match(0xff7f50,"\x8b\x44\x24\x04\x8b\x00\x83\xec\x08\x53\x56\x8b\xf1\x3b\x86\x80\x00\x00\x00") &&
            g.match(0xff7f69,"\x3b\x86\x84\x00\x00\x00") &&
            tuningHook.install(reinterpret_cast<void*>(g.at(0xff7f50)),tune,6);
    }
    static void __fastcall scan(Object self,void*,const char* const* name,float elapsed) {
        auto original=scanHook.original<Scan>();
        auto current=role.load();
        const auto& g=players::game();
        // HidePlayerTool and UnhidePlayerTool both write this slot in
        // the player manager. It survives an AI/player handoff.
        static const bool toolFlag=g.base &&
            g.match(0x979336,"\x69\xd2\x10\x01\x00\x00") &&
            g.match(0x979342,"\x8d\x34\x0a\x50\x88\x5e\x2a") &&
            g.match(0x979663,"\x6a\x01\x52\xe8\xc5\xfc\xff\xff") &&
            g.match(0x9796b3,"\x6a\x00\x52\xe8\x75\xfc\xff\xff");
        auto pm=toolFlag?players::manager():nullptr;
        const bool hidden=pm && pm[0x13a] && !players::field<unsigned>(pm,0x130);
        if (current==bindings::Role::Offline && !hidden) return original(self,name,elapsed);
        auto ctx=reinterpret_cast<Lookup>(g.at(0xa19060))(self,name);
        bool allowMouse=true;
#ifdef EM2DX_NET_TEST
        // The other window owns the desktop in a two-window session.
        if (twinTest() && current==bindings::Role::Guest) allowMouse=false;
#endif
        bindings::Scope scoped(current,ctx,g.get<const char*>(0x1424370),hidden,allowMouse);
        original(self,name,elapsed);
    }
    static bool installScan() {
        static_assert(offsetof(bindings::Context,count)==0x14);
        const auto& g=players::game();
        return g.base && g.match(0xa1c480,"\x8b\x44\x24\x04\x83\xec\x4c\x55\x57\x50\x8b\xf9\xe8\xcf\xcb\xff\xff") &&
            g.match(0xa19060,"\x8b\x54\x24\x04\x56\x8b\x32\x3b\x71\x18") &&
            g.match(0xa1c49b,"\x8b\x45\x14\xc6\x44\x24\x0b\x00") &&
            g.match(0xa1c4c0,"\x8b\x4d\x10\x8b\x54\x24\x20\x8b\x34\x91") &&
            g.get<uintptr_t>(0xa1c500)==g.at(0x1424370) &&
            g.match(0xaed910,"\x8b\xc1\xc3") &&
            g.match(0xaed9a0,"\x8b\x81\x98\x01\x00\x00\xc3") &&
            g.match(0xaed9b0,"\x8b\x44\x24\x04\xc1\xe0\x05\x8d\x44\x08\x58\xc2\x04\x00") &&
            g.match(0xaed9c0,"\x8b\x44\x24\x04\xc1\xe0\x05\x8d\x44\x08\x58\xc2\x04\x00") &&
            g.match(0xa1a3c3,"\xf7\xc6\x00\x00\x00\x04") && g.match(0xa1a415,"\xf7\xc6\x00\x00\x00\x08") &&
            scanHook.install(reinterpret_cast<void*>(g.at(0xa1c480)),scan,7);
    }
    using Poll=DWORD(WINAPI*)(DWORD,XINPUT_STATE*);
    inline static Poll physical{};
    inline static GamepadSamples samples;
    inline static XINPUT_STATE network{};
    inline static XINPUT_STATE guestDevice{};
    inline static Pad guestKeys{};
    inline static bool host{},gameplayPad{},driverPad{};
#ifdef EM2DX_NET_TEST
    inline static unsigned qaReads{},qaButtons{};
#endif
    static Poll* slot() {return reinterpret_cast<Poll*>(players::game().at(0x143ddb0));}
    static bool local(XINPUT_STATE& x) {
        auto poll=physical?physical:*slot();
        const bool ok=poll && poll(0,&x)==ERROR_SUCCESS;
        if (!host) guestDevice=ok?x:XINPUT_STATE{};
        return ok;
    }
    static DWORD WINAPI poll(DWORD n,XINPUT_STATE* x) {
        if (!x || n>1) return samples.publish(n,physical(n,x),x);
        if (!n && role.load()==bindings::Role::Companion) {
            *x={};return samples.publish(n,ERROR_SUCCESS,x);
        }
        if (n==unsigned(host)) {
            // The vehicle may have stopped between simulation and polling.
            if (!host && gameplayPad && driverPad!=mickeyDriving()) network.Gamepad={};
            *x=network;
#ifdef EM2DX_NET_TEST
            ++qaReads;qaButtons=x->Gamepad.wButtons;
#endif
            return samples.publish(n,ERROR_SUCCESS,x);
        }
        // Gameplay already sampled the device for the outgoing frame.
        // Re-polling here can put the guest one stick/trigger change ahead.
        const auto status=(!host && gameplayPad)?(*x=guestDevice,DWORD(ERROR_SUCCESS)):physical(0,x);
        if (host) return samples.publish(n,status,x);
        // The guest always owns logical port 1. Keep it present through
        // loading, menus and hot-unplug, even on a keyboard-only PC.
        Pad device{};
        if (status==ERROR_SUCCESS) memcpy(&device,&x->Gamepad,sizeof(device));
        const Pad localPad=localControls(status==ERROR_SUCCESS?&device:nullptr,guestKeys);
        memcpy(&x->Gamepad,&localPad,sizeof(localPad));
        return samples.publish(n,ERROR_SUCCESS,x);
    }
    static bool start(bool isHost) {
        auto src=slot();
        if (physical || !*src || *src==poll) return false;
        physical=*src;host=isHost;network={};guestKeys={};gameplayPad=false;
        *src=poll;
        role=isHost?bindings::Role::Host:bindings::Role::Guest;
        return true;
    }
    static void apply(Pad p,bool gameplay=false,bool driving=false,Pad desktop={}) {
        guestKeys=desktop;
        gameplayPad=gameplay;
        driverPad=driving;
        static_assert(sizeof(Pad)==sizeof(XINPUT_GAMEPAD));
        memcpy(&network.Gamepad,&p,sizeof(p));
    }
    static void stop() {
        tuningPoll=false;
        role=bindings::Role::Offline;
        if (physical && *slot()==poll) *slot()=physical;
        physical=nullptr;
        guestDevice={};
        guestKeys={};
        network={};
    }
};
}
