#include "../core/twin_test.hpp"
#include "../core/live_hooks.hpp"
#if defined(EM2DX_ALLY_TEST) && defined(EM2DX_NET_TEST) && defined(EM2DX_TRAVEL_TEST)
namespace em2dx {void allyTrial(unsigned char*);}
#endif
#include "coop_input.hpp"
#include "solo_controls.hpp"
#include "ngp_tv_hook.hpp"
#include "../core/ngp_state.hpp"
#include "scene_location.hpp"
#include "coop_mapping.hpp"
#include "coop_players.hpp"
#include "coop_mouse.hpp"
#include "visibility_probe.hpp"
#include "coop_hud.hpp"
#include "coop_prompt_glyph.hpp"
#include "online_coop.hpp"
#include "kpete.hpp"
#include "coop_clock.hpp"
#include "coop_camera.hpp"
#include "../core/settings.hpp"
#include "../core/camera_fov.hpp"
#include "../core/tuning.hpp"
#include "gamepad_samples.hpp"
#include "../core/prompt_style.hpp"
#include <d3d9.h>
#include <intrin.h>
#include <algorithm>
#include "split_surfaces.hpp"

namespace em2dx::coop {
thread_local bool splitPass=false;
thread_local unsigned fluidPane=0;
namespace {
using Clock=bool(__thiscall*)(void*,float*);
using Step=void(__thiscall*)(void*,unsigned);
using Ptr=unsigned char*;
InlineHook billboardHook,clockHook,stepHook,prepareHook,rayHook,preHudHook;
Input input;
online::Controller session;
uintptr_t delta;
unsigned nextView,participant,probeFrames;
bool playing;
// Retain only the renderer frame number and selected pane. Resolve all scene
// pointers again at the deferred click, after the world step has returned.
struct PendingPane {
    unsigned frame{}, index{};
    bool horizontal{}, waiting{};
} pending;
bool missedPreHud;
SplitSurfaces panes;

template<class T> T load(const void* p, unsigned offset=0) {
    T v; memcpy(&v,static_cast<const unsigned char*>(p)+offset,sizeof(v)); return v;
}
Ptr global(unsigned address) { return *reinterpret_cast<Ptr*>(delta+address); }
// Steam SceneApp_GameState slots 1 and 6. Preserve natural end, the
// extras viewer's QuickExit, and every offline transition unconditionally.
InlineHook singleMovieHook,playlistHook;
using MovieUpdate=void(__thiscall*)(Ptr,uintptr_t,uintptr_t);
void __fastcall singleMovie(Ptr state,void*,uintptr_t a,uintptr_t b) {
    singleMovieHook.original<MovieUpdate>()(state,a,b);
    if (!session.movieOnline()) return;
    if (!state[8] || state[9]) {
        session.movieUpdate(nullptr,false,true,1);
        return;
    }
    // The single-film input handler arms the native timer, but this PC
    // update only checks end-of-file. Respect the per-film skip permission.
    bool request=false;
    if (state[0x11] && state[0x10]) {
        using Elapsed=double(__thiscall*)(Ptr);
        auto duration=load<float>(state,0xc);
        request=duration>0 && reinterpret_cast<Elapsed>(delta+0xd7dbc0)(state+0x18)>duration;
    }
    if (session.movieUpdate(load<const char*>(state,4),request,false,1) && state[0x11])
        state[9]=1;
}
void __fastcall playlistMovie(Ptr state,void*,uintptr_t a,uintptr_t b) {
    const bool alreadyEnded=state[0x3c]!=0;
    playlistHook.original<MovieUpdate>()(state,a,b);
    if (!session.movieOnline() || state[0x30] || alreadyEnded) return;
    if (!state[0x3d] || (state[0x3c] && !state[0x48])) {
        session.movieUpdate(nullptr,false,true,6);
        return;
    }
    // FE9B00 sets the completion byte only after the native hold timer.
    // Replace that decision until both players have voted for this clip.
    state[0x3c]=session.movieUpdate(load<const char*>(state,0x34),state[0x3c]!=0,false,6);
}
bool installBossRolls() {
    const auto& g=players::game();
    // HKS has its own library alongside the other Lua VM. Verify the
    // registration table, native function and dispatch frame together.
    if (!g.match(0x9390bb,"\xba") || g.get<uintptr_t>(0x9390bc)!=g.at(0x1283130) ||
        g.get<uintptr_t>(0x9390c1)!=g.at(0x124db48) || !g.match(0x124db48,"math\0") ||
        g.get<uintptr_t>(0x12831d8)!=g.at(0x124e078) || !g.match(0x124e078,"random\0") ||
        g.get<uintptr_t>(0x12831dc)!=g.at(0x928350) ||
        !g.match(0x928350,"\x83\xec\x08\x56\xe8\x17\x25\xfc\xff\x99\xb9\xff\x7f\0\0\xf7\xf9\x8b\x74\x24\x10") ||
        !g.match(0x8ea887,"\x8b\xc1\xc1\xe8\x10\x25\xff\x7f\0\0\xc3") ||
        !g.match(0x11ce4fc,"\x8b\x54\x24\x10\x8b\x6e\x04\x52\x50\x56\x51\x8d\x5f\x0c\x57\x8b\xcb\xe8\xce\x03\x78\xff") ||
        !g.match(0x94e91b,"\x89\x50\x0c\x89\x48\x04") ||
        !g.match(0x11ce534,"\x57\xff\xd5\xff\x4f\x4c") ||
        g.get<uintptr_t>(0xf81edf)!=g.at(0xf81c10) || g.get<uintptr_t>(0xf81ee4)!=g.at(0x130fef0) ||
        !g.match(0x130fef0,"MT_GetTurretRandom\0") ||
        !g.match(0xf81cd0,"\x89\x90\xbc\0\0\0\x8b\xc2\x25\xff\xff\xff\x7f\x2b\xce\x99\xf7\xf9\x03\xd6") ||
        !g.match(0xf81ce4,"\x52\x8d\x4c\x24\x10\xe8\xe2\x9b\x98\xff") ||
        !g.match(0x90b8d0,"\x8b\x49\x04\xdb\x44\x24\x04\x8b\x41\x24\xc7\0\x03\0\0\0") ||
        !g.match(0x90b8e6,"\x89\x41\x24\xc2\x04\0")) return false;
    auto operand=reinterpret_cast<void*>(g.at(0x928355));
    const auto offset=uintptr_t(&rolls::sample)-g.at(0x928359);
    auto turret=reinterpret_cast<void*>(g.at(0xf81cea));
    const auto publish=uintptr_t(&rolls::turretResult)-g.at(0xf81cee);
    DWORD protection=0,previous=0;
    if (!VirtualProtect(operand,sizeof(offset),PAGE_EXECUTE_READWRITE,&protection)) return false;
    if (!VirtualProtect(turret,sizeof(publish),PAGE_EXECUTE_READWRITE,&previous)) {
        VirtualProtect(operand,sizeof(offset),protection,&protection);
        return false;
    }
    rolls::pushNumber=reinterpret_cast<rolls::PushNumber>(g.at(0x90b8d0));
    rolls::original=reinterpret_cast<rolls::NativeRandom>(g.at(0x8ea870));
    memcpy(turret,&publish,sizeof(publish));
    VirtualProtect(turret,sizeof(publish),previous,&previous);
    FlushInstructionCache(GetCurrentProcess(),turret,sizeof(publish));
    memcpy(operand,&offset,sizeof(offset));
    VirtualProtect(operand,sizeof(offset),protection,&protection);
    FlushInstructionCache(GetCurrentProcess(),operand,sizeof(offset));
    return true;
}
bool installMovies() {
    const auto& g=players::game();
    if (g.get<uintptr_t>(0x131ba90)!=g.at(0xfe7fd0) ||
        g.get<uintptr_t>(0x131becc)!=g.at(0xfe9a40) ||
        !g.match(0xfe7fd0,"\x56\x8b\xf1\x8b\x46\x14\x85\xc0") ||
        !g.match(0xfe801a,"\xe8\x51\xc5\xa3\xff\x88\x46\x08") ||
        !g.match(0xfe8136,"\x80\x7e\x10\x00\x75\x0c\x8d\x4e\x18\xc6\x46\x10\x01\xe8\xb8\x59\xd9\xff") ||
        !g.match(0xd7dbc0,"\x83\xec\x08\x56\x8d\x44\x24\x04") ||
        !g.match(0xfe9a40,"\x51\x56\x8b\xf1\x8b\x0d") || g.get<uintptr_t>(0xfe9a46)!=g.at(0x142471c) ||
        !g.match(0xfe9a4a,"\xe8\x21\xab\xa3\xff\x88\x46\x3d") ||
        !g.match(0xfe993a,"\x39\x5e\x34") ||
        !g.match(0xfe9ae6,"\x80\x7e\x48\x00\x74\x18\x8d\x4e\x50\xe8\xcc\x40\xd9\xff\xd9\x46\x44") ||
        !g.match(0xfe9b00,"\xc6\x46\x3c\x01\x5e\x59\xc2\x08\x00")) return false;
    if (!singleMovieHook.install(reinterpret_cast<void*>(g.at(0xfe7fd0)),singleMovie,6)) return false;
    if (playlistHook.install(reinterpret_cast<void*>(g.at(0xfe9a40)),playlistMovie,10)) return true;
    singleMovieHook.uninstall();
    return false;
}
void reset() {
    pending={};
    missedPreHud=false;
    if (!playing) scene::VisibilityProbe::splitViews(nullptr);
    panes.reset();
    nextView=0;
}
CameraMode cameras;
bool oswaldView();
bool storyStateSupported,sideSupported;
bool scriptLens=true;
unsigned fullAngle() {
    return playing || !fov::available?0:fov::extra(session.playing()?fov::Online:fov::Solo);
}
// Match the Steam HUD's CutSceneActive getter (F2D250), plus the
// IsInGameStateCutscene script predicate (97DB60) during scene handoffs.
void refreshCameraMode() {
    const bool multi=playing || oswaldView();
    const bool inspect=multi || fullAngle();
    auto movie=inspect?global(0x142471c):nullptr;
    auto state=inspect && storyStateSupported?global(0x1415aac):nullptr;
    using MovieActive=bool(__thiscall*)(Ptr);
    using StateId=unsigned(__thiscall*)(Ptr);
    const bool cinematic=movie && load<Ptr>(movie,0x60) &&
        reinterpret_cast<MovieActive>(delta+0xa22850)(movie);
    const bool story=state && load<Ptr>(state,0xc) &&
        reinterpret_cast<StateId>(delta+0x97c560)(state)==3;
    // IsSideScrollEnabled checks both player slots. Interiors can enter
    // this mode without a movie or a change of game state.
    const auto& g=players::game();
    const auto pm=inspect && sideSupported?players::manager():nullptr;
    const bool side=pm && (pm[0x24] || pm[0x134]);
    // Same live sequence check as Steam's TestToggleSecondPlayer.
    using Sequence=bool(__thiscall*)(void*,unsigned);
    auto igc=inspect && g.base?g.get<Ptr>(0x1424404):nullptr;
    const bool sequence=igc && reinterpret_cast<Sequence>(g.at(0xa20290))(igc,6);
    // A solo camera preference must not change co-op ownership or join gates.
    scriptLens=!storyStateSupported || !pm || !pm[0x25] || !movie || !igc ||
               cinematic || story || side || sequence;
    if (!cameras.update(multi,cinematic,story,side,sequence)) return;
    // Never composite the last pre-movie eye with the first live one.
    pending={};
    missedPreHud=false;
    panes.validViews=nextView=fluidPane=0;
    scene::VisibilityProbe::splitViews(nullptr);
    log_line("COOP_VIEW: shared camera=%d movie=%d story=%d side=%d sequence=%d",cameras.shared,cinematic,story,side,sequence);
}
void toggle(unsigned pad) {
    auto* pm=players::manager();
    if (!pm) return;
    auto s=players::read(pm);
    log_line("COOP: request pad=%u active=%d allowed=%d connected=%d state=%u enabled=%d handles=%x,%x users=%d,%d",
        pad,playing,can_join(),input.connected(pad),s.mode,s.enabled,s.mickey,s.oswald,s.first,s.second);
    if (playing) {
        if (!leave()) return;
        input.leave();
        playing=false;
    } else {
        auto manager=global(0x1424360);
        if (!manager || !global(0x1424370) || load<Ptr>(manager,0x10)!=global(0x1424370)) return;
        if (!load<Ptr>(manager,0xcc)) {
            log_line("COOP: no MouseCursor2 binding, check em2dx_coop.xml");
            return;
        }
        if (!can_join() || !input.join(pad)) return;
        if (!join()) { input.leave(); return; }
        participant=pad;
        playing=true;
    }
    reset();
    notifyHud(playing);
    log_line("COOP: joined=%d pad=%u",playing,pad);
}
#if defined(EM2DX_NET_TEST) && defined(EM2DX_TRAVEL_TEST)
#include "travel_test.hpp"
#endif
GamepadMotors motors;
DWORD WINAPI writeMotors(DWORD slot,XINPUT_VIBRATION* speeds) {
    return motors.send(online::Ports::role.load(),slot,speeds);
}
bool supportsMotors(const players::Game& g) {
    return g.base && g.match(0x1373bf8,"XInputSetState") &&
        g.get<uintptr_t>(0x1109f11)==g.at(0x1373bf8) &&
        g.match(0x1109f23,"\xa3") && g.get<uintptr_t>(0x1109f24)==g.at(0x143ddb4) &&
        g.match(0x110a779,"\xff\x15") && g.get<uintptr_t>(0x110a77b)==g.at(0x143ddb4) &&
        g.match(0x110f136,"\x8b\x48\x0c\x51\xe8\x21\xb6\xff\xff");
}
void updateMotors() {
    const auto& g=players::game();
    static const bool verified=supportsMotors(g);
    if(!verified) return;
    auto& dispatch=*reinterpret_cast<GamepadMotors::Write*>(g.at(0x143ddb4));
    if(dispatch!=writeMotors) {
        motors={};
        motors.device=dispatch;
        if(dispatch) dispatch=writeMotors;
        vibrationSupport=motors.device!=nullptr;
    }
    motors.refresh(online::Ports::role.load());
}
// Wrap only the physical device. Ports::start saves this callback for both
// the local game and its outgoing samples. Remote states bypass it entirely.
online::Ports::Poll devicePoll{};
// XInput 1.4 can expose the device ID on a per-port basis. A virtual
// Xbox controller can hide the underlying hardware, so never guess by
// enumerating unrelated HID devices or applying one ID to all four pads.
glyph::Style padFamily(unsigned slot) {
    struct Caps {
        XINPUT_CAPABILITIES common;
        WORD vendor,product,revision,unused;
        DWORD reserved;
    } caps{};
    using Query=DWORD (WINAPI*)(DWORD,DWORD,DWORD,Caps*);
    static const auto lib=LoadLibraryExW(L"xinput1_4.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    static const auto query=lib?reinterpret_cast<Query>(GetProcAddress(lib,MAKEINTRESOURCEA(108))):nullptr;
    return query && query(1,slot,0,&caps)==ERROR_SUCCESS ?
        glyph::identify(caps.vendor,caps.product) : glyph::Xbox;
}
DWORD WINAPI readDevice(DWORD slot,XINPUT_STATE* state) {
    const auto result=devicePoll(slot,state);
    if (result==ERROR_SUCCESS && state && slot<4) {
        auto& p=state->Gamepad;
        glyph::activity(slot,p.wButtons,p.bLeftTrigger,p.bRightTrigger,
                        p.sThumbLX,p.sThumbLY,p.sThumbRX,p.sThumbRY);
    } else if (slot<4 && result==ERROR_DEVICE_NOT_CONNECTED) glyph::held[slot]=0;
    auto manager=global(0x1424360),gameplay=global(0x1424370);
    GamepadSamples::tune(slot,result,state,manager && gameplay && load<Ptr>(manager,0x10)==gameplay);
    // Online assigns packet numbers after mapping slot zero to the local player.
    return online::Ports::physical?result:online::Ports::samples.publish(slot,result,state);
}
// Read the active story through the Steam GetGlobal implementation. The
// reset is exclusively the native Yes branch of MSN_Gus_TVPrompt.
// Follow the same factory path as CreateEntity (958E5C) and remove
// only this owned template through the entity manager (955B99).
void syncStatueBody(const armor::Engine& e,bool show) {
    const auto& g=e.g;
    static const bool ready=g.match(0x95ed40,"\x8b\x44\x24\x08\x56\x50\x8b\xf1") &&
        g.match(0x958e6f,"\xe8\xcc\x5e\x00\x00") &&
        g.match(0x95fc40,"\x8b\x44\x24\x04\x83\x38\x00\x56");
    if(!ready || !e.groups || !e.entities) return;
    auto node=e.first("DX_StatueCollision");
    if(node && e.resolve(node->id)) {
        if(!show) {
            unsigned id=node->id;
            reinterpret_cast<void(__thiscall*)(Ptr,unsigned*)>(g.at(0x95fc40))(e.entities,&id);
        }
        return;
    }
    if(!show) return;
    alignas(16) float at[]={statue::x,statue::y,statue::z,0};
    using Create=Ptr(__thiscall*)(Ptr,unsigned,const char*,const float*,unsigned,unsigned,unsigned);
    auto key=e.intern("dxstatuecollision");
    auto body=reinterpret_cast<Create>(g.at(0x95ed40))(e.entities,0,key,at,0,1,0);
    e.release(key);
    log_line("NGP_TV_CHECK: static television.hkx entity=%p",body);
}

void checkStatueStory(bool offline,bool focused) {
    static_assert(art::locationTag("meanstreet_north")!=0);
    static statue::Use button;
    static statue::Confirmation pending;

    static ULONGLONG next=0;
    const auto now=GetTickCount64();
    const auto& g=players::game();
    static const bool supported=g.base && mech::verified(g) &&
        g.match(0xa0c542,"\x8b\x0d") && g.get<uintptr_t>(0xa0c544)==g.at(0x1418260) &&
        g.match(0xa0c551,"\xe8\x6a\xfc\xff\xff") &&
        g.match(0xa0c1c0,"\x8b\x44\x24\x04\x83\xec\x10\x56\x8b\xf1\x50\x8d\x4c\x24\x08\x51") &&
        g.match(0xa0c1f8,"\x66\x8b\x50\x04\x8b\x44\x24\x18\x66\x89\x10") &&
        g.match(0x96c480,"\x55\x8b\xec\x83\xe4\xf0\x8b\x45\x08\xd9\xee\x83\xec\x20") &&
        g.match(0xa4fe6e,"\x8d\x4c\x24\x0c\x51\x8b\x0d") && g.get<uintptr_t>(0xa4fe75)==g.at(0x1425604) &&
        g.match(0xa4fe79,"\x8d\x54\x24\x7c\x52\x8d\x44\x24\x18\x50\xe8\x18\xfe\xff\xff") &&
        g.match(0xa4fca0,"\x53\x8b\x5c\x24\x08\x55\x56\x8b\xe9\x57\x8d\x7d\x1c\x53\x8b\xcf") &&
        g.match(0xa4fd6f,"\x8b\x44\x24\x18\x50\x8b\xcd\xe8\x65\xa6\xf1\xff\x8b\x4d\x54\x8b\x30");
    const bool north=art::currentTag.load()==art::locationTag("meanstreet_north");
    static const bool slotSupported=supported &&
        g.match(0x974870,"\x8b\x81\x28\x01\0\0\x8d\x44\xc1\x14\xc3") &&
        g.match(0x9765b9,"\x8b\x86\x28\x01\0\0\xc6\x44\xc6\x15\x01\x8b\x8e\x28\x01\0\0\xff\x44\xce\x18") &&
        g.match(0xec8776,"\x8b\x3d") && g.get<uintptr_t>(0xec8778)==g.at(0x1415a9c);
    // Observe the selected slot, never the last header seen by Serialize.
    // A cancelled conversation, a SaveEndGame request alone, and browsing
    // another save cannot award the challenge.
    auto header=[&](unsigned& index) -> const InitialSaveSlotHeader* {
        auto manager=slotSupported?g.get<Ptr>(0x1415a9c):nullptr;
        if (!manager) return nullptr;
        index=load<unsigned>(manager,0x128);
        if (index>=3) return nullptr;
        return reinterpret_cast<const InitialSaveSlotHeader*>(manager+0x14+index*8);
    };
    if (pending.slot!=~0u) {
        unsigned slot{};
        auto selected=header(slot);
        if (!selected || !offline) pending={};
        else if (pending.observe(slot,selected->num_playthroughs,selected->start_new_game,
                                 statue::saveRequests.load(),north,now)) {
            ngp_state().num_playthroughs=selected->num_playthroughs;
            trigger_ngp_from_tv(int32_t(slot));
        }
    }
    if (!offline || !supported || !north ||
        !players::manager()) {
        next=0;
        button={};
        if(statue::visible && supported && north && !offline && players::manager())
            syncStatueBody({g,g.get<Ptr>(0x14159dc),g.get<Ptr>(0x1415928),nullptr,nullptr},false);
        statue::visible=false;
        statue::hint=0;
        statue::drawnAt=0;
        return;
    }
    auto lookup=[&](const armor::Engine& engine) -> uint32_t {
        auto globals=g.get<Ptr>(0x1418260);
        if (!globals || !engine.groups || !engine.entities) return 0;
        using Get=bool(__thiscall*)(Ptr,const char*,int16_t*);
        auto get=reinterpret_cast<Get>(g.at(0xa0c1c0));
        int16_t episode=-1,outro=-1;
        if (!get(globals,"EM2_EpisodeCheck",&episode) ||
            !get(globals,"EM2_Movies_OutroMovie_Unlocked",&outro) ||
            !should_spawn_walt_statue_tv(episode,outro)) return 0;
        auto id=mech::Engine{engine}.named(ngp_tv_spec().trigger);
        return id && engine.resolve(id)?id:0;
    };
    armor::Engine engine{g,g.get<Ptr>(0x14159dc),g.get<Ptr>(0x1415928),nullptr,nullptr};
    if (now>=next) {
        next=now+500;
        bool show=lookup(engine)!=0;
        syncStatueBody(engine,show);
        if (statue::visible.exchange(show)!=show)
            log_line("NGP_TV_CHECK: story and Gus trigger available=%d",int(show));
    }
    bool close=false;
    if (statue::visible && focused && now-statue::drawnAt.load()<500) {
        auto actor=players::entity(0);
        if (actor) {
            online::Vector v{};
            reinterpret_cast<void(__cdecl*)(Ptr,online::Vector*)>(g.at(0x96c480))(actor,&v);
            close=statue::Use::inReach(v.point.x,v.point.y,v.point.z);
        }
    }
    auto bindings=close?global(0x1424360):nullptr;
    bool allowed=bindings && global(0x1424370) && load<Ptr>(bindings,0x10)==global(0x1424370) &&
        !cameras.shared && (playing ? active() : can_join()) && notifyHud(false,0,true);
    unsigned hint=0;
    bool down=false;
    if (allowed) {
        auto primary=ui::multiplayer::primary.load();
        const auto key=mapping::hostActions.useKey();
        const bool keyboard=!primary && (GetAsyncKeyState(key?key:'E')&0x8000);
        unsigned index=primary?primary-1:0;
        XINPUT_STATE state{};
        const bool connected=(!playing || index!=participant) && input.state(index,state);
        const auto& pad=state.Gamepad;
        static bool lastPad=false;
        if (connected && (pad.wButtons || abs(int(pad.sThumbLX))>9000 || abs(int(pad.sThumbLY))>9000))
            lastPad=true;
        if (!connected || keyboard || (GetAsyncKeyState('W')&0x8000) || (GetAsyncKeyState('S')&0x8000))
            lastPad=false;
        down=keyboard || (connected && (pad.wButtons&XINPUT_GAMEPAD_B));
        hint=primary || lastPad?2:!key || key=='E'?1:3;
    }
    statue::hint=hint;
    if (!button.update(allowed,down,now)) return;
    // Re-resolve at the press. No stale entity, peer packet or script text
    // can supply the sequence. ForceSequence's optional player is unset.
    auto id=lookup(engine);
    auto sequences=g.get<Ptr>(0x1425604);
    if (!id || !sequences || !load<Ptr>(sequences,0x54)) return;
    auto key=engine.intern(ngp_tv_spec().bsq_node);
    if (!key) return;
    uint32_t none=0;
    using Force=int(__thiscall*)(Ptr,const uint32_t*,const char**,const uint32_t*);
    unsigned slot{};
    auto selected=header(slot);
    if (!selected || selected->start_new_game || selected->num_playthroughs<0) {
        engine.release(key);
        return;
    }
    pending.open(slot,selected->num_playthroughs,statue::saveRequests.load(),now);
    int result=reinterpret_cast<Force>(g.at(0xa4fca0))(sequences,&id,&key,&none);
    if (result!=1) pending={};
    engine.release(key);
    log_line("NGP_TV: MSN_Gus_TVPrompt result=%d",result);
}
struct Companion {
    using Ports=online::Ports;
    using Role=online::bindings::Role;
    solo::Gesture gesture;
    solo::Restart restart;
    solo::Pulse pulse;
    bool joined{},ending{};
    uint64_t started{},map{},checkHudAt{};
    unsigned first{};
    bool view() const {return joined && pulse.direct();}
    bool busy() const {return pulse.action!=solo::None;}
    void finish() {
        Ports::apply({});
        ending=true;
        // Native Leave refuses a cutscene. Keep ownership until it is safe
        // to hand back, or until the game has already replaced our users.
        if (joined && input.active() && active()) {
            auto app=online::travelApp();
            auto pm=players::manager();
            if (!app || app[0x106c4] || !pm || !players::ready(players::read(pm)) || !leave()) return;
        }
        if (joined) {input.leave();notifyHud(false);}
        Ports::stop();
        input.primary(ui::multiplayer::primary.load());
        reset();
        joined=ending=false;pulse={};
        log_line("SOLO: returned to Mickey ai=%u",unsigned(can_join()));
    }
    bool step(bool focused) {
        namespace mp=ui::multiplayer;
        auto now=GetTickCount64();
        auto key=[&](int k){return focused && (GetAsyncKeyState(k)&0x8000);};
        XINPUT_STATE device{};
        const bool offline=!playing && !session.onlineSession() && !online::cabinet::run.active;
        bool reload=key(VK_CONTROL) && key(VK_SHIFT) && key(VK_F5);
#if defined(EM2DX_ALLY_TEST) && defined(EM2DX_NET_TEST) && defined(EM2DX_TRAVEL_TEST)
        static uint64_t qaRestart{},qaScan{};
        if(now>=qaScan) {
            qaScan=now+125;
            if(takeTestFlag(L"solo-reload.flag")) qaRestart=now+2950;
        }
        if(now<qaRestart) reload=true;
#endif
        if(restart.held || (offline && !busy() && !gesture.down && reload)) {
            auto app=online::travelApp();
            auto pm=players::manager();
            const auto& g=players::game();
            static const bool supports=online::verified() &&
                g.match(0xec9163,"\x8b\x8e\xe0\0\0\0\xe8\x12\xef\xac\xff\x8b\x08\x51\x8b\xce\xe8\x28\xea\xff\xff");
            bool ready=offline && supports && !mp::request && !busy() && focused && !key(VK_ESCAPE)
                && app && !app[0x106c4] && !app[0x209e4] && pm && players::read(pm).ai()
                && !players::read(pm).switching && !online::mickeyDriving() && notifyHud(false,0,true);
            auto room=ready?online::level():0;
            auto entry=room?online::currentState(load<Ptr>(app,0xe0)):std::string_view{};
            if(!restart.held) solo::warningAt=0;
            bool run=restart.sample(now,reload,entry.empty()?0:room);
            solo::display=restart.picture(now);
            if(run && room && !entry.empty() && solo::warningAt && now-solo::warningAt.load()<500) {
                // Steam RestartCurrentLevel (EC9140). Re-read the current
                // state each tick. No user-supplied path, save or quest edit.
                log_line("SOLO: restart current room %.*s",int(entry.size()),entry.data());
                using Transition=bool(__thiscall*)(Ptr,const char*);
                reinterpret_cast<Transition>(g.at(0xec7ba0))(app,entry.data());
            }
            if(ready && reload) return true;
        }
        if(!offline && !busy() && !gesture.down) return false;
        auto poll=Ports::physical?Ports::physical:*Ports::slot();
        bool connected=offline && focused && poll && poll(0,&device)==ERROR_SUCCESS;
        if(!connected) device={};
        auto& pad=device.Gamepad;
        bool held=key(VK_F3) || (pad.wButtons&XINPUT_GAMEPAD_LEFT_THUMB);
        int x=pad.sThumbRX,y=pad.sThumbRY;
        if(key(VK_RIGHT) || key(VK_LEFT)) x=(key(VK_RIGHT)-key(VK_LEFT))*32767;
        if(key(VK_UP) || key(VK_DOWN)) y=(key(VK_UP)-key(VK_DOWN))*32767;
#if defined(EM2DX_ALLY_TEST) && defined(EM2DX_NET_TEST) && defined(EM2DX_TRAVEL_TEST)
        static uint64_t next{},until{},walk{};
        static int direction{};
        if(offline && now>=next) {
            next=now+100;
            if(takeTestFlag(L"solo-tap.flag")) {direction=0;until=now+145;}
            for(int i=1;i<=4;++i) {
                wchar_t path[32];swprintf_s(path,L"solo-%d.flag",i);
                if(takeTestFlag(path)) {direction=i;until=now+1700;}
            }
            if(takeTestFlag(L"solo-walk.flag")) walk=now+380;
            if(takeTestFlag(L"solo-position.flag") && online::verified()) {
                net::Positions p{};
                if(online::readPositions(p)) log_line("SOLO_QA: direct=%d m=%.3f,%.3f,%.3f o=%.3f,%.3f,%.3f",
                    view(),p.player[0].x,p.player[0].y,p.player[0].z,p.player[1].x,p.player[1].y,p.player[1].z);
            }
        }
        if(now<until) {
            held=true;
            x=(direction==2)-(direction==4);y=(direction==1)-(direction==3);x*=32000;y*=32000;
        }
        if(now<walk && view()) pad={};
#endif
        if(!held && !gesture.down && !busy()) return false;
        auto app=online::travelApp();
        auto pm=players::manager();
        auto bindings=global(0x1424360);
        const bool loading=!app || app[0x106c4];
        const bool gameplay=offline && !loading && pm && !pm[0x24] && !pm[0x134] &&
            bindings && load<Ptr>(bindings,0xcc) && global(0x1424370) &&
            load<Ptr>(bindings,0x10)==global(0x1424370) && Ports::scanHook.is_installed() &&
            online::verified() && players::ready(players::read(pm));
        const bool remote=pm && !pm[0x13a];
        bool allow=(held || gesture.down) && focused && !mp::request && !key(VK_ESCAPE) &&
            ((view() && !loading) || (gameplay && !busy() && can_join())) && notifyHud(false,0,true);
        const bool wasOpen=gesture.open;
        auto action=gesture.sample(now,allow,held,x,y,remote,view());
        solo::display=gesture.picture(remote);
        if(wasOpen && !gesture.open && Ports::role==Role::Wheel) Ports::role=Role::Offline;
        if(gesture.open) {
            Ports::role=Role::Wheel;
            return true;
        }
        if(action==solo::Recall && !busy()) {
            net::Positions pos{};
            if(online::readPositions(pos) && net::distance2(pos.player[0],pos.player[1])>6.25f) {
                auto actor=players::entity(1);
                if(actor) {
                    // Leave clearance between the two character capsules.
                    online::Vector v{pos.player[0],0};
                    float dx=pos.player[1].x-v.point.x,dz=pos.player[1].z-v.point.z;
                    float length=std::sqrt(dx*dx+dz*dz);
                    if(length<.01f) {dx=1;dz=0;length=1;}
                    v.point.x+=1.55f*dx/length;v.point.z+=1.55f*dz/length;
                    v.point.y+=0.25f;
                    using Set=void(__cdecl*)(Ptr,const online::Vector*,unsigned,unsigned);
                    reinterpret_cast<Set>(players::game().at(0x96ea90))(actor,&v,1,1);
                    log_line("SOLO: recalled companion to Mickey");
                }
            }
            return true;
        }
        if(!busy()) {
            if(!action || !Ports::start(true)) return false;
            started=now;map=online::level();first=players::read(pm).mickey;
            pulse={action,now};
            log_line("SOLO: requested action=%u",unsigned(action));
            return true;
        }
        if(ending || !offline || mp::request || loading || !pm ||
            players::read(pm).mickey!=first || (joined && (!active() || !input.active())) ||
            (gameplay && online::level()!=map) ||
            (pm && (pm[0x24] || pm[0x134])) || (view() && action==solo::Switch)) {
            finish();return true;
        }
        if(!joined) {
            if(!gameplay || !focused || now-started>1800) {finish();return true;}
            if(!input.connected(1)) return true;
            if(!can_join() || !input.join(1) || !join()) {input.leave();finish();return true;}
            joined=true;pulse.began=now;
            Ports::role=view()?Role::Companion:Role::Host;
            input.primary(1);
            notifyHud(true,view()?2:1);
            reset();
            log_line("SOLO: active action=%u",unsigned(pulse.action));
        }
        if(!gameplay || !focused) {
            checkHudAt=0;
            net::Pad menu{};
            if(view() && focused) memcpy(&menu,&pad,sizeof(menu));
            Ports::apply(menu);
            if(!view()) finish();
            return true;
        }
        // Resuming recreates the HUD without the solo camera variable.
        // Poll every frame until the gameplay movie confirms solo view,
        // then back off to a periodic check.
        if(view() && now>=checkHudAt) {
            const bool synced=notifyHud(true,2,true);
            if(!synced && notifyHud(false,0,true)) notifyHud(true,2);
            checkHudAt=now+(synced?250:16);
        }
        if(pulse.done(now)) {finish();return true;}
        net::Pad p{};
        if(view()) {
            memcpy(&p,&pad,sizeof(p));
            p.buttons&=~XINPUT_GAMEPAD_LEFT_THUMB;
#if defined(EM2DX_ALLY_TEST) && defined(EM2DX_NET_TEST) && defined(EM2DX_TRAVEL_TEST)
            mapping::hostActions.merge(p,[&](int k){return now<walk?k=='W':key(k);},false,Ports::tuningPoll.exchange(false));
#else
            mapping::hostActions.merge(p,key,false,Ports::tuningPoll.exchange(false));
#endif
        } else if(pulse.driving(now)) {
            if(pulse.action==solo::Jump) p.buttons=XINPUT_GAMEPAD_A;
            if(pulse.action==solo::Spin) p.buttons=XINPUT_GAMEPAD_X;
            if(pulse.action==solo::Shock && remote) p.right=255;
        }
        Ports::apply(p);
        return true;
    }
} companion;
bool oswaldView() {return companion.view() || session.guest();}
#if defined(EM2DX_ALLY_TEST) && defined(EM2DX_NET_TEST) && defined(EM2DX_TRAVEL_TEST)
static void airlockTrial() {
    static ULONGLONG next{};
    if (GetTickCount64()<next) return;
    next=GetTickCount64()+100;
    if (GetFileAttributesW(L"airlock-observe.flag")==INVALID_FILE_ATTRIBUTES) return;
    const auto [slots,count]=online::scriptSlots();
    const char* keys[]={"FTL_MickeyTurnstile","FTL_TurnstileDoorGrabbed","FTL_TurnstileDoorClosed",
        "FTL_TurnstileDoorAirlockInProgress","FTL_TurnstileStreamRequireCheckPoint","FTL_MickeyStreamArea","FTL_OswaldStreamArea"};
    float values[]={-1,-1,-1,-1,-1,-1,-1};
    for(unsigned i=0;i<count;++i) {
        auto slot=slots+16*i;
        if (players::field<unsigned>(slot,8)!=3 || players::field<unsigned>(slot,0)!=4) continue;
        auto key=players::field<unsigned char*>(slot,4);
        if(!key) continue;
        auto size=players::field<unsigned>(key,4)&0x3fffffff;
        for(unsigned j=0;j<7;++j)
            if(size==strlen(keys[j]) && !memcmp(key+12,keys[j],size))
                values[j]=players::field<float>(slot,12);
    }
    if(values[3]>=0) log_line("AIRLOCK_QA: near=%.0f held=%.0f closed=%.0f busy=%.0f request=%.0f streams=%.0f/%.0f",
        values[0],values[1],values[2],values[3],values[4],values[5],values[6]);
}
#endif
void tick() {
    art::updateLocation();
#if defined(EM2DX_ALLY_TEST) && defined(EM2DX_NET_TEST) && defined(EM2DX_TRAVEL_TEST)
    if(!playing) allyTrial(online::travelApp());
    if(!playing) airlockTrial();
    if(!playing && takeTestFlag(L"station-probe.flag")) {
        const auto& g=players::game();
        armor::Engine engine{g,g.get<Ptr>(0x14159dc),g.get<Ptr>(0x1415928),nullptr,nullptr};
        auto actor=players::entity(0);
        auto inventory=g.get<Ptr>(0x1415ab4);
        if(actor && inventory && engine.groups && engine.entities) {
            auto position=reinterpret_cast<void(__cdecl*)(Ptr,online::Vector*)>(g.at(0x96c480));
            online::Vector p{};
            position(actor,&p);
            log_line("STATION: player %.3f %.3f %.3f hud=%u",p.point.x,p.point.y,p.point.z,unsigned(notifyHud(false,0,true)));
            unsigned index=0;
            for(auto name:{"Marker_OnlinePins","MSN_PinTraderBlind","OnlinePinsUseTrig","MSN_ArcadeMachine_Dragon","MSN_ArcadeMachine_Arena","MSN_ArcadeMachine_DocRide","MSN_ArcadeScores"}) {
                auto node=engine.first(name);
                auto id=node?node->id:mech::Engine{engine}.named(name);
                auto target=id?engine.resolve(id):nullptr;
                online::Vector v{};
                if(target) position(target,&v);
                log_line("STATION: %s id=%u %.3f %.3f %.3f",name,id,v.point.x,v.point.y,v.point.z);
                char path[48];sprintf_s(path,"station-%u.flag",index++);
                if(target && DeleteFileA(path)) {
                    v.point.z+=1.6f;v.point.y+=.5f;
                    reinterpret_cast<void(__cdecl*)(Ptr,const online::Vector*,unsigned,unsigned)>(g.at(0x96ea90))(actor,&v,1,1);
                }
            }
            if(takeTestFlag(L"station-entrance.flag")) {
                p.point={-3.65f,-3.98f,-77.3f};
                reinterpret_cast<void(__cdecl*)(Ptr,const online::Vector*,unsigned,unsigned)>(g.at(0x96ea90))(actor,&p,1,1);
            }
            if(takeTestFlag(L"station-scoredoor.flag")) {
                p.point={-567.455f,-3.24f,5.721f};
                reinterpret_cast<void(__cdecl*)(Ptr,const online::Vector*,unsigned,unsigned)>(g.at(0x96ea90))(actor,&p,1,1);
            }
            if(takeTestFlag(L"station-grant.flag")) {
                pins::Wallet w{};
                for(auto& c:w.copies) c=1;
                w.linked=1;online::trader::collection::publish(w);
            }
            for(auto& pin:pins::catalog) {
                auto key=engine.intern(pin.key);
                auto entry=reinterpret_cast<Ptr(__thiscall*)(Ptr,const char**)>(g.at(0x97fd90))(inventory,&key);
                log_line("STATION: %s entry=%p owned=%u area=%p",key,entry,entry?entry[0x10]:0,entry?load<Ptr>(entry,0x18):nullptr);
                engine.release(key);
            }
            if(takeTestFlag(L"station-radio.flag")) {
                auto id=online::kpete::audio.original<online::kpete::Post>()(L"Play_aut_pete_001",actor,nullptr,nullptr,0);
                online::kpete::playingId=id;
                log_line("STATION: KPETE posted=%u",id);
            }
            log_line("STATION: radio playing=%u",online::kpete::playingId.load());
            if(takeTestFlag(L"station-play.flag") && online::cabinet::inspect())
                arcade::menu.play=arcade::menu.nearest+1;
        }
    }
#endif
    static bool pressed,secondStart,startHeld;
    static unsigned absent;
    HWND focus=GetForegroundWindow();
    DWORD pid=0;
    if (focus) GetWindowThreadProcessId(focus,&pid);
#ifdef EM2DX_NET_TEST
    // Test a keyboard-only host even with a controller plugged in.
    // Otherwise give the guest fixture an idle pad if the slot is empty.
    // Confined to DEM2's private poll callback, never installed in release.
    using Ports=online::Ports;
    static Ports::Poll real{};
    if(!real && !Ports::physical && *Ports::slot()) {
        real=*Ports::slot();
        *Ports::slot()=static_cast<Ports::Poll>([](DWORD n,XINPUT_STATE* out) -> DWORD {
#if defined(EM2DX_ALLY_TEST) && defined(EM2DX_TRAVEL_TEST)
            static uint64_t checkPads{};
            static bool disablePads{};
            if(GetTickCount64()>=checkPads) {
                checkPads=GetTickCount64()+250;
                if(takeTestFlag(L"solo-no-pads.flag")) {disablePads=true;log_line("SOLO_QA: all physical pads disabled");}
            }
            if(disablePads && out) {*out={};return ERROR_DEVICE_NOT_CONNECTED;}
#endif
            if (out && GetEnvironmentVariableW(L"EM2DX_TEST_NO_PADS",nullptr,0)) {
                *out={};return ERROR_DEVICE_NOT_CONNECTED;
            }
            static const bool manual=twinTest() && GetEnvironmentVariableW(L"EM2DX_QA_MANUAL",nullptr,0);
            const bool manualGuest=manual && session.guest() && !n;
            auto result=twinTest() && !manualGuest?ERROR_DEVICE_NOT_CONNECTED:real(n,out);
            if (manualGuest) {
                static DWORD previous=~0u;
                if (previous!=result) {
                    log_line("TWIN: guest XInput 0 status=%lu",result);
                    previous=result;
                }
            }
            if (!n && out && result==ERROR_DEVICE_NOT_CONNECTED) {
                *out={};result=ERROR_SUCCESS;
            }
#if defined(EM2DX_ALLY_TEST) && defined(EM2DX_TRAVEL_TEST)
            if (!n && out && result==ERROR_SUCCESS) {
                static ULONGLONG check{},end{};
                auto now=GetTickCount64();
                if(now>=check) {
                    check=now+200;
                    if(takeTestFlag(L"ally-start.flag")) end=now+1400;
                }
                static ULONGLONG poll{},stop{};
                static int x,y,rx,ry,button,ms;
                if(now>=poll) {
                    poll=now+35;
                    if(takeTestFlag(L"ally-pad.flag")) if(auto f=fopen("ally-pad.txt","r")) {
                        if(fscanf(f,"%d%d%d%d%d%d",&x,&y,&rx,&ry,&button,&ms)==6)
                            stop=now+ms;
                        fclose(f);
                    }
                }
                if(now<stop) {
                    out->Gamepad.sThumbLX=SHORT(x);out->Gamepad.sThumbLY=SHORT(y);
                    out->Gamepad.sThumbRX=SHORT(rx);out->Gamepad.sThumbRY=SHORT(ry);
                    out->Gamepad.wButtons=WORD(button);
                    if(button & 0x10000) out->Gamepad.bLeftTrigger=255;
                    if(button & 0x20000) out->Gamepad.bRightTrigger=255;
                    out->dwPacketNumber=DWORD(now);
                }
                if(now<end) {
                    out->Gamepad.wButtons|=XINPUT_GAMEPAD_A;
                    out->dwPacketNumber=DWORD(now);
                }
            }
#endif
            // Optional local guest camera sweep after a host-to-guest
            // handoff. Never change the OS controller or menu inputs.
            if (!n && out && result==ERROR_SUCCESS && session.guest() && session.hz()) {
                static uint64_t until{},check{};
                auto now=GetTickCount64();
                if (now>=check) {
                    check=now+200;
                    if (takeTestFlag(L"em2dx-qa-orbit.flag")) until=now+1050;
                }
                if (now<until) {
                    out->Gamepad.sThumbRX=28000;
                    out->dwPacketNumber=DWORD(now);
                }
            }
            return result;
        });
    }
#endif
    updateMotors();
    if(!online::Ports::physical) {
        auto& device=*online::Ports::slot();
        if(device && device!=readDevice && device!=online::Ports::poll) {
            devicePoll=device;
            device=readDevice;
            stickSupport=true;
        }
    }
    namespace mp=ui::multiplayer;
    XINPUT_STATE localPad{};
    static ULONGLONG scan{};
    if (GetTickCount64()>=scan) {
        unsigned slots=0;
        for(unsigned i=0;i<XUSER_MAX_COUNT;++i) {
            // The online poll includes the peer and can redirect slot zero.
            // Device identity and menus always belong to this PC.
            auto physical=online::Ports::physical;
            if(physical ? physical(i,&localPad)==ERROR_SUCCESS : input.state(i,localPad)) {
                slots|=1u<<i;
                glyph::detected[i]=padFamily(i);
            } else glyph::detected[i]=0;
        }
        if (!(slots & (1u<<glyph::lastPad.load()))) {
            unsigned first=0;
            while (first<3 && slots && !(slots&(1u<<first))) ++first;
            glyph::lastPad=first;
        }
        mp::pads=slots;
        scan=GetTickCount64()+300;
    }
    const unsigned primary=mp::primary.load();
    const bool local=!online::Ports::physical;
    glyph::playerOne=local && primary && primary<=4 ? primary-1 : 0;
    glyph::playerTwo=local && playing && participant<4 ? participant : 0;
    if(companion.step(pid==GetCurrentProcessId())) {secondStart=false;startHeld=true;return;}
    unsigned command=mp::request.load();
    const auto target=mp::target.load();
    if (command) {
        // Title choices survive the save selector. Wait for the real HUD
        // to replace the pause movie before handing control to a player.
        if (command==mp::Leave && !playing && !session.playing()) {
            mp::request=mp::None;
            mp::state=mp::Offline;
        } else if (command==mp::Join ||
                   ((playing || session.playing() || can_join()) && notifyHud(false,0,true))) {
            command=mp::request.exchange(mp::None);
            log_line("NI_COOP: applying menu action=%u",command);
        } else command=mp::None;
    }
    const bool onlineActive=session.tick(input,pid==GetCurrentProcessId(),playing,command,target);
    if (playing && online::cabinet::run.active && online::cabinet::run.mode==arcade::Split &&
        can_join() && input.connected(participant) && notifyHud(false,0,true)) {
        auto app=online::travelApp();
        if(app && !app[0x106c4] && online::level()) {
            input.leave();
            playing=input.join(participant) && join();
            if(!playing) {input.leave();reset();mp::secondary=0;mp::state=mp::Offline;}
            notifyHud(playing);
        }
    }
    online::kpete::tick(cameras.shared || (onlineActive && session.dialogueActive()));
    session.arcadeTick(playing);
    tuning::online.store(onlineActive || session.onlineSession(),std::memory_order_relaxed);
    checkStatueStory(tuning::enabled(tuning::newGameTV) && !online::cabinet::run.active && !onlineActive && !session.onlineSession() && !command,pid==GetCurrentProcessId());
    if (onlineActive) {
        secondStart=false;startHeld=true;
        // Online port zero is always Mickey, including after a reconnect
        // that left the original local user assigned to another pad.
        input.primary(online::Ports::physical?1:0);return;
    }
    input.primary(mp::primary.load());
    bool key=pid==GetCurrentProcessId() && (GetAsyncKeyState(VK_F2)&0x8000);
    XINPUT_STATE pad{};
    bool pad1=input.state(1,pad);
    bool start=pad1 && (pad.Gamepad.wButtons&XINPUT_GAMEPAD_START);
    // Start belongs to the menu while paused. A press that resumes play
    // must not double as a drop-out on release, even on controller two.
    auto bindings=global(0x1424360);
    const bool gameplay=(start || secondStart) && pad1 && !cameras.shared &&
        mp::primary.load()!=2 && pid==GetCurrentProcessId() && bindings &&
        global(0x1424370) && load<Ptr>(bindings,0x10)==global(0x1424370);
    const bool release=secondStart && !start && gameplay && notifyHud(false,0,true);
    bool trigger=key && !pressed;
    pressed=key;
    secondStart=start && gameplay && (startHeld?secondStart:notifyHud(false,0,true));
    startHeld=start;
    if (online::cabinet::run.active && online::cabinet::run.mode==arcade::Split && playing && !input.active()) {
        // A level transition may temporarily drop the second native user.
        return;
    }
    if (!online::cabinet::run.active && (command==mp::Split || (command==mp::Leave && playing) ||
        (!command && !mp::request && (trigger || release)))) {
        const unsigned pad=command==mp::Split?mp::secondary.load()-1:playing?participant:(pad1?1:0);
        if (command==mp::Split) {
            if (playing && participant!=pad && input.connected(pad)) toggle(participant);
            if (!playing) toggle(pad);
        } else toggle(pad);
        mp::secondary=playing?participant+1:0;
        mp::state=playing?mp::Local:command==mp::Split?(input.connected(pad)?mp::Failed:mp::NeedPad):mp::Offline;
    }
    if (playing) {
        if (!input.active()) { input.leave(); playing=false; reset(); notifyHud(false); }
        else if (input.connected(participant)) absent=0;
        else if (++absent>30) { absent=0; toggle(participant); }
        if (!playing) {mp::state=mp::Offline;mp::secondary=0;}
    }
}
// Resolve on the simulation thread after any handoff. Only compare integer
// identities during this frame. Never call the manager from a physics job.
void update_motion_roles() {
    if (!motion_roles_needed()) return;
    auto pm=players::manager();
    if (pm) {
        auto s=players::read(pm);
        if (!s.switching && (s.playable() || (s.present() && s.ai()))) {
            auto m=reinterpret_cast<uintptr_t>(online::entity(0));
            auto o=reinterpret_cast<uintptr_t>(online::entity(1));
            if (m && o && m!=o) {
                set_motion_players(m,o,s.ai());
                return;
            }
        }
    }
    set_motion_players(0,0,false);
}
Ptr secondCamera();
// ED58E4 is the world update's focus query. If it returns false in
// state 3, Steam skips the simulation including every pending Lua wait.
// Only this caller needs background progress. Never grant input focus.
InlineHook updateFocus,worldClock;
// D7D260 samples QPC, clamps only simulation time using this minimum Hz,
// then updates both elapsed clocks and the script-scaled deltas together.
// Scope the cap to SceneApp's call. Leave the renderer and real timers alone.
void __cdecl updateWorldTime() {
    auto original=worldClock.original<void(__cdecl*)()>();
    const auto speed=session.guestSpeed();
    if (speed>=1.f || reinterpret_cast<uintptr_t>(_ReturnAddress())!=delta+0xed59ea)
        return original();
    const auto& g=players::game();
    auto& cap=*reinterpret_cast<unsigned*>(g.at(0x1439474));
    const auto saved=cap;
    LARGE_INTEGER now{},freq{};
    QueryPerformanceCounter(&now); QueryPerformanceFrequency(&freq);
    const auto previous=g.get<int64_t>(0x1439448);
    if (freq.QuadPart>0 && previous>0 && !g.get<uint8_t>(0x1439478))
        cap=net::GuestClock::cap(saved,speed,double(now.QuadPart-previous)/freq.QuadPart);
    original();
    cap=saved;
}
bool __fastcall focusForUpdate(void* app,void*) {
    if (reinterpret_cast<uintptr_t>(_ReturnAddress())==delta+0xed58e6 &&
        (session.playing() || twinTest()) && app==global(0x1431ef0) &&
        !load<unsigned char>(app,0x209e4)) return true;
    return updateFocus.original<bool(__thiscall*)(void*)>()(app);
}
bool __fastcall measure(void* app,void*,float* interval) {
    auto original=clockHook.original<Clock>();
    const bool native=app && app==global(0x1431ef0) && !load<unsigned char>(app,0xc4);
    // NiApplication checks this field before accepting a tick. Don't wait
    // for a graphics callback to undo the game's 30 Hz startup value.
    if(native && !native_timing_probe()) {
        const unsigned limit=frameLimit();
        const float period=limit?1.f/limit:0.f;
        auto& current=*reinterpret_cast<float*>(static_cast<unsigned char*>(app)+0x84);
        if(current!=period) current=period;
        static unsigned last=~0u;
        if(last!=limit) {
            log_line("NI_CLOCK: game limit=%u Hz (0 = unlocked)",limit);
            last=limit;
        }
    }
    const unsigned hz=native?session.hz():0;
    const unsigned pacing=native?session.pacingHz():0;
    const bool held=native && session.holdSimulation();
    static double next=0;
    using namespace std::chrono;
    const double now=pacing?duration<double>(steady_clock::now().time_since_epoch()).count():0;
    if (!pacing) next=0;
    else if (now<next) {
        if (interval) *interval=float(next-now);
        return false;
    }
    const float last=native?CoopClock::previous(app):0;
    if (!original(app,interval)) return false;
    if (pacing) {
        const double period=1.0/pacing;
        if (!next || now-next>2*period) next=now;
        next+=period;
        if (hz) CoopClock::commit(app,last,hz,false,interval);
    }
    // Poll the session on every accepted clock sample, even while the
    // caller is waiting. Steam, timeout handling and F8 remain responsive.
    tick();
    if (native) {
        refreshCameraMode();
        if (session.watchingCamera()) session.observeCamera(secondCamera(),cameras.shared);
    }
    if (native && (held || session.holdSimulation())) {
        next=0;
        if (!CoopClock::commit(app,last,session.hz(),session.holdSimulation(),interval))
            return false;
    }
    ++probeFrames;
    update_motion_roles();
    return true;
}
Ptr playerCamera(unsigned which) {
    using Component=Ptr(__thiscall*)(void*,int);
    auto cm=global(0x1427394);
    auto cc=cm?reinterpret_cast<Component>(delta+0xaff430)(cm,which):nullptr;
    return cc?load<Ptr>(cc,0x4c):nullptr;
}
Ptr secondCamera() { return playerCamera(1); }
// NiBillboardNode runs during UpdateDownwardPass as well as visibility.
// The renderer's cached camera can still be the previous pane at that point.
using Rotate=void(__thiscall*)(Ptr,const void*);
void __fastcall billboard(Ptr node,void*,const void* data) {
    auto original=billboardHook.original<Rotate>();
    if (!cameras.overrideView(playing,oswaldView()) || !data || !node || !active()) return original(node,data);
    auto app=global(0x1431ef0);
    if (!app || !load<Ptr>(app,4) || load<Ptr>(node,0x24)!=load<Ptr>(app,4))
        return original(node,data);
    auto view=load<Ptr>(app,0x20950);
    if (!view || load<unsigned>(view)!=delta+0x12fd4f8) return original(node,data);
    auto camera=(oswaldView() || nextView)?secondCamera():load<Ptr>(view,0x30);
    if (!camera) return original(node,data);
    // Preserve NiRendererCameraData's frustum and viewport. NiCamera's
    // basis is stored as matrix columns (-right, up, forward).
    float eye[23];
    memcpy(eye,data,sizeof eye);
    memcpy(eye,camera+0xa0,12);
    for (unsigned i=0;i<3;++i) {
        eye[3+i]= load<float>(camera,0x84+12*i);
        eye[6+i]= load<float>(camera,0x80+12*i);
        eye[9+i]=-load<float>(camera,0x7c+12*i);
    }
    original(node,eye);
}
// The camera in SceneApp + 0xc is the one passed to slot zero at ED5C34.
// Never widen a menu, reflection, cutscene or an unrelated effect camera.
unsigned fullLens(Ptr camera) {
    const auto extra=fullAngle();
    if (!extra || scriptLens || !camera) return 0;
    if (oswaldView()) return camera==secondCamera()?extra:0;
    auto app=global(0x1431ef0);
    return app && camera==load<Ptr>(app,0xc)?extra:0;
}
unsigned splitAngle(unsigned pane) {
    return !fov::available?0:fov::extra(pane?fov::SplitP2:fov::SplitP1);
}
struct Lens {
    Ptr camera;
    float saved[7];
    static inline thread_local Ptr projected{};
    Ptr previous{};
    bool changed=false;
    Lens(Ptr p,bool split,unsigned extra):camera(p) {
        if (!p || p==projected || (!split && !extra) || p[0x11c]) return;
        float f[7];
        memcpy(saved,p+0x104,sizeof saved);
        memcpy(f,saved,sizeof f);
        if (!fov::project(f,split,settings().split_screen==SplitScreenMode::Horizontal,extra)) return;
        using Frustum=void(__thiscall*)(Ptr,void*);
        reinterpret_cast<Frustum>(delta+0x4ad690)(p,f);
        previous=projected;
        projected=p;
        changed=true;
    }
    ~Lens() {
        if (!changed) return;
        projected=previous;
        memcpy(camera+0x104,saved,sizeof saved);
    }
};
// Cursor3DComponent supplies normalized full-pane coordinates through the
// native window conversion. Its ray must see the same frustum as the pane.
using Ray=bool(__thiscall*)(Ptr,int,int,Ptr,Ptr,Ptr);
bool __fastcall ray(Ptr camera,void*,int x,int y,Ptr origin,Ptr direction,Ptr target) {
    auto original=rayHook.original<Ray>();
    if (!cameras.shared && camera && reinterpret_cast<uintptr_t>(_ReturnAddress())==delta+0xf09985) {
        if (playing && active()) {
            Lens lens(camera,true,splitAngle(camera==secondCamera()));
            return original(camera,x,y,origin,direction,target);
        }
        Lens lens(camera,false,fullLens(camera));
        if (!session.hz() || !active()) return original(camera,x,y,origin,direction,target);
        // Only Cursor3D's gameplay ray. Keep camera motion, target selection
        // and the actual collision query local to each running game.
        if (!original(camera,x,y,origin,direction,target)) return false;
        if (origin && direction && !target) {
            Ptr a=playerCamera(0), b=playerCamera(1);
            if (a && b && a!=b && (camera==a || camera==b)) {
                auto eye=load<net::Point>(origin),dir=load<net::Point>(direction);
                if (session.cursor(unsigned(camera==b),eye,dir)) {
                    memcpy(origin,&eye,sizeof eye);
                    memcpy(direction,&dir,sizeof dir);
                }
            }
        }
        return true;
    }
    return original(camera,x,y,origin,direction,target);
}
using Cull=void(__thiscall*)(Ptr,unsigned,Ptr);
void __fastcall cull(Ptr self,void*,unsigned slot,Ptr camera) {
    auto original=prepareHook.original<Cull>();
    if ((playing || oswaldView() || fullAngle()) && !slot && camera &&
        reinterpret_cast<uintptr_t>(_ReturnAddress())==delta+0xed5c42) {
        refreshCameraMode();
        if (cameras.shared) return original(self,slot,camera);
        if (!playing && !oswaldView()) {
            Lens lens(camera,false,fullLens(camera));
            return original(self,slot,camera);
        }
        auto other=active()?secondCamera():nullptr;
        if (other && other!=camera) {
            const bool guest=oswaldView();
            Lens lens(guest || nextView?other:camera,!guest,guest?fullLens(other):splitAngle(nextView));
            return original(self,slot,lens.camera);
        }
    }
    original(self,slot,camera);
}
// NiRenderFrame keeps a separate screen-space step. A non-null PreHUD
// pointer alone doesn't mean the step is attached or enabled, e.g. during
// loading. Defer only if the next active step starts with this exact click.
bool scheduledPreHud(Ptr app,Ptr world,Ptr hud) {
    auto frame=load<Ptr>(app,0x10);
    if (!frame || load<uintptr_t>(frame)!=delta+0x12dd380) return false;
    auto entry=load<Ptr>(frame,0xc);
    auto remaining=load<unsigned>(frame,0x14);
    bool seenWorld=false;
    for (; entry && remaining; entry=load<Ptr>(entry),--remaining) {
        auto step=load<Ptr>(entry,8);
        if (!seenWorld) { seenWorld=step==world; continue; }
        if (!step || !step[0x20]) continue;
        if (load<uintptr_t>(step)!=delta+0x12dd34c) return false;
        auto first=load<Ptr>(step,0x34);
        return first && load<Ptr>(first,8)==hud;
    }
    return false;
}
void completePane(Ptr renderer,Ptr first,Ptr second,unsigned current,bool horizontal,bool afterHudClick) {
    const auto dev=load<IDirect3DDevice9*>(renderer,0x238);
    const bool copied=panes.collect(dev,current,horizontal);
    static unsigned frames,deferred;
    if (++frames<=6 || frames%180==0 || (afterHudClick && ++deferred<=4))
        log_line("COOP_VIEW: view=%u copies=%u ok=%d retained=%u first=%g,%g,%g second=%g,%g,%g deferred=%d",
            current,panes.validViews,copied,scene::VisibilityProbe::retained(),load<float>(first,0xa0),load<float>(first,0xa4),load<float>(first,0xa8),
            load<float>(second,0xa0),load<float>(second,0xa4),load<float>(second,0xa8),afterHudClick);
    nextView=copied?current^1:0;
}
// The PC accumulates world prompts during culling but draws them only
// after FXAA, in PreHUDRenderClick. This is still before Scaleform. Store
// the pane with its prompts so both eyes retain them on alternating frames.
using PreHud=void(__thiscall*)(Ptr,unsigned,unsigned);
void __fastcall preHud(Ptr click,void*,unsigned frame,unsigned pass) {
    auto original=preHudHook.original<PreHud>();
    auto app=global(0x1431ef0);
    if (cameras.shared || pass || !app || click!=load<Ptr>(app,0x20968))
        return original(click,frame,pass);
    if (!playing) {
        auto cam=fullAngle()?(oswaldView()?secondCamera():load<Ptr>(app,0xc)):nullptr;
        Lens lens(cam,false,fullLens(cam));
        return original(click,frame,pass);
    }
    missedPreHud=false;
    const auto pane=pending;
    pending={};
    if (!pane.waiting || frame!=pane.frame || !active()) return original(click,frame,pass);
    const auto renderer=global(0x13f8598);
    auto view=load<Ptr>(app,0x20950);
    if (!renderer || !view || load<uintptr_t>(view)!=delta+0x12fd4f8)
        return original(click,frame,pass);
    auto first=load<Ptr>(view,0x30);
    auto second=secondCamera();
    if (!first || !second || first==second) return original(click,frame,pass);
    {
        Lens lens(pane.index?second:first,true,splitAngle(pane.index));
        *reinterpret_cast<Ptr*>(view+0x30)=lens.camera;
        splitPass=true;
        original(click,frame,pass);
        splitPass=false;
        *reinterpret_cast<Ptr*>(view+0x30)=first;
    }
    completePane(renderer,first,second,pane.index,pane.horizontal,true);
}
void __fastcall render(Ptr step,void*,unsigned arg) {
    auto original=stepHook.original<Step>();
    auto app=global(0x1431ef0);
    if (!app || arg || load<Ptr>(app,0x20a08)!=step) return original(step,arg);
    if (!playing && !oswaldView()) {
        if (!fullAngle()) return original(step,arg);
        refreshCameraMode();
        auto view=load<Ptr>(app,0x20950);
        auto camera=view && load<uintptr_t>(view)==delta+0x12fd4f8?load<Ptr>(view,0x30):nullptr;
        Lens lens(camera,false,fullLens(camera));
        return original(step,arg);
    }
    if (!active()) return original(step,arg);
    refreshCameraMode();
    if (cameras.shared) return original(step,arg);
    // A menu or loading transition can remove the entire screen-space
    // step. Never collect stale content, and resume immediate copies until
    // the click is actually observed again.
    if (pending.waiting) { pending={}; missedPreHud=true; }
    auto view=load<Ptr>(app,0x20950);
    auto renderer=global(0x13f8598);
    if (!view || !renderer || load<unsigned>(view)!=delta+0x12fd4f8)
        return original(step,arg);
    auto first=load<Ptr>(view,0x30);
    auto second=secondCamera();
    const bool horizontal=settings().split_screen==SplitScreenMode::Horizontal;
    const unsigned current=nextView;
    if (!first || !second || first==second) return original(step,arg);
    if (oswaldView()) {
#ifdef EM2DX_NET_TEST
        static uint64_t report{};
        if (twinTest() && GetEnvironmentVariableW(L"EM2DX_QA_WAN",nullptr,0))
            log_line("EYE: %.5f %.5f %.5f %.5f %.5f %.5f",
                load<float>(second,0xa0),load<float>(second,0xa4),load<float>(second,0xa8),
                load<float>(second,0x7c),load<float>(second,0x88),load<float>(second,0x94));
        if (GetTickCount64()>=report) {
            report=GetTickCount64()+1500;
            log_line("ONLINE: fixture camera %g,%g,%g",load<float>(second,0xa0),load<float>(second,0xa4),load<float>(second,0xa8));
        }
#endif
        Lens lens(second,false,fullLens(second));
        *reinterpret_cast<Ptr*>(view+0x30)=second;
        *reinterpret_cast<unsigned*>(view+0x1c)=~0u;
        original(step,arg);
        *reinterpret_cast<Ptr*>(view+0x30)=first;
        *reinterpret_cast<unsigned*>(view+0x1c)=~0u;
        auto process=load<Ptr>(view,0x2c);
        if (process && load<Ptr>(process,0xc)==second) *reinterpret_cast<Ptr*>(process+0xc)=first;
        return;
    }
    auto dev=load<IDirect3DDevice9*>(renderer,0x238);
    if (!scene::VisibilityProbe::splitViews(dev)) {
        static bool reported=false;
        if (!reported) log_line("COOP: shared occlusion history could not be isolated");
        reported=true;
    }
    {
        // NiViewRenderClick normally clears only depth and stencil (6).
        // A hole in the color pass must never expose the other pane.
        // Add CLEAR_BACKBUFFER to the one-shot mask on this click only.
        auto click=load<Ptr>(app,0x20954);
        if (click && load<uintptr_t>(click)==delta+0x12fd830)
            *reinterpret_cast<unsigned*>(click+0x3c)|=1u;
        Lens lens(current?second:first,true,splitAngle(current));
        *reinterpret_cast<Ptr*>(view+0x30)=lens.camera;
        *reinterpret_cast<unsigned*>(view+0x1c)=~0u;
        fluidPane=current+1;
        splitPass=true;
        original(step,arg);
        splitPass=false;
        *reinterpret_cast<Ptr*>(view+0x30)=first;
        *reinterpret_cast<unsigned*>(view+0x1c)=~0u;
        auto process=load<Ptr>(view,0x2c);
        if (process && load<Ptr>(process,0xc)==second) *reinterpret_cast<Ptr*>(process+0xc)=first;
    }
    // Match NiClickRenderStep::PerformRendering (DADD00) and the exact
    // BaseRenderAccumulator::FinishDeferredAccumulating test (1143B70).
    auto hud=load<Ptr>(app,0x20968);
    if (!missedPreHud && hud && load<uintptr_t>(hud)==delta+0x13998b4 &&
        (hud[0xc]&1) && !load<Ptr>(hud,0x10) && !load<Ptr>(hud,0x28)) {
        auto accumulator=load<Ptr>(hud,0x58);
        if (accumulator && load<uintptr_t>(load<Ptr>(accumulator),0x64)==delta+0x1143b70 &&
            load<int>(accumulator,0x32c)>0 && scheduledPreHud(app,step,hud)) {
            pending={load<unsigned>(renderer,0x118),current,horizontal,true};
            return;
        }
    }
    completePane(renderer,first,second,current,horizontal,false);
}
}

bool online::storyCamera() {
    auto state=storyStateSupported?global(0x1415aac):nullptr;
    using StateId=unsigned(__thiscall*)(Ptr);
    return state && load<Ptr>(state,0xc) && reinterpret_cast<StateId>(delta+0x97c560)(state)==3;
}

bool online::arenaGameplay() {
    if (!storyStateSupported || !session.playing() || cameras.shared) return false;
    auto state=global(0x1415aac),movie=global(0x142471c),app=online::travelApp();
    using StateId=unsigned(__thiscall*)(Ptr);
    using MovieActive=bool(__thiscall*)(Ptr);
    return app && !app[0x106c4] && !app[0x209e4] && state && load<Ptr>(state,0xc) &&
        reinterpret_cast<StateId>(delta+0x97c560)(state)!=3 &&
        !(movie && load<Ptr>(movie,0x60) && reinterpret_cast<MovieActive>(delta+0xa22850)(movie)) &&
        notifyHud(false,0,true);
}

void beforeDeviceReset(IDirect3DDevice9* dev) {
    if (panes.owner==dev) reset();
}

bool install() {
    HMODULE game=GetModuleHandleW(nullptr);
    delta=reinterpret_cast<uintptr_t>(game)-addrs::kImageBase;
    auto at=[](uintptr_t va){return reinterpret_cast<void*>(delta+va);};
    if (memcmp(at(0xce71d0),"\x8b\x44\x24\x04\x83\xec\x18\x53\x33\xdb\x56",11) ||
        memcmp(at(0xaff430),"\x8b\x44\x24\x04\x8b\x44\x81\x04",8) ||
        memcmp(at(0xdadc20),"\x56\x8b\xf1\x8b\x06\x8b\x50\x2c\xff\xd2",10) ||
        memcmp(at(0x4ad690),"\x8b\x54\x24\x04\xd9\x42\x10",7) ||
        memcmp(at(0x4a0b60),"\x8b\x44\x24\x04\x8b\x4c\x81\x0c",8) ||
        memcmp(at(0xed5c3d),"\xe8\x1e\xaf\x5c\xff",5) ||
        memcmp(at(0x1145d60),"\x8b\x41\x58\x85\xc0\x74\x1f\x80\x7c\x24\x08\x00",12) ||
        memcmp(at(0x1143b70),"\x56\x8b\xf1\x83\xbe\x2c\x03\x00\x00\x00",10) ||
        load<uintptr_t>(at(0x13998d4))!=delta+0x1145d60 ||
        memcmp(at(0x4ca640),"\x81\xec\x1c\x01\x00\x00\x55\x8b\xe9",9) ||
        memcmp(at(0x4aed80),"\x56\x8b\xf1\x8b\x0d",5) ||
        load<uintptr_t>(at(0x4aed85))!=delta+0x13f8598 ||
        memcmp(at(0xf09980),"\xe8\xfb\x53\x5a\xff",5) ||
        !players::game().base || !input.install(game)) return false;
#if defined(EM2DX_NET_TEST) && defined(EM2DX_TRAVEL_TEST)
    if (!isolateTravelSaves()) return false;
    log_line("TRAVEL_TEST: local saves isolated");
#endif
    storyStateSupported=!memcmp(at(0x97c560),"\x8b\x41\x0c\x8b\x50\x14\x83\xc1\x0c\xff\xe2",11) &&
        !memcmp(at(0x97db8a),"\xff\xd0\x83\xf8\x03\x0f\x94\xc1",8);
    const auto& g=players::game();
    sideSupported=g.base &&
        g.match(0x97845b,"\xa1") && g.get<uintptr_t>(0x97845c)==g.at(0x1415aa8) &&
        g.match(0x978460,"\x80\x78\x24\x00\x75\x0d\x80\xb8\x34\x01\x00\x00\x00\x75\x04");
    if (mapping::install(delta) && Mouse::install() && installHudCursor() &&
        installPromptGlyph([](){return (playing || session.playing()) && active();}) &&
        preHudHook.install(at(0x1145d60),preHud,5) && rayHook.install(at(0x4aed80),ray,9) &&
        billboardHook.install(at(0x4ca640),billboard,6) &&
        prepareHook.install(at(0x4a0b60),cull,8) && stepHook.install(at(0xdadc20),render,5) &&
        clockHook.install(at(0xce71d0),measure,7)) {
        log_line("ONLINE: camera-relative movement supported=%u",unsigned(online::walking::install()));
        log_line("ONLINE: gameplay and menu input routing supported=%u",unsigned(online::Ports::installScan()));
        log_line("COOP: keyboard tuning supported=%u",unsigned(online::Ports::installTuning()));
        log_line("ONLINE: host boss rolls supported=%u",unsigned(installBossRolls()));
        log_line("ONLINE: script bridge supported=%u",unsigned(online::scripts::install()));
        log_line("ONLINE: race launch detection supported=%u",unsigned(online::racing::install()));
        bool travel=online::racing::installTransition();
        log_line("ONLINE: race transition detection supported=%u",unsigned(travel));
        log_line("KPETE: radio support=%u",unsigned(online::kpete::install()));
        log_line("PINS: native inventory support=%u",unsigned(online::trader::install()));
        log_line("ARCADE: replay support=%u",unsigned(online::cabinet::install(travel)));
        log_line("ONLINE: derby targets supported=%u",unsigned(online::derby::install()));
        log_line("ONLINE: castle turnstile supported=%u",unsigned(online::castle::install()));
        log_line("ONLINE: native scene clock supported=%u",unsigned(online::scene::install()));
        const bool background=g.match(0xcea900,"\x8a\x81\x8d\x00\x00\x00\xc3") &&
            g.match(0xed58e0,"\x8b\x50\x64\x57\xff\xd2\x84\xc0\x75\x1d") &&
            g.match(0xed58fe,"\x83\xf8\x03\x0f\x84\x20\x07\x00\x00") &&
            updateFocus.install(at(0xcea900),focusForUpdate,6);
        log_line("ONLINE: background scene update supported=%u",unsigned(background));
        const bool timeSync=g.match(0xed59e5,"\xe8\x76\x78\xea\xff") &&
            g.match(0xd7d260,"\x83\xec\x20\x53\x55\x8b\x2d") &&
            g.get<uintptr_t>(0xd7d267)==g.at(0x1439448) &&
            g.get<uintptr_t>(0xd7d2be)==g.at(0x1439478) &&
            g.get<uintptr_t>(0xd7d2c3)==g.at(0x1439474) &&
            worldClock.install(at(0xd7d260),updateWorldTime,5);
        log_line("ONLINE: independent guest clock supported=%u",unsigned(timeSync));
        if (!installMovies()) log_line("ONLINE: movie support unavailable on this build");
        fov::available=storyStateSupported && sideSupported &&
            g.match(0xed5c34,"\x8b\x4e\x0c\x51\x8b\x4e\x04\x6a\x00") &&
            g.match(0x4aee91,"\xe8\x6a\xed\xff\xff") &&
            g.match(0xa20290,"\x32\xc0\x33\xd2\x83\xc1\x0c\x83\x7c\x24\x04\x06") &&
            g.match(0xa22850,"\x8b\x41\x60\x8b\x88\xd0\x00\x00\x00");
        log_line("NI_FOV: gameplay cameras supported=%u",unsigned(fov::available.load()));
        ui::multiplayer::available=true;
        return true;
    }
    billboardHook.uninstall(); rayHook.uninstall();preHudHook.uninstall();uninstallPromptGlyph();uninstallHudCursor();
    mapping::hook.uninstall(); Mouse::uninstall();prepareHook.uninstall();stepHook.uninstall();input.uninstall();
    return false;
}
}
