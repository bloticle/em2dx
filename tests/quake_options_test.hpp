#pragma once
#include "../src/ui/quake_options.hpp"
#include <cstdio>

#if defined(_M_IX86)
// The fixture is supplied by check_options.py from an actual PC prefab.
// Reconstruct only the inspected HKS fields in private memory.
static int checkQuakeSites() {
    using namespace em2dx::ui::quake;
    uint8_t state[0x18]{},frame[16]{},caller[8]{},closure[0x20]{};
    uint8_t constants[78][8]{},strings[78][12+96]{};
    uint32_t code[179]{};
    auto put=[](void* p,unsigned off,const void* value) {
        memcpy(static_cast<uint8_t*>(p)+off,&value,4);
    };
    if (fread(code,sizeof(code),1,stdin)!=1) return 21;
    for (unsigned j=0;j<78;++j) {
        const int n=getchar();
        if (n<0 || n>95) return 22;
        if (!n) continue;
        strings[j][4]=uint8_t(n);
        if (fread(strings[j]+12,1,n,stdin)!=size_t(n)) return 23;
        constants[j][0]=4;
        put(constants[j],4,strings[j]);
    }
    put(state,0x14,frame);
    put(frame,0,caller+8);
    caller[0]=9;
    put(caller,4,closure);
    put(closure,0x11,constants);
    put(closure,0x15,code);
    unsigned passed=0,filtered=0;
    for (unsigned i=0;i<179;++i) {
        put(frame,4,code+i+1);
        for (auto effect:{Rumble,Sound,Shake,Reaction}) {
            const bool expected=(effect==Rumble && (i==34 || i==42)) ||
                (effect==Sound && i==49) || (effect==Shake && (i==114 || i==124)) ||
                (effect==Reaction && i==177);
            if (matches(state,effect)!=expected) return 24;
            if (!expected) { ++passed; continue; }
            ++filtered;
            const auto original=code[i];
            // Runtime specializes a generic call after the first dispatch.
            code[i]=(original&0x1ffffff)|(3u<<25);
            if (!matches(state,effect)) return 25;
            code[i]=original^256;
            if (matches(state,effect)) return 26;
            code[i]=original;
            for (int slot:{23,27,32,56,76,77}) {
                strings[slot][12]^=1;
                if (matches(state,effect)) return 27;
                strings[slot][12]^=1;
            }
            frame[12]=1;
            if (matches(state,effect)) return 28;
            frame[12]=0;
            caller[0]=10;
            if (matches(state,effect)) return 29;
            caller[0]=9;
        }
    }
    printf("Random quake sites %u matched, %u unrelated pairs passed through\n",filtered,passed);
    return 0;
}
#endif

