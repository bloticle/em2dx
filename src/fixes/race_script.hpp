#pragma once
#include "../ui/quake_options.hpp"
#include "../net/race_sync.hpp"
#include "../net/campaign_travel.hpp"

namespace em2dx::coop::online::racing {
#if defined(_M_IX86)
// Steam pushes a 16-byte record for each Lua and native call. Inspect only
// two zero-result frames for a countdown or transition request.
// The VM specializes the call opcode after the first invocation.
inline const uint8_t* caller(const uint8_t* frame,unsigned& pc,unsigned operands,unsigned results=0) {
    using namespace ui::quake;
    if (word(frame,12)!=results) return nullptr;
    auto stack=pointer(frame,0);
    if (!stack || (word(stack,-8)&15)!=9) return nullptr;
    auto closure=pointer(stack,-4);
    if (!closure) return nullptr;
    auto start=word(closure,0x15),next=word(frame,4);
    if (!start || next<=start || next-start>200*4 || (next-start)%4) return nullptr;
    pc=(next-start)/4-1;
    auto op=word(reinterpret_cast<const void*>(next-4));
    if ((op&0x1ffffff)!=operands) return nullptr;
    switch (op>>25) {
        case 2: case 3: case 29: case 69: return pointer(closure,0x11);
        default: return nullptr;
    }
}
inline const uint8_t* framesFor(const void* vm) {
    using namespace ui::quake;
    auto base=word(vm,0xc),end=word(vm,0x10),top=word(vm,0x14);
    if (!base || top<=base || top>=end || (top-base)%16) return nullptr;
    return reinterpret_cast<const uint8_t*>(top);
}
// Read only TransitionToLevel <- LoadLevel <- AUT_LoadRace or
// AUT_GetOut_Confirm. A matching constant alone could be a debug call.
inline net::travel::RaceRequest loadFor(const void* vm,uint64_t now) {
    using namespace ui::quake;
    using namespace net::travel;
    if (!vm) return {};
    __try {
        auto frame=framesFor(vm);
        if (!frame) return {};
        unsigned pc{};
        auto k=caller(frame,pc,0x102);
        if (!k || pc!=6 || !literal(k,0,"TransitionToLevel") || !literal(k,3,"tostring")) return {};
        k=caller(frame-16,pc,0x60101);
        if (!k) return {};
        auto args=pointer(vm,0x28);
        if (!args || word(vm,0x24)!=uintptr_t(args)+8) return {};
        uint64_t from{},to{};
        if ((pc==39 || pc==51) && literal(k,11,"AUT_RaceStreamed") &&
            literal(k,18,"Autotopia_Core_Progression") && literal(k,21,"LoadLevel")) {
            from=town;
            to=pc==39?derby:trial;
        } else if ((pc==62 || pc==74) && literal(k,20,"AUT_EjectPlayers") &&
                   literal(k,26,"AUT_Race_PracticeFlag") && literal(k,34,"LoadLevel")) {
            from=pc==62?derby:trial;
            to=town;
        } else return {};
        for (const auto& r:routes) {
            if (r.mode!=Exit::Race || key(r.from)!=from || destination(r)!=to) continue;
            auto text=pointer(args,4);
            if ((word(args)&15)!=4 || !text || (word(text,4)&0x3fffffff)!=r.entry.size() ||
                memcmp(text+12,r.entry.data(),r.entry.size()+1)) return {};
            return {from,to,id(r),now};
        }
    } __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return {};
    }
    return {};
}
inline uint8_t eventFor(const void* vm) {
    using namespace ui::quake;
    if (!vm) return 0;
    __try {
        auto frame=framesFor(vm);
        if (!frame) return 0;
        unsigned pc{};
        auto k=caller(frame,pc,0x80106);
        const bool trial=k && pc==63 && literal(k,43,"TimerStart") && literal(k,18,"racePumpPipes");
        if (!trial) {
            k=caller(frame,pc,0x80104);
            if (!k || pc!=70 || !literal(k,35,"TimerStart") || !literal(k,12,"Auto_Derby_Target")) return 0;
        }
        k=caller(frame-16,pc,0xa0100);
        if (!k || !literal(k,12,"AUT_RaceActive") || !literal(k,17,"Autotopia_RaceState") ||
            !literal(k,23,"AUT_TimeTrial_Start") || !literal(k,31,"AUT_DerbyStart")) return 0;
        for (unsigned course=0;course<4;++course)
            if (pc==43+46*course+(trial?0:18)) return uint8_t(1+2*course+(trial?0:1));
    } __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return 0;
    }
    return 0;
}
#endif
} // namespace em2dx::coop::online::racing
