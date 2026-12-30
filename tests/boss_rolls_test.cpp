#include "../src/fixes/coop_rolls.hpp"
#include <cstdio>
#include <fcntl.h>
#include <io.h>

using namespace em2dx::coop::rolls;
using namespace em2dx::net;
static int calls;
static void __fastcall pushResult(void* binding,void*,int value) {
    memcpy(binding,&value,4);
}
static int __cdecl retail() {++calls;return 521;}

// Equivalent stack at the call inside 928350, including the original
// cdecl VM parameter. Exercise the release callback with optimizations.
__declspec(naked) static int __cdecl dispatch(void* vm,NativeRandom fn) {
    __asm {
        sub esp,8
        push esi
        call dword ptr [esp+20]
        pop esi
        add esp,8
        ret
    }
}
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"boss roll error line %d\n",__LINE__);return 1;} } while(0)
int main() {
    _setmode(_fileno(stdin),_O_BINARY);
    original=retail;
    pushNumber=reinterpret_cast<PushNumber>(&pushResult);
    CHECK(dispatch(nullptr,sample)==521 && calls==1);
    BossRolls online{},reference{};
    unsigned matched=0,total=0;
    for (;;) {
        int f=getchar();
        if (f==EOF) break;
        auto fight=Fight(f);
        CHECK(fight>=Fight::Dragon && fight<=Fight::Ride);
        uint8_t state[0x18]{},frame[16]{},caller[8]{},closure[0x20]{};
        uint8_t constants[64][8]{},strings[64][12+128]{};
        uint32_t code[57]{};
        uint8_t expected[57]{};
        CHECK(fread(code,sizeof(code),1,stdin)==1 && fread(expected,sizeof(expected),1,stdin)==1);
        auto put=[](void* p,unsigned off,const void* value) {
            memcpy(static_cast<uint8_t*>(p)+off,&value,4);
        };
        for (unsigned i=0;i<64;++i) {
            int n=getchar();
            if (n==255) {
                constants[i][0]=3;
                CHECK(fread(constants[i]+4,4,1,stdin)==1);
                continue;
            }
            CHECK(n>=0 && n<128);
            if (!n) continue;
            constants[i][0]=4;
            put(constants[i],4,strings[i]);
            strings[i][4]=uint8_t(n);
            CHECK(fread(strings[i]+12,1,n,stdin)==size_t(n));
        }
        put(state,0x14,frame);
        put(frame,0,caller+8);
        frame[12]=1;
        caller[0]=9;
        put(caller,4,closure);
        put(closure,0x11,constants);
        put(closure,0x15,code);
        online.enter(889,26,fight);
        reference.enter(889,26,fight);
        active=&online;
        for (unsigned i=0;i<57;++i) {
            unsigned op=code[i]>>25;
            if (op!=2 && op!=3 && op!=69 && Roll(expected[i])==Roll::Count) continue;
            put(frame,4,code+i+1);
            auto site=Roll(expected[i]);
            if (site==Roll::TurretPatrol) {
                CHECK(identify(state,fight)==Roll::Count && identify(state,fight,true)==site);
                ++matched;
                ++total;
                uint32_t binding[2]{0,uint32_t(state)};
                turretResult(binding,nullptr,0);
                CHECK(binding[0]==0);
                for (int value=1;value<=6;value++) {
                    turretResult(binding,nullptr,value);
                    CHECK(binding[0]==1+reference.sample(site,0)%6);
                }
                constants[17][7]^=1;
                turretResult(binding,nullptr,4);
                CHECK(binding[0]==4);
                constants[17][7]^=1;
                continue;
            }
            CHECK(identify(state,fight,true)==Roll::Count && identify(state,fight)==site);
            auto before=calls;
            CHECK(unsigned(dispatch(state,sample))==reference.sample(site,521) && calls==before+1);
            ++total;
            if (site==Roll::Count) continue;
            ++matched;
            auto saved=code[i];
            code[i]=(saved&0x1ffffff)|(3u<<25);
            CHECK(identify(state,fight)==site);
            code[i]=saved^256;
            CHECK(identify(state,fight)==Roll::Count);
            code[i]=saved;
            CHECK(identify(state,fight==Fight::Ride?Fight::Dragon:Fight::Ride)==Roll::Count);
            frame[12]=0;
            CHECK(dispatch(state,sample)==521);
            frame[12]=1;
            caller[0]=10;
            CHECK(dispatch(state,sample)==521);
            caller[0]=9;
            for (auto& string:strings) if (!strcmp(reinterpret_cast<char*>(string+12),"random")) {
                string[12]^=1;
                CHECK(dispatch(state,sample)==521);
                string[12]^=1;
            }
            active=nullptr;
            CHECK(dispatch(state,sample)==521);
            active=&online;
        }
        CHECK(!memcmp(&online.positions,&reference.positions,sizeof(RollPositions)));
    }
    CHECK(matched==rollCount && total>100);
    printf("Steam boss calls matched %u, unrelated calls preserved %u, retail draws %d\n",matched,total-matched,calls);
}
