#pragma once
#include "options_movie.hpp"

namespace em2dx::ui {
// StartScreen in UIMainMenu. Keep the original localized copyright and
// button handlers. Compact long SWF headers so the movie never has to grow.
inline bool extendTitle(uint8_t* b,unsigned size) {
    if(size!=103722 || movieCrc(b+0x2504,0x276a-0x2504)!=0x1089b700) return false;
    constexpr unsigned creditId=300,spaceId=301;
    constexpr char credit[]="Remastered by Bloticle";
    Bytes out;
    auto word=[&](unsigned v){out.push_back(uint8_t(v));out.push_back(uint8_t(v>>8));};
    auto tag=[&](unsigned type,unsigned len){word((type<<6)|len);};
    auto copy=[&](unsigned pos,unsigned len){out.insert(out.end(),b+pos,b+pos+len);};
    // Both copyright lines share the Start field's centered alignment
    // and 230px text box. Use a quieter 16px size for this footer.
    auto footer=[&](unsigned id) {
        word(id); copy(0x258a,12); word(16*20); copy(0x25c1+16,14);
    };
    // The initial HTML paragraph overrides the layout when the localized
    // copyright is assigned. Let both fields inherit the centered layout.
    tag(37,31); footer(110); out.push_back(0);
    // The start and separator fields are filled by the movie on load.
    // Their empty initial paragraphs can be stored as empty strings.
    for(unsigned p : {0x25c1u,0x25fcu}) {
        tag(37,31); copy(p,30); out.push_back(0);
    }
    tag(37,30+sizeof(credit)); footer(creditId);
    out.insert(out.end(),credit,credit+sizeof(credit));
    // The PC keyboard image is an empty keycap. Put the legend inside
    // b_space so its visibility follows the original controller logic.
    constexpr char space[]="Space";
    tag(37,30+sizeof(space)); word(spaceId); copy(0x258a,12); word(10*20);
    out.insert(out.end(),4,255); copy(0x25c1+20,10);
    out.insert(out.end(),space,space+sizeof(space));
    // Five-byte SWF translation matrix, in twips. The design stage is
    // 1280x720. Center the full Space / Start group below its label.
    auto move=[&](int x,int y){
        const uint64_t bits=(16ull<<33)|(uint64_t(uint16_t(x*20))<<17)|(uint16_t(y*20)<<1);
        for(int shift=32;shift>=0;shift-=8) out.push_back(uint8_t(bits>>shift));
    };
    tag(2,44); copy(0x2637,44);
    tag(39,27); copy(0x2669,12);
    tag(26,9); out.push_back(6); word(2); word(spaceId);
    // The key's local translation fits two signed 12-bit coordinates.
    constexpr unsigned offset=(12u<<25)|(((-99*20)&4095u)<<13)|(9*20<<1);
    for(int shift=24;shift>=0;shift-=8) out.push_back(uint8_t(offset>>shift));
    copy(0x2675,4);
    tag(2,34); copy(0x267f,34);
    tag(39,16); copy(0x26a7,16);
    // The five short placements and short action save 24 bytes inside
    // StartScreen. The new credit placement consumes 12 of them.
    tag(39,63); word(851-12); word(0); copy(0x26bd,4);
    tag(12,14); copy(0x26c7,14); copy(0x26d5,8);
    auto place=[&](unsigned p,unsigned n,unsigned x,unsigned y){
        tag(26,n); copy(p,5); move(x,y); copy(p+10,n-10);
    };
    place(0x26e3,22,525,519); // copyright
    place(0x26ff,25,525,405); // Start
    place(0x271e,22,525,441); // separator
    tag(26,10); out.push_back(6); word(7); word(creditId);
    move(525,541);
    place(0x273a,18,589,437);
    place(0x2752,18,655,436);
    if(out.size()!=0x2764-0x2582) return false;
    // Shape 108 also contains the background. Raise just the logo by
    // 79px, moving its bitmap fill and clipping rectangle together.
    auto writeBits=[&](unsigned bit,unsigned width,unsigned value) {
        while(width--) {
            unsigned at=bit+width;
            auto& byte=b[at/8];
            unsigned mask=0x80u>>(at%8);
            byte=uint8_t((byte&~mask)|((value&1)?mask:0));
            value>>=1;
        }
    };
    writeBits(0x2544*8+70,14,4240-79*20);
    writeBits(0x2551*8+27,16,10160-79*20);
    memcpy(b+0x2582,out.data(),out.size());
    return true;
}
}
