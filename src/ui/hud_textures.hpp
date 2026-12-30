#pragma once
#include "hud_reconstruction.hpp"
#include "keycap.hpp"
#include "controller_icons.hpp"
#include "title_logo.hpp"
#include "../core/flight_recorder.hpp"
#include "../core/verified_addrs.hpp"
#include <windows.h>
#include <d3d9.h>
#include <wrl/client.h>
#include <memory>

namespace em2dx::hud {
using Microsoft::WRL::ComPtr;
// GFx's triangle list call at 010FF5AD in DEM2. Keep every other draw
// free of texture or state queries, even for shared textures.
inline bool movie_draw(void* caller) {
    static const auto pc=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))+
        (0x010ff5af-addrs::kImageBase);
    return reinterpret_cast<uintptr_t>(caller)==pc;
}

inline ComPtr<IDirect3DTexture9> create(IDirect3DDevice9* dev,IDirect3DTexture9* src,const D3DSURFACE_DESC& desc) {
    if (desc.Width!=extent || desc.Height!=extent ||
        desc.Format!=D3DFMT_DXT5 || desc.Pool!=D3DPOOL_MANAGED || desc.Usage!=0 ||
        src->GetLevelCount()!=1) return {};
    D3DLOCKED_RECT input{};
    if (FAILED(src->LockRect(0,&input,nullptr,D3DLOCK_READONLY))) return {};
    const auto* data=static_cast<const uint8_t*>(input.pBits);
    const Icon icon=identify(data,input.Pitch);
    std::unique_ptr<Tile> tile;
    if (icon!=Icon::Unknown) {
        tile.reset(new(std::nothrow) Tile);
        if (tile) tile->decode(data,input.Pitch);
    }
    if (FAILED(src->UnlockRect(0)) || !tile) return {};
    ComPtr<IDirect3DTexture9> result;
    if (FAILED(dev->CreateTexture(target,target,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,
                                  result.GetAddressOf(),nullptr))) return {};
    D3DLOCKED_RECT output{};
    if (FAILED(result->LockRect(0,&output,nullptr,0))) return {};
    const bool valid=output.pBits && output.Pitch>=4*target;
    if (valid) tile->reconstruct(static_cast<uint8_t*>(output.pBits),output.Pitch);
    if (FAILED(result->UnlockRect(0)) || !valid) return {};
    DWORD mag=0;
    dev->GetSamplerState(0,D3DSAMP_MAGFILTER,&mag);
    log_line("NI_HUD: %s %d->%d mag=%u",icon==Icon::Portrait?"portrait":
             icon==Icon::Fairy?"fairy":"blueprint",extent,target,mag);
    return result;
}

struct Binding {
    inline static constexpr GUID key{0x14a5fbe9,0x16bc,0x446c,{0xbd,0x7e,0xa8,0x93,0x37,0x65,0xc2,0x10}};
    IDirect3DDevice9* device{};
    ComPtr<IDirect3DBaseTexture9> original;
    Binding(IDirect3DDevice9* dev,bool enabled,int actionKey=0,bool logoOnly=false,unsigned pane=0) {
        if (!enabled) return;
        static const bool control=GetEnvironmentVariableW(L"EM2DX_HUD_CONTROL",nullptr,0)!=0;
        if (control || FAILED(dev->GetTexture(0,original.GetAddressOf())) || !original ||
            original->GetType()!=D3DRTYPE_TEXTURE) return;
        auto* src=static_cast<IDirect3DTexture9*>(original.Get());
        const bool world=actionKey!=0 || pane!=0;
        const unsigned pad=world?(pane==2?glyph::playerTwo.load():glyph::playerOne.load()):glyph::menuPad();
        if (pad<4 && (glyph::style(pad)!=glyph::Xbox || (world && (buttonLayouts[pad].load() || stickProfiles[pad].load())))) {
            auto logical=glyph::inspect(src);
            auto icon=glyph::icon(dev,src,logical,pad,world,actionKey,pane==2);
            if (icon && SUCCEEDED(dev->SetTexture(0,icon.Get()))) {
                device=dev;
#if defined(EM2DX_TRAVEL_TEST)
                static unsigned seen[4]{};
                if (!(seen[pad]&(1u<<logical))) {
                    seen[pad]|=1u<<logical;
                    log_line("NI_ICONS: pad=%u style=%s key=%u world=%d",pad,glyph::names[glyph::style(pad)],logical,world);
                }
#endif
                return;
            }
        }
        // Positive and negative results belong to the source object. No
        // retained game/device references, pointer reuse or repeated locks.
        // D3DSPD_IUNKNOWN makes GetPrivateData return a retained reference.
        ComPtr<IDirect3DTexture9> replacement;
        DWORD size=sizeof(IDirect3DTexture9*);
        GUID cache=key;
        if (world) cache.Data4[6]=1;
        if (FAILED(src->GetPrivateData(cache,replacement.GetAddressOf(),&size))) {
            if(world) {
                replacement=keycap::create(dev,src,actionKey);
                if(replacement) log_line("NI_HUD: labeled action prompt vk=%d",actionKey);
            } else {
                D3DSURFACE_DESC desc{};
                if(FAILED(src->GetLevelDesc(0,&desc))) return;
                if(desc.Width==1024 && desc.Height==512 && desc.Format==D3DFMT_DXT5 && desc.Pool==D3DPOOL_MANAGED)
                    replacement=title::create(dev,src);
                else if(logoOnly) return;
                else replacement=create(dev,src,desc);
            }
            if (!replacement) {
                IDirect3DTexture9* none=nullptr;
                src->SetPrivateData(cache,&none,sizeof(none),0);
                return;
            }
            if (FAILED(src->SetPrivateData(cache,static_cast<IUnknown*>(replacement.Get()),
                                           sizeof(IUnknown*),D3DSPD_IUNKNOWN))) return;
        }
        if (!replacement || FAILED(dev->SetTexture(0,replacement.Get()))) return;
        device=dev;
        static unsigned binds=0;
        ++binds;
        if (binds<=3 || binds==120 || binds%3600==0)
            log_line("NI_HUD: bindings=%u",binds);
    }
    Binding(const Binding&)=delete;
    Binding& operator=(const Binding&)=delete;
    ~Binding() {
        if (device) device->SetTexture(0,original.Get());
    }
};
} // namespace em2dx::hud
