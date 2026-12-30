#pragma once
#include "steam_friends.hpp"
#include "pins.hpp"

namespace em2dx::net {
// Independent Steam-authenticated friend channel. Never join, invite,
// inspect the friend's lobby, or let a trade change gameplay state.
struct PinChannel {
    static constexpr int port=57;
    struct Packet {uint32_t magic,version;pins::Signal signal;};
    static_assert(sizeof(Packet)==24);
    inline static PinChannel* instance{};
    ISteamNetworkingSockets* api{};
    HSteamListenSocket listener{};
    HSteamNetConnection conn{};
    uint64_t owner{},peer{},last{},nextTry{},nextListen{};
    static bool friends(uint64_t id) {
        auto f=steamInterface("SteamFriends017");
        if(!individual(id) || !f) return false;
        using Relationship=int(__thiscall*)(void*,FriendId);
        return reinterpret_cast<Relationship>((*static_cast<void***>(f))[5])(f,FriendId(id))==3;
    }
    void drop() {
        if(conn) api->CloseConnection(conn,1000,"Board closed",false);
        conn=0;peer=0;
    }
    void close() {
        if(instance==this) instance=nullptr;
        drop();
        if(listener) api->CloseListenSocket(listener);
        listener=0;api=nullptr;owner=0;nextTry=nextListen=0;
    }
    static void incoming(SteamNetConnectionStatusChangedCallback_t* ev) {
        auto p=instance;
        auto& info=ev->m_info;
        if(!p || !p->listener || info.m_hListenSocket!=p->listener ||
            info.m_eState!=k_ESteamNetworkingConnectionState_Connecting) return;
        uint64_t id=info.m_identityRemote.GetSteamID64();
        // Resolve crossed connects deterministically.
        if(p->conn && p->peer==id && p->owner>id) p->drop();
        if(p->conn || id==p->owner || !friends(id) || p->api->AcceptConnection(ev->m_hConn)!=k_EResultOK) {
            p->api->CloseConnection(ev->m_hConn,1002,"Unavailable",false);return;
        }
        p->conn=ev->m_hConn;p->peer=id;p->last=GetTickCount64();
    }
    bool listen(uint64_t id,uint64_t now) {
        if(owner!=id) close();
        if(!individual(id)) return false;
        if(listener) return true;
        if(now<nextListen) return false;
        owner=id;nextListen=now+15000;api=sockets();
        SteamNetworkingIdentity me{};
        if(!api || !api->GetIdentity(&me) || me.GetSteamID64()!=owner) return false;
        SteamNetworkingConfigValue_t opt{};
        opt.SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged,reinterpret_cast<void*>(&incoming));
        instance=this;
        listener=api->CreateListenSocketP2P(port,1,&opt);
        return listener!=0;
    }
    void send(uint64_t id,pins::Signal s,uint64_t now) {
        if(!listener || !s.valid() || !individual(id) || id==owner || (conn && peer!=id)) return;
        if(!conn) {
            if(now<nextTry || !friends(id)) return;
            nextTry=now+15000;
            SteamNetworkingIdentity target{};target.SetSteamID64(id);
            conn=api->ConnectP2P(target,port,0,nullptr);
            if(!conn) return;
            peer=id;last=now;
        }
        SteamNetConnectionInfo_t info{};
        if(!api->GetConnectionInfo(conn,&info) || info.m_eState!=k_ESteamNetworkingConnectionState_Connected ||
           info.m_identityRemote.GetSteamID64()!=id) return;
        Packet pkt{0x50445832,1,s};
        api->SendMessageToConnection(conn,&pkt,sizeof(pkt),k_nSteamNetworkingSend_ReliableNoNagle,nullptr);
        last=now;
    }
    template<class Receive> void pump(uint64_t now,Receive receive) {
        if(!listener) return;
        api->RunCallbacks();
        if(!conn) return;
        SteamNetConnectionInfo_t info{};
        if(!api->GetConnectionInfo(conn,&info) || info.m_eState<=0 || info.m_eState>=k_ESteamNetworkingConnectionState_ClosedByPeer ||
           info.m_identityRemote.GetSteamID64()!=peer || now>last+20000) {drop();return;}
        if(info.m_eState!=k_ESteamNetworkingConnectionState_Connected) return;
        for(int i=0;i<8;++i) {
            SteamNetworkingMessage_t* msg=nullptr;
            if(api->ReceiveMessagesOnConnection(conn,&msg,1)<=0) break;
            Packet pkt{};
            if(msg->m_cbSize==sizeof(pkt)) memcpy(&pkt,msg->m_pData,sizeof(pkt));
            msg->Release();
            if(pkt.magic!=0x50445832 || pkt.version!=1 || !pkt.signal.valid() || !friends(peer)) {drop();break;}
            last=now;
            send(peer,receive(peer,pkt.signal),now);
        }
    }
};
}
