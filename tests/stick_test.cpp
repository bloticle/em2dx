#include <algorithm>
#include "../src/ui/visual_options.hpp"
#include "../src/fixes/gamepad_samples.hpp"
using namespace em2dx;
#define CHECK(x) do { if(!(x)) { std::fprintf(stderr,"stick check failed at %d\n",__LINE__); return 1; } } while(0)

static DWORD calls,outputPort;
static XINPUT_VIBRATION output;
static DWORD WINAPI capture(DWORD slot,XINPUT_VIBRATION* request) {
    ++calls;
    outputPort=slot;
    output=*request;
    return slot==3?ERROR_DEVICE_NOT_CONNECTED:ERROR_SUCCESS;
}

int main() {
    coop::GamepadMotors motor{capture};
    using Role=coop::GamepadMotors::Role;
    XINPUT_VIBRATION pulse{65535,10000};
    vibrationPercent[0]=50;
    CHECK(motor.send(Role::Guest,0,&pulse)==ERROR_SUCCESS && calls==0);
    CHECK(motor.send(Role::Guest,1,&pulse)==ERROR_SUCCESS && calls==1 && outputPort==0);
    CHECK(output.wLeftMotorSpeed==32768 && output.wRightMotorSpeed==5000 && pulse.wLeftMotorSpeed==65535);
    motor.refresh(Role::Host);
    CHECK(calls==2 && outputPort==0 && !output.wLeftMotorSpeed && !output.wRightMotorSpeed);
    CHECK(motor.send(Role::Host,1,&pulse)==ERROR_SUCCESS && calls==2);
    CHECK(motor.send(Role::Host,0,&pulse)==ERROR_SUCCESS && calls==3 && output.wRightMotorSpeed==5000);
    vibrationPercent[0]=0;
    motor.refresh(Role::Host);
    CHECK(calls==4 && !output.wRightMotorSpeed && !output.wLeftMotorSpeed);
    CHECK(!motor.send(Role::Offline,0,&pulse) && !output.wLeftMotorSpeed);
    CHECK(!motor.send(Role::Offline,1,&pulse) && outputPort==1 && output.wLeftMotorSpeed==65535);
    vibrationPercent[2]=25;
    CHECK(!motor.send(Role::Offline,2,&pulse) && outputPort==2 && output.wRightMotorSpeed==2500);
    CHECK(motor.send(Role::Offline,3,&pulse)==ERROR_DEVICE_NOT_CONNECTED && !motor.active[3]);
    CHECK(motor.send(Role::Offline,4,&pulse)==ERROR_BAD_ARGUMENTS);
    CHECK(motor.send(Role::Offline,1,nullptr)==ERROR_BAD_ARGUMENTS);
    puts("Both motors: strength, mute, role changes, disconnected pad and remote isolation passed");
    static_assert(!StickProfile{}.pack());
    using Menu=ui::VisualMenu;
    Menu menu;
    menu.page=Menu::categories;
    menu.changePage(Menu::controls,L"");
    CHECK(menu.page==Menu::categories);
    menu.allowSticks=true;
    menu.changePage(Menu::controls,L"");
    CHECK(menu.page==Menu::controls && !menu.edit(100,1));
    menu.changePage(Menu::vibrationPage,L"");
    CHECK(menu.page==Menu::controls);
    menu.allowVibration=true;
    menu.changePage(Menu::vibrationPage,L"");
    CHECK(menu.page==Menu::vibrationPage && !menu.edit(100,1) && !menu.edit(110,101));
    CHECK(menu.edit(110,0) && menu.pending.vibration[0]==0 && menu.saved.vibration[0]==100);
    menu.changePage(6,L"");
    CHECK(menu.pending.vibration[0]==100);
    menu.changePage(Menu::controls,L"");
    for(unsigned i=0;i<4;++i) {
        menu.changePage(Menu::firstPad+i,L"");
        CHECK(!menu.edit(102,1) && !menu.edit(110,50));
        for(unsigned j=0;j<=i;++j) menu.changePage(21,L"");
        CHECK(menu.pending.sticks[i].moveZone==25+5*i);
        CHECK(menu.edit(101,1));
        CHECK(!menu.saved.sticks[i].pack());
    }
    menu.changePage(6,L"");
    CHECK(!menu.pending.sticks[3].pack() && menu.pending.sticks[2].flipY);
    menu.changePage(Menu::lookPage,L"");
    CHECK(menu.page==Menu::lookPage && !menu.edit(100,1));
    menu.changePage(Menu::lookX,L"");
    for(unsigned step=1;step<=glyph::Count;++step) {
        menu.changePage(Menu::cycleIcons,L"");
        CHECK(menu.pending.icons[3]==step%glyph::Count && menu.pending.icons[0]==0 && !menu.saved.icons[3]);
    }
    menu.changePage(Menu::cycleIcons,L"");
    menu.changePage(Menu::lookY,L"");
    menu.changePage(Menu::lookY,L"");
    auto aim=StickProfile::unpack(menu.pending.sticks[3].pack());
    CHECK(aim.lookGain==110 && aim.lookGainY==125 && !menu.saved.sticks[3].pack());
    XINPUT_GAMEPAD axes{};
    axes.sThumbRX=axes.sThumbRY=axes.sThumbLX=axes.sThumbLY=14000;
    aim.apply(axes);
    CHECK(axes.sThumbRY>axes.sThumbRX && axes.sThumbRX>14000 && axes.sThumbLX==14000 && axes.sThumbLY==14000);
    menu.changePage(6,L"");
    CHECK(!menu.pending.icons[3] && !menu.pending.sticks[3].pack() && menu.pending.sticks[2].flipY);
    puts("Independent horizontal and vertical response, button icons, defaults and device isolation passed");
    menu.changePage(Menu::firstPad+3,L"");
    menu.changePage(Menu::triggerPage,L"");
    CHECK(menu.page==Menu::triggerPage && !menu.edit(101,1) && !menu.edit(110,25));
    CHECK(menu.edit(100,1));
    for(unsigned i=0;i<19;++i) menu.changePage(Menu::ltStart,L"");
    const auto& triggers=menu.pending.sticks[3].triggers;
    CHECK(triggers.swap && triggers.left.start==95 && triggers.left.full==100);
    menu.changePage(Menu::ltFull,L"");
    CHECK(triggers.left.full==100);
    menu.changePage(Menu::ltStart,L"");
    CHECK(triggers.left.start==0);
    for(unsigned i=0;i<19;++i) menu.changePage(Menu::rtFull,L"");
    CHECK(triggers.right.full==5 && triggers.right.start==0);
    menu.changePage(Menu::rtStart,L"");
    CHECK(triggers.right.start==0);
    menu.changePage(Menu::rtFull,L"");
    CHECK(triggers.right.full==100);
    menu.changePage(6,L"");
    CHECK(!triggers.pack() && menu.pending.sticks[2].flipY);
    for(unsigned low=0;low<100;low+=5) for(unsigned high=low+5;high<=100;high+=5) {
        const TriggerRange travel{low,high};
        CHECK(travel.valid() && TriggerRange::unpack(travel.pack())==travel);
        unsigned last=0;
        for(unsigned raw=0;raw<=255;++raw) {
            const auto value=travel.apply(uint8_t(raw));
            CHECK(value>=last);
            CHECK(TriggerRange{}.apply(uint8_t(raw))==raw);
            if(raw*100<=low*255) CHECK(value==0);
            if(raw*100>=high*255) CHECK(value==255);
            last=value;
        }
        for(unsigned b=0;b<100;b+=5) for(unsigned e=b+5;e<=100;e+=5) {
            StickProfile profile{true,false,35,15,125,175,65};
            profile.triggers={travel,{b,e},false};
            for(bool flip:{true,false}) {
                profile.triggers.swap=flip;
                CHECK(StickProfile::unpack(profile.pack())==profile);
            }
        }
    }
    {
        StickProfile profile{};
        profile.triggers={{20,80},{0,25},true};
        stickProfiles[2]=profile.pack();
        coop::GamepadSamples inputs{};
        XINPUT_STATE raw{77,{0x1010,102,64,-5,0,0,1}};
        for(unsigned i=0;i<4;++i) {
            auto held=raw;
            inputs.tune(i,0,&held,false);
            CHECK(!memcmp(&held,&raw,sizeof(raw)));
            inputs.tune(i,ERROR_DEVICE_NOT_CONNECTED,&held,true);
            CHECK(!memcmp(&held,&raw,sizeof(raw)));
            inputs.publish(i,0,&held);
            const DWORD packet=held.dwPacketNumber;
            inputs.tune(i,0,&held,true);
            inputs.publish(i,0,&held);
            if(i==2) {
                CHECK(held.Gamepad.bLeftTrigger==255 && held.Gamepad.bRightTrigger==85);
                CHECK(held.dwPacketNumber!=packet && held.Gamepad.wButtons==0x1010);
                const auto fired=held.dwPacketNumber;
                held=raw;
                inputs.tune(i,0,&held,true);
                inputs.publish(i,0,&held);
                CHECK(held.dwPacketNumber==fired);
                inputs.publish(i,0,&raw);
                CHECK(raw.dwPacketNumber!=fired);
            } else CHECK(held.dwPacketNumber==packet && !memcmp(&held.Gamepad,&raw.Gamepad,sizeof(raw.Gamepad)));
        }
        stickProfiles[2]=0;
    }
    puts("210 trigger ranges, 88200 paired profiles, calibration before swap, menu and packet isolation passed");
    XINPUT_GAMEPAD test={0x8012,80,250,-32768,32767,-32768,-1};
    auto p=test;
    StickProfile{}.apply(p);
    CHECK(!memcmp(&test,&p,sizeof(test)));
    StickProfile both{true,true};
    both.apply(p);
    CHECK(p.sThumbRX==32767 && p.sThumbRY==1 && p.sThumbLX==-32768 && p.sThumbLY==32767);
    CHECK(p.wButtons==test.wButtons && p.bLeftTrigger==80 && p.bRightTrigger==250);
    for(auto zone:StickProfile::zones) for(auto gain:StickProfile::gains) {
        StickProfile profile{false,true,zone,zone,gain,gain};
        CHECK(StickProfile::unpack(profile.pack())==profile);
        int previous=0;
        for(int i=0;i<=32767;++i) {
            int x=StickProfile::axis(int16_t(i),zone,gain);
            int y=StickProfile::axis(int16_t(-i),zone,gain);
            CHECK(x>=previous && std::abs(x+y)<=1);
            if(zone!=20 || gain!=100) {
                CHECK((x==0)==(100*i<=32768*int(zone)));
                CHECK(!x || (x>6554 && y< -6554));
            }
            previous=x;
        }
        CHECK(previous==32767 && StickProfile::axis(-32768,zone,gain)==-32768);
    }

    for(unsigned g=0;g<2;++g) {
        const auto& masks=ButtonLayout::masks[g];
        unsigned order[]={0,1,2,3,4,5};
        unsigned total=0;
        do {
            ButtonLayout layout{};
            for(unsigned i=0;i<6;++i) {
                unsigned j=i;
                while(j<6 && layout.output(g,j)!=order[i]) ++j;
                CHECK(j<6);
                layout.swapKeys(g,i,j);
            }
            ButtonLayout fromDisk{};
            fromDisk.load(g,layout.bank[g]);
            CHECK(fromDisk==layout && ButtonLayout::unpack(layout.pack())==layout);
            if(!g) {
                buttonLayouts[2]=layout.pack();
                for(unsigned k=0;k<6;k++) CHECK(glyph::physical(glyph::Button(order[k]),2)==k);
                buttonLayouts[2]=0;
            }
            for(unsigned keys=0;keys<64;++keys) {
                uint16_t held=0x30, expected=0x30; // never swap Back or Start
                for(unsigned i=0;i<6;++i) if(keys&(1u<<i)) {
                    held|=masks[i];expected|=masks[order[i]];
                }
                CHECK(layout.apply(held)==expected);
            }
            ++total;
        } while(std::next_permutation(order,order+6));
        CHECK(total==720);
        ButtonLayout invalid{};
        for(unsigned n:{1u,7u,0x40000u,~0u}) {
            invalid.load(g,n);
            CHECK(!invalid.pack());
        }
    }
    ButtonLayout mapped{};
    mapped.swapKeys(0,3,5); // Y to RB
    mapped.swapKeys(1,1,4); // Down to LS
    buttonLayouts[0]=mapped.pack();
    // Held stick, unpause, guest controller 1 mapped to local port 1,
    // remote Mickey on port 0, then a disconnect and return to solo.
    coop::GamepadSamples ports;
    stickProfiles[0]=both.pack();
    stickProfiles[1]=StickProfile{false,false,50,50}.pack();
    XINPUT_STATE sample{22,test};
    ports.tune(0,0,&sample,false);
    ports.publish(0,0,&sample);
    auto menuId=sample.dwPacketNumber;
    CHECK(sample.Gamepad.sThumbRY==-1 && sample.Gamepad.wButtons==test.wButtons);
    sample={22,test};
    ports.tune(0,0,&sample,true);
    ports.publish(0,0,&sample);
    CHECK(sample.dwPacketNumber!=menuId && sample.Gamepad.sThumbRY==1);
    CHECK(sample.Gamepad.wButtons==0x250 && sample.Gamepad.bLeftTrigger==80 && sample.Gamepad.bRightTrigger==250);
    auto localId=sample.dwPacketNumber;
    ports.publish(0,0,&sample);
    CHECK(sample.dwPacketNumber==localId);
    sample={22,test};
    ports.tune(0,0,&sample,true);
    ports.publish(1,0,&sample);
    CHECK(sample.Gamepad.sThumbRY==1 && sample.Gamepad.sThumbRX==32767);
    XINPUT_STATE remote{localId,test};
    ports.publish(0,0,&remote);
    CHECK(remote.dwPacketNumber!=localId && remote.Gamepad.sThumbRY==-1);
    auto onlineId=remote.dwPacketNumber;
    CHECK(ports.publish(0,ERROR_DEVICE_NOT_CONNECTED,&remote)==ERROR_DEVICE_NOT_CONNECTED);
    ports.publish(0,0,&remote);
    CHECK(remote.dwPacketNumber!=onlineId);
    ports.tune(1,0,&remote,true);
    CHECK(remote.Gamepad.sThumbRY==0 && remote.Gamepad.wButtons==test.wButtons);
    std::puts("Button swaps: all 1440 layouts x 64 chords, invalid profiles, gameplay, menus and remote bypass OK");
    std::puts("Stick profiles: stock passthrough, 4 slots, 110 curves, full travel, role changes, reconnect and inversion OK");
}
