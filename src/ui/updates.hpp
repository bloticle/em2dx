#pragma once
#include <windows.h>
#include <cstdio>
#include <string>
#include <mutex>

namespace em2dx::ui::updates {
// The helper returns only a packed version. No network-supplied strings
// or markup ever reach GFx. Polling a child handle never waits on HTTP.
enum Phase { Idle, Checking, Available, Downloading, Queued, Failed };
constexpr unsigned install=96, later=97;
struct Session {
    std::mutex guard;
    HANDLE process{};
    Phase phase=Idle, announced=Idle;
    unsigned version{};
    std::wstring folder;
    bool open=false;
    bool launch(const wchar_t* mode) {
        if(folder.empty()) return false;
        auto file=folder+L"em2dx_update.exe";
        if(GetFileAttributesW(file.c_str())==INVALID_FILE_ATTRIBUTES) return false;
        auto cmd=L"\""+file+L"\" "+mode+L" "+std::to_wstring(GetCurrentProcessId())+L" "+std::to_wstring(version);
        STARTUPINFOW si{sizeof(si)};
        PROCESS_INFORMATION pi{};
        if(!CreateProcessW(file.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                           nullptr,folder.c_str(),&si,&pi)) return false;
        CloseHandle(pi.hThread);
        process=pi.hProcess;
        return true;
    }
    void start(const wchar_t* ini) {
        std::lock_guard lock(guard);
        folder=ini;
        folder.resize(folder.rfind(L'\\')+1);
        if(process || !launch(L"--check")) return;
        phase=Checking;
        // At bootstrap the player cannot have entered a save yet. A slow
        // network falls back to the normal non-blocking Options notification.
        if(WaitForSingleObject(process,5000)!=WAIT_OBJECT_0) return;
        poll();
        if(phase!=Available || !launch(L"--prompt")) return;
        DWORD result=1;
        if(WaitForSingleObject(process,INFINITE)==WAIT_OBJECT_0)
            GetExitCodeProcess(process,&result);
        CloseHandle(process);
        process=nullptr;
        phase=Idle;
        // The helper returns this only after a verified installer has started.
        if(result==0x2b000000u) ExitProcess(0);
    }
    void poll() {
        if(!process || WaitForSingleObject(process,0)!=WAIT_OBJECT_0) return;
        DWORD status=1;
        GetExitCodeProcess(process,&status);
        CloseHandle(process);process=nullptr;
        if(phase==Checking) {
            version=status&0xffffff;
            phase=(status>>24)==0x2a && version?Available:Idle;
        } else phase=status==0?Queued:Failed;
    }
    bool offer() {
        std::lock_guard lock(guard);
        poll();
        return phase==Available || phase==Failed;
    }
    Phase notice(Phase consumed=Idle) {
        std::lock_guard lock(guard);
        if(consumed==Idle) poll();
        if(phase==announced || phase==Idle || phase==Checking) return Idle;
        if(consumed==phase) announced=phase;
        return phase;
    }
    // Both shell movies use command 8 for the original EM2DX entry.
    // A dismissal goes straight through to settings for this session.
    bool route(unsigned& command, bool root) {
        if(!open) {
            if(root && command==8 && offer()) {open=true;return true;}
            return command==install || command==later;
        }
        open=false;
        if(command!=install && command!=later) return false;
        std::lock_guard lock(guard);
        announced=Idle;
        if(command==later) phase=Idle;
        else if(phase==Available || phase==Failed)
            phase=launch(L"--queue")?Downloading:Failed;
        command=8;
        return false;
    }
    template<class Sink> void status(Sink& sink,bool entry,bool categories) {
        if(entry && offer()) sink.string("em2dx","EM2DX Update");
        if(categories) {
            std::lock_guard lock(guard);
            poll();
            if(phase==Downloading) sink.string("heading","Downloading Update");
            if(phase==Queued) sink.string("heading","Installing on Exit");
            if(phase==Failed) sink.string("heading","Download Failed");
        }
    }
    template<class Sink> void populate(Sink& sink) {
        std::lock_guard lock(guard);
        char title[64]{};
        sprintf_s(title,"EM2DX  %u.%u.%u",version>>16,(version>>8)&255,version&255);
        sink.string("heading",title);
        sink.number("pg",9);sink.number("go",0);sink.number("dg",0);
        sink.number("returnTo",later);sink.string("back","Back");
        sink.number("hx",465);
        sink.string("h0","<p align='center'><font face='Sweater School Xb' size='21' color='#E6F5FF'>Update available</font></p>");
        for(unsigned i=0;i<17;++i) {
            char key[8];
            sprintf_s(key,"v%u",i);sink.boolean(key,i==11 || i==12);
            key[0]='l';sink.string(key,i==11?"Install on Exit":i==12?"Later":"");
            key[0]='i';sink.number(key,i==11?install:i==12?later:0);
            key[0]='d';
            if(i<5) sink.boolean(key,false);
            else if(i<9) sink.number(key,0);
        }
        sink.number("rows",1);sink.number("a0",11);sink.number("b0",12);
    }
};
inline Session session;
}

