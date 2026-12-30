#pragma once
#include <cstdint>
#include <cstring>
namespace em2dx::pins {
// Only SetupBlackBags. Take the shipped success path after the disabled
// PC check. Preserve the native Use marker, tutorial and GoOnline branch.
inline bool raiseBlind(uint32_t* code) {
    constexpr uint32_t animation[]={0xb6001200,0x98001314,0x32001501,0x32001602,0x04060100};
    constexpr uint32_t offline[]={0xb6002200,0x98002314,0x32001501,0x04040100,
                                  0xb6000000,0x98000114,0x32002601,0x04040100};
    if(memcmp(code+27,animation,sizeof(animation)) || memcmp(code+59,offline,sizeof(offline)) ||
       code[67]!=0x1a020000 || code[37]!=0x39001800) return false;
    if(code[8]!=0x39002300 || code[32]!=0xb6001700 || code[35]!=0x1a020002) return false;
    code[8]=0x39001100; // JMP +18 to AnimGBSequence and SetGlobal
    return true;
}
}
