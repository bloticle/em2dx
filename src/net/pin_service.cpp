#include "pin_service.hpp"
#include <windows.h>
#include <winhttp.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <filesystem>
#include <mutex>
#include <memory>
#include <fstream>

namespace em2dx::pins::service {
namespace {
struct Handle {
    HINTERNET h;
    ~Handle(){if(h) WinHttpCloseHandle(h);}
};
struct Url {
    std::wstring host;
    INTERNET_PORT port{};
    bool secure{};
    bool parse(const std::wstring& url) {
        URL_COMPONENTS parts{sizeof(parts)};
        parts.dwHostNameLength=parts.dwUserNameLength=parts.dwPasswordLength=
            parts.dwUrlPathLength=parts.dwExtraInfoLength=DWORD(-1);
        if (!WinHttpCrackUrl(url.c_str(),0,0,&parts) || !parts.dwHostNameLength ||
            parts.dwUserNameLength || parts.dwPasswordLength || parts.dwExtraInfoLength ||
            parts.dwUrlPathLength) return false;
        host.assign(parts.lpszHostName,parts.dwHostNameLength);
        port=parts.nPort;
        secure=parts.nScheme==INTERNET_SCHEME_HTTPS;
        return secure || (parts.nScheme==INTERNET_SCHEME_HTTP && host==L"127.0.0.1");
    }
};
std::string send(const std::wstring& origin,const std::string& text,const std::string& token) {
    Url url;
    if(!url.parse(origin)) return {};
    Handle session{WinHttpOpen(L"EM2DX Pin Trader/1",WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,nullptr,nullptr,0)};
    if(!session.h || !WinHttpSetTimeouts(session.h,3500,4000,4000,6000)) return {};
    Handle conn{WinHttpConnect(session.h,url.host.c_str(),url.port,0)};
    if(!conn.h) return {};
    Handle req{WinHttpOpenRequest(conn.h,L"POST",L"/v1",nullptr,nullptr,nullptr,url.secure?WINHTTP_FLAG_SECURE:0)};
    DWORD policy=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if(!req.h || !WinHttpSetOption(req.h,WINHTTP_OPTION_REDIRECT_POLICY,&policy,sizeof(policy))) return {};
    std::wstring header=L"Content-Type: text/plain\r\n";
    if(!token.empty()) header+=L"Authorization: Bearer "+std::wstring(token.begin(),token.end())+L"\r\n";
    if(!WinHttpSendRequest(req.h,header.c_str(),DWORD(-1),const_cast<char*>(text.data()),
                           DWORD(text.size()),DWORD(text.size()),0) || !WinHttpReceiveResponse(req.h,nullptr)) return {};
    DWORD status{},size=sizeof(status);
    if(!WinHttpQueryHeaders(req.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
        nullptr,&status,&size,nullptr) || status!=200) return {};
    std::string answer;
    while(answer.size()<8192) {
        char chunk[1024];DWORD got{};
        if(!WinHttpReadData(req.h,chunk,sizeof(chunk),&got)) return {};
        if(!got) return answer;
        answer.append(chunk,got);
    }
    return {};
}

struct Journal {
    std::filesystem::path path;
    std::string token,pending;
    std::wstring origin;
    bool open(const Request& r) {
        wchar_t root[MAX_PATH]{};
        auto n=GetEnvironmentVariableW(L"LOCALAPPDATA",root,MAX_PATH);
        if(!n || n>=MAX_PATH) return false;
        origin=r.origin;
        auto dir=std::filesystem::path(root)/L"em2dx";
        std::filesystem::create_directories(dir);
        path=dir/("pin-session-"+std::to_string(r.owner)+".bin");
        if(!std::filesystem::exists(path)) return true;
        if(std::filesystem::file_size(path)>8192) return false;
        std::ifstream in(path,std::ios::binary);
        std::string raw((std::istreambuf_iterator<char>(in)),{});
        DATA_BLOB src{DWORD(raw.size()),reinterpret_cast<BYTE*>(raw.data())},data{};
        if(!CryptUnprotectData(&src,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&data)) return false;
        std::string plain(reinterpret_cast<char*>(data.pbData),data.cbData);
        LocalFree(data.pbData);
        std::istringstream contents(plain);
        std::string base;
        if(!std::getline(contents,base) || base!=std::string(origin.begin(),origin.end())) return false;
        return bool(std::getline(contents,token) && std::getline(contents,pending));
    }
    bool save() const {
        auto plain=std::string(origin.begin(),origin.end())+"\n"+token+"\n"+pending+"\n";
        DATA_BLOB src{DWORD(plain.size()),reinterpret_cast<BYTE*>(plain.data())},data{};
        if(!CryptProtectData(&src,L"Pin Trader",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&data)) return false;
        auto tmp=path.wstring()+L".tmp";
        auto h=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        DWORD n{};
        bool ok=h!=INVALID_HANDLE_VALUE && WriteFile(h,data.pbData,data.cbData,&n,nullptr)
            && n==data.cbData && FlushFileBuffers(h);
        if(h!=INVALID_HANDLE_VALUE) CloseHandle(h);
        LocalFree(data.pbData);
        return ok && MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
    }
};
std::string uniqueKey() {
    BYTE b[16];
    if(BCryptGenRandom(nullptr,b,sizeof(b),BCRYPT_USE_SYSTEM_PREFERRED_RNG)!=0) return {};
    const char hex[]="0123456789abcdef";
    std::string id;
    for(auto c:b){id+=hex[c>>4];id+=hex[c&15];}
    return id;
}
std::string execute(const Request& r) {
    Journal j;
    if(!j.open(r)) return "Error Storage";
    auto call=[&](std::string command){return send(r.origin,command,j.token);};
    if(r.command.starts_with("ticket ")) {
        auto reply=call("ticket "+std::to_string(r.owner)+" "+r.command.substr(7));
        if(reply.empty()) return "Error Offline";
        if(reply.size()!=72 || !reply.starts_with("Session ")) return reply.starts_with("Error ") ? reply : "Error Denied";
        j.token=reply.substr(8);
        return j.save()?"SignedIn":"Error Storage";
    }
    if(j.token.empty()) return "Error SignIn";
    bool query=r.command.starts_with("board ");
    if(!query && j.pending.empty()) {
        auto id=uniqueKey();
        if(id.empty() ) return "Error Invalid";
        j.pending=id+" "+r.command;
        if(!j.save()) return "Error Storage";
    }
    auto reply=call(j.pending.empty()?"- "+r.command:j.pending);
    if(reply.empty() || reply=="Error Unavailable") return "Error Offline";
    if(reply=="Error SignIn") j.token.clear();
    else j.pending.clear();
    if(!j.save()) return "Error Storage";
    return reply;
}
struct State {
    std::mutex lock;
    bool busy{},ready{};
    Request in;
    Response out;
};
State& jobs(){static auto state=new State;return *state;}
DWORD WINAPI work(void*) {
    auto& s=jobs();
    Response result{s.in.owner};
    try {result.value=execute(s.in);}
    catch(...) {result.value="Error Storage";}
    std::lock_guard guard(s.lock);
    s.out=std::move(result);s.ready=true;
    return 0;
}
}
std::wstring endpoint(){
    wchar_t buf[256]{};
    auto n=GetPrivateProfileStringW(L"Pins",L"Server",L"",buf,256,L".\\em2dx_pins.ini");
    std::wstring origin(buf);
    return n && n<255 && origin.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.:/")==std::wstring::npos &&
        Url{}.parse(origin)?origin:L"";
}
bool post(Request r) {
    auto& s=jobs();
    std::lock_guard guard(s.lock);
    if(s.busy || !r.owner || r.origin.empty()) return false;
    s.in=std::move(r);
    s.busy=true;
    if(!QueueUserWorkItem(work,nullptr,WT_EXECUTELONGFUNCTION)) {s.busy=false;return false;}
    return true;
}
bool collect(Response& out) {
    auto& s=jobs();
    std::lock_guard guard(s.lock);
    if(!s.ready) return false;
    out=std::move(s.out);
    s.busy=s.ready=false;
    return true;
}
}
