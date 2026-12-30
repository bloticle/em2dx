#pragma once
#include "steam_link.hpp"
#include "net_protocol.hpp"
#include <charconv>
#include <string>
#include <string_view>
#include <algorithm>
#include <cstdio>
#include <vector>

namespace em2dx::net {
// Subset of SteamFriends017 (the game predates the flat API).
// GetFriendByIndex takes a hidden x86 return buffer before index and flags.
class FriendId {
    uint64_t value;
public:
    explicit FriendId(uint64_t id=0):value(id){}
    uint64_t get() const {return value;}
};
static_assert(sizeof(FriendId)==8);
struct Friend {
    uint64_t id;
    uint64_t room;
    char caption[40];
};
inline std::vector<Friend> friendsList(bool roomsOnly=true) {
    std::vector<Friend> result;
    auto obj=steamInterface("SteamFriends017");
    if (!obj) return result;
    auto table=*static_cast<void***>(obj);
    auto count=reinterpret_cast<int(__thiscall*)(void*,int)>(table[3]);
    auto at=reinterpret_cast<FriendId*(__thiscall*)(void*,FriendId*,int,int)>(table[4]);
    struct Game {uint64_t game;uint32_t ip;uint16_t port,query;uint64_t lobby;};
    auto playing=reinterpret_cast<bool(__thiscall*)(void*,FriendId,Game*)>(table[8]);
    auto name=reinterpret_cast<const char*(__thiscall*)(void*,FriendId)>(table[7]);
    constexpr int immediate=4;
    int n=count(obj,immediate);
    if (n<0 || n>5000) return result;
    for (int i=0;i<n;++i) {
        FriendId who;
        at(obj,&who,i,immediate);
        if (!individual(who.get())) continue;
        Game game{};
        if (roomsOnly && (!playing(obj,who,&game) || game.game!=245300 || !game.lobby)) continue;
        Friend f{who.get(),game.lobby,{}};
        const char* s=name(obj,who);
        // Retail English typeface and label markup accept only a subset.
        char shortName[13]{};
        int len=0;
        for(int j=0;s && s[j] && j<128 && len<12;++j) {
            unsigned char c=s[j];
            if ((c>='a' && c<='z') || (c>='A' && c<='Z') ||
                (c>='0' && c<='9') || c==' ' || c=='-' || c=='_') shortName[len++]=c;
        }
        if(len) strcpy_s(f.caption,shortName);
        else sprintf_s(f.caption,"Friend %04u",unsigned(f.id%10000));
        result.push_back(f);
    }
    std::stable_sort(result.begin(),result.end(),[](const Friend& a,const Friend& b) {
        return _stricmp(a.caption,b.caption)<0;
    });
    return result;
}

enum class OpenResult { Requested, Failed, NeedOverlay };

// A pasted link identifies a room, but only Steam can authorize a private
// join. Never retry a private request with a discoverable lobby.
template<class Lobby>
OpenResult openRoom(Lobby& room,bool host,uint64_t id,uint64_t leader,bool inviteOnly) {
    if (!host && (!id || !individual(leader))) return OpenResult::Failed;
    const bool hidden=host && inviteOnly;
    if (hidden && !room.overlayEnabled()) return OpenResult::NeedOverlay;
    return room.start(host?0:id,leader,hidden)?OpenResult::Requested:OpenResult::Failed;
}

template<class Lobby>
bool prepareInvites(Lobby& room,bool automatic,bool manual) {
    return manual || automatic ? room.invite() : room.canInvite();
}

// SteamMatchMaking009 handles discovery only. Once both members agree on
// the host, the game uses the authenticated SteamLink for all simulation.
class Room {
    void *mm{},*utils{},*friends{};
    uint64_t call{},room{},self{},owner{},since{};
    bool host{},cancelled{},listed{};
    template<class R,class... T> static R invoke(void* obj,int slot,T... args) {
        auto table=*static_cast<void***>(obj);
        return reinterpret_cast<R(__thiscall*)(void*,T...)>(table[slot])(obj,args...);
    }
public:
    static const char* version() {
        static const auto v=std::to_string(kProtocolVersion);
        return v.c_str();
    }
    void publicGame(bool value) {if(!active()) listed=value;}
    bool isPublic() const {return listed;}
    static uint64_t advertisedHost(std::string_view s) {
        uint64_t id{};
        if (s.size()!=17) return 0;
        auto result=std::from_chars(s.data(),s.data()+s.size(),id);
        return result.ec==std::errc{} && result.ptr==s.data()+s.size() && individual(id)?id:0;
    }
    struct Browser {
        uint64_t query{},began{};
#ifdef EM2DX_STEAM_SELF_TEST
        uint64_t observedSelf{};
#endif
        std::vector<Friend> games;
        bool search() {
            auto api=steamInterface("SteamMatchMaking009");
            if (!api) return false;
            auto now=GetTickCount64();
            if (query && now-began<22000) return true;
            began=now;
            invoke<void>(api,5,"em2dx_public",version(),0);
            invoke<void>(api,8,1);
            invoke<void>(api,9,3);
            invoke<void>(api,10,32);
            query=invoke<uint64_t>(api,4);
            return query!=0;
        }
        bool collect() {
            auto api=steamInterface("SteamMatchMaking009");
            auto util=steamInterface("SteamUtils010");
            if (!query || !api || !util) return false;
            bool failed=false;
            if (!invoke<bool>(util,11,query,&failed)) return false;
            unsigned count{};
            auto token=query;query=0;
            games.clear();
#ifdef EM2DX_STEAM_SELF_TEST
            observedSelf=0;
#endif
            if (failed || !invoke<bool>(util,13,token,&count,4,510,&failed) || failed || count>32) return false;
            SteamNetworkingIdentity me{};
            auto sock=sockets();
            if(!sock || !sock->GetIdentity(&me)) return false;
            for (unsigned i=0;i<count;++i) {
                FriendId id;
                invoke<FriendId*>(api,12,&id,int(i));
                if (!id.get()) continue;
                auto tag=invoke<const char*>(api,19,id,"em2dx_public");
                if (!tag || strcmp(tag,version())) continue;
                auto s=invoke<const char*>(api,19,id,"em2dx_owner");
                auto who=s?advertisedHost(s):0;
#ifdef EM2DX_STEAM_SELF_TEST
                if (who && who==me.GetSteamID64()) observedSelf=id.get();
#endif
                if (!who || who==me.GetSteamID64()) continue;
                Friend item{who,id.get(),{}};
                sprintf_s(item.caption,"Game %04u",unsigned(id.get()%10000));
                games.push_back(item);
            }
            return true;
        }
    };
    bool active()const{return call || room;}
    bool ready()const{return room!=0;}
    uint64_t id()const{return room;}
    bool start(uint64_t id=0,uint64_t leader=0,bool hidden=false) {
        if(active())return false;
        auto api=sockets();
        SteamNetworkingIdentity me{};
        if(!api || !api->GetIdentity(&me))return false;
        self=me.GetSteamID64();
        host=!id;
        owner=host?self:leader;
        if(!individual(owner) || (!host && self==owner))return false;
        mm=steamInterface("SteamMatchMaking009");
        utils=steamInterface("SteamUtils010");
        friends=steamInterface("SteamFriends017");
        if(!mm || !utils || !friends)return false;
        cancelled=false;
        since=GetTickCount64();
        if (hidden) listed=false;
        call=host?invoke<uint64_t>(mm,13,hidden?0:listed?2:1,2):invoke<uint64_t>(mm,14,FriendId(id));
        return call!=0;
    }
    static bool overlayEnabled() {
        auto api=steamInterface("SteamUtils010");
        return api && invoke<bool>(api,17);
    }
    bool canInvite()const {return room && host && invoke<bool>(utils,17);}
    bool invite()const {
        if (!canInvite())return false;
        invoke<void>(friends,33,FriendId(room));
        return true;
    }
    void leave() {
        cancelled=true;
        if(room)invoke<void>(mm,15,FriendId(room));
        room=0;
    }
    // CSteamID is a class returned via an implicit pointer on win32.
    uint64_t leader()const {
        FriendId result;
        invoke<FriendId*>(mm,35,&result,FriendId(room));
        return result.get();
    }
    bool poll(uint64_t& peer) {
        peer=0;
        if(call) {
            bool failed=false;
            if (!invoke<bool>(utils,11,call,&failed)) {
                if (GetTickCount64()-since<30000) return true;
                call=0;
                return false;
            }
            auto token=call;call=0;
            struct Created {int result;uint64_t id;} created{};
            struct Entered {uint64_t id;unsigned flags;bool locked;unsigned result;} entered{};
            static_assert(sizeof(Created)==16 && sizeof(Entered)==24);
            void* out=host?static_cast<void*>(&created):static_cast<void*>(&entered);
            bool ok=!failed && invoke<bool>(utils,13,token,out,host?16:24,host?513:504,&failed);

            if (!ok || failed || (host?created.result:entered.result)!=1)return false;
            room=host?created.id:entered.id;
            if(!room || cancelled || leader()!=owner){leave();return false;}
            if (listed && host) {
                auto text=std::to_string(owner);
                if (!invoke<bool>(mm,20,FriendId(room),"em2dx_owner",text.c_str()) ||
                    !invoke<bool>(mm,20,FriendId(room),"em2dx_public",version())) {leave();return false;}
            } else if (listed) {
                auto tag=invoke<const char*>(mm,19,FriendId(room),"em2dx_public");
                if (!tag || strcmp(tag,version())) {leave();return false;}
            }
        }
        if(!room || (!(host && listed) && GetTickCount64()-since>180000))return false;
        if(invoke<int>(mm,17,FriendId(room))!=2)return true;
        if(leader()!=owner)return false;
        for(int i=0;i<2;++i) {
            FriendId other;
            invoke<FriendId*>(mm,18,&other,FriendId(room),i);
            if(other.get()==self)continue;
            if(!individual(other.get()) || (!host && other.get()!=owner) ||
                (!listed && invoke<int>(friends,5,other)!=3))return false;
            peer=other.get();
        }
        return true;
    }
    void listening() {
        if(listed) invoke<bool>(mm,34,FriendId(room),false);
        invoke<bool>(mm,20,FriendId(room),"em2dx_ready","1");
    }
    bool canConnect()const {
        auto s=invoke<const char*>(mm,19,FriendId(room),"em2dx_ready");
        return s && !strcmp(s,"1");
    }
};
} // namespace em2dx::net
