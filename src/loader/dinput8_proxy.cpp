#include <windows.h>
#include <unknwn.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <cstdio>

namespace {

using DirectInput8Create_t = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
using DllCanUnloadNow_t = HRESULT(WINAPI*)();
using DllGetClassObject_t = HRESULT(WINAPI*)(REFCLSID, REFIID, LPVOID*);
using DllRegisterServer_t = HRESULT(WINAPI*)();
using DllUnregisterServer_t = HRESULT(WINAPI*)();
using GetdfDIJoystick_t = LPCDIDATAFORMAT(WINAPI*)();

HMODULE g_real_dinput8 = nullptr;
HMODULE g_em2dx = nullptr;
INIT_ONCE g_init_once = INIT_ONCE_STATIC_INIT;

DirectInput8Create_t pDirectInput8Create = nullptr;
DllCanUnloadNow_t pDllCanUnloadNow = nullptr;
DllGetClassObject_t pDllGetClassObject = nullptr;
DllRegisterServer_t pDllRegisterServer = nullptr;
DllUnregisterServer_t pDllUnregisterServer = nullptr;
GetdfDIJoystick_t pGetdfDIJoystick = nullptr;

bool load_real_dinput8() {
    if (g_real_dinput8) return true;
    wchar_t sys_dir[MAX_PATH]{};
    UINT n = GetSystemDirectoryW(sys_dir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH - 16) return false;
    wcscat_s(sys_dir, L"\\dinput8.dll");
    g_real_dinput8 = LoadLibraryW(sys_dir);
    if (!g_real_dinput8) return false;

    pDirectInput8Create = reinterpret_cast<DirectInput8Create_t>(GetProcAddress(g_real_dinput8, "DirectInput8Create"));
    pDllCanUnloadNow = reinterpret_cast<DllCanUnloadNow_t>(GetProcAddress(g_real_dinput8, "DllCanUnloadNow"));
    pDllGetClassObject = reinterpret_cast<DllGetClassObject_t>(GetProcAddress(g_real_dinput8, "DllGetClassObject"));
    pDllRegisterServer = reinterpret_cast<DllRegisterServer_t>(GetProcAddress(g_real_dinput8, "DllRegisterServer"));
    pDllUnregisterServer = reinterpret_cast<DllUnregisterServer_t>(GetProcAddress(g_real_dinput8, "DllUnregisterServer"));
    pGetdfDIJoystick = reinterpret_cast<GetdfDIJoystick_t>(GetProcAddress(g_real_dinput8, "GetdfDIJoystick"));
    return pDirectInput8Create != nullptr;
}

BOOL CALLBACK init_em2dx_once(PINIT_ONCE, PVOID, PVOID*) {
    // Neutralize the PCGamingWiki Intel OpenSSL workaround env var for this process;
    // leaving a 64-bit OPENSSL_ia32cap mask set breaks 32-bit OpenSSL/GNS init.
    SetEnvironmentVariableW(L"OPENSSL_ia32cap", nullptr);
    load_real_dinput8();
    // Defer em2dx.dll init until after Steam DRM unpacks .text (first DirectInput8Create call).
    const wchar_t* cmd = GetCommandLineW();
    bool safe_mode = (cmd && wcsstr(cmd, L"--safe-mode") != nullptr);
    if (!safe_mode) {
        g_em2dx = LoadLibraryW(L"em2dx.dll");
        if (!g_em2dx) {
            const DWORD err = GetLastError();
            if (err == ERROR_MOD_NOT_FOUND || err == ERROR_DLL_INIT_FAILED) {
                wchar_t msg[512]{};
                swprintf_s(msg,
                    L"EM2DX could not load em2dx.dll (error 0x%08lX).\n\n"
                    L"Install or repair the Microsoft Visual C++ 2015-2022 Redistributable (x86):\n"
                    L"https://aka.ms/vs/17/release/vc_redist.x86.exe",
                    err);
                MessageBoxW(nullptr, msg, L"EM2DX Missing Visual C++ (x86)", MB_OK | MB_ICONERROR);
            }
        } else {
            using em2dx_boot_t = bool(__cdecl*)();
            auto boot = reinterpret_cast<em2dx_boot_t>(GetProcAddress(g_em2dx, "em2dx_bootstrap"));
            if (boot) boot();
        }
    }
    return TRUE;
}

// Optional local integration fixture. Only the game's mouse instance sees
// test reports. Never move the desktop pointer or send system input.
#include "brush_fixture.inl"

} // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        SetEnvironmentVariableW(L"OPENSSL_ia32cap", nullptr);
#if defined(EM2DX_ALLY_TEST) && defined(EM2DX_TRAVEL_TEST) && defined(EM2DX_NET_TEST)
        // Scope DEM2's application mutex to this QA guest. This is the
        // literal in game data, not a hook on any OS or Steam function.
        wchar_t opt[2]{};
        if (GetEnvironmentVariableW(L"EM2DX_QA_TWIN",opt,2)==1 && opt[0]==L'1' &&
            GetEnvironmentVariableW(L"EM2DX_QA_GUEST_LOCK",opt,2)==1 && opt[0]==L'1') {
            constexpr char name[]="DEM2-85437943-954D-482a-AEBF-9DE13B3BB0BC";
            auto base=reinterpret_cast<char*>(GetModuleHandleW(nullptr));
            auto nt=reinterpret_cast<IMAGE_NT_HEADERS*>(base+reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
            constexpr unsigned offset=0x12dd2cc-0x400000;
            DWORD old{};
            if (nt->OptionalHeader.SizeOfImage>=offset+sizeof(name) &&
                !memcmp(base+offset,name,sizeof(name)) &&
                VirtualProtect(base+offset,4,PAGE_READWRITE,&old)) {
                if (GetEnvironmentVariableW(L"EM2DX_QA_SOLO_RENDER",opt,2)==1 && opt[0]==L'1') {
                    // A terminated GPU client may retain its mutex while
                    // Windows retires driver resources between test runs.
                    const DWORD pid=GetCurrentProcessId();
                    for(unsigned i=0;i<4;++i)
                        base[offset+i]="0123456789ABCDEF"[(pid>>(4*i))&15];
                } else memcpy(base+offset,"TWIN",4);
                VirtualProtect(base+offset,4,old,&old);
            }
        }
#endif
        // Never scan/hook game code inside DllMain (Steam DRM wraps DEM2.exe).
    }
    return TRUE;
}

