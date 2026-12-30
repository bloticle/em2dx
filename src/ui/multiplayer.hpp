#pragma once
#include "../core/tuning.hpp"
#include <atomic>
#include "arcade_menu.hpp"
#include "pin_menu.hpp"
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <vector>

namespace em2dx::ui::multiplayer {
// The movie queues intent. Only the simulation thread may change ownership,
// and only when both actors and the gameplay movie are present.
enum Action : unsigned { None, Split=10, Host, Join, Leave, Friends, Refresh, Prev, Next, Pick, CopyInvite, PasteInvite, HostPublic, Browse=30 };
enum State : unsigned { Offline, Local, Listening, Connecting, Mickey, Oswald, Recovering, Waiting, RaceDrift, Diverged, Mismatch, Failed, NeedPad, Lost, NeedOverlay };
inline std::atomic<unsigned> state{Offline}, request{None};
inline std::atomic<uint64_t> target{},roomId{},inviteRoom{},inviteHost{};
inline std::atomic<bool> available{},overlay{},overlayAvailable{};
inline std::atomic<bool> publicRoom{};
inline std::atomic<unsigned> pads{}, primary{}, secondary{};
// Publish a whole sample at once. Steam reports negative values until it
// has enough observations. Never display those as zero ping or packet loss.
inline std::atomic<unsigned> networkSample{};
inline unsigned sample(unsigned hz,int ping,float quality) {
    const unsigned ms=ping>=0 && ping<65535?unsigned(ping):65535;
    const unsigned ok=quality>=0 && quality<=1?unsigned(quality*100+.5f):255;
    return hz>=30 && hz<=120?(hz<<24)|(ok<<16)|ms:0;
}
inline constexpr unsigned keyboard=5;
inline const char* device(unsigned value,bool first) {
    static const char* names[]={"None","Controller 1","Controller 2","Controller 3","Controller 4","Keyboard + Mouse"};
    if (!value && first) return "Keyboard + Mouse / Pad 1";
    return value<=keyboard?names[value]:"None";
}
inline const char* title(unsigned s) {
    switch(s) {
    case Local:return "Split Screen";
    case Listening:return "Waiting for Oswald";
    case Connecting:return "Joining Game";
    case Mickey:return "Playing as Mickey";
    case Oswald:return "Playing as Oswald";
    case NeedOverlay:return "Invite Only needs Steam Overlay";
    case NeedPad:return "Connect Controller";
    case Failed:return "Unable to Start";
    case Recovering:return "Reconnecting to partner";
    case Waiting:return "Waiting for partner";
    case RaceDrift:return "Race progress differs. Retry race";
    case Diverged:return "Boss out of sync";
    case Mismatch:return "Check level and checkpoint";
    case Lost:return "Disconnected";
    default:return "Multiplayer";
    }
}
struct Partner {uint64_t id; char label[40]; uint64_t room{};};
struct Lobby {
    bool browsing{};
    bool open{},pause{},listing{},setup{},hasSave{true},exit{},missing{};
    unsigned first{},second{},index{},launch{},preferred{};
    const char* message{};
    std::vector<Partner> friends;
    char heading[64]{},help[4][192]{};
    bool online() const { auto s=state.load();return (s>=Listening && s<=Diverged) || request==Host || request==Join; }
    void apply() {
        if (!setup || online() || !available) return;
        primary=first;
        secondary=second;
        request=second?Split:state==Local?Leave:None;
    }
    template<class Loader> void select(unsigned cmd,Loader load) {
        launch=0;message=nullptr;exit=cmd==26;
        if(cmd==arcade::QuitRun && pause && open && arcade::menu.active) {
            arcade::menu.stop=true;launch=1;return;
        }
        if (exit) {if(open)apply();open=false;return;}
        if(cmd==23 && open && setup) {apply();setup=missing=false;return;}
        if (!cmd || cmd==22) {if(cmd==22)apply();open=listing=false;return;}
        if (cmd==9 || cmd==23 || cmd==24) {
            pause=cmd==23;hasSave=cmd!=24;
            if (!pause && (request==Host || request==Join)) request=None;
            preferred=first=primary;second=secondary;
            open=true;setup=listing=missing=false;
            return;
        }
        if (!open) return;
        if (pause && (cmd==27 || cmd==28 || cmd==29)) {launch=cmd-26;return;}
        if (pause && cmd==Split && !online() && available) {setup=true;missing=false;return;}
        if (cmd==Leave && online()) {request=Leave;launch=true;return;}
        if (cmd==Friends && pause && state==Listening) {overlay=true;return;}
        if (online() || !available || !hasSave) return;
        const unsigned mask=pads.load();
        missing=false;
        if (setup && (cmd==Prev || cmd==Next)) {
            unsigned& choice=cmd==Prev?first:second;
            do {
                choice=(choice+1)%(cmd==Prev?6:5);
            } while (choice && choice!=keyboard &&
                     (!(mask & (1u<<(choice-1))) || (cmd==Prev && choice==second)));
            if (cmd==Prev) preferred=first;
            // Temporarily give a shared pad to P2. Restore the original
            // selection if the pad is freed before committing the page.
            first=preferred;
            if (second && (first==second || (!first && second==1)))
                first=second==1?keyboard:0;
            missing=!mask && cmd==Next;
            return;
        }
        if ((cmd==Join || cmd==Browse) && !pause) {
            browsing=cmd==Browse;
            friends.clear();load(friends);index=0;listing=true;return;
        }
        if (listing && !friends.empty() && cmd==Next) {
            index=(index+1)%friends.size();return;
        }
        if (((cmd==Host || cmd==HostPublic) && !setup && !second && state!=Local) ||
            (cmd==Pick && listing && !friends.empty() && !pause)) {
            publicRoom=cmd==HostPublic || (cmd==Pick && browsing);
            target=cmd==Pick?friends[index].id:0;
            roomId=cmd==Pick?friends[index].room:0;
            request=cmd==Pick?Join:Host;
            launch=true;
        }
    }
    template<class Sink> void populate(Sink& sink) {
        sink.number("pg",9);
        sink.number("go",launch);
        // Set only while leaving the root. The shell consumes this after
        // PopSubState. Explicit Map (2) and Quit (3) must survive Back.
        sink.number("dg",pause && !setup?(launch?launch:1):0);
        sink.boolean("exit",false);
        sink.string("back",setup?"Done":pause?"Resume":"Back");
        sink.number("returnTo",!launch && listing?9:setup?23:26);
        struct Button {const char* label{};unsigned id{};};
        Button buttons[7]{};
        const char* hint[4]={"","","",""};
        const auto status=state.load();

        const bool pauseStatus=pause && !setup;
        sink.number("hx",setup?352:pauseStatus?465:650);
        const char* caption=pause?(setup?"Split Screen":"Paused"):"Online Multiplayer";
        if (pause && !setup) {
            if(arcade::menu.active) buttons[6]={"End Replay",arcade::QuitRun};
            buttons[0]={"Resume Game",27};buttons[1]={"Map & Quests",28};
            buttons[4]={"Options",22};buttons[5]={"Quit Game",29};
            if(online()) {
                if(status==Listening && inviteRoom) {
                    buttons[2]={"Copy Invite",CopyInvite};
                    if(overlayAvailable)buttons[6]={"Steam Invites",Friends};
                }
                buttons[3]={status==Listening || status==Connecting?"Cancel Connection":"End Co-op",Leave};
                hint[0]=title(status);
                const unsigned stats=networkSample.load();
                if (stats && (status==Mickey || status==Oswald || status==Waiting)) {
                    const unsigned ms=stats&65535, ok=(stats>>16)&255;
                    char ping[16]{},quality[16]{};
                    if(ms<65535) sprintf_s(ping,"  %u ms",ms);
                    if(ok<=100) sprintf_s(quality,"  %u%% OK",ok);
                    sprintf_s(heading,"%s  %u Hz%s%s",status==Waiting?"Waiting":status==Mickey?"Mickey":"Oswald",stats>>24,ping,quality);
                    hint[0]=heading;
                }
            } else if(available && !arcade::menu.active) {
                if (status==Mismatch || status==Lost) hint[0]=title(status);
                buttons[2]={"Split Screen",Split};
                if(!second && status!=Local) buttons[3]={"Host Online",Host};
                if(!second && status!=Local) buttons[6]={"Host Public",HostPublic};
                if(second || status==Local)hint[0]=second?(status==Local?"Split screen active":"Split on resume"):"Solo on resume";
            }
        } else if (!available || !hasSave) {
            caption=!available?"Co-op Unavailable":"Start a Story First";
            buttons[0]={"Host Game",Host};buttons[2]={"Join Game",Join};
            hint[1]=!available?"Check the co-op install.":"Create a save to play together.";
        } else if (setup) {
            hint[1]="Player 1";hint[2]="Player 2";
            buttons[1]={device(first,true),Prev};
            buttons[3]={device(second,false),Next};
            if(second) hint[0]=status==Local?"Split screen active":"Split on resume";
            else if(status==Local) hint[0]="Solo on resume";
        } else if (listing) {
            caption=browsing?"Public Games":"Join Game";
            if (!browsing) buttons[5]={"Paste Invite",PasteInvite};
            auto refresh=browsing?Browse:Join;
            if(friends.empty()) {
                buttons[0]={"Refresh",refresh};hint[1]=browsing?"No open games.":"No friends hosting yet.";
                buttons[4]={"Back",9};
            } else {
                buttons[0]={friends[index].label,Next};
                sprintf_s(heading,"Host %u of %u",index+1,unsigned(friends.size()));
                hint[1]=heading;
                buttons[2]={"Join as Oswald",Pick};hint[2]="Play as Oswald.";
                buttons[4]={"Refresh",refresh};
            }
        } else {
            buttons[0]={"Host Game",Host};hint[1]="Continue as Mickey.";
            buttons[4]={"Host Public",HostPublic};
            buttons[5]={"Public Games",Browse};
            buttons[2]={"Join Game",Join};hint[2]="Play as Oswald.";
        }
        if(missing && setup)hint[0]="Connect a controller.";
        else if(!*hint[0] && status>=Failed && (status!=NeedPad || listing || setup)) hint[0]=title(status);
        if(message)hint[0]=message;
        sink.string("heading",caption);
        unsigned rows[4][2]{},n=0;
        if(buttons[6].label) {rows[n][0]=rows[n][1]=15;++n;}
        for (unsigned i=0;i<17;++i) {
            char k[12];
            const Button b=i>=9 && i<16?buttons[i-9]:Button{};
            sprintf_s(k,"v%u",i);sink.boolean(k,b.label!=nullptr);
            k[0]='l';sink.string(k,b.label?b.label:"");
            k[0]='i';sink.number(k,b.id);
            if(i<5){k[0]='d';sink.boolean(k,false);}
            else if(i<9){k[0]='d';sink.number(k,0);}
            if(i<4){
                sprintf_s(help[i],"%s<font face='Sweater School Xb' size='21' color='#E6F5FF'>%s</font>%s",
                    pauseStatus?"<p align='center'>":"",hint[i],pauseStatus?"</p>":"");
                k[0]='h';sink.string(k,help[i]);
            }
            if (i>=9 && i<15 && (i&1) && (b.label || buttons[i-8].label)) {
                rows[n][0]=b.label?i:i+1;rows[n++][1]=buttons[i-8].label?i+1:i;
            }
        }
        sink.number("rows",n);
        for(unsigned i=0;i<n;++i) {
            char k[12];
            sprintf_s(k,"a%u",i);sink.number(k,rows[n-i-1][0]);
            k[0]='b';sink.number(k,rows[n-i-1][1]);
        }
    }
};
} // namespace em2dx::ui::multiplayer
