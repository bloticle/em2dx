#pragma once
#include "steam_link.hpp"
namespace em2dx::pins {
inline uint64_t account() {
    SteamNetworkingIdentity id{};
    auto api=net::sockets();
    if(!api || !api->GetIdentity(&id) || !net::individual(id.GetSteamID64())) return 0;
    // ISteamUser::BLoggedOn. Socket identity alone survives offline mode.
    auto user=net::steamInterface("SteamUser023");
    if(!user) user=net::steamInterface("SteamUser021");
    if(!user || !reinterpret_cast<bool(__thiscall*)(void*)>((*static_cast<void***>(user))[1])(user)) return 0;
    return id.GetSteamID64();
}
}
