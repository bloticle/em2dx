// Game-local D3D9 factory. Ask Windows for a 9On12 device before NiInput starts.
// Resolve the system implementation by absolute path to avoid recursive loads.
#include <windows.h>
#include "../core/twin_test.hpp"
#include <d3d9on12.h>
#include <d3d12.h>
#include <wrl/client.h>

static Microsoft::WRL::ComPtr<ID3D12CommandQueue> presentation;
extern "C" ID3D12CommandQueue* WINAPI EM2DXPresentationQueue() {return presentation.Get();}
#include <cwchar>

static HMODULE runtime() {
    static HMODULE lib=[]{
        wchar_t path[MAX_PATH]{};
        UINT n=GetSystemDirectoryW(path,MAX_PATH);
        if (!n || n>=MAX_PATH || wcscat_s(path,L"\\d3d9.dll")) return HMODULE{};
        return LoadLibraryW(path);
    }();
    return lib;
}
#include <cstdio>
#include <cstring>
class Factory final : public IDirect3D9 {
    IDirect3D9* api;
    LONG refs=1;
public:
    explicit Factory(IDirect3D9* impl):api(impl){}
    HRESULT WINAPI QueryInterface(REFIID id,void** ptr) override {
        if (!ptr) return E_POINTER;
        if (id==__uuidof(IUnknown) || id==__uuidof(IDirect3D9)) {
            *ptr=this; AddRef(); return S_OK;
        }
        return api->QueryInterface(id,ptr);
    }
    ULONG WINAPI AddRef() override {return InterlockedIncrement(&refs);}
    ULONG WINAPI Release() override {
        LONG count=InterlockedDecrement(&refs);
        if (!count) { api->Release(); delete this; }
        return count;
    }
    HRESULT WINAPI RegisterSoftwareDevice(void* pInitializeFunction) override {return api->RegisterSoftwareDevice(pInitializeFunction);}
    UINT WINAPI GetAdapterCount() override {return api->GetAdapterCount();}
    HRESULT WINAPI GetAdapterIdentifier(UINT Adapter,DWORD Flags,D3DADAPTER_IDENTIFIER9* pIdentifier) override {return api->GetAdapterIdentifier(Adapter,Flags,pIdentifier);}
    UINT WINAPI GetAdapterModeCount(UINT Adapter,D3DFORMAT Format) override {return api->GetAdapterModeCount(Adapter,Format);}
    HRESULT WINAPI EnumAdapterModes(UINT Adapter,D3DFORMAT Format,UINT Mode,D3DDISPLAYMODE* pMode) override {return api->EnumAdapterModes(Adapter,Format,Mode,pMode);}
    HRESULT WINAPI GetAdapterDisplayMode(UINT Adapter,D3DDISPLAYMODE* pMode) override {return api->GetAdapterDisplayMode(Adapter,pMode);}
    HRESULT WINAPI CheckDeviceType(UINT Adapter,D3DDEVTYPE DevType,D3DFORMAT AdapterFormat,D3DFORMAT BackBufferFormat,BOOL bWindowed) override {return api->CheckDeviceType(Adapter,DevType,AdapterFormat,BackBufferFormat,bWindowed);}
    HRESULT WINAPI CheckDeviceFormat(UINT Adapter,D3DDEVTYPE DeviceType,D3DFORMAT AdapterFormat,DWORD Usage,D3DRESOURCETYPE RType,D3DFORMAT CheckFormat) override {return api->CheckDeviceFormat(Adapter,DeviceType,AdapterFormat,Usage,RType,CheckFormat);}
    HRESULT WINAPI CheckDeviceMultiSampleType(UINT Adapter,D3DDEVTYPE DeviceType,D3DFORMAT SurfaceFormat,BOOL Windowed,D3DMULTISAMPLE_TYPE MultiSampleType,DWORD* pQualityLevels) override {return api->CheckDeviceMultiSampleType(Adapter,DeviceType,SurfaceFormat,Windowed,MultiSampleType,pQualityLevels);}
    HRESULT WINAPI CheckDepthStencilMatch(UINT Adapter,D3DDEVTYPE DeviceType,D3DFORMAT AdapterFormat,D3DFORMAT RenderTargetFormat,D3DFORMAT DepthStencilFormat) override {return api->CheckDepthStencilMatch(Adapter,DeviceType,AdapterFormat,RenderTargetFormat,DepthStencilFormat);}
    HRESULT WINAPI CheckDeviceFormatConversion(UINT Adapter,D3DDEVTYPE DeviceType,D3DFORMAT SourceFormat,D3DFORMAT TargetFormat) override {return api->CheckDeviceFormatConversion(Adapter,DeviceType,SourceFormat,TargetFormat);}
    HRESULT WINAPI GetDeviceCaps(UINT Adapter,D3DDEVTYPE DeviceType,D3DCAPS9* pCaps) override {return api->GetDeviceCaps(Adapter,DeviceType,pCaps);}
    HMONITOR WINAPI GetAdapterMonitor(UINT Adapter) override {return api->GetAdapterMonitor(Adapter);}
    HRESULT WINAPI CreateDevice(UINT adapter,D3DDEVTYPE type,HWND hwnd,DWORD flags,D3DPRESENT_PARAMETERS* pp,IDirect3DDevice9** out) override {
        if (pp && type==D3DDEVTYPE_HAL && pp->BackBufferWidth>=320) {
            // QA peers cannot both own the same fullscreen swap chain.
            if (em2dx::twinTest()) {
                pp->Windowed=TRUE;
                pp->FullScreen_RefreshRateInHz=0;
                pp->PresentationInterval=D3DPRESENT_INTERVAL_ONE;
#if defined(EM2DX_NET_TEST)
                if (GetEnvironmentVariableW(L"EM2DX_QA_MANUAL",nullptr,0)) {
                    HWND window=pp->hDeviceWindow?pp->hDeviceWindow:hwnd;
                    wchar_t role[4]{};
                    GetEnvironmentVariableW(L"EM2DX_QA_GUEST_LOCK",role,4);
                    const int width=GetSystemMetrics(SM_CXSCREEN)/2;
                    const int height=width*9/16+30;
                    SetWindowLongW(window,GWL_STYLE,WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_VISIBLE);
                    ShowWindow(window,SW_SHOWNOACTIVATE);
                    SetWindowPos(window,HWND_TOP,role[0]=='1'?width:0,
                        (GetSystemMetrics(SM_CYSCREEN)-height)/2,width,height,
                        SWP_FRAMECHANGED|SWP_SHOWWINDOW|SWP_NOACTIVATE);
                    pp->hDeviceWindow=window;
                }
#endif
            }
            // The factory is created before the core loads its settings.
            char json[4096]{};
            if (FILE* file=fopen("em2dx.json","rb")) {
                fread(json,1,sizeof(json)-1,file);
                fclose(file);
            }
            auto* key=strstr(json,"\"vsync\"");
            auto* colon=key?strchr(key,':'):nullptr;
            const char* value=colon?colon+1+strspn(colon+1," \t\r\n"):"";
            int sync=!strncmp(value,"true",4)?1:0;
            wchar_t path[MAX_PATH]{};
            auto n=GetModuleFileNameW(nullptr,path,MAX_PATH);
            if(n && n<MAX_PATH && wcsrchr(path,L'\\')) {
                wcsrchr(path,L'\\')[1]=0;
                if(wcslen(path)+18<MAX_PATH) {
                    wcscat_s(path,L"em2dx_visuals.ini");
                    sync=GetPrivateProfileIntW(L"Game",L"VSync",sync,path);
                }
            }
            if (sync==0 || sync==1) {
                auto copy=*pp;
                copy.PresentationInterval=sync?D3DPRESENT_INTERVAL_ONE:D3DPRESENT_INTERVAL_IMMEDIATE;
                auto hr=api->CreateDevice(adapter,type,hwnd,flags,&copy,out);
                if (SUCCEEDED(hr)) { *pp=copy; return hr; }
            }
        }
        return api->CreateDevice(adapter,type,hwnd,flags,pp,out);
    }
};
extern "C" IDirect3D9* WINAPI Direct3DCreate9(UINT sdk) {
    auto lib=runtime();
    if(!lib) return nullptr;
#if defined(EM2DX_NET_TEST)
    if (em2dx::twinTest() && GetEnvironmentVariableW(L"EM2DX_QA_MANUAL",nullptr,0)) {
        auto native=reinterpret_cast<decltype(&Direct3DCreate9)>(GetProcAddress(lib,"Direct3DCreate9"));
        auto api=native?native(sdk):nullptr;
        return api?new Factory(api):nullptr;
    }
#endif
    // All factories in a process must agree, including the dummy device.
    static const bool manual=GetFileAttributesW(L"em2dx_native9.flag")!=INVALID_FILE_ATTRIBUTES;
    static const bool rescue=GetFileAttributesW(L"em2dx_boot_recovery.flag")!=INVALID_FILE_ATTRIBUTES;
    static const bool wine=GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"wine_get_version")!=nullptr;
    const bool safe=wcsstr(GetCommandLineW(),L"--safe-mode")!=nullptr;
    if (!manual && !safe && !rescue && !wine) {
        auto make=reinterpret_cast<PFN_Direct3DCreate9On12>(GetProcAddress(lib,"Direct3DCreate9On12"));
        D3D9ON12_ARGS opt{}; opt.Enable9On12=TRUE;
        // Keep opaque import and the game's overlay on the same timeline.
        // Resolve dynamically so native D3D9 remains available without 12.
        static auto dx=LoadLibraryExW(L"d3d12.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto create=dx?reinterpret_cast<decltype(&D3D12CreateDevice)>(GetProcAddress(dx,"D3D12CreateDevice")):nullptr;
        Microsoft::WRL::ComPtr<ID3D12Device> dev;
        Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue;
        D3D12_COMMAND_QUEUE_DESC desc{};
        if (make && create && SUCCEEDED(create(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev))) &&
            SUCCEEDED(dev->CreateCommandQueue(&desc,IID_PPV_ARGS(&queue)))) {
            opt.pD3D12Device=dev.Get();
            opt.ppD3D12Queues[0]=queue.Get();
            opt.NumQueues=1;
            if (auto* factory=make(sdk,&opt,1)) {
                presentation=queue;
                return new Factory(factory);
            }
            opt={}; opt.Enable9On12=TRUE;
        }
        if (make) if (auto* factory=make(sdk,&opt,1)) return new Factory(factory);
    }
    auto make=reinterpret_cast<decltype(&Direct3DCreate9)>(GetProcAddress(lib,"Direct3DCreate9"));
    auto* factory=make?make(sdk):nullptr;
    // DXVK implements D3D9 directly. Still apply the game's selected
    // presentation interval instead of inheriting a half-refresh interval.
    if(factory && wine && !safe && !manual) return new Factory(factory);
    return factory;
}
extern "C" int WINAPI D3DPERF_BeginEvent(D3DCOLOR color,LPCWSTR name) {
    static auto begin=reinterpret_cast<decltype(&D3DPERF_BeginEvent)>(GetProcAddress(runtime(),"D3DPERF_BeginEvent"));
    return begin?begin(color,name):-1;
}
extern "C" int WINAPI D3DPERF_EndEvent() {
    static auto end=reinterpret_cast<decltype(&D3DPERF_EndEvent)>(GetProcAddress(runtime(),"D3DPERF_EndEvent"));
    return end?end():-1;
}
