#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>

namespace em2dx {
// Settings belong to the physical XInput slot, even when an online guest
// plays as player two with the first local device.
struct TriggerRange {
    unsigned start=0,full=100;
    constexpr bool operator==(const TriggerRange&) const = default;
    constexpr bool valid() const {return start<full && full<=100 && start%5==0 && full%5==0;}
    constexpr void cycle(bool adjustFull) {
        if(adjustFull) full=full>start+5?full-5:100;
        else start=start+5<full?start+5:0;
    }
    // Two five-bit indices. Encode the upper limit relative to stock.
    constexpr unsigned pack() const {return start/5 | (((100-full)/5)<<5);}
    static constexpr TriggerRange unpack(unsigned n) {
        return {(n&31)*5,100-((n>>5)&31)*5};
    }
    uint8_t apply(uint8_t value) const {
        if((!start && full==100) || !valid()) return value;
        const unsigned raw=unsigned(value)*100;
        if(raw<=start*255) return 0;
        if(raw>=full*255) return 255;
        const unsigned width=full-start;
        return uint8_t((raw-start*255+width/2)/width);
    }
};

struct TriggerProfile {
    TriggerRange left{},right{};
    bool swap{};
    constexpr bool operator==(const TriggerProfile&) const = default;
    constexpr unsigned pack() const {return left.pack() | (right.pack()<<10) | (unsigned(swap)<<20);}
    static constexpr TriggerProfile unpack(unsigned n) {
        return {TriggerRange::unpack(n),TriggerRange::unpack(n>>10),bool(n&(1u<<20))};
    }
    template<class Gamepad> void apply(Gamepad& p) const {
        // Calibration follows physical travel, even when firing is swapped.
        const auto l=left.apply(p.bLeftTrigger),r=right.apply(p.bRightTrigger);
        p.bLeftTrigger=swap?r:l;
        p.bRightTrigger=swap?l:r;
    }
};

struct StickProfile {
    bool flipX{},flipY{};
    unsigned moveZone=20,lookZone=20,moveGain=100,lookGain=100,lookGainY=lookGain;
    TriggerProfile triggers{};
    bool operator==(const StickProfile&) const = default;
    static constexpr unsigned slots=4;
    static constexpr unsigned gains[]={50,65,80,90,100,110,125,150,175,200};
    static constexpr unsigned zones[]={0,5,10,15,20,25,30,35,40,45,50};

    // Store a whole profile with one atomic write. Zero is the stock profile.
    constexpr uint64_t pack() const {
        return (uint64_t(triggers.pack())<<40) | (uint64_t(lookGainY^100u)<<32) | ((unsigned(flipX)|(unsigned(flipY)<<1)|(moveZone<<2)|(lookZone<<8)|
                (moveGain<<14)|(lookGain<<22)) ^ ((20u<<2)|(20u<<8)|(100u<<14)|(100u<<22)));
    }
    static constexpr StickProfile unpack(uint64_t packed) {
        unsigned value=unsigned(packed);
        value^=(20u<<2)|(20u<<8)|(100u<<14)|(100u<<22);
        return {bool(value&1),bool(value&2),(value>>2)&63,(value>>8)&63,(value>>14)&255,(value>>22)&255,(unsigned(packed>>32)&255)^100u,
                TriggerProfile::unpack(unsigned(packed>>40))};
    }
    static int16_t invert(int16_t n) { return n==-32768?32767:int16_t(-n); }
    static int16_t axis(int16_t input,unsigned zone,unsigned gain) {
        if((zone==20 && gain==100) || input==32767 || input==-32768) return input;
        int magnitude=input<0?-int(input):input;
        if(magnitude*100<=int(zone)*32768) return 0;
        // Steam 110EF90 discards each component independently at 20%
        // of 32768 before the XML mapping runs. Preserve this square
        // dead zone and both signed endpoints when moving the threshold.
        constexpr int limit=32767;
        float dead=zone*327.68f;
        float t=(magnitude-dead)/(limit-dead);
        float s=t*gain/(100*(1-t)+gain*t);
        int n=int(std::lround(6555+(limit-6555)*s));
        return int16_t(input<0?-n:n);
    }
    template<class Gamepad> void apply(Gamepad& p) const {
        p.sThumbLX=axis(p.sThumbLX,moveZone,moveGain);
        p.sThumbLY=axis(p.sThumbLY,moveZone,moveGain);
        p.sThumbRX=axis(p.sThumbRX,lookZone,lookGain);
        p.sThumbRY=axis(p.sThumbRY,lookZone,lookGainY);
        if(flipX) p.sThumbRX=invert(p.sThumbRX);
        if(flipY) p.sThumbRY=invert(p.sThumbRY);
        triggers.apply(p);
    }
};
inline std::atomic<uint64_t> stickProfiles[StickProfile::slots]{};
// Each bank is a permutation. A binding swap always leaves all actions
// reachable. The stored value is XORed with identity so missing keys are stock.
struct ButtonLayout {
    static constexpr unsigned count=6;
    static constexpr uint16_t masks[][count]={
        {0x1000,0x2000,0x4000,0x8000,0x100,0x200},
        {1,2,4,8,0x40,0x80}
    };
    static constexpr const char* names[][count]={
        {"A","B","X","Y","LB","RB"},{"Up","Down","Left","Right","LS","RS"}
    };
    unsigned bank[2]{};
    bool operator==(const ButtonLayout&) const = default;
    unsigned output(unsigned group,unsigned key) const {
        return key^((bank[group]>>(key*3))&7);
    }
    void load(unsigned group,unsigned value) {
        bank[group]=value;
        unsigned used=0;
        for(unsigned k=0;k<count;++k) used|=1u<<output(group,k);
        if(used!=63 || (value>>18)) bank[group]=0;
    }
    void swapKeys(unsigned group,unsigned a,unsigned b) {
        unsigned change=output(group,a)^output(group,b);
        bank[group]^=(change<<(3*a))^(change<<(3*b));
    }
    uint64_t pack() const { return bank[0]|(uint64_t(bank[1])<<32); }
    static ButtonLayout unpack(uint64_t value) {
        return {{unsigned(value),unsigned(value>>32)}};
    }
    uint16_t apply(uint16_t buttons) const {
        uint16_t result=buttons;
        for(unsigned g=0;g<2;++g) if(bank[g]) {
            for(auto mask:masks[g]) result&=~mask;
            for(unsigned i=0;i<count;++i)
                if(buttons&masks[g][i]) result|=masks[g][output(g,i)];
        }
        return result;
    }
};
inline std::atomic<uint64_t> buttonLayouts[StickProfile::slots]{};
inline std::atomic<bool> stickSupport{},vibrationSupport{};
inline std::atomic<unsigned> vibrationPercent[StickProfile::slots]{100,100,100,100};
}
