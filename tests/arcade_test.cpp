#include "../src/ui/multiplayer.hpp"
#include "../src/net/replication.hpp"
#include "../src/fixes/arcade_scores.hpp"
#include <string>
using namespace em2dx::arcade;
using em2dx::net::Replication;
namespace mp=em2dx::ui::multiplayer;
#define CHECK(x) do { if(!(x)) {fprintf(stderr,"Arcade failed %s at %d\n",#x,__LINE__); return 1;} } while(0)
struct Movie {
    unsigned rows{},go{},button[17]{};
    std::string title;
    void boolean(const char*,bool) {}
    void number(const char* key,unsigned v) {
        if(!strcmp(key,"rows")) rows=v;
        if(!strcmp(key,"go")) go=v;
        if(key[0]=='i') button[atoi(key+1)]=v;
    }
    void string(const char* key,const char* value) {
        if(!strcmp(key,"heading"))title=value;
    }
};
int wmain(int argc,wchar_t** argv) {
    TurretStart intro{};
    CHECK(intro.step(300,1,15,0,0,false,true)==TurretStart::Wait);
    CHECK(intro.step(400,1,15,4,0,true,true)==TurretStart::Wait);
    CHECK(intro.step(500,1,12,4,0,false,true)==TurretStart::Wait);
    CHECK(intro.step(600,1,15,4,1,false,true)==TurretStart::Wait);
    CHECK(intro.step(900,1,15,4,0,false,true)==TurretStart::Lower);
    CHECK(intro.step(2499,17,15,4,0,false,true)==TurretStart::Wait);
    auto normal=intro;
    CHECK(normal.step(2500,15,15,4,0,false,true)==TurretStart::Wait && normal.done);
    CHECK(intro.step(2500,17,15,4,0,false,true)==TurretStart::Resume);
    CHECK(intro.step(2800,17,15,4,0,false,true)==TurretStart::Wait);
    if(argc==3 && !_wcsicmp(argv[1],L"--read-only")) {
        auto api=LoadLibraryW(argv[2]);
        CHECK(api);
        auto init=reinterpret_cast<bool(__cdecl*)()>(GetProcAddress(api,"SteamAPI_Init"));
        auto stop=reinterpret_cast<void(__cdecl*)()>(GetProcAddress(api,"SteamAPI_Shutdown"));
        auto poll=reinterpret_cast<void(__cdecl*)()>(GetProcAddress(api,"SteamAPI_RunCallbacks"));
        CHECK(init && stop && poll && init());
        menu.fetch=1;
        do {
            poll();
            steam.poll(GetTickCount64());
            Sleep(20);
        } while(steam.call);
        stop();
        auto status=menu.world[0].status;
        CHECK(status && !menu.post);
        printf("Steam read only lookup: %s\n",status);
        CHECK(!strcmp(status,"No board yet") || !strcmp(status,"Steam") || !strcmp(status,"No times yet"));
        return 0;
    }
    CHECK(argc==1);
    for(unsigned flags=0;flags<64;++flags) {
        unsigned expected=0;
        for(unsigned i=0;i<3;++i) if(((flags>>(2*i))&3u)==3u) expected|=1u<<i;
        CHECK(unlocked([&](const char* name){
            for(unsigned i=0;i<3;++i) {
                if(!strcmp(name,games[i].pinA)) return bool(flags&(1u<<(2*i)));
                if(!strcmp(name,games[i].pinB)) return bool(flags&(2u<<(2*i)));
            }
            return false;
        })==expected);
    }
    for(unsigned game=0;game<3;++game) {
        Replication h{},g{};
        h.host=true;
        for(auto p:{&h,&g}) {
            p->level=p->remoteLevel=north;
            p->pairedCheckpoint=p->introduced=p->ready=true;
        }
        Pair a{},b{};
        auto exchange=[](Replication& src,Replication& dst,Signal s) {
            auto packet=src.cabinet(s);
            if(!dst.receive(&packet,sizeof(packet)) || dst.arcadeCount!=1) return Signal{};
            return dst.arcadeInbox[--dst.arcadeCount];
        };
        auto offer=a.offer(game,100);
        auto ready=b.receive(exchange(h,g,offer),false,true,110);
        CHECK(ready.op==Op::Ready);
        auto go=a.receive(exchange(g,h,ready),true,true,120);
        CHECK(go.op==Op::Go);
        b.receive(exchange(h,g,go),false,true,130);
        CHECK(a.phase==Pair::Started && b.phase==Pair::Started);
        h.level=g.level=games[game].level;
        auto win=a.send(Op::Finish,20000);
        auto bad=g.cabinet(win);
        CHECK(!h.receive(&bad,sizeof(bad)));
        CHECK(!g.receive(&bad,sizeof(bad)-1));
        bad.signal.game=3;CHECK(!g.receive(&bad,sizeof(bad)));
        b.receive(exchange(h,g,win),false,true,20130);
        CHECK(b.phase==Pair::Idle && !g.received && !h.received);
        CHECK(b.receive(offer,false,true,20135).op==Op::Nothing);
        a.reset();
        ready=b.receive(a.offer(game,20140),false,false,20145);
        CHECK(ready.op==Op::Cancel);
        a.receive(ready,true,true,20150);
        CHECK(a.phase==Pair::Idle);
        ready=b.receive(a.offer(game,20160),false,true,20165);
        CHECK(a.receive(ready,true,true,35160).op==Op::Cancel);
        for(unsigned mode=Solo;mode<=Online;++mode) {
            Run r;
            r.start(game,mode,1);
            CHECK(!r.staging());
            r.returning=true;
            CHECK(r.staging()==(mode==Online));
            r.returning=false;
            r.invalid=true;
            CHECK(r.staging()==(mode==Online));
            r.invalid=false;
            r.started=100;
            CHECK(!r.result(110));
            r.won=true;
            CHECK(r.result(2100)==2000 && !r.result(101+maxMs));
            r.invalid=true;CHECK(!r.result(2100));
            r.invalid=false;r.returning=true;CHECK(!r.result(2100));
        }
    }
    Movie m;
    mp::Lobby lobby;
    auto cmd=[&](unsigned id) {
        lobby.select(id,[](auto&){});
        lobby.populate(m);
    };
    mp::available=true;
    cmd(23);CHECK(m.button[15]==mp::HostPublic);
    menu.inside=true;menu.nearest=1;
    cmd(23);CHECK(m.button[15]==mp::HostPublic);
    ScoreSheet page;
    CHECK(!strcmp(page.interact(10),"Local High Scores"));
    page.interact(9);
    CHECK(!strcmp(page.interact(0),"Global High Scores") && menu.fetch==2 && !menu.post);
    menu.records.best[1].add(45210);
    page.interact(0);CHECK(!menu.post);
    page.interact(0);CHECK(menu.post==2);
    page.interact(15);CHECK(strstr(page.interact(13),"00:45.210"));
    menu.records={};
    menu.active=2;
    cmd(23);CHECK(m.button[15]==QuitRun);
    cmd(QuitRun);CHECK(menu.stop && m.go==1);
    // Redirect the test process alone. Never open the player's scores.
    auto folder=std::filesystem::temp_directory_path()/("em2dx-arcade-"+std::to_string(GetCurrentProcessId()));
    CHECK(std::filesystem::create_directory(folder));
    CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA",folder.c_str()));
    ScoreFile db;
    for(unsigned i=0;i<9;++i) {
        for(unsigned ms:{0u,1100u,900u,1700u,1400u,900u,maxMs+1}) db.finish(i/3,i%3,ms+i*(ms>0));
    }
    menu.records={};
    ScoreFile read;
    read.load();
    CHECK(menu.records.valid());
    for(unsigned i=0;i<9;++i) {
        auto t=menu.records.best[i].ms;
        CHECK(t[0]==900+i && t[1]==1100+i && t[2]==1400+i);
    }
    char result[64]{},detail[128]{};
    CHECK(menu.banner(result,detail) && !strcmp(result,"Mad Doctor's Ride"));
    CHECK(strstr(detail,"00:00.908") && strstr(detail,"Challenge complete")); // tied time
    read.finish(0,0,741);
    CHECK(menu.banner(result,detail) && !strcmp(result,"Blotworx Dragon"));
    CHECK(strstr(detail,"00:00.741") && strstr(detail,"Local leaderboard updated"));
    menu.message(nullptr);
    CHECK(!menu.banner(result,detail));
    menu.message("Partner not ready");
    CHECK(menu.banner(result,detail) && !strcmp(detail,"Partner not ready"));
    menu.records.best[4].ms[0]=2000;
    CHECK(!menu.records.valid());
    CHECK(std::filesystem::remove(read.file));
    std::filesystem::remove(folder/L"em2dx");
    std::filesystem::remove(folder);
    puts("Arcade unlocks, UI, packet validation, cooperative starts, aborts and score roundtrip passed");
}
