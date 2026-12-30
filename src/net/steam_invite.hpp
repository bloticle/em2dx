#pragma once
#include "steam_friends.hpp"
#include <charconv>
#include <string_view>

namespace em2dx::net {
struct Invite {
    uint64_t room{},host{};
    explicit operator bool()const {
        // Steam public universe, chat account with the lobby instance flag.
        return individual(host) && room>>52==0x018 && (room & (1ull<<50)) && uint32_t(room);
    }
    static Invite parse(std::string_view text) {
        constexpr std::string_view prefix="steam://joinlobby/245300/";
        if(text.substr(0,prefix.size())!=prefix)return {};
        text.remove_prefix(prefix.size());
        Invite result;
        auto end=text.data()+text.size();
        auto a=std::from_chars(text.data(),end,result.room);
        if(a.ec!=std::errc{} || a.ptr==end || *a.ptr!='/')return {};
        auto b=std::from_chars(a.ptr+1,end,result.host);
        if(b.ec!=std::errc{} || b.ptr!=end || !result)return {};
        return result;
    }
    bool copy()const {
        HWND window=GetForegroundWindow();
        DWORD pid{};
        if(!*this || !window || !GetWindowThreadProcessId(window,&pid) || pid!=GetCurrentProcessId())return false;
        auto block=GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,96);
        auto dest=block?static_cast<char*>(GlobalLock(block)):nullptr;
        if(!dest){if(block)GlobalFree(block);return false;}
        sprintf_s(dest,96,"steam://joinlobby/245300/%llu/%llu",room,host);
        GlobalUnlock(block);
        if(OpenClipboard(window)) {
            if(EmptyClipboard() && SetClipboardData(CF_TEXT,block))block=nullptr;
            CloseClipboard();
        }
        if(block)GlobalFree(block);
        return !block;
    }
    static Invite paste() {
        Invite result;
        if(!OpenClipboard(nullptr))return {};
        auto data=GetClipboardData(CF_TEXT);
        if(data) {
            auto size=GlobalSize(data);
            auto s=static_cast<const char*>(GlobalLock(data));
            if(s) {
                auto len=strnlen(s,size<96?size:96);
                if(len<size && len<96)result=parse({s,len});
                GlobalUnlock(data);
            }
        }
        CloseClipboard();
        if(!result)return {};
        auto friends=steamInterface("SteamFriends017");
        if(!friends)return {};
        auto relationship=reinterpret_cast<int(__thiscall*)(void*,FriendId)>((*static_cast<void***>(friends))[5]);
        if(relationship(friends,FriendId(result.host))!=3)return {};
        return result;
    }
};
}
