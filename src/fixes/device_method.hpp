#pragma once
#include "../core/hook.hpp"
#include <windows.h>
#include <cstring>

namespace em2dx::scene {
// Wine/DXVK implements the same COM interface with different machine code.
// Use the shared device method slot there. Keep the existing Windows path
// for drivers whose device tables differ between the probe and the game.
class DeviceMethod {
    InlineHook native;
    void** entry{};
    void* prior{};
    void* replacement{};
public:
    template<class Fn> Fn original() const {
        return prior ? reinterpret_cast<Fn>(prior) : native.original<Fn>();
    }
    bool is_installed() const {return entry || native.is_installed();}
    bool install(void** slot,void* method) {
        if(is_installed() || !slot || !*slot || *slot==method) return false;
        auto t=static_cast<const unsigned char*>(*slot);
        if(!GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"wine_get_version")) {
            size_t n=0;
            if(t[0]==0xe9 || !std::memcmp(t,"\x8b\xff\x55\x8b\xec",5)) n=5;
            else if(t[0]==0x6a && (t[2]==0x68 || t[2]==0xb8)) n=7;
            if(n && native.install(*slot,method,n)) return true;
        }
        DWORD old{},unused{};
        if(!VirtualProtect(slot,sizeof(void*),PAGE_READWRITE,&old)) return false;
        prior=*slot;
        replacement=method;
        if(InterlockedCompareExchangePointer(slot,method,prior)==prior) entry=slot;
        else prior=nullptr;
        VirtualProtect(slot,sizeof(void*),old,&unused);
        return entry!=nullptr;
    }
    void uninstall() {
        native.uninstall();
        DWORD old{},unused{};
        if(entry && VirtualProtect(entry,sizeof(void*),PAGE_READWRITE,&old)) {
            InterlockedCompareExchangePointer(entry,prior,replacement);
            VirtualProtect(entry,sizeof(void*),old,&unused);
            entry=nullptr;
        }
    }
};
}
