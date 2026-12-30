#pragma once
#include "quake_options.hpp"

namespace em2dx::ui::remarks {
enum Group : unsigned { Cloth, Chest, MickeyExit, OswaldExit, Count };
inline constexpr unsigned all=(1u<<Count)-1;
inline constexpr const wchar_t* keys[Count]={
    L"GusCloth",L"GusChest",L"MickeyExitCalls",L"OswaldExitCalls"
};

#if defined(_M_IX86)
// Check the exact two-argument statement and preceding LOADK. The script
// keeps running, including inventory, checkpoints, markers and exit radius.
// Never intercept a call whose result is consumed or a dynamically chosen BSQ.
inline unsigned classify(void* state,bool force) {
    using namespace quake;
    if(!state) return 0;
    __try {
        const auto* frame=pointer(state,0x14);
        if(!frame || word(frame,12)) return 0;
        const auto* caller=pointer(frame,0);
        const auto next=word(frame,4);
        if(!caller || !next || (word(caller,-8)&15)!=9) return 0;
        const auto* closure=pointer(caller,-4);
        if(!closure) return 0;
        const unsigned code=word(closure,0x15);
        if(!code || next<=code || next-code<8 || next-code>46*4 || (next-code)%4) return 0;
        const unsigned index=(next-code)/4-1;
        const auto* pc=reinterpret_cast<const uint8_t*>(next);
        const unsigned call=word(pc,-4),op=call>>25;
        if(op!=2 && op!=3 && op!=29) return 0;
        const unsigned reg=call&255;
        if((call&0x1ffffff)!=(0x60100|reg)) return 0;
        const unsigned load=word(pc,-8);
        if((load>>25)!=25 || (load&255)!=reg+2) return 0;
        const unsigned slot=(load>>8)&0x1ffff;
        const auto* k=pointer(closure,0x11);
        if(!k) return 0;
        // IncreaseClothCount and the Blot Alley return visit.
        if((!force && index==43 && reg==2 && slot==24) ||
           (force && index==8 && reg==1 && slot==8))
            return literal(k,slot,"Global_Gus_FoundCloth")?1u<<Cloth:0;
        if(reg!=0) return 0;
        // Mean Street, OsTown, Autotopia and Ventureland's costume chests.
        if((!force && index==19 && slot==14) ||
           (force && ((index==19 && slot==18) || (index==4 && slot==4) ||
                      (index==23 && slot==18) || (index==41 && slot==32) ||
                      (index==45 && slot==31))))
            return literal(k,slot,"Gus_FoundObject")?1u<<Chest:0;
        // Both ends of the Mean Street underground passage use these calls.
        if(force && index==27 && slot==18 && literal(k,slot,"Util_Mickey_BeckonExit")) return 1u<<MickeyExit;
        if(force && index==41 && slot==20 && literal(k,slot,"Util_Oswald_BeckonExit")) return 1u<<OswaldExit;
    } __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
    return 0;
}
#endif
}
