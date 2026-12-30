#pragma once
#include <string>
#include <string_view>
#include "host_actions.hpp"
#include <cstdio>
#include "../core/hook.hpp"
#include "../core/flight_recorder.hpp"
#include <windows.h>
#include <intrin.h>

namespace em2dx::coop::mapping {
// The options utility can write InputMappings_User.xml at any time.
// Augment the actual file selected by the PC game, never replace that file.
inline bool merge(std::string& base,std::string_view extra) {
    using S=std::string_view;
    if (base.find('\0')!=S::npos || extra.find('\0')!=S::npos) return false;
    for (const char* ctx:{"MainGame","Menu"}) {
        const std::string key=std::string("<context name=\"")+ctx+"\"";
        auto a=base.find(key), b=extra.find(key);
        if (a==S::npos || b==S::npos) return false;
        auto end=base.find("</context>",a), stop=extra.find("</context>",b);
        if (end==S::npos || stop==S::npos) return false;
        std::string additions;
        while ((b=extra.find("<action name=\"",b))<stop) {
            const auto quote=extra.find('"',b+14), close=extra.find("</action>",b);
            if (close>=stop || quote>=close) return false;
            auto item=extra.substr(b,close+9-b);
            if (item.find("player=\"PlayerTwo\"")==S::npos || item.find("<win32 ")==S::npos ||
                item.find("<action ",1)!=S::npos) return false;
            if (base.find(extra.substr(b,quote+1-b),a)>=end) {
                additions.append(item);
                additions.append("\r\n    ");
            }
            b=close+9;
        }
        base.insert(end,additions);
    }
    return base.find("name=\"Movement2\"")!=S::npos && base.find("name=\"MouseCursor2\"")!=S::npos &&
           base.find("name=\"Jump2\"")!=S::npos;
}
inline bool read(const char* path,std::string& data) {
    FILE* f=nullptr;
    if (!path || fopen_s(&f,path,"rb") || !f) return false;
    auto n=fseek(f,0,SEEK_END)?-1L:ftell(f);
    if (n<=0 || n>1024*1024 || fseek(f,0,SEEK_SET)) { fclose(f); return false; }
    data.resize(n);
    bool ok=fread(data.data(),1,data.size(),f)==data.size();
    fclose(f);
    return ok;
}
inline InlineHook hook;
inline uintptr_t caller;
using Load=uintptr_t(__thiscall*)(void*,const char*);
inline uintptr_t __fastcall onLoad(void* self,void*,const char* path) {
    auto original=hook.original<Load>();
    if (reinterpret_cast<uintptr_t>(_ReturnAddress())!=caller) return original(self,path);
    std::string base,extra;
    const bool selected=read(path,base);
    hostActions.load(base);
    if (!selected || !read("em2dx_coop.xml",extra) || !merge(base,extra)) {
        log_line("COOP: loading unmodified input file");
        return original(self,path);
    }
    // Synchronous XML parse. Create a private file beside the executable
    // so the engine resolves it in the same way as InputMappings.xml.
    char tmp[80];
    sprintf_s(tmp,"em2dx_input_%lu.xml",GetCurrentProcessId());
    auto h=CreateFileA(tmp,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY,nullptr);
    if (h==INVALID_HANDLE_VALUE) return original(self,path);
    DWORD n=0;
    bool ok=WriteFile(h,base.data(),DWORD(base.size()),&n,nullptr) && n==base.size();
    CloseHandle(h);
    auto result=original(self,ok?tmp:path);
    DeleteFileA(tmp);
    log_line("COOP: input merged=%d size=%lu",ok,n);
    return result;
}
inline bool install(uintptr_t delta) {
    caller=delta+0xed6ecb;
    auto at=reinterpret_cast<void*>(delta+0xa166a0);
    return !memcmp(at,"\x8b\x54\x24\x04\x83\xec\x10",7) &&
        !memcmp(reinterpret_cast<void*>(caller-5),"\xe8\xd5\xf7\xb3\xff",5) &&
        hook.install(at,onLoad,7);
}
}
