#pragma once
#include "stick_profile.hpp"

namespace em2dx::glyph {
enum Style : unsigned { Auto, Xbox, DualShock, DualSense, Switch, Deck, Numbers, Count };
enum Button : unsigned { A,B,X,Y,LB,RB,LT,RT,Start,LS,RS,L3,R3,DPad,Up,Down,Left,Right,Unknown };
inline constexpr const char* names[]={"Auto","Xbox","PS4","PS5","Switch","Deck","Numbers"};
static_assert(sizeof(names)/sizeof(*names)==Count);
inline std::atomic<unsigned> preference[4]{},detected[4]{},lastPad{},playerOne{},playerTwo{};
// A held stick on the other pad must not take back the legend on every poll.
inline std::atomic<unsigned> held[4]{},preview{4};
inline unsigned menuPad() {
    const unsigned slot=preview.load();
    return slot<4 ? slot : lastPad.load();
}
inline void activity(unsigned slot,unsigned buttons,int lt,int rt,int lx,int ly,int rx,int ry) {
    if (slot>=4) return;
    const unsigned prior=held[slot].load(std::memory_order_relaxed);
    unsigned bits=buttons;
    auto add=[&](unsigned i,int value,int press,int release) {
        const unsigned mask=1u<<i;
        if(value>((prior&mask)?release:press)) bits|=mask;
    };
    add(16,lt,30,22); add(17,rt,30,22);
    unsigned index=18;
    const int axes[]={lx,ly,rx,ry};
    for(int axis:axes) {
        add(index++,axis,9000,7000);
        add(index++,-axis,9000,7000);
    }
    if(bits!=prior && (bits & ~held[slot].exchange(bits,std::memory_order_relaxed)))
        lastPad.store(slot,std::memory_order_relaxed);
}
inline Style identify(unsigned vendor,unsigned product) {
    if (vendor==0x054c)
        return product==0xce6 || product==0xdf2 ? DualSense : DualShock;
    if (vendor==0x057e) return Switch;
    if (vendor==0x28de && (product==0x1205 || product==0x1206)) return Deck;
    return Xbox;
}
inline Style resolve(unsigned pad,unsigned value) {
    if (pad>=4) return Xbox;
    if (!value) value=detected[pad].load();
    return value && value<Count ? Style(value) : Xbox;
}
inline Style style(unsigned pad) {
    return pad<4 ? resolve(pad,preference[pad].load()) : Xbox;
}
// Menu navigation uses unmodified buttons. In gameplay the profile maps
// physical -> logical, so the prompt needs the inverse permutation.
inline Button physical(Button b,unsigned pad) {
    if (pad<4 && b<=RB) {
        const auto layout=ButtonLayout::unpack(buttonLayouts[pad].load());
        for (unsigned i=0;i<6;++i) if (layout.output(0,i)==b) return Button(i);
    }
    if (pad<4 && (b==L3 || b==R3)) {
        const auto layout=ButtonLayout::unpack(buttonLayouts[pad].load());
        constexpr Button keys[]={Up,Down,Left,Right,L3,R3};
        for (unsigned i=0;i<6;++i) if (layout.output(1,i)==(b==L3?4u:5u)) return keys[i];
    }
    if (pad<4 && (b==LT || b==RT) && StickProfile::unpack(stickProfiles[pad].load()).triggers.swap)
        return b==LT?RT:LT;
    return b;
}
inline const char* label(Style family,Button b) {
    constexpr const char* directions[]={"Up","Down","Left","Right"};
    if (b>=Up && b<=Right) return directions[b-Up];
    static constexpr const char* keys[][Up]={
        {"A","B","X","Y","LB","RB","LT","RT","Start","LS","RS","L3","R3","D-pad"},
        {"Cross","Circle","Square","Triangle","L1","R1","L2","R2","Options","L","R","L3","R3","D-pad"},
        {"B","A","Y","X","L","R","ZL","ZR","+","L","R","L3","R3","D-pad"},
        {"A","B","X","Y","L1","R1","L2","R2","Menu","L","R","L3","R3","D-pad"},
        {"1","2","3","4","5","6","7","8","Start","LS","RS","L3","R3","D-pad"}
    };
    return b>=Unknown?"":keys[family==DualShock || family==DualSense?1:family==Switch?2:
                              family==Deck?3:family==Numbers?4:0][b];
}
}
