#include "options_movie.hpp"
#include "multiplayer.hpp"
#include "multiplayer_movie.hpp"
#include "title_movie.hpp"
#include "updates.hpp"
#include "../net/steam_invite.hpp"
#include "../fixes/coop_hud.hpp"
#include "../fixes/train_movie.hpp"
#include "../core/settings.hpp"
#include "visual_options.hpp"
#include "quake_options.hpp"
#include "../core/hook.hpp"
#include "../core/flight_recorder.hpp"
#include <windows.h>
#include <cmath>
#include <atomic>
#include <cstdio>

namespace em2dx::ui {
std::atomic<bool> titleLoaded{};
std::atomic<bool> renderEffects{true};
#if defined(_M_IX86)
namespace {
InlineHook inflateHook, getHook, setHook;
void* resumeGet;
wchar_t config[MAX_PATH]{};
VisualMenu menu;
multiplayer::Lobby lobby;
net::Room::Browser publicGames;
InlineHook quakeHooks[4],reactionHook,forceHook;
volatile LONG remarksEnabled=remarks::all;
volatile LONG voiceEnabled=reaction::all;

// The native queue has already rolled its chance and chosen a line here.
// Skip just the optional request before it starts voice and subtitles.
// Its caller still releases the queued fixed string. The shared sequence
// manager also runs quests and cinematics, so leave that dispatch intact.
void __fastcall onReaction(void* component,void*,const char* const* name,unsigned priority) {
    const unsigned mask=unsigned(InterlockedCompareExchange(&voiceEnabled,0,0));
    if(name && reaction::muted(mask,*name)) return;
    using Fire=void(__thiscall*)(void*,const char* const*,unsigned);
    reactionHook.original<Fire>()(component,name,priority);
}
volatile LONG quakeEnabled=15;
void publishOptions() {
    renderEffects.store((menu.page?menu.pending:menu.saved).mask!=0,std::memory_order_relaxed);
    tuning::publish(menu.saved.tuningValues,menu.page?menu.pending.tuningValues:menu.saved.tuningValues);
    fov::publish(menu.page?menu.pending.angles:menu.saved.angles);
    const auto& g=menu.saved.game;
    runtimeOptions.fps=g.fps;
    runtimeOptions.syncHz=g.syncHz;
    runtimeOptions.originals=g.originals;
    runtimeOptions.inviteOnly=menu.saved.online.inviteOnly;
    runtimeOptions.autoInvite=menu.saved.online.autoInvite;
    runtimeOptions.pauseStats=menu.saved.online.stats;
    runtimeOptions.retrySeconds=menu.saved.online.retrySeconds;
    runtimeOptions.joinCamera=menu.saved.online.joinCamera;
    if (!menu.saved.online.stats) multiplayer::networkSample=0;
    for(unsigned i=0;i<StickProfile::slots;++i) {
        vibrationPercent[i]=menu.saved.vibration[i];
        glyph::preference[i]=(menu.page?menu.pending:menu.saved).icons[i];
        stickProfiles[i]=menu.saved.sticks[i].pack();
        buttonLayouts[i]=menu.saved.buttons[i].pack();
    }
    glyph::preview=menu.page==VisualMenu::lookPage ? menu.lookPad : 4u;
    runtimeOptions.ready=true;
    InterlockedExchange(&remarksEnabled,LONG(menu.allowRemarks?menu.activeRemarks():remarks::all));
    InterlockedExchange(&voiceEnabled,LONG(menu.activeVoices()));
    InterlockedExchange(&quakeEnabled,LONG(menu.activeQuakes()));
}
bool skipRemark(void* state,bool force) {
    const unsigned enabled=unsigned(InterlockedCompareExchange(&remarksEnabled,0,0));
    return enabled!=remarks::all && (remarks::classify(state,force)&~enabled);
}
int __cdecl onForce(void* state) {
    if(skipRemark(state,true)) return 0;
    return forceHook.original<int(__cdecl*)(void*)>()(state);
}
template<quake::Effect effect>
int __cdecl quakeCall(void* state) {
    if constexpr(effect==quake::Reaction)
        if(skipRemark(state,false)) return 0;
    // The options thread never shares its mutable page state with Lua.
    const unsigned mask=unsigned(InterlockedCompareExchange(&quakeEnabled,0,0));
    if (!(mask&(1u<<effect)) && quake::matches(state,effect)) {
        log_line("NI_QUAKE: suppressed random effect=%u",unsigned(effect));
        return 0;
    }
    return quakeHooks[effect].original<int(__cdecl*)(void*)>()(state);
}
bool installQuakes() {
    auto at=[](unsigned va){return reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr))+(va-0x400000);};
    struct Entry {
        unsigned address,registration,name;
        const char* signature;
        unsigned length;
        int (__cdecl *callback)(void*);
    };
    constexpr Entry entries[]={
        {0xa1bf90,0xa1c150,0x129d7a4,"\x83\xec\x68\x8b\x44\x24\x6c\x56\x57",7,quakeCall<quake::Rumble>},
        {0xa42510,0xa429a0,0x12a38e4,"\x83\xec\x64\x8b\x44\x24\x68\x56\x57",7,quakeCall<quake::Sound>},
        {0xf1b560,0xf1ca1a,0x130856c,"\x81\xec\x84\x00\x00\x00\x8b\x84\x24",6,quakeCall<quake::Shake>},
        {0xa505b0,0xa50750,0x12a4af0,"\x83\xec\x6c\x8b\x44\x24\x70\x55\x33",7,quakeCall<quake::Reaction>}
    };
    if (memcmp(at(0x94e8e0),"\x56\x8b\x74\x24\x08\x57\x8b\xf9\x8b\x47\x08\x83\xc0\x10",14) ||
        memcmp(at(0x11cd108),"\x8b\x6f\x28\x8b\x45\xfc\x89\x44\x24\x3c\x8b\x40\x11",13)) return false;
    for (const auto& e:entries) {
        auto* p=at(e.registration);
        if (*p!=0x68 || p[5]!=0x68 || p[10]!=0xe8 ||
            quake::pointer(p,1)!=at(e.address) || quake::pointer(p,6)!=at(e.name) ||
            memcmp(at(e.address),e.signature,9)) return false;
    }
    unsigned count=0;
    for (const auto& e:entries) {
        if (!quakeHooks[count].install(at(e.address),e.callback,e.length)) {
            while(count) quakeHooks[--count].uninstall();
            return false;
        }
        ++count;
    }
    return true;
}
struct Value {
    void* api;
    unsigned type;
    union {double value; const char* text; unsigned char flag;};
    unsigned pad[2];
};
struct Arguments { Value* args; unsigned count; };
static_assert(sizeof(Value)==24);
using SetMember=void(__thiscall*)(void*,const Value*,const char*);
SetMember member;
struct ObjectSink {
    void* object;
    void number(const char* key,unsigned n) {
        Value v{};v.type=5;v.value=n;member(object,&v,key);
    }
    void boolean(const char* key,bool state) {
        Value v{};v.type=2;v.flag=state;member(object,&v,key);
    }
    void string(const char* key,const char* text) {
        Value v{};v.type=6;v.text=text;member(object,&v,key);
    }
};
void __stdcall populate(void* object) {
    ObjectSink sink{object};
    sink.number("focus",0);
    if(lobby.open) {lobby.populate(sink);return;}
    sink.boolean("exit",lobby.exit);
    for(auto key:{"h0","h1","h2","h3"}) sink.string(key,"");
    sink.boolean("v15",false);
    if(updates::session.open) {updates::session.populate(sink);return;}
    menu.populate(sink);
    updates::session.status(sink,!menu.page,menu.page==VisualMenu::categories);
    log_line("NI_OPTIONS: page=%u mask=%u",menu.page,menu.pending.mask);
}
__declspec(naked) void onGet() {
    __asm {
        push eax
        push eax
        call populate
        pop eax
        jmp dword ptr [resumeGet]
    }
}
void changePage(unsigned command) {
    static_assert(VisualMenu::openCategories==8 && VisualMenu::lastCommand<updates::install);
    if(updates::session.route(command,!lobby.open && !menu.page)) return;
    if(lobby.open || command==9 || command==23 || command==24) {

        namespace mp=multiplayer;
        if (command==9 && !lobby.online()) publicGames.search();
        if(command==mp::CopyInvite && lobby.open && lobby.pause && mp::state==mp::Listening) {
            const net::Invite invite{mp::inviteRoom.load(),mp::inviteHost.load()};
            lobby.message=invite.copy()?"Invite link copied.":"Could not copy invite.";
            return;
        }
        if(command==mp::PasteInvite && lobby.open && lobby.listing && !lobby.pause) {
            const auto invite=net::Invite::paste();
            if(!invite){lobby.message="Copy a friend's invite first.";return;}
            lobby.friends={{invite.host,"Steam Invite",invite.room}};
            lobby.index=0;lobby.browsing=false;
            lobby.message="Select Join as Oswald.";
            return;
        }
        lobby.select(command,[](auto& list) {
            if (lobby.browsing) {
                const bool complete=publicGames.collect();
                if (!publicGames.search() && !complete) lobby.message="Steam search unavailable.";
                else if (!complete && publicGames.games.empty()) lobby.message="Searching... choose Refresh.";
            }
            for(const auto& f:lobby.browsing?publicGames.games:net::friendsList()) {
                multiplayer::Partner entry{f.id,{}};
                entry.room=f.room;
                strcpy_s(entry.label,f.caption);
                list.push_back(entry);
            }
        });
        log_line("NI_COOP: command=%u queued=%u",command,multiplayer::request.load());
        return;
    }
    if(!menu.page) {
        if(command) menu.display.detect();
        menu.allowLens=fov::available.load();
        menu.allowSticks=stickSupport.load();
        menu.allowVibration=vibrationSupport.load();
    }
    menu.changePage(command,config);
    publishOptions();
    log_line("NI_OPTIONS: command=%u page=%u saveFailed=%d",command,menu.page,menu.failed);
}
void __cdecl onSet(Arguments* a) {
    if(a && a->count==2 && a->args && (a->args[0].type&0x8f)==5 &&
       (a->args[0].value==150 || (a->args[0].value>=100 && a->args[0].value<=113))) {
        if((a->args[1].type&0x8f)!=5) return;
        const double id=a->args[0].value, value=a->args[1].value;
        if(id==150) {
            if(value>=0 && value<=updates::later && value==int(value)) changePage(unsigned(value));
            return;
        }
        if(value>=0 && value<=100 && id==int(id)) {
            const unsigned n=unsigned(value+.5);
            if(menu.edit(unsigned(id),n)) {
                publishOptions();
                log_line("NI_OPTIONS: preview page=%u id=%d value=%u mask=%u",menu.page,int(id),n,menu.pending.mask);
            }
        }
        return;
    }
    setHook.original<decltype(&onSet)>()(a);
}
struct Stream { void* in; unsigned availIn,totalIn; uint8_t* out; unsigned availOut,totalOut; };
int __cdecl onInflate(Stream* stream,int flush) {
    auto* start=stream?stream->out:nullptr;
    const unsigned capacity=stream?stream->availOut:0;
    const int result=inflateHook.original<decltype(&onInflate)>()(stream,flush);
    if (result==1 && stream && capacity>=stream->totalOut && start && start+stream->totalOut==stream->out &&
        (stream->totalOut==103722 || stream->totalOut==99520)) {
        if(stream->totalOut==103722) {
            titleLoaded.store(true,std::memory_order_relaxed);
            log_line("NI_TITLE: credit=%d",extendTitle(start,stream->totalOut));
        }
        log_line("NI_COOP: shell=%u extended=%d",stream->totalOut,extendTop(start,stream->totalOut) || extendPause(start,stream->totalOut));
    }
    if (result==1 && stream && stream->totalOut==coop::kShopSize && capacity>=stream->totalOut &&
        start && start+stream->totalOut==stream->out)
        log_line("NI_COOP: train shop extended=%d",coop::extendTrain(start,stream->totalOut));
    if (result==1 && stream && stream->totalOut==coop::kDiscHudSize && capacity>=stream->totalOut &&
        start && start+stream->totalOut==stream->out)
        log_line("NI_COOP: Xbox HUD extended=%d",coop::extendHud(start,stream->totalOut,
            settings().split_screen==SplitScreenMode::Horizontal));
    if (result==1 && stream && capacity>=stream->totalOut && (stream->totalOut==83158 || stream->totalOut==83121)) {
        // Only patch a contiguous output buffer owned by this inflate call.
        const auto n=stream->totalOut;
        const bool changed=capacity>=n && start && start+n==stream->out && extendOptions(start,n);
        if(changed && (menu.page || lobby.open || updates::session.open)) changePage(0);
        log_line("NI_OPTIONS: movie=%u capacity=%u extended=%d",n,capacity,changed);
    }
    return result;
}
}
bool installOptions() {
    auto at=[](unsigned va){return reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr))+(va-0x400000);};
    auto n=GetModuleFileNameW(nullptr,config,MAX_PATH);
    if (!n || n>=MAX_PATH || !wcsrchr(config,L'\\')) return false;
    wcsrchr(config,L'\\')[1]=0;
    if (wcslen(config)+20>=MAX_PATH) return false;
    wcscat_s(config,L"em2dx_visuals.ini");
    if (memcmp(at(0x107ae40),"\x8b\x44\x24\x04\x83\xec\x2c\x57\x85\xc0",10) ||
        memcmp(at(0xfd9f8c),"\x8b\x4c\x24\x3c\x50\xe8\x2a\x8a\xb3\xff",10) ||
        memcmp(at(0xfd9fc0),"\x83\xec\x24\x53\x55\x56\x57\x8b\x7c\x24\x38",11) ||
        memcmp(at(0xa4bbb0),"\x53\x8b\xc1\x8b\x58\x04",6)) return false;
    member=reinterpret_cast<SetMember>(at(0xa4bbb0));
    menu.preview.open(GetCurrentProcessId());
    if (!setHook.install(at(0xfd9fc0),onSet,5)) return false;
    if (getHook.install(at(0xfd9f8c),onGet,5)) {
        resumeGet=getHook.trampoline();
        if (inflateHook.install(at(0x107ae40),onInflate,7)) {
            menu.allowQuakes=installQuakes();
            auto* registration=at(0xa50766);
            menu.allowRemarks=menu.allowQuakes &&
                registration[0]==0x68 && registration[5]==0x68 && registration[10]==0xe8 &&
                quake::pointer(registration,1)==at(0xa4fdc0) &&
                quake::pointer(registration,6)==at(0x12a4ae0) &&
                !memcmp(at(0x12a4ae0),"ForceSequence",14) &&
                !memcmp(at(0xa4fdc0),"\x83\xec\x6c\x8b\x44\x24\x70\x55\x33\xed\x56",11) &&
                forceHook.install(at(0xa4fdc0),onForce,7);
            menu.allowVoices=menu.allowQuakes &&
                !memcmp(at(0xeed3c0),"\x51\x56\x8b\xf1\x8b\x46\x24\x85\xc0\x74\x05",11) &&
                !memcmp(at(0xeed3fc),"\x52\x50\xe8\xed\x30\xb6\xff\x8b\x4c\x24\x10",11) &&
                !memcmp(at(0xeed4c0),"\x51\x56\x8b\xcd\xe8\xf7\xfe\xff\xff\x8b\x06",11) &&
                !memcmp(at(0xeedaa3),"\x57\x51\x8b\xce\xe8\x14\xf9\xff\xff",9) &&
                reactionHook.install(at(0xeed3c0),onReaction,7);
            auto& s=settings();
            menu.fallback={s.fps_limit,s.online_sync_hz,s.original_gremlin_names,true,
                           s.split_screen==SplitScreenMode::Horizontal,s.vsync};
            menu.saved=VisualOptions::read(config,menu.fallback);
            updates::session.start(config);
            // Both the HUD and device settings are latched for this run.
            s.split_screen=menu.saved.game.horizontal?SplitScreenMode::Horizontal:SplitScreenMode::Vertical;
            s.vsync=menu.saved.game.vsync;
            publishOptions();
            log_line("NI_REMARKS: controls=%d enabled=%u",menu.allowRemarks,menu.activeRemarks());
            log_line("NI_CHATTER: controls=%d enabled=%u",menu.allowVoices,menu.activeVoices());
            log_line("NI_QUAKE: controls=%d enabled=%u",menu.allowQuakes,menu.activeQuakes());
            return true;
        }
        getHook.uninstall();
    }
    setHook.uninstall();
    return false;
}
#else
bool installOptions(){return false;}
#endif
}
