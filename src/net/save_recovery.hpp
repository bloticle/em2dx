#pragma once
#include <windows.h>
#include "checkpoint.hpp"
#include <filesystem>
#include <array>
#include <vector>
#include <cstdint>
#include <string>
#include <algorithm>
#include <cstring>

namespace em2dx::net::backup {
namespace fs=std::filesystem;
using Bytes=std::vector<uint8_t>;
inline constexpr const wchar_t* names[]={L"SAVEGAME",L"QUESTS",L"FOTOALBM",L"FOTOROLL",L"OPTIONS"};
constexpr size_t limit=16*1024*1024;
inline bool read(const fs::path& path,Bytes& b) {
    auto h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                       nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    if (h==INVALID_HANDLE_VALUE) return false;
    struct Close {HANDLE h; ~Close(){CloseHandle(h);}} close{h};
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h,&size) || !size.QuadPart || size.QuadPart>limit) return false;
    b.resize(size_t(size.QuadPart));
    DWORD n{};
    return ReadFile(h,b.data(),DWORD(b.size()),&n,nullptr) && n==b.size();
}
inline uint64_t digest(const Bytes& b) {
    uint64_t result=14695981039346656037ull;
    for (auto v:b) result=(result^v)*1099511628211ull;
    return result;
}
// This deliberately has no function which writes to Steam userdata.
// Compare the complete five-file sample before publishing a recovery copy.
class Copies {
    fs::path source,primary,alternate,latest;
    uint32_t account{};
    uint64_t last{},seenSave{};
    Bytes pending;
    static void append(Bytes& b,uint32_t n) {
        for (int j=0;j<4;j++) b.push_back(uint8_t(n>>(j*8)));
    }
    fs::path destination(const fs::path& dir,bool repair) const {
        if (latest.empty()) return dir/L"before-session.em2bak";
        if (repair && dir==latest.parent_path()) return latest;
        fs::path oldest;
        auto stamp=fs::file_time_type::max();
        for (unsigned i=0;i<5;i++) {
            auto path=dir/(L"checkpoint-"+std::to_wstring(i)+L".em2bak");
            if (!fs::exists(path)) return path;
            if (path==latest) continue;
            auto time=fs::last_write_time(path);
            if (oldest.empty() || time<stamp) {oldest=path;stamp=time;}
        }
        return oldest;
    }
    bool store(const fs::path& dir,const Bytes& data,bool repair) {
        if (dir.empty()) return false;
        try {
            fs::create_directories(dir);
            // An installation on a different volume can still save a copy
            // if the Windows profile hits its quota or runs out of space.
            ULARGE_INTEGER free{};
            if (GetDiskFreeSpaceExW(dir.c_str(),&free,nullptr,nullptr) &&
                free.QuadPart<data.size()) return false;
            auto dest=destination(dir,repair);
            auto tmp=dest;
            tmp+=L"."+std::to_wstring(GetCurrentProcessId())+L"."+
                 std::to_wstring(GetTickCount64())+L".partial";
            auto h=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
            if (h==INVALID_HANDLE_VALUE) return false;
            DWORD n{};
            const bool written=WriteFile(h,data.data(),DWORD(data.size()),&n,nullptr) &&
                               n==data.size() && FlushFileBuffers(h);
            CloseHandle(h);
            struct Cleanup {
                const fs::path& path;
                bool moved{};
                ~Cleanup(){if (!moved) DeleteFileW(path.c_str());}
            } cleanup{tmp};
            Bytes buf;
            if (!written || !read(tmp,buf) || buf!=data ||
                !MoveFileExW(tmp.c_str(),dest.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
                return false;
            cleanup.moved=true;
            latest=std::move(dest);
            return true;
        } catch (const fs::filesystem_error&) {return false;}
    }
public:
    // A stable SAVEGAME lets peers compare the initial checkpoint markers.
    // Only an independently rechecked archive may authorize a forced wipe.
    uint64_t stableSource{},identity{};
    bool observed{};
    bool fallback() const {return !latest.empty() && latest.parent_path()==alternate;}
    void begin(const fs::path& remote,const fs::path& local,uint32_t user,const fs::path& backup={}) {
        *this={};
        source=remote;
        if (!local.empty()) primary=local/std::to_wstring(user);
        if (!backup.empty()) alternate=backup/std::to_wstring(user);
        account=user;
    }
    enum Status {Missing,Unchanged,Pending,Saved,Error};
    Status poll() {
        stableSource=identity=0;
        if (!account) return Missing;
        Bytes data{'E','M','2','B','A','K','0','1'},buf;
        append(data,account);
        uint64_t key{};
        for (auto name:names) {
            if (!read(source/name,buf) || data.size()+buf.size()+12>limit) {
                if (name==names[0]) {
                    seenSave=0;
                    // Empty or locked files during an autosave must not look
                    // like a profile that has never had a SAVEGAME.
                    if (GetFileAttributesW((source/name).c_str())!=INVALID_FILE_ATTRIBUTES) observed=true;
                }
                pending.clear();
                return Missing;
            }
            if (name==names[0]) {
                observed=true;
                key=checkpoint::identity({reinterpret_cast<const char*>(buf.data()),buf.size()});
                if (!key) {seenSave=0;pending.clear();return Error;}
                const auto hash=digest(buf);
                if (seenSave && seenSave==hash) stableSource=key;
                seenSave=hash;
            }
            append(data,uint32_t(buf.size()));
            data.insert(data.end(),buf.begin(),buf.end());
        }
        const auto hash=digest(data);
        const bool repair=!latest.empty() && last==hash;
        append(data,uint32_t(hash));append(data,uint32_t(hash>>32));
        // A matching in-memory hash is not proof the file still exists.
        if (repair && read(latest,buf) && buf==data) {
            pending.clear();
            stableSource=identity=key;
            return Unchanged;
        }
        if (data!=pending) {pending=std::move(data);return Pending;}
        const bool secondary=fallback();
        if (!store(secondary?alternate:primary,data,repair) &&
            !store(secondary?primary:alternate,data,repair)) return Error;
        pending.clear();
        last=hash;
        stableSource=identity=key;
        return Saved;
    }
};

// Freeze the initial key only when sending the first Hello. A save which
// changes while the socket is connecting needs another matching sample.
// Reconnects keep the original pair's key, even after a room transition.
struct Opening {
    enum Decision {Wait,Ready,Unstable};
    static Decision decide(const Copies& copies,Copies::Status status,uint64_t elapsed) {
        if (copies.identity) return Ready;
        if (elapsed>=1200 && status!=Copies::Pending &&
            (copies.stableSource || !copies.observed)) return Ready;
        return elapsed>=8000?Unstable:Wait;
    }
};
} // namespace em2dx::net::backup
