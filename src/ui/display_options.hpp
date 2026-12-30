#pragma once
#include <windows.h>
#include <d3d9.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <string>
#include <string_view>
#include <vector>

namespace em2dx::ui {
// The Steam constructor at CEA1F1 reads these before the first DirectInput
// callback. Change only the chosen numeric fields for the next launch.
struct DisplayOptions {
    struct Size {
        unsigned w{},h{};
        bool operator==(const Size&) const = default;
    };
    struct Output {
        unsigned index{};
        Size desktop;
        std::vector<Size> resolutions;
        HMONITOR monitor{};
        bool operator==(const Output&) const = default;
    };
    enum Key : unsigned {width,height,adapter,mode,dynamic,ground,aa,count};
    static constexpr const char* keys[]={"WindowWidth","WindowHeight","AdapterIndex",
        "WindowDisplayMode","DynamicShadowQuality","GroundingShadowQuality","AntiAliasing"};
    using Values=std::array<unsigned,count>;
    Values saved{},pending{},previous{};
    bool hasPrevious=false;
    bool changed() const {return available && saved!=pending;}
    std::vector<Output> outputs;
    std::vector<Output> (*query)()=nullptr;
    std::wstring path;
    std::string original;
    bool available=false;

    static std::vector<Output> enumerate() {
        std::vector<Output> list;
        wchar_t folder[MAX_PATH]{};
        UINT n=GetSystemDirectoryW(folder,MAX_PATH);
        if(!n || n+11>=MAX_PATH) return list;
        wcscat_s(folder,L"\\d3d9.dll");
        HMODULE lib=LoadLibraryW(folder);
        if(!lib) return list;
        auto make=reinterpret_cast<decltype(&Direct3DCreate9)>(GetProcAddress(lib,"Direct3DCreate9"));
        auto api=make?make(D3D_SDK_VERSION):nullptr;
        if(api) {
            const unsigned adapters=api->GetAdapterCount();
            for(unsigned i=0;i<adapters;++i) {
                D3DDISPLAYMODE m{};
                auto monitor=api->GetAdapterMonitor(i);
                if(!monitor || FAILED(api->GetAdapterDisplayMode(i,&m))) continue;
                Output o{i,{m.Width,m.Height},{},monitor};
                const auto format=D3DFMT_X8R8G8B8;
                const unsigned modes=api->GetAdapterModeCount(i,format);
                for(unsigned j=0;j<modes;++j) {
                    if(FAILED(api->EnumAdapterModes(i,format,j,&m)) || m.Width<800 || m.Height<600) continue;
                    Size size{m.Width,m.Height};
                    if(std::find(o.resolutions.begin(),o.resolutions.end(),size)==o.resolutions.end())
                        o.resolutions.push_back(size);
                }
                std::sort(o.resolutions.begin(),o.resolutions.end(),[](Size a,Size b){
                    return a.w==b.w?a.h<b.h:a.w<b.w;
                });
                if(!o.resolutions.empty()) list.push_back(std::move(o));
            }
            api->Release();
        }
        FreeLibrary(lib);
        return list;
    }
    void detect() {
        wchar_t folder[MAX_PATH]{};
        auto n=GetEnvironmentVariableW(L"APPDATA",folder,MAX_PATH);
        if(!n || n>=MAX_PATH) return;
        path=std::wstring(folder)+L"\\Disney Interactive Studios\\Epic Mickey 2\\AppSettings.ini";
        query=enumerate;
    }
    bool read(std::string& bytes) const {
        HANDLE f=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        if(f==INVALID_HANDLE_VALUE) return false;
        DWORD length=GetFileSize(f,nullptr),got=0;
        bool ok=length && length<=65536;
        if(ok) {
            bytes.resize(length);
            ok=ReadFile(f,bytes.data(),length,&got,nullptr) && got==length;
        }
        CloseHandle(f);
        return ok && bytes.find('\0')==std::string::npos;
    }
    struct Span {size_t start{},length{};};
    std::array<Span,count> spans{};
    // An undo entry belongs to one specific launcher configuration and
    // display pairing. Never persist HMONITOR handles across launches.
    std::wstring receipt(const Values& from,const Values& to) const {
        std::wstring line=L"v1";
        unsigned check=2166136261u;
        auto mix=[&](unsigned x){check=(check^x)*16777619u;};
        for(auto& v:{from,to}) {
            for(auto n:v) {
                line+=L","+std::to_wstring(n);
                mix(n);
            }
            auto it=std::find_if(outputs.begin(),outputs.end(),[&](const Output& o){return o.index==v[adapter];});
            if(it==outputs.end()) return L"unavailable";
            if(it->monitor) {
                MONITORINFOEXW info{};
                info.cbSize=sizeof(info);
                DISPLAY_DEVICEW device{};
                device.cb=sizeof(device);
                if(!GetMonitorInfoW(it->monitor,&info) ||
                   !EnumDisplayDevicesW(info.szDevice,0,&device,EDD_GET_DEVICE_INTERFACE_NAME) ||
                   !device.DeviceID[0]) return L"unavailable";
                for(auto p=device.DeviceID;*p;++p) mix(*p);
            }
        }
        return line+L","+std::to_wstring(check);
    }
    bool loadPrevious(const wchar_t* config) {
        wchar_t text[256]{};
        auto size=GetPrivateProfileStringW(L"Display",L"Undo",L"",text,256,config);
        if(size>=255 || !std::wstring_view(text).starts_with(L"v1,")) return false;
        auto p=text+3;
        for(auto& n:previous) {
            if(*p<L'0' || *p>L'9') return false;
            n=0;
            while(*p>=L'0' && *p<=L'9') {
                unsigned digit=*p++-L'0';
                if(n>(UINT_MAX-digit)/10) return false;
                n=n*10+digit;
            }
            if(*p++!=L',') return false;
        }
        if(previous==saved || previous[mode]>2 || previous[aa]>1 ||
           previous[dynamic]>3 || previous[ground]>3 || receipt(previous,saved)!=text) return false;
        const Size old{previous[width],previous[height]};
        for(auto& o:outputs) if(o.index==previous[adapter])
            return previous[mode]==2 || old==o.desktop ||
                std::find(o.resolutions.begin(),o.resolutions.end(),old)!=o.resolutions.end();
        return false;
    }
    void open(const wchar_t* config=nullptr) {
        available=hasPrevious=false;
        if(query) outputs=query();
        if(outputs.empty() || !read(original)) return;
        spans={};
        std::string_view text(original);
        if(text.starts_with("\xef\xbb\xbf")) text.remove_prefix(3);
        bool renderer=false;
        while(!text.empty()) {
            auto end=text.find('\n');
            auto line=text.substr(0,end);
            text.remove_prefix(end==text.npos?text.size():end+1);
            line=line.substr(0,line.find(';'));
            while(!line.empty() && (line.front()==' ' || line.front()=='\t')) line.remove_prefix(1);
            while(!line.empty() && (line.back()==' ' || line.back()=='\r' || line.back()=='\t')) line.remove_suffix(1);
            if(line.empty()) continue;
            if(line.front()=='[') {renderer=line=="[Renderer]";continue;}
            if(!renderer) continue;
            auto eq=line.find('=');
            if(eq==line.npos) continue;
            auto key=line.substr(0,eq);
            while(!key.empty() && (key.back()==' ' || key.back()=='\t')) key.remove_suffix(1);
            for(unsigned i=0;i<count;++i) if(key==keys[i]) {
                auto val=line.substr(eq+1);
                while(!val.empty() && (val.front()==' ' || val.front()=='\t')) val.remove_prefix(1);
                const auto last=val.data()+val.size();
                auto result=std::from_chars(val.data(),last,saved[i]);
                if(spans[i].length || result.ec!=std::errc{} || result.ptr!=last) return;
                spans[i]={size_t(val.data()-original.data()),val.size()};
            }
        }
        for(auto p:spans) if(!p.length) return;
        if(saved[mode]>2 || saved[aa]>1 || saved[dynamic]>3 || saved[ground]>3) return;
        pending=saved;
        available=true;
        hasPrevious=config && loadPrevious(config);
    }
    const Output& selected() const {
        for(const auto& o:outputs) if(o.index==pending[adapter]) return o;
        return outputs.front();
    }
    Size size() const {return {pending[width],pending[height]};}
    void set(Size value) {pending[width]=value.w;pending[height]=value.h;}
    void defaults() {
        const auto& o=outputs.front();
        pending={o.desktop.w,o.desktop.h,o.index,2,3,3,1};
    }
    void cycle(unsigned slot) {
        const auto& o=selected();
        if(slot==0) pending[mode]=(pending[mode]+1)%3;
        if(slot==1) {
            size_t next=pending[adapter]==o.index?size_t(&o-outputs.data()+1)%outputs.size():0;
            pending[adapter]=outputs[next].index;
        }
        if(slot<2 && pending[mode]!=2) {
            auto& modes=selected().resolutions;
            if(std::find(modes.begin(),modes.end(),size())==modes.end()) {
                auto desk=selected().desktop;
                set(std::find(modes.begin(),modes.end(),desk)!=modes.end()?desk:modes.back());
            }
        }
        if(slot==2 && pending[mode]!=2) {
            const auto& modes=o.resolutions;
            auto it=std::find(modes.begin(),modes.end(),size());
            set(it==modes.end() || ++it==modes.end()?modes.front():*it);
        }
        if(slot==3) pending[aa]^=1;
        if(slot==4) pending[dynamic]=(pending[dynamic]+1)%4;
        if(slot==5) pending[ground]=(pending[ground]+1)%4;
    }
    template<class Save> bool commit(Save save) {
        if(!available || saved==pending) return save();
        // D3D9 ordinals can move when a monitor is unplugged. Let the
        // player reopen Options and select again with the new topology.
        if(query && query()!=outputs) return false;
        if(pending[adapter]!=selected().index) return false;
        // Preserve the launcher's formatting, comments, language and unknown
        // keys, even when the new values have a different number of digits.
        auto bytes=original;
        std::array<unsigned,count> order{width,height,adapter,mode,dynamic,ground,aa};
        std::sort(order.begin(),order.end(),[&](unsigned a,unsigned b){return spans[a].start>spans[b].start;});
        for(unsigned i:order) if(saved[i]!=pending[i])
            bytes.replace(spans[i].start,spans[i].length,std::to_string(pending[i]));
        std::string live;
        if(!read(live) || live!=original) return false;
        auto tmp=path+L".em2dx.tmp",backup=path+L".em2dx.bak";
        // Never discard a recovery copy left by an interrupted Apply.
        if(GetFileAttributesW(backup.c_str())!=INVALID_FILE_ATTRIBUTES) return false;
        HANDLE f=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(f==INVALID_HANDLE_VALUE) return false;
        DWORD wrote=0;
        bool ok=WriteFile(f,bytes.data(),DWORD(bytes.size()),&wrote,nullptr) &&
            wrote==bytes.size() && FlushFileBuffers(f);
        CloseHandle(f);
        if(!ok || !read(live) || live!=original ||
           !ReplaceFileW(path.c_str(),tmp.c_str(),backup.c_str(),0,nullptr,nullptr)) {
            DeleteFileW(tmp.c_str());
            return false;
        }
        if(!save()) {
            if(read(live) && live==bytes)
                MoveFileExW(backup.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
            return false;
        }
        DeleteFileW(backup.c_str());
        saved=pending;
        return true;
    }
};
} // namespace em2dx::ui
