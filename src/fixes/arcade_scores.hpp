#pragma once
#include "../ui/arcade_menu.hpp"
#include "../net/steam_friends.hpp"
#include <filesystem>
#include <fstream>

namespace em2dx::arcade {
// No Steam save slot or campaign flags are used as score storage.
struct ScoreFile {
    std::filesystem::path file;
    bool loaded{};
    void load() noexcept {
        if(loaded) return;
        loaded=true;
        try {
            wchar_t dir[MAX_PATH]{};
            auto n=GetEnvironmentVariableW(L"LOCALAPPDATA",dir,MAX_PATH);
            if(!n || n>=MAX_PATH) return;
            auto path=std::filesystem::path(dir)/L"em2dx"/L"arcade-v1.dat";
            Records data{};
            if(std::filesystem::exists(path)) {
                std::ifstream in(path,std::ios::binary);
                if(!in.read(reinterpret_cast<char*>(&data),sizeof(data)) || in.peek()!=EOF || !data.valid()) return;
            }
            std::lock_guard guard(menu.lock);
            file=path;menu.records=data;
        } catch(...) {file.clear();}
    }
    void finish(unsigned game,unsigned mode,unsigned ms) noexcept {
        if(game>=3 || mode>Online || !ms || ms>maxMs) return;
        load();
        std::lock_guard guard(menu.lock);
        menu.last=game+1;menu.lastMs=ms;
        menu.notice=nullptr;
        if(!menu.records.best[board(game,mode)].add(ms)) return;
        menu.notice="Time kept for this session";
        if(file.empty()) return;
        try {
            std::filesystem::create_directories(file.parent_path());
            auto tmp=file;tmp+=L".tmp";
            std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
            out.write(reinterpret_cast<const char*>(&menu.records),sizeof(Records));
            out.close();
            if(out && MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
                menu.notice="Local leaderboard updated";
        } catch(...) {}
    }
};
inline ScoreFile scores;

// The same SteamUtils010 polling path as Room. Browsing is read-only.
// Only Post Best issues FindOrCreate and KeepBest (ascending milliseconds).
struct SteamScores {
    void *stats{},*utils{},*friends{};
    uint64_t call{},since{},handle{};
    unsigned slot{},score{};
    enum Stage { Find, Upload, Download } stage{};
    struct Found {uint64_t id;bool found;};
    struct Uploaded {bool success;uint64_t id;int score;bool changed;int rank,prior;};
    struct Downloaded {uint64_t id,entries;int count;};
    struct Entry {uint64_t user;int rank,ms,details;uint64_t ugc;};
    static_assert(sizeof(Found)==16 && sizeof(Uploaded)==32 && sizeof(Downloaded)==24 && sizeof(Entry)==32);
    template<class R,class... T> static R invoke(void* obj,int i,T... args) {
        return reinterpret_cast<R(__thiscall*)(void*,T...)>((*static_cast<void***>(obj))[i])(obj,args...);
    }
    void done(const char* status,BoardView view={}) {
        std::lock_guard guard(menu.lock);
        view.status=status;menu.world[slot]=view;call=0;
    }
    template<class T> bool read(int id,T& data) {
        bool failed=false;
        return invoke<bool>(utils,13,call,static_cast<void*>(&data),int(sizeof(data)),id,&failed) && !failed;
    }
    void download() {
        stage=Download;
        call=invoke<uint64_t>(stats,28,handle,0,1,3);
    }
    void poll(uint64_t now) {
        if(!call) {
            unsigned post=menu.post.exchange(0);
            unsigned choice=post?post:menu.fetch.exchange(0);
            if(!choice || choice>9) return;
            slot=choice-1;since=now;stage=Find;
            {
                std::lock_guard guard(menu.lock);
                score=post?menu.records.best[slot].ms[0]:0;
            }
            {std::lock_guard guard(menu.lock);menu.world[slot].status="Loading...";}
            stats=net::steamInterface("STEAMUSERSTATS_INTERFACE_VERSION012");
            utils=net::steamInterface("SteamUtils010");
            friends=net::steamInterface("SteamFriends017");
            if(!stats || !utils || !friends) return done("Steam unavailable");
            char name[64]{};
            sprintf_s(name,"EM2DX_Arcade_v1_%u_%u",slot/3,slot%3);
            call=score?invoke<uint64_t>(stats,22,name,1,3):invoke<uint64_t>(stats,23,name);
        } else {
            bool failed=false;
            if(now-since>20000) return done("Steam timeout");
            if(!invoke<bool>(utils,11,call,&failed)) return;
            if(failed) return done("Steam unavailable");
            if(stage==Find) {
                Found result{};
                if(!read(1104,result)) return done("Lookup failed");
                if(!result.found || !result.id) return done(score?"Posting unavailable":"No board yet");
                handle=result.id;
                if(invoke<int>(stats,26,handle)!=1 || invoke<int>(stats,27,handle)!=3)
                    return done("Incompatible board");
                if(score) {
                    stage=Upload;
                    call=invoke<uint64_t>(stats,31,handle,1,int(score),static_cast<const int*>(nullptr),0);
                } else download();
            } else if(stage==Upload) {
                Uploaded result{};
                if(!read(1106,result) || !result.success || result.id!=handle) return done("Posting failed");
                download();
            } else {
                Downloaded result{};
                if(!read(1105,result) || result.id!=handle || result.count<0 || result.count>3)
                    return done("Download failed");
                BoardView view{};
                for(int i=0;i<result.count;++i) {
                    Entry row{};
                    if(!invoke<bool>(stats,30,result.entries,i,&row,static_cast<int*>(nullptr),0) ||
                       row.ms<1 || unsigned(row.ms)>maxMs || !net::individual(row.user)) continue;
                    view.times[i]=unsigned(row.ms);
                    auto name=invoke<const char*>(friends,7,net::FriendId(row.user));
                    unsigned n=0;
                    if(name) while(n<14 && name[n]) {
                        char c=name[n];
                        view.names[i][n++]=c>=32 && c<=126 && c!='<' && c!='>' && c!='&'?c:'?';
                    }
                    if(!n) strcpy_s(view.names[i],"Player");
                }
                return done(score?"Best submitted":result.count?"Steam":"No times yet",view);
            }
        }
        if(!call) done("Steam unavailable");
    }
};
inline SteamScores steam;
}