extern "C" {

HRESULT WINAPI DirectInput8Create(HINSTANCE hinst, DWORD dwVersion, REFIID riidltf, LPVOID* ppvOut, LPUNKNOWN punkOuter) {
    InitOnceExecuteOnce(&g_init_once, init_em2dx_once, nullptr, nullptr);
    if (!pDirectInput8Create) return E_FAIL;
    HRESULT hr=pDirectInput8Create(hinst, dwVersion, riidltf, ppvOut, punkOuter);
    if (SUCCEEDED(hr) && ppvOut && *ppvOut && g_em2dx &&
        GetFileAttributesW(L"em2dx_brush_test.flag")!=INVALID_FILE_ATTRIBUTES)
        brush_test::attach(riidltf,*ppvOut);
    return hr;
}

HRESULT WINAPI DllCanUnloadNow() {
    InitOnceExecuteOnce(&g_init_once, init_em2dx_once, nullptr, nullptr);
    return pDllCanUnloadNow ? pDllCanUnloadNow() : E_FAIL;
}

HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv) {
    InitOnceExecuteOnce(&g_init_once, init_em2dx_once, nullptr, nullptr);
    return pDllGetClassObject ? pDllGetClassObject(rclsid, riid, ppv) : E_FAIL;
}

HRESULT WINAPI DllRegisterServer() {
    InitOnceExecuteOnce(&g_init_once, init_em2dx_once, nullptr, nullptr);
    return pDllRegisterServer ? pDllRegisterServer() : E_FAIL;
}

HRESULT WINAPI DllUnregisterServer() {
    InitOnceExecuteOnce(&g_init_once, init_em2dx_once, nullptr, nullptr);
    return pDllUnregisterServer ? pDllUnregisterServer() : E_FAIL;
}

LPCDIDATAFORMAT WINAPI GetdfDIJoystick() {
    InitOnceExecuteOnce(&g_init_once, init_em2dx_once, nullptr, nullptr);
    return pGetdfDIJoystick ? pGetdfDIJoystick() : nullptr;
}

} // extern "C"
