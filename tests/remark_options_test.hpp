#pragma once
#include "../src/ui/pickup_options.hpp"
#include <cstdio>

#if defined(_M_IX86)
// Drive the x86 filter with the shipped instruction words and constants.
// Blank cache entries model the mutable global lookup slots in HKS.
static int checkRemarkSites() {
    using em2dx::ui::remarks::classify;
    unsigned hits=0,other=0;
    for (;;) {
        uint32_t code[46]{};
        uint8_t state[0x18]{},frame[16]{},caller[8]{},closure[0x20]{};
        uint8_t constants[64][8]{},strings[64][12+96]{};
        auto put=[](void* p,unsigned off,const void* value) {
            memcpy(static_cast<uint8_t*>(p)+off,&value,4);
        };
        const int length=getchar();
        if(length==EOF) break;
        if(!length || length>46 || fread(code,4,length,stdin)!=size_t(length)) return 50;
        for(unsigned j=0;j<64;++j) {
            const int n=getchar();
            if(n<0 || n>95) return 51;
            if(!n) continue;
            if(fread(strings[j]+12,1,n,stdin)!=size_t(n)) return 52;
            strings[j][4]=uint8_t(n);
            constants[j][0]=4;
            put(constants[j],4,strings[j]);
        }
        put(state,0x14,frame);
        put(frame,0,caller+8);
        caller[0]=9;
        put(caller,4,closure);
        put(closure,0x11,constants);
        put(closure,0x15,code);
        for(int j=0;j<length;++j) {
            put(frame,4,code+j+1);
            for(bool force:{false,true}) {
                const int expected=getchar();
                if(expected<0 || classify(state,force)!=unsigned(expected)) return 53;
                if(!expected) { ++other; continue; }
                ++hits;
                const auto old=code[j];
                for(unsigned op:{3u,29u}) {
                    code[j]=(old&0x1ffffff)|(op<<25);
                    if(classify(state,force)!=unsigned(expected)) return 54;
                }
                code[j]=old^256;
                if(classify(state,force)) return 55;
                code[j]=old;
                const unsigned slot=(code[j-1]>>8)&0x1ffff;
                if(slot>=64) return 56;
                strings[slot][12]^=1;
                if(classify(state,force)) return 57;
                strings[slot][12]^=1;
                code[j-1]^=1;
                if(classify(state,force)) return 58;
                code[j-1]^=1;
                frame[12]=1;
                if(classify(state,force)) return 59;
                frame[12]=0;
            }
        }
    }
    printf("Pickup and exit calls %u matched, %u other instruction and callback pairs ignored\n",hits,other);
    return hits==27?0:60;
}
#endif
