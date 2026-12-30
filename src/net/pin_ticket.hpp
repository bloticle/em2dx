#pragma once
#include "pin_account.hpp"
#include <mutex>
#include <string>

namespace em2dx::pins::service {
// SteamUser023 only. The retail steam_api dispatches callbacks. Do not
// start a second Steam client or run the game's callbacks from a worker.
class Ticket {
    struct Reply {unsigned ticket;int result,size;unsigned char data[2560];};
    struct Callback {
        virtual void run(void* data);
        virtual void run(void* data,bool failed,uint64_t) {if(!failed) run(data);}
        virtual int size(){return sizeof(Reply);}
        unsigned char flags{};
        int id=168;
    };
    static_assert(sizeof(Callback)==12);
    Callback callback;
    std::mutex guard;
    unsigned handle{};
    std::string hex;
    uint64_t deadline{};
    bool registered{};
public:
    static Ticket& instance() {static Ticket t;return t;}
    void cancel() {
        unsigned old{};
        {
            std::lock_guard lock(guard);
            old=handle;handle=0;deadline=0;hex.clear();
        }
        if(old) if(auto user=net::steamInterface("SteamUser023"))
            reinterpret_cast<void(__thiscall*)(void*,unsigned)>((*static_cast<void***>(user))[17])(user,old);
    }
    std::string take(uint64_t now) {
        if(!registered) {
            auto api=GetModuleHandleW(L"steam_api.dll");
            auto reg=api?GetProcAddress(api,"SteamAPI_RegisterCallback"):nullptr;
            if(!reg) return {};
            reinterpret_cast<void(__cdecl*)(void*,int)>(reg)(&callback,168);
            registered=true;
        }
        if(handle && now>=deadline) cancel();
        if(!handle) {
            auto user=net::steamInterface("SteamUser023");
            if(!user) return {};
            auto request=reinterpret_cast<unsigned(__thiscall*)(void*,const char*)>((*static_cast<void***>(user))[14]);
            auto value=request(user,"em2dx.pins.v1");
            std::lock_guard lock(guard);
            handle=value;deadline=now+30000;
        }
        std::lock_guard lock(guard);
        return hex;
    }
};
inline void Ticket::Callback::run(void* data) {
    auto r=static_cast<Reply*>(data);
    auto& t=instance();
    std::lock_guard lock(t.guard);
    if(!r || !t.handle || r->ticket!=t.handle || r->result!=1 || r->size<=0 || r->size>2560) return;
    const char digits[]="0123456789abcdef";
    t.hex.clear();
    for(int i=0;i<r->size;i++) {
        auto byte=r->data[i];
        t.hex+=digits[byte>>4];t.hex+=digits[byte&15];
    }
}
}
