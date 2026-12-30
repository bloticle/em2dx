#pragma once
#if defined(_M_IX86)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../src/fixes/race_script.hpp"

// Exercise the production reader on 32-bit closure and value layouts.
// tools/check_race_clock.py checks the call sites and frame writers in Steam.
inline bool checkRaceScripts() {
    using em2dx::coop::online::racing::eventFor;
    struct Script {
        uint8_t closure[40]{};
        uint32_t code[201]{},slot[2]{},keys[100]{};
        struct Key {uint32_t pad,size,more;char str[48];} text[50]{};
        Script() {
            slot[0]=9;
            slot[1]=uintptr_t(closure);
            auto pc=uintptr_t(code),k=uintptr_t(keys);
            memcpy(closure+0x15,&pc,4);
            memcpy(closure+0x11,&k,4);
        }
        void key(unsigned index,const char* name) {
            keys[index*2]=4;
            keys[index*2+1]=uintptr_t(&text[index]);
            text[index].size=uint32_t(strlen(name));
            strcpy_s(text[index].str,name);
        }
        void call(uint32_t* frame,unsigned pc,unsigned instruction) {
            frame[0]=uintptr_t(slot+2);
            frame[1]=uintptr_t(code+pc+1);
            code[pc]=instruction;
        }
    } launch,routine;
    launch.key(12,"AUT_RaceActive");
    launch.key(17,"Autotopia_RaceState");
    launch.key(23,"AUT_TimeTrial_Start");
    launch.key(31,"AUT_DerbyStart");
    routine.key(43,"TimerStart");
    routine.key(18,"racePumpPipes");
    routine.key(35,"TimerStart");
    routine.key(12,"Auto_Derby_Target");
    uint32_t frames[3][4]{};
    uint32_t vm[12]={0,0,0,uintptr_t(frames),uintptr_t(frames+3),uintptr_t(frames+2)};
    if (eventFor(nullptr)) return false;
    for (unsigned i=0;i<8;++i) for (unsigned op:{2u,3u,29u,69u}) {
        auto derby=i%2;
        launch.call(frames[1],43+46*(i/2)+18*derby,(op<<25)|0xa0100);
        routine.call(frames[2],derby?70:63,(op<<25)|(derby?0x80104:0x80106));
        if (eventFor(vm)!=i+1) return false;
        launch.text[17].str[0]='?';
        if (eventFor(vm)) return false;
        launch.text[17].str[0]='A';
        frames[1][3]=1;
        if (eventFor(vm)) return false;
        frames[1][3]=0;
        frames[2][1]+=4;
        if (eventFor(vm)) return false;
    }
    using em2dx::coop::online::racing::loadFor;
    namespace travel=em2dx::net::travel;
    routine.key(0,"TransitionToLevel");
    routine.key(3,"tostring");
    launch.key(11,"AUT_RaceStreamed");
    launch.key(18,"Autotopia_Core_Progression");
    launch.key(21,"LoadLevel");
    launch.key(20,"AUT_EjectPlayers");
    launch.key(26,"AUT_Race_PracticeFlag");
    launch.key(34,"LoadLevel");
    vm[10]=uintptr_t(routine.keys+16);
    vm[9]=vm[10]+8;
    unsigned loads=0;
    for (auto& route:travel::routes) if (route.mode==travel::Exit::Race) {
        auto source=travel::key(route.from),target=travel::destination(route);
        unsigned pc=source==travel::town?(target==travel::derby?39:51):(source==travel::derby?62:74);
        for (unsigned op:{2u,3u,29u,69u}) {
            launch.call(frames[1],pc,(op<<25)|0x60101);
            routine.call(frames[2],6,(op<<25)|0x102);
            routine.key(8,route.entry.data());
            auto result=loadFor(vm,100);
            if (!result.matches(101,source,target,travel::id(route)) ||
                result.matches(60100,source,target,travel::id(route)) || eventFor(vm)) return false;
            routine.text[8].str[0]='?';
            if (loadFor(vm,100).route) return false;
            routine.text[8].str[0]='T';
            frames[1][1]+=4;
            if (loadFor(vm,100).route) return false;
            frames[1][1]-=4;
            vm[9]+=8;
            if (loadFor(vm,100).route) return false;
            vm[9]-=8;
        }
        ++loads;
    }
    if (loads!=4) return false;
    vm[5]=vm[4];
    return !eventFor(vm);
}
#endif
