#pragma once
#include "kpete_show.hpp"
#include "online_game.hpp"
#include "ngp_tv_hook.hpp"

namespace em2dx::coop::online::kpete {
using Post=unsigned(__cdecl*)(const wchar_t*,Object,void*,void*,unsigned);
using Callback=void(__cdecl*)(unsigned,const unsigned*);
inline InlineHook audio,end;
inline std::atomic<int> selection{};
inline std::atomic<unsigned> playingId{};
inline bool supported{};

inline unsigned __cdecl observe(const wchar_t* event,Object actor,void* bone,void* position,unsigned flags) {
    if(event && !_wcsicmp(event,L"Play_SFX_Veh_Radio_On")) selection=1;
    if(event && !_wcsicmp(event,L"Play_SFX_Veh_Radio_Off")) selection=-1;
    return audio.original<Post>()(event,actor,bone,position,flags);
}
inline void __cdecl callback(unsigned type,const unsigned* info) {
    // AK_EndOfEvent. Preserve the original audio thread callback and
    // never touch the level, player or script VM from this thread.
    if(type==1 && info) {
        unsigned id=info[2];
        playingId.compare_exchange_strong(id,0);
    }
    end.original<Callback>()(type,info);
}
inline bool install() {
    const auto& g=players::game();
    if(!driverSupported(g) ||
       !g.match(0xa41550,"\x55\x8b\xec\x83\xe4\xf0\x83\xec\x44") ||
       !g.match(0xa425f5,"\xe8\x56\xef\xff\xff\x83\xc4\x18") ||
       !g.match(0xa4ce60,"\x8b\x44\x24\x08\x8b\x4c\x24\x04\x6a\x04") ||
       !g.match(0xa4d000,"\xa1") || g.get<uintptr_t>(0xa4d001)!=g.at(0x1414b44) || !g.match(0xa4d005,"\x64\x8b\x0d") ||
       !g.match(0xa4d097,"\x8b\x44\x24\x18\x8b\x08\x89\x4d\x04") ||
       !g.match(0xa0c1c0,"\x8b\x44\x24\x04\x83\xec\x10\x56") ||
       !g.match(0xa0c1f8,"\x66\x8b\x50\x04") ||
       !end.install(reinterpret_cast<void*>(g.at(0xa4d000)),callback,5)) return false;
    supported=audio.install(reinterpret_cast<void*>(g.at(0xa41550)),observe,6);
    if(!supported) end.uninstall();
    return supported;
}
inline void tick(bool interrupted) {
    if(!supported) return;
    static radio::Show show;
    static bool on{},speaking{};
    static uint64_t deadline{};
    const int cmd=selection.exchange(0);
    if(!on && cmd!=1) return;
    const auto now=GetTickCount64();
    const auto& g=players::game();
    auto app=travelApp();
    auto map=app && !app[0x106c4] && !app[0x209e4]?level():0;
    const bool car=(travel::inAutotopia(map) || map==travel::key("tcy_autotopia_visit2")) && mickeyDriving();
    auto actor=car?players::entity(0):nullptr;
    auto manager=g.get<Object>(0x14255fc);
    auto globals=g.get<Object>(0x1418260);
    auto stop=[&]() {
        auto id=playingId.exchange(0);
        if(id && manager && g.get<Object>(0x1425a70))
            reinterpret_cast<void(__thiscall*)(Object,unsigned,unsigned)>(g.at(0xa4ce60))(manager,id,100);
        speaking=false;
    };
    if(cmd<0 || !actor || !manager || !globals || !g.get<Object>(0x1425a70)) {
        stop();on=false;return;
    }
    if(cmd>0) {stop();on=true;show.tune(now);}
    if(interrupted || !notifyHud(false,0,true)) {
        stop();show.due=now+800;return;
    }
    if(playingId) {
        if(now>=deadline) {stop();on=false;}
        return;
    }
    char flag[64];
    auto marker=[&](unsigned i) {
        sprintf_s(flag,"AUT_Pete_RadioShow%u_Played",i+1);
        return flag;
    };
    if(speaking) {
        speaking=false;
        if(show.ended(now)) {
            // Same short-global lookup as arcade preparation. Write a
            // completion flag only after the final Wwise end callback.
            struct It {unsigned a,b;Object node;unsigned c;} it{};
            using Lookup=It*(__thiscall*)(Object,It*,const char*);
            reinterpret_cast<Lookup>(g.at(0xa0c0e0))(globals,&it,marker(show.episode));
            if(it.node) {short value=1;memcpy(it.node+4,&value,2);}
        }
    }
    if(now<show.due) return;
    if(!show.line) {
        using Get=bool(__thiscall*)(Object,const char*,short*);
        auto get=reinterpret_cast<Get>(g.at(0xa0c1c0));
        unsigned mask=0;
        short episode{},outro{},played{};
        for(unsigned i=0;i<5;++i)
            if(get(globals,marker(i),&played) && played) mask|=1u<<i;
        show.begin(mask,get(globals,"EM2_EpisodeCheck",&episode) &&
            get(globals,"EM2_Movies_OutroMovie_Unlocked",&outro) && should_spawn_walt_statue_tv(episode,outro));
    }
    wchar_t event[32];
    swprintf_s(event,L"Play_aut_pete_%03u",show.line);
    unsigned id=audio.original<Post>()(event,actor,nullptr,nullptr,0);
    log_line("KPETE: show=%u line=%u playing=%u",show.episode+1,show.line,id);
    if(!id) {on=false;return;}
    playingId=id;speaking=true;deadline=now+30000;
}
}
