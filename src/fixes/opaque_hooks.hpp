#pragma once
#include "../core/hook.hpp"
#include "../core/settings.hpp"
#include <d3d9.h>
#include <cstring>

namespace em2dx::scene {
// The dummy device and the game share D3D9's surface methods. Run before
// either binding disappears so the compositor can still test the game's Z.
class OpaqueHooks {
    using Surface=IDirect3DSurface9*;
    using Device=IDirect3DDevice9*;
    using Observer=void(*)(Device,Surface,bool);
    inline static Observer notify{};
    using ResetObserver=void(*)(Device);
    inline static ResetObserver beforeReset{};
    inline static InlineHook color,depth,reset;

    static HRESULT STDMETHODCALLTYPE resetDevice(Device dev,D3DPRESENT_PARAMETERS* params) {
        beforeReset(dev);
        auto call=reset.original<decltype(&resetDevice)>();
        if(params && runtimeOptions.ready) {
            auto copy=*params;
            copy.PresentationInterval=settings().vsync?D3DPRESENT_INTERVAL_ONE:D3DPRESENT_INTERVAL_IMMEDIATE;
            if(copy.PresentationInterval!=params->PresentationInterval) {
                auto hr=call(dev,&copy);
                if(SUCCEEDED(hr)) { *params=copy; return hr; }
                if(hr!=D3DERR_INVALIDCALL) return hr;
            }
        }
        return call(dev,params);
    }

    static HRESULT STDMETHODCALLTYPE setTarget(Device dev,DWORD index,Surface next) {
        if (!index) notify(dev,next,false);
        return color.original<decltype(&setTarget)>()(dev,index,next);
    }
    static HRESULT STDMETHODCALLTYPE setDepth(Device dev,Surface next) {
        // The game can replace Z directly. The armed scene compares the
        // old binding with next and ignores redundant binds.
        notify(dev,next,true);
        return depth.original<decltype(&setDepth)>()(dev,next);
    }
    using Warm=void(*)(Device,IDirect3DResource9*,unsigned);
    inline static Warm warm{};
    inline static InlineHook texture,vertex,index;
    static HRESULT STDMETHODCALLTYPE makeTexture(Device d,UINT w,UINT h,UINT levels,DWORD usage,D3DFORMAT fmt,
        D3DPOOL pool,IDirect3DTexture9** out,HANDLE* share) {
        auto hr=texture.original<decltype(&makeTexture)>()(d,w,h,levels,usage,fmt,pool,out,share);
        if (FAILED(hr) || pool!=D3DPOOL_MANAGED || (usage&D3DUSAGE_DYNAMIC) ||
            !out || !*out || !w || !h || w>2048 || h>2048) return hr;
        // Count source payload including BC block rounding and the mip tail.
        // Leave uncommon surfaces and large atlases to normal demand loading.
        unsigned block=4,stride=0;
        switch (fmt) {
            case D3DFMT_DXT1: stride=8; break;
            case D3DFMT_DXT3: case D3DFMT_DXT5: stride=16; break;
            case D3DFMT_A8R8G8B8: case D3DFMT_X8R8G8B8: block=1; stride=4; break;
            default: return hr;
        }
        unsigned bytes=0;
        for (unsigned i=1;;++i) {
            bytes+=((w+block-1)/block)*((h+block-1)/block)*stride;
            if (i==levels || (w==1 && h==1)) break;
            if (w>1) w>>=1;
            if (h>1) h>>=1;
        }
        warm(d,*out,bytes);
        return hr;
    }
    static HRESULT STDMETHODCALLTYPE makeVertices(Device d,UINT bytes,DWORD usage,DWORD fvf,
        D3DPOOL pool,IDirect3DVertexBuffer9** out,HANDLE* share) {
        auto hr=vertex.original<decltype(&makeVertices)>()(d,bytes,usage,fvf,pool,out,share);
        if (SUCCEEDED(hr) && pool==D3DPOOL_MANAGED && !(usage&D3DUSAGE_DYNAMIC) && out && *out)
            warm(d,*out,bytes);
        return hr;
    }
    static HRESULT STDMETHODCALLTYPE makeIndices(Device d,UINT bytes,DWORD usage,D3DFORMAT format,
        D3DPOOL pool,IDirect3DIndexBuffer9** out,HANDLE* share) {
        auto hr=index.original<decltype(&makeIndices)>()(d,bytes,usage,format,pool,out,share);
        if (SUCCEEDED(hr) && pool==D3DPOOL_MANAGED && !(usage&D3DUSAGE_DYNAMIC) && out && *out)
            warm(d,*out,bytes);
        return hr;
    }
    static bool attach(InlineHook& hook,void* entry,void* detour) {
        const auto* t=static_cast<const uint8_t*>(entry);
        if (t[0]==0xe9 || !std::memcmp(t,"\x8b\xff\x55\x8b\xec",5))
            return hook.install(entry,detour,5);
        // push imm8 followed by push imm32 or mov eax,imm32. Both
        // seven-byte prefixes end on a complete instruction boundary.
        if (t[0]==0x6a && (t[2]==0x68 || t[2]==0xb8))
            return hook.install(entry,detour,7);
        return false;
    }
public:
    static bool colorReady() { return color.is_installed(); }
    static bool depthReady() { return depth.is_installed(); }
    static bool resetReady() { return reset.is_installed(); }
    static void install(Device dev,Observer callback,ResetObserver release=nullptr) {
        auto table=*reinterpret_cast<void***>(dev);
        notify=callback;
        if (release) {
            beforeReset=release;
            attach(reset,table[16],reinterpret_cast<void*>(&resetDevice));
        }
        attach(color,table[37],reinterpret_cast<void*>(&setTarget));
        attach(depth,table[39],reinterpret_cast<void*>(&setDepth));
    }
    static void streams(Device dev,Warm fn) {
        auto table=*reinterpret_cast<void***>(dev);
        // IDirect3DDevice9::CreateTexture, CreateVertexBuffer and CreateIndexBuffer.
        warm=fn;
        attach(texture,table[23],reinterpret_cast<void*>(&makeTexture));
        attach(vertex,table[26],reinterpret_cast<void*>(&makeVertices));
        attach(index,table[27],reinterpret_cast<void*>(&makeIndices));
    }
    static void uninstall() {
        texture.uninstall(); vertex.uninstall(); index.uninstall();
        reset.uninstall();
        beforeReset=nullptr;
        depth.uninstall();
        color.uninstall();
        notify=nullptr;
    }
};
}
