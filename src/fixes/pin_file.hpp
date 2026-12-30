#pragma once
#include "../net/pins.hpp"
#include <windows.h>
#include <filesystem>
#include <string>
namespace em2dx::pins {
// One process per wallet. Never turn an unreadable journal into a new account.
struct Mail {
    uint64_t peer{};
    Signal signal{};
    unsigned incoming{},notice{};
    bool valid(const Wallet& w) const {
        if(notice>4 || incoming>1 || (notice==4 && (incoming || signal.op!=Op::Offer || !peer))) return false;
        if(!peer) return !signal.serial && signal.op==Op::Empty && !incoming;
        return !w.partner && w.linked && peer!=w.owner && signal.valid() &&
               (signal.op==Op::Offer || (!incoming && (signal.op==Op::Cancel || signal.op==Op::Decline)));
    }
};
class File {
    std::filesystem::path path,temp;
    HANDLE lock=INVALID_HANDLE_VALUE;
    uint64_t owner{};
    struct Record {
        uint64_t format=0x31534e4950584445ull;
        Wallet data{};
        Mail mail{};
        uint64_t check{};
        uint64_t checksum(bool legacy=false) const {
            auto p=reinterpret_cast<const unsigned char*>(this)+offsetof(Record,data);
            uint64_t sum=14695981039346656037ull;
            for(size_t i=0;i<sizeof(data)+(legacy?0:sizeof(mail));++i) sum=(sum^p[i])*1099511628211ull;
            return sum;
        }
    };
public:
    File()=default;
    File(const File&)=delete;
    File& operator=(const File&)=delete;
    ~File(){close();}
    void close() {
        if(lock!=INVALID_HANDLE_VALUE) CloseHandle(lock);
        lock=INVALID_HANDLE_VALUE;owner=0;mail={};
    }
    Mail mail{};
    bool save(const Wallet& w,Mail next) {
        if(lock==INVALID_HANDLE_VALUE || w.owner!=owner || !w.valid() || !next.valid(w)) return false;
        Record r{};r.format+=1;r.data=w;r.mail=next;r.check=r.checksum();
        HANDLE h=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(h==INVALID_HANDLE_VALUE) return false;
        DWORD n{};
        bool ok=WriteFile(h,&r,sizeof(r),&n,nullptr) && n==sizeof(r) && FlushFileBuffers(h);
        CloseHandle(h);
        if(!ok || !MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return false;
        mail=next;
        return true;
    }
    bool save(const Wallet& w) {return save(w,mail);}
    bool open(const std::filesystem::path& dir,uint64_t id,uint32_t today,Wallet& w) noexcept {
        close();
        try {
            if(dir.empty() || !id || !today) return false;
            std::filesystem::create_directories(dir);
            path=dir/(L"pins-"+std::to_wstring(id)+L".dat");
            temp=path;temp+=L".tmp";
            auto key=path;key+=L".lock";
            lock=CreateFileW(key.c_str(),GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(lock==INVALID_HANDLE_VALUE) return false;
            owner=id;
            HANDLE h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(h==INVALID_HANDLE_VALUE) {
                if(GetLastError()==ERROR_FILE_NOT_FOUND) {
                    Wallet fresh{};fresh.owner=id;fresh.day=today;
                    if(save(fresh)) {w=fresh;return true;}
                }
            } else {
                Record r{};LARGE_INTEGER size{};DWORD n{};
                constexpr DWORD old=sizeof(Record)-sizeof(Mail);
                bool ok=GetFileSizeEx(h,&size) && (size.QuadPart==old || size.QuadPart==sizeof(r)) &&
                    ReadFile(h,&r,DWORD(size.QuadPart),&n,nullptr) && n==size.QuadPart;
                CloseHandle(h);
                const bool legacy=n==old;
                if(legacy) {r.check=r.mail.peer;r.mail={};}
                if(ok && r.format==Record{}.format+!legacy && r.data.owner==id &&
                   r.check==r.checksum(legacy) && r.data.valid() && r.mail.valid(r.data)) {
                    w=r.data;mail=r.mail;return true;
                }
            }
        } catch(...) {}
        close();return false;
    }
};
}
