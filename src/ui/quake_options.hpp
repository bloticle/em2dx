#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>

namespace em2dx::ui::quake {
enum Effect : unsigned { Rumble, Sound, Shake, Reaction };

// Only the random timer's six calls have zero requested results. The
// scripted earthquake, story sequences and ordinary rumble keep their calls.
// The VM patches CALL to a fast opcode in place. Its operands stay intact.
inline bool site(Effect effect,unsigned index,uint32_t word) {
    unsigned opcode=word>>25;
    if (opcode!=2 && opcode!=3 && opcode!=29) return false;
    const unsigned operands=word&0x1ffffff;
    switch (effect) {
    case Rumble: return (index==34 && operands==0x60102) || (index==42 && operands==0x80102);
    case Sound: return index==49 && operands==0x60102;
    case Shake: return (index==114 && operands==0x102) || (index==124 && operands==0xe0102);
    case Reaction: return index==177 && operands==0x60102;
    }
    return false;
}

#if defined(_M_IX86)
// The Steam Havok Script VM at 011CE4FC passes the next instruction to
// 0094E8E0. Frame +0 holds the caller's base and +4 its return PC.
// Do not pop arguments or walk any extra frames. Unsupported layouts and
// callers from C always take the unfiltered path.
inline uint32_t word(const void* p,int offset=0) {
    uint32_t value;
    memcpy(&value,static_cast<const uint8_t*>(p)+offset,4);
    return value;
}
inline const uint8_t* pointer(const void* p,int offset) {
    return reinterpret_cast<const uint8_t*>(word(p,offset));
}
template<size_t N>
inline bool literal(const uint8_t* constants,unsigned index,const char (&name)[N]) {
    const auto* slot=constants+8*index;
    if ((word(slot)&15)!=4) return false;
    const auto* s=pointer(slot,4);
    return s && (word(s,4)&0x3fffffff)==N-1 && !memcmp(s+12,name,N);
}
inline bool matches(void* state,Effect effect) {
    if (!state) return false;
    __try {
        const auto* frame=pointer(state,0x14);
        if (!frame || word(frame,12)!=0) return false;
        const auto* caller=pointer(frame,0);
        const auto next=word(frame,4);
        if (!caller || !next || (word(caller,-8)&15)!=9) return false;
        const auto* closure=pointer(caller,-4);
        if (!closure) return false;
        const unsigned code=word(closure,0x15);
        if (!code || next<=code || next-code>179*4 || (next-code)%4) return false;
        const auto index=(next-code)/4-1;
        if (!site(effect,index,word(reinterpret_cast<const void*>(next-4)))) return false;
        // Literal operands survive global lookup cache updates in adjacent slots.
        const auto* k=pointer(closure,0x11);
        return k && literal(k,23,".EarthquakeTimer") && literal(k,27,"RumbleTime") &&
            literal(k,32,"Play_sfx_EarthquakeCamShake") && literal(k,56,".DebrisSpawner") &&
            literal(k,76,".EarthQuakeMickeyReact") && literal(k,77,"Generic_Mickey_EarthquakeReact");
    } __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}
#endif
}

