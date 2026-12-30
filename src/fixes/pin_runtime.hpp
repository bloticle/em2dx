#pragma once
#include "../core/twin_test.hpp"
#include "../core/tuning.hpp"
#include "pin_mail.hpp"
#include "../net/pin_ticket.hpp"
#include "../net/pin_channel.hpp"
#include "pin_shop.hpp"
#include "../net/pin_account.hpp"
#include "../ui/pin_menu.hpp"
#include "../ui/multiplayer.hpp"
#include "../ui/updates.hpp"
#include "arcade_runtime.hpp"
#include "pin_inventory.hpp"

namespace em2dx::coop::online::trader {
namespace pt=em2dx::pins;
inline bool supported{};
inline pt::File file;
inline pt::Mailbox mailbox;
inline net::PinChannel channel;
inline pt::Desk& desk=mailbox.desk;
inline uint64_t checkAt{},resendAt{},syncAt{};
inline const char* failure{};
inline InlineHook enabledHook;
inline bool openCounter(void* vm) {
    using namespace ui::quake;
    __try {
        auto frame=racing::framesFor(vm);
        unsigned pc{};
        auto k=frame?racing::caller(frame,pc,0x20200,1):nullptr;
        if(!k || pc!=6 || !literal(k,4,"IsOnlineEnabled") || !literal(k,18,"AnimGBSequence") ||
           !literal(k,21,"MSN_PinTraderBlind") || !literal(k,22,"up") ||
           !literal(k,31,"OnlinePinsUseTrig") || !literal(k,34,"DestroyEntity") ||
           !literal(k,39,"MSN_TraderSetup")) return false;
        auto code=reinterpret_cast<uint32_t*>(word(frame,4))-7;
        return pt::raiseBlind(code);
    } __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
inline int __cdecl enabled(void* vm) {
    if(supported && tuning::enabled(tuning::pinBoard) && openCounter(vm)) log_line("PINS: restored Becca's Pin Trader blind");
    return enabledHook.original<cabinet::Script>()(vm);
}
// Reuse the game's Lua registration pass, including on VM recreation.
// Only script calls made by a nearby loaded station may commit an action.
inline InlineHook registration;
using Register=void(__thiscall*)(Object,const char*,cabinet::Script);
template<unsigned I> int __cdecl rematch(void*) {
    if(!tuning::enabled(tuning::arcadeMenu) || cabinet::run.active ||
       !cabinet::inspect(false,I)) return 0;
    auto& menu=arcade::menu;
    bool play=menu.host && (menu.unlocked&(1u<<I));
    log_line("ARCADE: Gus cabinet=%u replay=%u",I,unsigned(play));
    if(play) menu.play=1+I;
    return 0;
}
inline InlineHook pressedHook,collectionHook;
using UIHandler=void(__cdecl*)(Object);
struct GFValue {Object api;unsigned type;union {double number;const char* text;};unsigned padding[2];};
static_assert(sizeof(GFValue)==24);
inline void __cdecl button(Object args) {
    auto& ui=pt::menu;
    if(!ui.active && !arcade::browsing) return;
    auto a=field<GFValue*>(args,0);
    if(!a || !field<unsigned>(args,4)) return;
    unsigned key=10;
    if((a->type&0x8f)==5 && a->number>=0 && a->number<=79) key=unsigned(a->number);
    std::lock_guard guard(ui.mutex);
    if(key>=70 && key<76) {
        if(!arcade::browsing && ui.hosted && ui.trade.cursor!=key-70) {
            ui.trade.cursor=key-70;ui.dirty=true;
        }
        return;
    }
    if(key>15 && (arcade::browsing || !ui.hosted)) return;
    const auto value=arcade::browsing?arcade::sheet.interact(key):ui.interact(key);
    if(!value) return;
    GFValue result{};result.type=6;result.text=value;
    if(key<=10 && key!=7) log_line("PINS: PinShop selection=%u",key);
    reinterpret_cast<void(__thiscall*)(Object,const GFValue*)>(players::game().at(0xb129c0))(args,&result);
}
inline int __cdecl highScores(void* vm) {
    if(!tuning::enabled(tuning::arcadeMenu) || cabinet::run.active || level()!=arcade::north) return 0;
    arcade::scores.load();
    pt::menu.active=false;arcade::browsing=true;
    log_line("ARCADE: opening score sheet");
    return collectionHook.original<cabinet::Script>()(vm);
}
inline int __cdecl normalBoard(void* vm) {
    arcade::browsing=false;
    pt::menu.active=false;
    return collectionHook.original<cabinet::Script>()(vm);
}
inline int __cdecl kiosk(void* vm) {
    auto& ui=pt::menu;
    if(!tuning::enabled(tuning::pinBoard) || !ui.visible) return 0;
    if(!ui.hosted && (mailbox.mail.notice==2 || mailbox.mail.notice==3)) {
        auto read=mailbox.mail;read.notice=0;
        if(file.save(desk.w,read)) mailbox.mail=read;
    }
    arcade::browsing=false;
    auto friends=ui.hosted?std::vector<net::Friend>{}:net::friendsList(false);
    {
        std::lock_guard guard(ui.mutex);
        if(!ui.hosted) ui.names.clear();
        ui.chatResult=nullptr;
        for(auto& f:friends) {
            pt::Friend entry{f.id};strcpy_s(entry.name,f.caption);
            ui.names.push_back(entry);
        }
        if(ui.hosted) {ui.trade.opened();ui.dirty=true;}
        ui.active=true;
    }
    log_line("PINS: Becca requested native PinShop friends=%u",unsigned(ui.names.size()));
    return collectionHook.original<cabinet::Script>()(vm);
}
inline void __fastcall bind(Object self,void*,const char* name,cabinet::Script proc) {
    auto add=registration.original<Register>();
    add(self,name,proc);
    if(reinterpret_cast<uintptr_t>(proc)!=players::game().at(0x97db20)) return;
    add(self,"LoadPinKiosk",kiosk);
    add(self,"DXReplay0",rematch<0>);
    add(self,"DXReplay1",rematch<1>);
    add(self,"DXReplay2",rematch<2>);
    add(self,"DXHighScores",highScores);
    log_line("STATIONS: registered Becca and Gus callbacks");
}
inline bool install() {
    const auto& g=players::game();
    supported=verified() &&
        g.match(0x97fd90,"\x8b\x44\x24\x04\x83\xec\x0c\x56\x57") &&
        g.match(0x984550,"\x83\xec\x28\x53\x55\x56\x57\x8b\x7c\x24\x3c") &&
        g.match(0x97ff84,"\x80\x7e\x10\x00") &&
        g.match(0x984790,"\x8a\x46\x15\x3a\x46\x14") &&
        g.match(0x47ac30,"\x53\x8b\x5c\x24\x08\x85\xdb") &&
        g.match(0x401050,"\x53\x8b\x5c\x24\x08\x8b\x03");
    supported=supported && collection::install() &&
        g.match(0x90c190,"\x8b\x44\x24\x04\x56\x57") &&
        g.match(0x97e44e,"\x68") && g.get<uintptr_t>(0x97e44f)==g.at(0x97db20) &&
        g.match(0xfe2ce0,"\x56\x8b\x74\x24\x08") &&
        g.match(0x97db20,"\x83\xec\x60\x8b\x44\x24\x64") &&
        g.match(0xb129c0,"\x8b\x49\x08\xe9") &&
        pressedHook.install(reinterpret_cast<void*>(g.at(0xfe2ce0)),button,5) &&
        collectionHook.install(reinterpret_cast<void*>(g.at(0x97db20)),normalBoard,7) &&
        registration.install(reinterpret_cast<void*>(g.at(0x90c190)),bind,6);
    if(supported && g.match(0xf2aae0,"\x83\xec\x60\x8b\x44\x24\x64") &&
       g.match(0xf2aafb,"\x6a\x00\x8d\x4c\x24\x04"))
        enabledHook.install(reinterpret_cast<void*>(g.at(0xf2aae0)),enabled,7);
    return supported;
}
// Only the three campaign challenge trackers use GiveCollectible.
inline bool applyOne(const pt::Wallet& w,unsigned bought=~0u) {
    const auto& g=players::game();
    auto inventory=g.get<Object>(0x1415ab4);
    if(!inventory || !g.get<Object>(0x14159dc) || !players::entity(0)) return false;
    armor::Engine engine{g,g.get<Object>(0x14159dc),g.get<Object>(0x1415928),nullptr,nullptr};
    using Lookup=Object(__thiscall*)(Object,const char**);
    using Grant=void(__thiscall*)(Object,const char**,int);
    static unsigned cursor{};
    for(unsigned j=0;j<3;++j) {
        unsigned i=6+(cursor+j)%3;
        unsigned progress=bought!=~0u && i==7?std::min(3u,bought):w.count(i);
        if(!progress) continue;
        auto name=engine.intern(pt::trackers[i-6]);
        if(!name) continue;
        auto entry=reinterpret_cast<Lookup>(g.at(0x97fd90))(inventory,&name);
        bool missing=entry && entry[0x14]==(i==7?3:1) && std::max(entry[0x15],entry[0x16])<progress;
        if(missing) {
            reinterpret_cast<Grant>(g.at(0x984550))(inventory,&name,tuning::enabled(tuning::pinAlerts)?1:0);
            cursor=(i+1)%3;
        }
        engine.release(name);
        if(missing) return true;
    }
    return false;
}
inline uint32_t today() {
    FILETIME t{};GetSystemTimeAsFileTime(&t);
    return uint32_t(((uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime)/864000000000ull);
}
inline void refreshAccount() {
    auto id=pt::account();
    if(!id || id!=desk.w.owner) {
        channel.close();file.close();mailbox={};collection::publish(desk.w);
        failure="Sign in to Steam";
        if(!id) return;
        wchar_t base[MAX_PATH]{};
        auto len=GetEnvironmentVariableW(L"LOCALAPPDATA",base,MAX_PATH);
        failure="Pin file locked or damaged";
        try {
            if(!len || len>=MAX_PATH || !file.open(std::filesystem::path(base)/L"em2dx",id,today(),desk.w)) return;
        } catch(...) {return;}
        mailbox.load(desk.w,file.mail);
        failure=nullptr;
    }
    // Steam server time, not the user's wall clock, controls eligibility.
}
inline unsigned eventDay() {
    auto api=net::steamInterface("SteamUtils010");
    if(!api) return 0;
    auto utc=reinterpret_cast<unsigned(__thiscall*)(void*)>((*static_cast<void***>(api))[3])(api);
    return 134774u+utc/86400u;
}
inline bool atCounter(unsigned player) {
    const auto& g=players::game();
    armor::Engine engine{g,g.get<Object>(0x14159dc),g.get<Object>(0x1415928),nullptr,nullptr};
    auto actor=players::entity(player);
    if(!actor || !engine.groups || !engine.entities) return false;
    auto position=reinterpret_cast<void(__cdecl*)(Object,Vector*)>(g.at(0x96c480));
    for(auto key:{"Marker_OnlinePins","OnlinePinsUseTrig","MSN_PinTraderBlind"}) {
        auto node=engine.first(key);
        auto id=node?node->id:mech::Engine{engine}.named(key);
        if(auto counter=id?engine.resolve(id):nullptr) {
            Vector v{},p{};
            position(counter,&v);position(actor,&p);
            return net::distance2(p.point,v.point)<=3.6f*3.6f;
        }
    }
    return false;
}
// Use the retail notification clip only while no story banner owns it.
// Query the live clip every tick rather than retaining GFx objects on travel.
inline void boardBanner(uint64_t now,bool eligible,bool byScores) {
    static uint64_t until{},check{},shownPeer{},shownSerial{},titleHash{};
    static bool atScores{};
    namespace mp=ui::multiplayer;
    if(now<check) return;
    check=now+250;
    if(!byScores) atScores=false;
    if(!eligible) return;
    auto offer=desk.in;
#ifdef EM2DX_ALLY_TEST
    static bool sample{};
    sample|=takeTestFlag(L"station-notice.flag")!=0;
    if(sample) offer.serial=UINT64_MAX;
#endif
    bool pending=tuning::enabled(tuning::pinAlerts) && offer.serial && (shownPeer!=desk.peer || shownSerial!=offer.serial);
    char result[64]{},detail[128]{};
    bool report=arcade::menu.banner(result,detail);
    namespace up=ui::updates;
    auto update=up::session.notice();
    if(!until && !report && !pending && update==up::Idle && (!byScores || atScores)) return;
    if(!notifyHud(false,0,true)) return;
    QuestionHud hud;
    const auto& g=hud.g;
    if(!hud.ui ||
       !g.match(0x997ad0,"\x83\xec\x54\x53\x55\x8b\x6c\x24\x68") ||
       !g.match(0x9975e0,"\x8b\x0d") || g.get<uintptr_t>(0x9975e2)!=g.at(0x141825c) ||
       !g.match(0x9975e6,"\x6a\x00\x6a\x00\x68") ||
       g.get<uintptr_t>(0x9975eb)!=g.at(0x128a1a8)) return;
    constexpr auto name="_level0.container.notifications.banner._data.titleText";
    if(until) {
        if(now<until) return;
        uint64_t actual=0;
        hud.read(name,&actual);
        if(actual==titleHash) reinterpret_cast<void(__cdecl*)()>(g.at(0x9975e0))();
        until=0;return;
    }
    if(hud.read("_level0.container.notifications.banner._visible")==1 ||
       hud.read("_level0.container.notifications.choices.isActive")==1 ||
       hud.read("_level0.container.notifications.subtitles.isActive")==1) return;
    // Same three string references as the native queued banner at F10E45.
    const char* title=report?result:pending?"Pin Trade":"High Scores";
    const char* message=report?detail:pending?"An offer is waiting at Becca's Pin Trader on Mean Street North.":
        "Use the red cabinet to view local and global times.";
    const char* icon=hud.empty;
    if(!report && !pending && update!=up::Idle) {
        title="EM2DX";
        message=update==up::Available?"Update available. Open Options and select EM2DX Update.":
                update==up::Downloading?"Downloading update...":
                update==up::Queued?"Update ready. It will install when you quit the game.":
                "Update failed. Try again in Options.";
    }
    using Show=bool(__cdecl*)(const char**,const char**,const char**);
    if(reinterpret_cast<Show>(g.at(0x997ad0))(&title,&message,&icon)) {
        titleHash=fingerprint(title,strlen(title)+1,0);
        if(report) arcade::menu.message(nullptr);
        else if(pending) {shownPeer=desk.peer;shownSerial=offer.serial;}
        else if(update!=up::Idle) up::session.notice(update);
        else atScores=true;
#ifdef EM2DX_ALLY_TEST
        if(!report) sample=false;
#endif
        until=now+4500;
        log_line("STATIONS: banner %s",report?"arcade":pending?"offer":"scores");
    }
}
#include "pin_sync.inl"
inline void tick(bool guest) {
    if(!supported) return;
    auto now=GetTickCount64();
    auto app=travelApp();
    bool loaded=app && !app[0x106c4] && !app[0x209e4] && !cabinet::run.active;
    auto map=loaded?level():0;
    static uint64_t next{},pumpAt{};
    static bool shop{};
    if(map!=arcade::north) arcade::browsing=false;
    const bool enabled=tuning::enabled(tuning::pinBoard);
    if(map!=arcade::north || !enabled) {shop=false;next=0;pt::menu.active=false;}
    else if(now>=next) {
        shop=atCounter(guest?1:0);
        next=now+150;
    }
    static bool byScores{};
    static uint64_t positionAt{};
    if(map!=arcade::north) byScores=false;
    else if(now>=positionAt) {
        byScores=false;positionAt=now+300;
        auto player=players::entity(guest?1:0);
        if(player && tuning::enabled(tuning::arcadeMenu)) {
            Vector p{};
            reinterpret_cast<void(__cdecl*)(Object,Vector*)>(players::game().at(0x96c480))(player,&p);
            auto x=p.point.x+566.48f,z=p.point.z-5.38f;
            byScores=x*x+z*z<2.7f;
        }
    }
    boardBanner(now,map!=0,byScores);
    auto& ui=pt::menu;
#ifdef EM2DX_ALLY_TEST
    // Explicit isolated smoke test. No offers, purchases, or simulated players.
    // Only allow a fresh session, so a pending purchase cannot be replayed.
    static unsigned checkCloud{};
    static uint64_t checkOwner{},checkDeadline{};
    if(map && !checkCloud && takeTestFlag(L"station-cloud-check.flag")) {
        checkOwner=pt::account();
        wchar_t root[MAX_PATH]{};
        auto length=GetEnvironmentVariableW(L"LOCALAPPDATA",root,MAX_PATH);
        if(!checkOwner || !length || length>=MAX_PATH ||
           std::filesystem::exists(std::filesystem::path(root)/L"em2dx"/("pin-session-"+std::to_string(checkOwner)+".bin"))) {
            log_line("STATIONS: cloud check needs a clean Steam session");
        } else {
            checkCloud=1;checkDeadline=now+60000;
            log_line("STATIONS: cloud verification started");
        }
    }
    if(checkCloud) {
        namespace svc=pt::service;
        constexpr auto server=L"https://em2dx.bloticle.workers.dev";
        auto& ticket=svc::Ticket::instance();
        svc::Response reply;
        if(now>=checkDeadline || pt::account()!=checkOwner) {
            ticket.cancel();checkCloud=0;
            log_line("STATIONS: cloud verification stopped");
        } else if(checkCloud==1) {
            auto proof=ticket.take(now);
            if(!proof.empty() && svc::post({checkOwner,server,"ticket "+proof})) checkCloud=2;
        } else if(svc::collect(reply)) {
            ticket.cancel();
            if(checkCloud==2 && reply.owner==checkOwner && reply.value=="SignedIn" &&
               svc::post({checkOwner,server,"board 0"})) checkCloud=3;
            else {
                svc::Board board;
                if(checkCloud==3 && reply.owner==checkOwner && board.parse(reply.value,checkOwner))
                    log_line("STATIONS: verified Steam and Cloudflare board for current player");
                else log_line("STATIONS: cloud check stage %u failed (%s)",checkCloud,
                    reply.value=="Error NoKey"?"NoKey":reply.value=="Error Denied"?"Denied":
                    reply.value=="Error Offline"?"Offline":reply.value=="Error WrongAccount"?"WrongAccount":"other");
                checkCloud=0;
            }
        }
        return;
    }
    // Read-only art fixture. No network requests from the simulated players.
    if(map && takeTestFlag(L"station-board.flag")) {
        {
            std::lock_guard guard(ui.mutex);
            ui.hosted=true;ui.active=true;ui.visible=true;ui.dirty=true;
            ui.names={{2,"Louie"},{3,"Minnie"},{4,"Horace"},{5,"Gus"}};
            ui.trade={};ui.trade.online=true;
            auto& b=ui.trade.board;
            b.owner=1;b.peer=2;b.sharing=3;b.credits=5;
            b.copies={4,3,1,3,1,1};b.price.fill(1);b.seconds.fill(86400);
            b.spares={3,2,0,2,0,0};b.theirs={1,1,1,0,2,3};
            collection::publish(pt::Wallet{});
        }
        arcade::browsing=false;
        collectionHook.original<cabinet::Script>()(nullptr);
    }
    if(ui.hosted) {
        ui.active=true;
        static bool sampled=false;
        if(!sampled) {
            auto& proof=pt::service::Ticket::instance();
            if(!proof.take(now).empty()) {
                sampled=true;proof.cancel();
                log_line("STATIONS: Steam ticket callback received and cancelled locally");
            }
        }
        return;
    }
#else
    static const auto origin=pt::service::endpoint();
    if(!origin.empty()) {
        if(enabled) syncBoard(origin,now,shop,map!=0);
        return;
    }
#endif
    pt::Action a{};
    {
        std::lock_guard guard(ui.mutex);
        a=ui.queue;ui.queue={};
        ui.visible=shop;
        if(!shop) ui.active=false;
    }
    if((map || desk.w.owner) && (now>=checkAt || a.cmd)) {refreshAccount();checkAt=now+3000;}
    auto save=[](const pt::Wallet& w,pt::Mail msg){return file.save(w,msg);};
    if(shop && desk.w.owner && !desk.w.linked) {
        auto w=desk.w;w.linked=1;
        if(file.save(w)) desk.w=w;
    }
    static uint64_t stockAt{};
    if(shop && desk.w.linked && !desk.w.pack && now>=stockAt) {
        desk.stock(eventDay(),[](const pt::Wallet& w){return file.save(w);});
        stockAt=now+3000;
    }
#ifdef EM2DX_ALLY_TEST
    // Isolated test wallets must never exchange offers with real accounts.
    bool active=false;
    channel.close();
#else
    bool active=desk.w.linked && (enabled || mailbox.busy()) && channel.listen(desk.w.owner,now);
    if(!desk.w.linked || (!enabled && !mailbox.busy())) channel.close();
#endif
    if(active && now>=pumpAt) {
        channel.pump(now,[&](uint64_t id,pt::Signal s) {
            auto reply=mailbox.receive(id,s,save);syncAt=0;return reply;
        });
        pumpAt=now+100;
    }
    if(a.cmd && a.owner && a.owner==desk.w.owner && shop && atCounter(guest?1:0) &&
       (a.peer==mailbox.partner() || net::PinChannel::friends(a.peer))) {
        if(a.cmd==pt::Notify) {
            const char* status="Steam unavailable";
#ifndef EM2DX_ALLY_TEST
            // ReplyToFriendMessage on SteamFriends017. Only a second
            // explicit selection on the preview can send. Never retry it.
            auto api=net::steamInterface("SteamFriends017");
            if(api && desk.out.serial && a.peer==mailbox.partner() && a.seen.matches(desk.out) &&
               mailbox.mail.notice!=4 && net::PinChannel::friends(a.peer)) {
                using Chat=bool(__thiscall*)(void*,net::FriendId,const char*);
                auto chat=reinterpret_cast<Chat>((*static_cast<void***>(api))[65]);
                auto m=mailbox.mail;m.notice=4;
                if(file.save(desk.w,m)) {
                    mailbox.mail=m;
                    if(chat(api,net::FriendId(a.peer),pt::steamNote)) status="Steam message sent";
                    else {m.notice=0;if(file.save(desk.w,m)) mailbox.mail=m;}
                }
            }
#else
            status="Test only - no message sent";
#endif
            std::lock_guard guard(ui.mutex);
            ui.chatResult=status;
        } else if(a.cmd==pt::Send) {
            mailbox.send(a.peer,a.give,a.want,save);
            std::lock_guard guard(ui.mutex);ui.chatResult=nullptr;
        }
        else mailbox.answer(a.peer,a.seen,a.cmd==pt::Accept,save);
        resendAt=syncAt=0;
    }
    if(active && now>=resendAt) {
        channel.send(mailbox.partner(),mailbox.repeat(),now);resendAt=now+2500;
    }
    if(shop && !ui.active) {
        // MSN_Becca_TradeOnline branches on this original short global.
        const auto& g=players::game();
        auto globals=g.get<Object>(0x1418260);
        struct It {unsigned a,b;Object node;unsigned c;} it{};
        using Lookup=It*(__thiscall*)(Object,It*,const char*);
        if(globals) reinterpret_cast<Lookup>(g.at(0xa0c0e0))(globals,&it,"MSN_OnlineCheck");
        if(it.node) {short value=!desk.w.owner?0:desk.in.serial?2:mailbox.mail.notice==2?3:mailbox.mail.notice==3?4:1;memcpy(it.node+4,&value,2);}
    }
    if(map && desk.w.linked && now>=syncAt && players::manager() &&
       !players::read(players::manager()).switching && notifyHud(false,0,true) && !puddle::wiping())
    {
        collection::publish(desk.w);
        syncAt=now+(applyOne(desk.w)?500:2600);
    }
    std::lock_guard guard(ui.mutex);
    const char* reason=failure?failure:mailbox.mail.signal.op==pt::Op::Decline?"Decline queued":nullptr;
    if(a.cmd || reason!=ui.error || ui.desk.peer!=desk.peer ||
       memcmp(&ui.desk.w,&desk.w,sizeof(desk.w)) ||
       !ui.desk.in.matches(desk.in) || !ui.desk.out.matches(desk.out)) ui.dirty=true;
    ui.notified=mailbox.mail.notice==4;
    ui.desk=desk;
    ui.error=reason;
}
}
