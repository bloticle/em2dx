#pragma once
#include <windows.h>
#include <steam/isteamnetworkingsockets.h>
#if defined(EM2DX_ALLY_TEST) && defined(EM2DX_TRAVEL_TEST) && defined(EM2DX_NET_TEST)
#include "../core/twin_test.hpp"
#endif
#include <cstdint>

namespace em2dx::net {
// DEM2 ships an older steam_api. Reuse its initialized user and pipe,
// leaving callback dispatch and SteamAPI_Shutdown to the game.
inline void* steamInterface(const char* version) {
    using Factory=void*(__cdecl*)(const char*,int*);
    using Handle=int(__cdecl*)();
    using Generic=void*(__thiscall*)(void*,int,int,const char*);
    auto api=GetModuleHandleW(L"steam_api.dll");
    auto client=GetModuleHandleW(L"steamclient.dll");
    if (!api || !client) return nullptr;
    auto user=reinterpret_cast<Handle>(GetProcAddress(api,"SteamAPI_GetHSteamUser"));
    auto pipe=reinterpret_cast<Handle>(GetProcAddress(api,"SteamAPI_GetHSteamPipe"));
    auto factory=reinterpret_cast<Factory>(GetProcAddress(client,"CreateInterface"));
    if (!factory || !user || !pipe || !user() || !pipe()) return nullptr;
    auto self=factory("SteamClient020",nullptr);
    if (!self) return nullptr;
    // ISteamClient020::GetISteamGenericInterface
    auto get=reinterpret_cast<Generic>((*static_cast<void***>(self))[12]);
    return get(self,user(),pipe(),version);
}
inline ISteamNetworkingSockets* sockets() {
    return static_cast<ISteamNetworkingSockets*>(steamInterface(STEAMNETWORKINGSOCKETS_INTERFACE_VERSION));
}
inline bool individual(uint64_t id) {
    return id>>32==0x01100001 && uint32_t(id)!=0;
}
class SteamLink {
    ISteamNetworkingSockets* api_{};
    HSteamListenSocket listen_{};
    HSteamNetConnection conn_{};
    uint64_t allowed_{};
    static constexpr int port=56;
    inline static SteamLink* host_{};
    static void incoming(SteamNetConnectionStatusChangedCallback_t* change) {
        auto* h=host_;
        const auto& info=change->m_info;
        if (!h || !h->listen_ || info.m_hListenSocket!=h->listen_ ||
            info.m_eState!=k_ESteamNetworkingConnectionState_Connecting) return;
        if (h->conn_ || info.m_identityRemote.GetSteamID64()!=h->allowed_ ||
            h->api_->AcceptConnection(change->m_hConn)!=k_EResultOK) {
            h->api_->CloseConnection(change->m_hConn,1002,"Unavailable",false);
            return;
        }
        h->conn_=change->m_hConn;
    }
public:
    SteamLink()=default;
    SteamLink(const SteamLink&)=delete;
    SteamLink& operator=(const SteamLink&)=delete;
    bool open(bool host,uint64_t peer) {
        if (listen_ || conn_ || !individual(peer) || (host && host_)) return false;
        api_=sockets();
        SteamNetworkingIdentity me{};
        if (!api_ || !api_->GetIdentity(&me) || !individual(me.GetSteamID64())) return false;
#if !defined(EM2DX_STEAM_SELF_TEST) && !defined(EM2DX_NET_TEST)
        if (me.GetSteamID64()==peer) return false;
#endif
        allowed_=peer;
        api_->InitAuthentication();
#if defined(EM2DX_ALLY_TEST) && defined(EM2DX_TRAVEL_TEST) && defined(EM2DX_NET_TEST)
        if (twinTest()) {
            // Only a signed-in peer on this machine. Leave the normal
            // Steam identity checks, callback and message path intact.
            if (peer!=me.GetSteamID64()) return false;
            SteamNetworkingIPAddr addr{};
            const bool proxy=!host && GetEnvironmentVariableW(L"EM2DX_QA_WAN",nullptr,0);
            addr.SetIPv4(0x7f000001,proxy?39557:39556);
            if (host) {
                SteamNetworkingConfigValue_t opt{};
                opt.SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged,reinterpret_cast<void*>(&incoming));
                listen_=api_->CreateListenSocketIP(addr,1,&opt);
                if (listen_) host_=this;
                return listen_!=0;
            }
            conn_=api_->ConnectByIPAddress(addr,0,nullptr);
            return conn_!=0;
        }
#endif
        if (host) {
            SteamNetworkingConfigValue_t opt{};
            opt.SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged,reinterpret_cast<void*>(&incoming));
            listen_=api_->CreateListenSocketP2P(port,1,&opt);
            if (listen_) host_=this;
            return listen_!=0;
        }
        SteamNetworkingIdentity target{};
        target.SetSteamID64(peer);
        conn_=api_->ConnectP2P(target,port,0,nullptr);
        return conn_!=0;
    }
    enum Status { Pending, Connected, Lost, Ended };
    Status status() const {
        // DEM2's legacy SteamAPI_RunCallbacks does not dispatch the
        // networking interface's per-listener callback on this build.
        if (api_) api_->RunCallbacks();
        if (!conn_) return listen_?Pending:Lost;
        SteamNetConnectionInfo_t i{};
        if (!api_->GetConnectionInfo(conn_,&i)) return Lost;
        switch (i.m_eState) {
            case k_ESteamNetworkingConnectionState_Connecting:
            case k_ESteamNetworkingConnectionState_FindingRoute:return Pending;
            case k_ESteamNetworkingConnectionState_Connected:
                return !allowed_ || i.m_identityRemote.GetSteamID64()==allowed_ ? Connected : Lost;
            case k_ESteamNetworkingConnectionState_ClosedByPeer:
                return i.m_eEndReason==1000?Ended:Lost;
            default:return Lost;
        }
    }
    bool metrics(int& ping,float& quality) const {
        SteamNetConnectionRealTimeStatus_t info{};
        if (!api_ || !conn_ ||
            api_->GetConnectionRealTimeStatus(conn_,&info,0,nullptr)!=k_EResultOK ||
            info.m_eState!=k_ESteamNetworkingConnectionState_Connected) return false;
        ping=info.m_nPing;
        quality=info.m_flConnectionQualityLocal;
        return true;
    }
    bool send(const void* data,unsigned size,bool reliable) {
        const int flags=reliable?k_nSteamNetworkingSend_ReliableNoNagle:k_nSteamNetworkingSend_UnreliableNoNagle;
        return api_->SendMessageToConnection(conn_,data,size,flags,nullptr)==k_EResultOK;
    }
    template<class Receive> bool drain(Receive receive,bool* backlog=nullptr) {
        if (backlog) *backlog=false;
        for (int i=0;i<64;++i) {
            SteamNetworkingMessage_t* msg=nullptr;
            int n=api_->ReceiveMessagesOnConnection(conn_,&msg,1);
            if (n<=0) return n==0;
            const bool ok=receive(msg->m_pData,msg->m_cbSize);
            msg->Release();
            if (!ok) return false;
        }
        if (backlog) *backlog=true;
        return true;
    }
    void close(bool retry=false) {
        if (host_==this) host_=nullptr;
        if (conn_) api_->CloseConnection(conn_,retry?1001:1000,retry?"Resync":"Session ended",false);
        if (listen_) api_->CloseListenSocket(listen_);
        conn_=0;listen_=0;allowed_=0;api_=nullptr;
    }
    static bool loopback(SteamLink& a,SteamLink& b) {
        auto api=sockets();
        if (!api || &a==&b || a.conn_ || b.conn_ || a.listen_ || b.listen_) return false;
        a.api_=b.api_=api;
        return api->CreateSocketPair(&a.conn_,&b.conn_,true,nullptr,nullptr);
    }
};
}
