#pragma once
#include "../net/arcade.hpp"
#include <atomic>
#include <cstdio>
#include <mutex>
namespace em2dx::arcade {
struct BoardView {
    unsigned times[3]{};
    char names[3][15]{};
    const char* status{};
};
struct Display {
    std::atomic<unsigned> unlocked{},nearest{},mode{},active{},play{},fetch{},post{};
    std::atomic<bool> inside{},host{},stop{};
    std::mutex lock;
    Records records{};
    BoardView world[9]{};
    unsigned last{},lastMs{};
    const char* notice{};
    void message(const char* s) {
        std::lock_guard guard(lock);
        last=lastMs=0;notice=s;
    }
    // Called by the game thread only, after the normal HUD has returned.
    bool banner(char (&title)[64],char (&body)[128]) {
        std::lock_guard guard(lock);
        if(last && last<=3 && lastMs) {
            strcpy_s(title,games[last-1].title);
            sprintf_s(body,"%02u:%02u.%03u    %s",lastMs/60000,lastMs/1000%60,lastMs%1000,
                notice?notice:"Challenge complete");
        } else if(notice) {
            strcpy_s(title,"Penny Arcade");
            strcpy_s(body,notice);
        } else return false;
        return true;
    }
};
inline Display menu;
inline constexpr unsigned QuitRun=38;
// A separate score sheet on the native parchment. Filter arrows browse
// the nine boss/party pairings. Reading a board never submits a score.
struct ScoreSheet {
    bool world{},confirm{};
    unsigned slot{},revision{};
    const char* lastStatus{};
    char filter[80]{},ranks[200]{},action[96]{};
    const char* interact(unsigned key) {
        if(key==11) return filter;
        if(key==12) return action;
        if(key==13) return ranks;
        std::lock_guard guard(menu.lock);
        if(key==10) {*this={};slot=menu.mode%3;}
        if(key==7 && revision>1 && lastStatus==menu.world[slot].status) return nullptr;
        if(key==8 || key==9) {
            slot=(slot+(key==8?8:1))%9;
            confirm=false;
            if(world) menu.fetch=slot+1;
        }
        auto& global=menu.world[slot];
        auto& local=menu.records.best[slot];
        if(key==14 || key==15) {
            world=!world;confirm=false;
            if(world) menu.fetch=slot+1;
        }
        if(key<6) {
            if(!world) {world=true;menu.fetch=slot+1;}
            else if(!local.ms[0]) world=false;
            else if(!confirm) confirm=true;
            else {menu.post=slot+1;confirm=false;}
        }
        lastStatus=global.status;
        ++revision;
        sprintf_s(filter,"%s  /  %s",games[slot/3].title,modes[slot%3]);
        char row[3][55]{};
        for(unsigned i=0;i<3;++i) {
            auto ms=world?global.times[i]:local.ms[i];
            if(ms) sprintf_s(row[i],"%u     %s    %02u:%02u.%03u",i+1,world?global.names[i]:"",ms/60000,ms/1000%60,ms%1000);
            else sprintf_s(row[i],"%u        --:--.---",i+1);
        }
        sprintf_s(ranks,"%s\r\r%s\r\r%s",row[0],row[1],row[2]);
        if(!world) strcpy_s(action,"Select to view global times");
        else if(confirm) strcpy_s(action,"Post personal best to Steam? Select again to confirm.");
        else sprintf_s(action,"%s   /   %s",lastStatus?lastStatus:"Loading...",local.ms[0]?"Select to post best":"Select for local times");
        return world?"Global High Scores":"Local High Scores";
    }
};
inline ScoreSheet sheet;
inline std::atomic<bool> browsing{};
}
