#include "../src/fixes/online_bindings.hpp"
#include "../src/fixes/solo_controls.hpp"
#include <cstdio>
#include <iostream>
#include <string>
using namespace em2dx::coop::online::bindings;
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"routing failed at %d: %s\n",__LINE__,#x);return 1;} } while(0)
static const char* mainGame="MainGame";
static_assert(offsetof(Context,count)==0x14);
int main(int argc,char**) {
    // Optional stream from check_online_bindings.py with the actual desktop
    // and controller identifiers from this copy of the game.
    if (argc>1) {
        std::string context,name;
        unsigned role,n;
        while (std::cin>>role>>context>>name>>n) {
            CHECK(role<=2 && n<=10);
            Action a{name.c_str()};
            a.count=n;
            for (unsigned i=0;i<n;i++) CHECK(std::cin>>a.slots[i].player>>a.slots[i].device);
            auto before=a;
            Action* list[]={&a};
            Context ctx{context==mainGame?mainGame:context.c_str(),{},list,1};
            {
                Scope scope(Role(role),&ctx,mainGame);
                std::cout<<a.count;
                for (unsigned i=0;i<a.count;i++) std::cout<<' '<<a.slots[i].player<<' '<<a.slots[i].device;
                std::cout<<'\n';
            }
            CHECK(!std::memcmp(&a,&before,sizeof(a)));
        }
        return 0;
    }
    {
        namespace solo=em2dx::coop::solo;
        solo::Gesture g;
        auto press=[&](unsigned t,bool held,int x=0,int y=0,bool enabled=true,bool remote=true) {
            return g.sample(t,enabled,held,x,y,remote);
        };
        CHECK(!press(1,true) && press(170,false)==solo::Switch);
        CHECK(!press(200,true) && !press(440,true,0,32000) && g.picture(true)==2);
        CHECK(press(500,false)==solo::Jump);
        CHECK(!press(600,true) && !press(900,true,32000,0,true,false) && !press(901,false));
        CHECK(!press(1000,true) && !press(1240,true,32000,0) && !press(1260,true,0,0,false));
        CHECK(!press(1261,true) && !press(1262,false)); // no re-arm on focus
        CHECK(!press(1300,true) && !press(1590,true,-29000,0) && press(1650,false)==solo::Recall);
        CHECK(!press(1800,true) && !press(2100,true,0,-24000) && !press(2200,true) && !press(2300,false));
        solo::Restart r;
        CHECK(!r.sample(0,true,1) && !r.sample(2400,true,1) && !r.sample(2700,true,2));
        CHECK(!r.sample(3200,false,2) && !r.sample(3201,true,2) && r.sample(5701,true,2));
        CHECK(!r.sample(6200,true,2) && !r.sample(6300,false,0));
        CHECK(!r.sample(6400,true,0) && !r.sample(9600,true,2));
        Action first{"MouseCursor"},second{"MouseCursor2"},pause{"PauseMenu"},jump{"Jump"};
        first.count=4;second.count=2;pause.count=jump.count=1;
        first.slots[2]={0,0x04000001};first.slots[3]={0,0x04000002};
        jump.slots[0]={0,0x08000001};
        Action* items[]={&first,&second,&pause,&jump};
        Context ctx{mainGame,{},items,4};
        for(auto role:{Role::Companion,Role::Guest}) {
            Scope scoped(role,&ctx,mainGame);
            CHECK(first.count==2 && second.count==4 && second.slots[2].device==0x04000001);
            CHECK(!jump.count && pause.count==1 && pause.slots[0].player==1);
            second.slots[3].state[0]=72;
        }
        CHECK(first.count==4 && first.slots[3].state[0]==72 && second.count==2);
        CHECK(jump.count && !pause.slots[0].player);
        {
            Scope scoped(Role::Guest,&ctx,mainGame,false,false);
            CHECK(first.count==2 && second.count==2 && jump.count==0);
        }
        {
            Scope scoped(Role::Wheel,&ctx,mainGame);
            CHECK(!first.count && !second.count && !jump.count && pause.count);
        }
        CHECK(first.count==4 && second.count==2 && jump.count && pause.count);
    }
    for (Role role:{Role::Offline,Role::Host,Role::Guest}) {
        Action beam{"Start Electric Stream2"},blast{"BlastElectric2"},stop{"End Electric Stream2"},jump{"Jump2"};
        Action* items[]={&beam,&blast,&stop,&jump};
        for (auto item:items) { item->count=1; item->slots[0]={1,0x41000015}; }
        Context ctx{mainGame,{},items,4};
        for (bool hidden:{true,false,true}) {
            {
                Scope scoped(role,&ctx,mainGame,hidden);
                CHECK(beam.count==!hidden && blast.count==!hidden && stop.count && jump.count);
            }
            for (auto item:items) CHECK(item->count==1 && item->slots[0].player==1);
        }
    }
    Action a{"Movement"},pause{"PauseMenu"},pad{"DPadRight"},p2{"Jump2"};
    pause.slots[0]={0,0x41000015};pause.slots[1]={0,0x05000001};pause.count=2;
    pad.slots[0]={7,0x41000004};pad.count=1;
    p2.slots[0]={1,0x41000013};p2.count=1;
    Action* list[]={&a,&pause,&pad,nullptr,&p2};
    Context ctx{mainGame,{},list,5};
    for (unsigned mask=0;mask<1024;++mask) {
        a.count=10;
        unsigned expected=0;
        for (unsigned i=0;i<10;++i) {
            const bool desktop=(mask>>i)&1;
            a.slots[i]={0,desktop?(i%2?0x05000039u:0x0a000007u):0x42000022u,{uint8_t(i)}};
            expected+=!desktop;
        }
        auto restored=a;
        {
            Scope scope(Role::Guest,&ctx,mainGame);
            CHECK(a.count==expected && pause.slots[0].player==1 && pause.slots[1].player==0);
            CHECK(!pad.slots[0].player && p2.slots[0].player==1);
            unsigned j=0;
            for (unsigned i=0;i<10;++i) if (!((mask>>i)&1)) {
                auto& slot=a.slots[j++];
                CHECK(slot.state[0]==i && slot.device==0x42000022);
                slot.state[9]=restored.slots[i].state[9]=1;
            }
        }
        CHECK(!std::memcmp(&a,&restored,sizeof(a)) && pad.slots[0].player==7 && !pause.slots[0].player);
        for (auto role:{Role::Host,Role::Offline}) {
            Scope scope(role,&ctx,mainGame);
            CHECK(a.count==10 && !pause.slots[0].player && pad.slots[0].player==(role==Role::Host?0:7));
        }
    }
    for (auto ui:{"Menu","UI_Global","CutScene","WaitForPlayerInput","Unrelated"}) {
        ctx.name=ui;
        Scope scope(Role::Guest,&ctx,mainGame);
        CHECK(a.count==10 && pause.slots[0].player==unsigned(std::strcmp(ui,"Unrelated")!=0));
    }
    puts("All 1024 interleavings preserved pad state, restored bindings and isolated guest gameplay.");
}
