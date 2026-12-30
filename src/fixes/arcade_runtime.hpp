#pragma once
#include "../core/twin_test.hpp"
#include "arcade_scores.hpp"
#include "arcade_loading.hpp"
#include "online_race.hpp"
#include "online_dialog.hpp"

namespace em2dx::coop::online::cabinet {
namespace ac=em2dx::arcade;
using ac::menu;
inline ac::Run run;
inline ac::Pair pair;
inline InlineHook checkpointHook,scriptSaveHook,globalHook,reloadHook;
inline bool supported{},holding{};
// A visiting player keeps their own in-memory checkpoint. Use the same
// save guards as a cabinet replay until the local campaign is restored.
inline bool visiting{};
inline uint64_t retryAt{},refreshAt{},pendingAt{};
inline unsigned pending{};
inline uint64_t returnAt{},insideAt{};
inline bool enteredArcade{},reenter{};
inline ac::TurretStart turretStart;

using Script=int(__cdecl*)(void*);
using Reload=bool(__thiscall*)(Object);
using Checkpoint=bool(__thiscall*)(Object,const char*,const char*,const char*,unsigned);
inline bool __fastcall save(Object self,void*,const char* callback,const char* first,const char* second,unsigned flags) {
    if(!run.active && !visiting) return checkpointHook.original<Checkpoint>()(self,callback,first,second,flags);
    // The callee owns all three by-value NiFixedStrings even on failure.
    auto drop=reinterpret_cast<void(__cdecl*)(const char**)>(players::game().at(0x401050));
    if(callback) drop(&callback);
    if(first) drop(&first);
    if(second) drop(&second);
    return false;
}
inline int __cdecl saveGame(void* vm) {
    return run.active || visiting?0:scriptSaveHook.original<Script>()(vm);
}
inline bool __fastcall reload(Object app,void*) {
    const bool starting=run.active && !run.returning;
    if(starting) {
        ac::loadingUntil=GetTickCount64()+24000;
        run.returning=true;
        returnAt=insideAt=0;
        enteredArcade=reenter=false;
        holding=false;
    }
    bool ok=reloadHook.original<Reload>()(app);
    if(!ok && starting) {run.returning=false;ac::loadingUntil=0;}
    if(ok && run.active) {
        run.returning=true;
        run.invalid=true;
        holding=false;
    }
    return ok;
}
inline bool checkpoint(Object app) {
    auto mgr=players::game().get<Object>(0x1415a9c);
    return app && !app[0x209e4] && mgr && field<unsigned>(mgr,0x1c)==6 &&
        mgr[0x2c] && field<Object>(mgr,0x24);
}

// Intercept the scripts' proposed story exit. The rematch must restore
// inventory and story from memory even when the original ending fires.
inline bool transition(void* vm) {
    using namespace ui::quake;
    if(!run.active || run.returning) return false;
    __try {
        auto args=pointer(vm,0x28);
        if(!args || word(vm,0x24)!=uintptr_t(args)+8 ||
           !literal(args,0,"MeanStreet_North.Visit_2")) return false;
        auto frame=racing::framesFor(vm);
        unsigned pc{};
        auto k=frame?racing::caller(frame,pc,0x102):nullptr;
        if(k && pc==6 && literal(k,0,"TransitionToLevel")) {
            k=racing::caller(frame-16,pc,0x60100);
            if(run.game==1 && k &&
               ((pc==193 && literal(k,95,"LoadLevel") && literal(k,101,"MeanStreet_North.Visit_2")) ||
                (pc==103 && literal(k,61,"LoadLevel") && literal(k,67,"MeanStreet_North.Visit_2"))))
                run.won=true;
        }
        if(!run.won) run.invalid=true;
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) {run.invalid=true;return true;}
}
inline int __cdecl getGlobal(void* vm) {
    using namespace ui::quake;
#if defined(EM2DX_TRAVEL_TEST) && defined(EM2DX_NET_TEST)
    // Observe ordinary script reads, never call the VM or change its stack.
    char identifier[97]{};
    __try {
        auto args=pointer(vm,0x28);
        if (args && word(vm,0x24)==uintptr_t(args)+8 && (word(args)&15)==4) {
            auto key=pointer(args,4);
            auto size=key?word(key,4)&0x3fffffff:0;
            if (size && size<sizeof(identifier)) {
                memcpy(identifier,key+12,size);
                if(strspn(identifier,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_")!=size) identifier[0]=0;
            }
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {identifier[0]=0;}
#endif
    // 90C85D pops the name. The numeric result replaces that slot.
    bool fromArcade=false;
    if(run.active && !run.returning && vm) {
        __try {
            auto args=pointer(vm,0x28);
            fromArcade=args && word(vm,0x24)==uintptr_t(args)+8 && literal(args,0,"MSN_Arcade_FromArcade");
        } __except(EXCEPTION_EXECUTE_HANDLER) {fromArcade=false;}
    }
    int count=globalHook.original<Script>()(vm);
#if defined(EM2DX_TRAVEL_TEST) && defined(EM2DX_NET_TEST)
    if (*identifier && count==1) {
        __try {
            auto top=pointer(vm,0x24);
            if(top && top==pointer(vm,0x28)+8 && word(top,-8)==3) {
                float value;
                memcpy(&value,top-4,sizeof(value));
                log_line("TWIN_GLOBAL: %s=%g",identifier,value);
            }
        } __except(EXCEPTION_EXECUTE_HANDLER) {}
    }
#endif
    if(!fromArcade || count!=1) return count;
    __try {
        auto args=pointer(vm,0x28),top=pointer(vm,0x24);
        if(!args || top!=args+8 || word(top,-8)!=3) return count;
        auto frame=racing::framesFor(vm);
        unsigned pc{};
        auto k=frame?racing::caller(frame,pc,0x40200,1):nullptr;
        float flag=run.game==1?2.f:1.f;
        if(k && run.game==0 && pc==3 && literal(k,3,"MSN_Arcade_FromArcade") &&
           literal(k,5,"StartFadeOut") && literal(k,12,"ClearOverridesAndLoadLevel")) run.won=true;
        // Mech_Stream accidentally gated the entire second arena on story mode.
        if(k && run.game==1 && pc==78 && literal(k,38,"LightBeam") &&
           literal(k,60,"MSN_Arcade_FromArcade")) flag=0;
        // Only the second branch in SpiderBossEndStage2 may finish a run.
        if(k && run.game==2 && pc==61 && literal(k,7,"MSN_Arcade_FromArcade") &&
           literal(k,27,"StartFadeOut") && literal(k,37,"MST_NewRide_LoadNextLevel")) {
            run.won=true;
            flag=2; // skip the story projector
        }
        memcpy(const_cast<uint8_t*>(top)-4,&flag,4);
    } __except(EXCEPTION_EXECUTE_HANDLER) {run.invalid=true;}
    return count;
}
// ScriptedElectricStream assumes the actor always has the named weapon.
// A missing actor component or missing ElectricStream must finish the task
// before accessing the weapon's target vector (Steam F96501).
inline InlineHook componentHook,weaponHook;
inline uintptr_t componentResume{},weaponResume{},done{};
__declspec(naked) inline void checkComponent() {
    __asm {
        test esi,esi
        jz missing
        jmp dword ptr [componentResume]
    missing:
        jmp dword ptr [done]
    }
}
__declspec(naked) inline void checkWeapon() {
    __asm {
        test edi,edi
        jz missing
        jmp dword ptr [weaponResume]
    missing:
        jmp dword ptr [done]
    }
}
// Steam registers this one function-local string at F8C019. Its CRT
// callback runs after game teardown and the crash dump shows the last
// reference count at [string-8] already unmapped. Keep the ordinary
// assignments and releases during play. At process exit let the OS reclaim
// the final cached value. No other destructor or string release is changed.
inline InlineHook exitStringHook;
inline void __cdecl leaveExitString() {}
inline void installFightHooks() {
    const auto& g=players::game();
    auto at=[&](unsigned va){return reinterpret_cast<void*>(g.at(va));};
    const bool exitString=g.match(0xf8c019,"\x68") && g.get<uintptr_t>(0xf8c01a)==g.at(0x11be420) &&
        g.match(0xf8c01e,"\xe8\xef\x72\x95\xff\x83\xc4\x04") &&
        g.match(0x11be420,"\xb9") && g.get<uintptr_t>(0x11be421)==g.at(0x143c040) &&
        g.match(0x11be425,"\xe9\x16\x6e\x2c\xff") && g.get<uintptr_t>(0xf8c080)==g.at(0x143c040) &&
        exitStringHook.install(at(0x11be420),leaveExitString,5);
    log_line("ARCADE: shutdown string guard=%d",int(exitString));
    done=g.at(0xf966a9);
    bool stream=g.match(0xf9640c,"\x68") && g.get<uintptr_t>(0xf9640d)==g.at(0x12fe4f4) &&
        g.match(0x12fe4f4,"ElectricStream") &&
        g.match(0xf96478,"\x8b\x45\x34\x83\xf8\x04") &&
        g.match(0xf96501,"\x89\x97\xc0\x00\x00\x00") &&
        g.match(0xf966a9,"\x5f\x5e\x5d\xb8\x02\x00\x00\x00\x5b\x83\xc4\x1c\xc2\x04\x00") &&
        componentHook.install(at(0xf9640c),checkComponent,5) &&
        weaponHook.install(at(0xf96478),checkWeapon,6);
    componentResume=reinterpret_cast<uintptr_t>(componentHook.trampoline());
    weaponResume=reinterpret_cast<uintptr_t>(weaponHook.trampoline());
    log_line("ARCADE: electric stream guard=%d",int(stream));
}
inline bool install(bool travel) {
    const auto& g=players::game();
    if(!g.match(0x956983,"\x6a\x0b\xe8\x06\x75\xfb\xff") ||
       g.get<uintptr_t>(0x956994)!=g.at(0x1285790) || !g.match(0x1285790,"OnUse\0") ||
       g.get<uintptr_t>(0x1284b64)!=g.at(0x95c920) ||
       !g.match(0x9689a0,"\x83\xec\x08\x53\x55\x56\x8b\xf1\x57") ||
       !g.match(0xf81fa0,"\x56\x57\x8b\xf9\x33\xf6\x39\x77\x08") ||
       !g.match(0xf7ed70,"\x56\x57\x8b\x7c\x24\x0c\x8b\x47\x04") ||
       !g.match(0xf7ef80,"\x53\x33\xdb\x38\x99\xa6\x00\x00\x00") ||
       !g.match(0xf7ef8f,"\x38\x99\x9c\x00\x00\x00\x74\x41")) return false;
    if(!travel || !verified() || !mech::verified(g) || !g.match(0x97fea0,"\x8b\x44\x24\x04\x53\x56\x50\x32\xdb\xe8") ||
       !g.match(0xa0c0e0,"\x8b\x44\x24\x08\x83\xec\x10\x33\xd2") ||
       !g.match(0xa0c1f8,"\x66\x8b\x50\x04") ||
       !g.match(0x100abd4,"\x8b\x11\x8b\x82\x60\x01\x00\x00\xff\xd0\x84\xc0") ||
       !g.match(0xecdbe0,"\x53\x55\x56\x8b\xf1\x8d\xae\x90\x06\x00\x00") ||
       !g.match(0xed1640,"\x83\xec\x78\x8b\x44\x24\x7c") ||
       !g.match(0xec8820,"\x53\x56\x57\x8b\xf9\x80\xbf\xe4\x09\x02\x00\x00") ||
       !g.match(0xa0c4a0,"\x83\xec\x64\x8b\x44\x24\x68")) return false;
    auto at=[&](uintptr_t va){return reinterpret_cast<void*>(g.at(va));};
    if(!checkpointHook.install(at(0xecdbe0),save,5) ||
       !scriptSaveHook.install(at(0xed1640),saveGame,7) ||
       !reloadHook.install(at(0xec8820),reload,5) ||
       !globalHook.install(at(0xa0c4a0),getGlobal,7)) return false;
    installFightHooks();
    if(!componentResume || !weaponResume) return false;
    racing::arcadeTransition=transition;
    supported=true;
    return true;
}
inline bool inspect(bool guest=false,unsigned requested=3) {
    const auto& g=players::game();
    armor::Engine engine{g,g.get<Object>(0x14159dc),g.get<Object>(0x1415928),nullptr,nullptr};
    auto inventory=g.get<Object>(0x1415ab4),actor=players::entity(0);
    if(!inventory || !engine.groups || !engine.entities || !actor) return false;
    auto position=reinterpret_cast<void(__cdecl*)(Object,Vector*)>(g.at(0x96c480));
    Vector mickey{};
    position(actor,&mickey);
    unsigned nearest=3;
    float best=0;
    for(unsigned i=0;i<3;++i) {
        if(requested<3 && i!=requested) continue;
        auto node=engine.first(ac::games[i].model);
        auto id=node?node->id:mech::Engine{engine}.named(ac::games[i].model);
        auto cabinet=id?engine.resolve(id):nullptr;
        if(!cabinet) continue;
        using IsHidden=bool(__thiscall*)(Object);
        if(requested<3 && field<IsHidden>(field<Object>(cabinet,0),0x160)(cabinet)) continue;
        Vector v{};
        position(cabinet,&v);
        float d=net::distance2(mickey.point,v.point);
        if(nearest==3 || d<best) {nearest=i;best=d;}
    }
    if(nearest==3 || !(best<=(guest?15.f*15.f:2.5f*2.5f))) return false;
    menu.nearest=nearest;
    menu.unlocked=ac::unlocked([&](const char* pin){
        auto name=engine.intern(pin);
        if(!name) return false;
        auto has=reinterpret_cast<bool(__thiscall*)(Object,const char**)>(g.at(0x97fea0))(inventory,&name);
        engine.release(name);
        return has;
    });
    return true;
}
// Change pre-existing short globals only after all lookups succeed. This
// is the same node and field read by 0xA0C1C0. Checkpoint bytes stay intact.
inline bool prepare(unsigned game) {
    const auto& g=players::game();
    auto globals=g.get<Object>(0x1418260);
    if(!globals) return false;
    struct It {unsigned a,b;Object node;unsigned c;};
    using Lookup=It*(__thiscall*)(Object,It*,const char*);
    struct Flag {const char* name;short value;};
    const Flag flags[]={{"MSN_Arcade_FromArcade",short(game==1?2:1)},
        {"FTL_BlotworxDragon_ReprogramSpot1",0},{"FTL_BlotworxDragon_ReprogramSpot2",0},
        {"FTL_BlotworxDragon_ReprogramSpot3",0},{"FTL_Gulch_ProjectorExit",1},
        {"EM2_EpisodeCheck",2},{"FTL_PrescottMech_OutsideCutscenePlayed",0}};
    It found[7]{};
    for(unsigned i=0;i<7;++i) {
        if(i && game!=(i<=4?0u:1u)) continue;
        reinterpret_cast<Lookup>(g.at(0xa0c0e0))(globals,&found[i],flags[i].name);
        if(!found[i].node) {
            log_line("ARCADE: missing global %s",flags[i].name);
            return false;
        }
    }
    for(unsigned i=0;i<7;++i) if(found[i].node) memcpy(found[i].node+4,&flags[i].value,2);
    return true;
}

// The HUD only binds the quest properties for a scripted countdown.
// Keep that binding intact. The arcade stopwatch borrows the idle clip
// directly and relinquishes it for movies, travel and the Ride countdown.
inline void clockHud(uint64_t now,unsigned ms) {
    static uint64_t next{};
    static bool showing{};
    if(!ms && !showing) return;
    if(ms && now<next) return;
    next=now+100;
    if(!notifyHud(false,0,true)) {showing=false;return;}
    QuestionHud hud;
    if(hud.read("_level0.container.questtimer.isActive")!=0) {showing=false;return;}
    if(!ms || hud.read("_level0.container._isShowing")!=1 || hud.read("_level0.container._cutSceneActive")==1) {
        if(showing) hud.invoke("_level0.container.questtimer.hide");
        showing=false;return;
    }
    if(hud.read("_level0.container.questtimer.isShowing")==0)
        hud.invoke("_level0.container.questtimer.show");
    showing=true;
    char label[24];
    sprintf_s(label,"%02u:%02u",ms/60000,ms/1000%60);
    QuestionHud::Value value{1,label,0};
    using Write=void(__thiscall*)(Object,const char*,const QuestionHud::Value*);
    reinterpret_cast<Write>(hud.g.at(0xa0a4c0))(hud.ui,"_level0.container.questtimer.t_time.text",&value);
}

// The dormant hard-load route unloads the floor after the teleport.
// Queue the real Penny Arcade door's OnUse and wait for the interior
// and its side-scrolling camera before moving either player.
inline bool enterCabinet(uint64_t now) {
    const auto& g=players::game();
    armor::Engine engine{g,g.get<Object>(0x14159dc),g.get<Object>(0x1415928),nullptr,nullptr};
    auto actor=players::entity(0);
    if(!actor || !engine.groups || !engine.entities) return false;
    if(!enteredArcade) {
        if(now-returnAt<200 || !notifyHud(false,0,true) || !players::manager()) return false;
        auto door=mech::Engine{engine}.named("meanstreetnorth_art.exitbuildingcamera_PennyArcade.Trigger_EnterInterior");
        auto user=field<uint32_t>(players::manager(),0x14);
        if(!door || !engine.resolve(door) || !user) return false;
        const derby::Event event{g.at(0x1284b64),11,0,door,user};
        using Queue=bool(__thiscall*)(Object,const derby::Event*,unsigned);
        bool sent=reinterpret_cast<Queue>(g.at(0x9689a0))(engine.groups,&event,0);
        enteredArcade=sent;
        log_line("ARCADE: arcade door=%u user=%u sent=%d",door,user,int(sent));
        return false;
    }
    auto name=ac::games[run.game].model;
    auto node=engine.first(name);
    auto id=node?node->id:mech::Engine{engine}.named(name);
    auto model=id?engine.resolve(id):nullptr;
    if(!model) return false;
    auto pos=reinterpret_cast<void(__cdecl*)(Object,Vector*)>(g.at(0x96c480));
    Vector v{},p{};
    pos(model,&v);pos(actor,&p);
    if(!(net::distance2(p.point,v.point)<225.f)) {insideAt=0;return false;}
    if(!insideAt) insideAt=now;
    if(now-insideAt<900 || !notifyHud(false,0,true)) return false;
    auto place=reinterpret_cast<void(__cdecl*)(Object,const Vector*,unsigned,unsigned)>(g.at(0x96ea90));
    v.point.z+=1.45f;v.point.y+=.25f;
    place(actor,&v,1,1);
    auto ally=players::entity(1);
    if(ally && ally!=actor) {
        v.point.z+=1.25f;
        place(ally,&v,1,1);
    }
    log_line("ARCADE: returned to cabinet=%u",run.game);
    return true;
}

// ArcadeStart queues the attacks but skips the cinematic that lowers
// the turret. Use MT_OnLevelLoaded's checkpoint state, then complete
// only the missing intro handshake. The game owns all later attacks.
inline void startCannon(uint64_t now) {
    const auto& g=players::game();
    armor::Engine e{g,g.get<Object>(0x14159dc),g.get<Object>(0x1415928),nullptr,nullptr};
    if(!e.groups || !e.entities) return;
    auto id=mech::Engine{e}.named("ftl_prescottsarena_01a_main.AI_MechTurret 01");
    auto turret=id?e.resolve(id):nullptr;
    auto ai=turret?puddle::component(turret,0x1417b88):nullptr;
    auto brain=ai?reinterpret_cast<Object(__thiscall*)(Object)>(g.at(0xf81fa0))(ai+0xc4):nullptr;
    if(!brain || !field<Object>(brain,0x110)) return;
    auto step=turretStart.step(now,field<int>(brain,0xe4),field<int>(brain,0xe8),
        field<int>(brain,0xd8),field<int>(brain,0xb4),brain[0xa5]!=0,brain[0xa6]!=0);
    if(step==ac::TurretStart::Lower) {
        int state[]={0,15,-1,0};
        reinterpret_cast<void(__thiscall*)(Object,int*)>(g.at(0xf7ed70))(brain,state);
        log_line("ARCADE: lowered cannon");
    } else if(step==ac::TurretStart::Resume) {
        brain[0x9c]=1;
        reinterpret_cast<bool(__thiscall*)(Object)>(g.at(0xf7ef80))(brain);
        log_line("ARCADE: cannon ready");
    }
}

inline void tick(Replication& peer,SteamLink& link,bool session,bool connected,bool split) {
    if(!supported) return;
    using ac::Op;
    auto now=GetTickCount64();
    ac::steam.poll(now);
    auto app=travelApp();
    bool loaded=app && !app[0x106c4];
    auto map=loaded?level():0;
    // The Ride's authored countdown has priority when it is active.
    auto timer=players::game().get<Object>(0x143d020);
    bool countdown=run.game==2 && timer && field<float>(timer,0x14)>0;
    unsigned elapsedMs=run.active && run.started && !run.returning && !run.invalid && !countdown &&
              map==ac::games[run.game].level?unsigned(now-run.started)+1:0;
    clockHud(now,elapsedMs);
    bool north=map==ac::north;
    bool online=connected && peer.ready && peer.pairedCheckpoint && !peer.party.pending;
    unsigned mode=session?ac::Online:split?ac::Split:ac::Solo;
    auto send=[&](ac::Signal s) {
        if(s.op==Op::Nothing) return true;
        auto packet=peer.cabinet(s);
        return connected && link.send(&packet,sizeof(packet),true);
    };
    if(!run.active) {
        menu.mode=mode;
        menu.host=!session || (online && peer.host && peer.together());
        if(!north) {menu.inside=false;refreshAt=0;}
        else if(now>=refreshAt) {
            refreshAt=now+120;
            menu.inside=inspect(session && !peer.host);
            if(menu.inside) ac::scores.load();
        }
        if(auto request=menu.play.exchange(0)) {
            pending=request;pendingAt=now;
            log_line("ARCADE: requested cabinet=%u",request);
        }
    }
    auto eligible=[&](unsigned i) {
        return i<3 && !run.active && north && checkpoint(app) && menu.inside &&
            (!session || (online && peer.together() && peer.level==ac::north)) &&
            (session || split?active():players::manager() && !players::read(players::manager()).switching) &&
            notifyHud(false,0,true) &&
            inspect(session && !peer.host,i) && (menu.unlocked&(1u<<i));
    };
    auto start=[&](unsigned i) {
        if(!prepare(i)) {
            menu.message("Arcade data unavailable");
            send(pair.cancel());
            return;
        }
        menu.message(nullptr);
        menu.nearest=i;
        run.start(i,mode,now);
        turretStart={};
        retryAt=0;menu.active=i+1;menu.stop=false;
        using Travel=bool(__thiscall*)(Object,const char*);
        if(!reinterpret_cast<Travel>(players::game().at(0xec7ba0))(app,ac::games[i].entry) && !app[0x106c4]) run.invalid=true;
        log_line("ARCADE: start %s mode=%u",ac::games[i].entry,mode);
    };
#if defined(EM2DX_ALLY_TEST) && defined(EM2DX_TRAVEL_TEST) && defined(EM2DX_NET_TEST)
    if(north && !session && !run.active && checkpoint(app) && notifyHud(false,0,true)) {
        if(takeTestFlag(L"station-dragon.flag")) start(0);
        else if(takeTestFlag(L"station-mech.flag")) start(1);
        else if(takeTestFlag(L"station-ride.flag")) start(2);
    }
    if(run.active && takeTestFlag(L"station-end.flag")) menu.stop=true;
#endif
    if(!connected) pair={};
    if(pending && (!menu.host || !north || now-pendingAt>=5000)) {
        log_line("ARCADE: cancelled host=%u north=%u checkpoint=%u near=%u mask=%x ready=%u",
                 unsigned(menu.host),unsigned(north),unsigned(checkpoint(app)),unsigned(menu.inside),
                 menu.unlocked.load(),unsigned(notifyHud(false,0,true)));
        menu.message("Check party and checkpoint");pending=0;
    }
    // Leaving the retail menu schedules a checkpoint. The HUD can
    // reappear before that checkpoint is ready, particularly in interiors.
    if(pending && now-pendingAt>=150 && eligible(pending-1)) {
        auto i=pending-1;pending=0;
        if(!session) start(i);
        else if(pair.phase==ac::Pair::Idle) {
            if(send(pair.offer(i,now))) menu.message("Waiting for partner");
            else {pair.reset();menu.message("Partner unavailable");}
        }
    }
    for(unsigned j=0;connected && j<peer.arcadeCount;++j) {
        auto s=peer.arcadeInbox[j];
        auto prior=pair.phase;
        bool canStart=!run.active && online && eligible(s.game);
        auto reply=pair.receive(s,peer.host,canStart,now);
        if(!send(reply)) {pair.reset();run.invalid=true;continue;}
        if(prior!=ac::Pair::Started && pair.phase==ac::Pair::Started) start(pair.game);
        if(prior!=ac::Pair::Idle && pair.phase==ac::Pair::Idle) {
            if(prior==ac::Pair::Started && run.active && run.mode==ac::Online) {
                if(s.op==Op::Finish && !run.invalid && !run.returning && run.started && online)
                    ac::scores.finish(run.game,run.mode,s.ms);
                run.invalid=true;
            } else menu.message("Partner not ready");
        }
    }
    peer.arcadeCount=0;
    if(!run.active) {
        if(pair.phase!=ac::Pair::Idle && (!north || now-pair.since>=15000)) {
            send(pair.cancel());menu.message("Partner not ready");
        }
        return;
    }
    if(run.returning) {
        holding=false;
        if(pair.phase!=ac::Pair::Idle) send(pair.cancel());
        if(!map || map==ac::games[run.game].level || !(can_join() || active())) return;
        if(!returnAt) {returnAt=now;log_line("ARCADE: loaded map=%llx north=%u",map,unsigned(north));}
        if(!app[0x209e4] && now-returnAt<20000) {
            if(!reenter && !north) {
                // Only travel if the checkpoint predates arrival in North.
                if(now-returnAt<950 || !notifyHud(false,0,true)) return;
                using Travel=bool(__thiscall*)(Object,const char*);
                auto travel=reinterpret_cast<Travel>(players::game().at(0xec7ba0));
                reenter=travel(app,"MeanStreet_North.Visit_2") || app[0x106c4];
                if(reenter) returnAt=now;
                return;
            }
            if(!north || !enterCabinet(now)) return;
        } else {
            if(app[0x209e4]) return;
            log_line("ARCADE: interior timeout, leaving checkpoint unchanged");
        }
        log_line("ARCADE: checkpoint restored level=%llx",map);
        ac::loadingUntil=0;
        run={};menu.active=0;menu.inside=false;menu.stop=false;refreshAt=0;
        return;
    }
    bool network=run.mode==ac::Online;
    bool boss=map==ac::games[run.game].level;
    if(boss && run.game==1 && run.started && !run.invalid && !app[0x209e4] &&
       now-run.started>=900 && !turretStart.done) startCannon(now);
    if(menu.stop.exchange(false) || mode!=run.mode || (network && !online) ||
       (!run.started && now-run.launched>120000) ||
       (run.started && (puddle::wiping() || (map && !boss) || now-run.started>ac::maxMs))) run.invalid=true;
    if(!run.invalid && !run.started && boss && (mode==ac::Solo?can_join():active())) {
        holding=network && (peer.level!=map || !peer.together());
        if(!holding) {
            run.started=now;
            log_line("ARCADE: started timer game=%u",run.game);
        }
    }
    if(run.won && !run.invalid && (!network || peer.host)) {
        auto time=run.result(now);
        if(time && boss && (!network || (pair.phase==ac::Pair::Started && peer.together() &&
            send(pair.send(Op::Finish,time))))) {
            pair.reset();
            ac::scores.finish(run.game,run.mode,time);
            log_line("ARCADE: finished game=%u ms=%u",run.game,time);
        }
        run.invalid=true;
    }
    if(!run.invalid) return;
    holding=false;
    send(pair.cancel());
    if(loaded && now>=retryAt) {
        retryAt=now+3000;
        if(!checkpoint(app) || !reload(app,nullptr)) {
            menu.message("Checkpoint unavailable");
            log_line("ARCADE: checkpoint unavailable, save guard retained");
        }
    }
}
} // namespace em2dx::coop::online::cabinet

