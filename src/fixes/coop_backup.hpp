#pragma once
#include "../net/backup_poll.hpp"
#include "../net/steam_link.hpp"
#include "../core/flight_recorder.hpp"

namespace em2dx::coop::online {
struct SessionCopies {
    using Copies=net::backup::Copies;
    using Opening=net::backup::Opening;
    Copies copies;
    net::backup::BackgroundPoll worker;
    Copies::Status status{Copies::Missing};
    uint64_t next{},lastPoll{},verifiedCheckpoint{};
    bool enabled{},reported{};

    void poll(uint64_t now,bool opening=false,bool force=false) noexcept {
        if (!enabled || (!worker.pending() && now<next)) return;
        try {
            if (worker.pending()) {
                if (!worker.collect(copies,status,force || opening)) return;
            } else {
                lastPoll=now;
                verifiedCheckpoint=0;
                // Only periodic polls can be deferred. Opening and party
                // recovery must check the source before authorizing a move.
                if (!opening && !force && worker.start(copies)) return;
                status=copies.poll();
            }
            verifiedCheckpoint=copies.identity;
            next=now+(status==Copies::Pending || (opening && !verifiedCheckpoint)?300:5000);
            if (status==Copies::Saved) {
                log_line("ONLINE: verified local recovery copy in %s",
                         twinTest()?"isolated QA folder":copies.fallback()?"game folder":"local app data");
                reported=false;
            } else if ((status==Copies::Error || status==Copies::Missing) && !reported) {
                log_line("ONLINE: checkpoint copy unavailable, previous backups retained");
                reported=true;
            }
        } catch (...) {
            status=Copies::Error;
            next=now+5000;
            copies.identity=copies.stableSource=0;
            if (!reported) log_line("ONLINE: recovery storage unavailable, will retry");
            reported=true;
        }
    }
    uint64_t recheck(uint64_t now) noexcept {
        // Do not count two polls from the same game frame as stable reads.
        if (worker.pending()) poll(now,false,true);
        if (lastPoll!=now && verifiedCheckpoint) next=0;
        poll(now,false,true);
        return verifiedCheckpoint;
    }
    void start(uint64_t now) noexcept {
        // Never let an old session publish after the new one starts.
        worker.collect(copies,status,true);
        *this={};
        try {
            auto steam=GetModuleHandleW(L"steamclient.dll");
            auto api=net::sockets();
            SteamNetworkingIdentity user{};
            wchar_t client[MAX_PATH]{},root[MAX_PATH]{},game[MAX_PATH]{};
            DWORD n=steam?GetModuleFileNameW(steam,client,MAX_PATH):0;
            DWORD count=GetEnvironmentVariableW(L"LOCALAPPDATA",root,MAX_PATH);
            DWORD exe=GetModuleFileNameW(nullptr,game,MAX_PATH);
            if (!n || n>=MAX_PATH || !api || !api->GetIdentity(&user) ||
                !net::individual(user.GetSteamID64())) {
                log_line("ONLINE: Steam recovery folder not identified");
                return;
            }
            namespace fs=std::filesystem;
            uint32_t id=uint32_t(user.GetSteamID64());
            auto remote=fs::path(client).parent_path()/L"userdata"/std::to_wstring(id)/L"245300"/L"remote";
            fs::path primary,alternate;
            if (count && count<MAX_PATH) primary=fs::path(root)/L"em2dx"/L"OnlineBackup";
            if (exe && exe<MAX_PATH) alternate=fs::path(game).parent_path()/L"em2dx"/L"OnlineBackup";
            if (twinTest()) {
                if (alternate.empty()) return;
                primary=alternate;
                alternate.clear();
            }
            copies.begin(remote,primary,id,alternate);
            enabled=true;
            poll(now,true);
        } catch (...) {log_line("ONLINE: backup directory unavailable");}
    }
};
}
