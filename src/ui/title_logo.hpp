#pragma once
#include "options_movie.hpp"
#include "../core/flight_recorder.hpp"
#include <windows.h>
#include <d3d9.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>

namespace em2dx::hud::title {
using Microsoft::WRL::ComPtr;
// Match only the retail title texture. Leave modded logos and other UI alone.
inline bool matches(IDirect3DTexture9* src) {
    D3DLOCKED_RECT rect{};
    if(FAILED(src->LockRect(0,&rect,nullptr,D3DLOCK_READONLY))) return false;
    uint32_t crc=0;
    if(rect.pBits && rect.Pitch>=4096) {
        const auto* data=static_cast<const uint8_t*>(rect.pBits);
        if(rect.Pitch==4096) crc=ui::movieCrc(data,524288);
        else {
            ui::Bytes rows(524288);
            for(int y=0;y<128;++y) memcpy(rows.data()+4096*y,data+rect.Pitch*y,4096);
            crc=ui::movieCrc(rows.data(),unsigned(rows.size()));
        }
    }
    if(FAILED(src->UnlockRect(0))) return false;
    switch(crc) {
        case 0xd7fec9ab: case 0x8a6468ad: case 0x7de5cd32:
        case 0x0a9bc051: case 0x3fe4686d: return true;
        default: return false;
    }
}

inline ComPtr<IDirect3DTexture9> create(IDirect3DDevice9* dev, IDirect3DTexture9* src) {
    if(!matches(src)) return {};
    HMODULE module{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&create),&module)) return {};
    auto resource=FindResourceW(module,MAKEINTRESOURCEW(101),MAKEINTRESOURCEW(10));
    if(!resource) return {};
    auto data=static_cast<BYTE*>(LockResource(LoadResource(module,resource)));
    if(!data) return {};
    struct Apartment {
        HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        ~Apartment(){ if(SUCCEEDED(hr)) CoUninitialize(); }
    } apartment;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICBitmapSource> pixels;
    // The native title quad compresses Y. Compensate in texture space so
    // the release logo retains its proportions through the intro animation.
    constexpr UINT w=2048,h=1024,artW=1920,artH=900;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) ||
       FAILED(factory->CreateStream(&stream)) ||
       FAILED(stream->InitializeFromMemory(data,SizeofResource(module,resource))) ||
       FAILED(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnLoad,&decoder)) ||
       FAILED(decoder->GetFrame(0,&frame)) || FAILED(factory->CreateBitmapScaler(&scaler)) ||
       FAILED(scaler->Initialize(frame.Get(),artW,artH,WICBitmapInterpolationModeFant)) ||
       FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA,scaler.Get(),&pixels))) return {};
    ComPtr<IDirect3DTexture9> result;
    D3DLOCKED_RECT dest{};
    if(FAILED(dev->CreateTexture(w,h,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&result,nullptr)) ||
       FAILED(result->LockRect(0,&dest,nullptr,0))) return {};
    auto* buf=static_cast<BYTE*>(dest.pBits);
    memset(buf,0,h*dest.Pitch);
    HRESULT hr=pixels->CopyPixels(nullptr,dest.Pitch,artH*dest.Pitch,buf+2*(w-artW));
    // Illuminate the printed faces from above left. Sample only inside
    // the silhouette for highlights, keeping the trailer's clean edges.
    const auto alpha=[&](int x,int y) {
        if(UINT(x)>=w || UINT(y)>=artH) return 0.f;
        return buf[dest.Pitch*y+4*x+3]/255.f;
    };
    uint32_t seed=971;
    for(int y=0;y<int(artH);++y) {
        BYTE* p=buf+y*dest.Pitch;
        for(int x=0;x<int(w);++x,p+=4) {
            if(!p[3]) continue;
            seed=1664525u*seed+1013904223u;
            float grain=float(seed>>24)/255.f-.5f;
            float key=1-.55f*alpha(x-1,y-3)-.30f*alpha(x-2,y-6)-.15f*alpha(x-4,y-10);
            float shade=1-.6f*alpha(x+2,y+5)-.4f*alpha(x+3,y+11);
            const bool ink=y<int(artH*46/100);
            const float t=ink?y/405.f:(y-430)/370.f;
            const float gleam=std::exp(-std::pow((t-.27f+.10f*std::sin(x*.008f))*5.f,2.f));
            for(int c=0;c<3;++c) {
                constexpr float navy[]={74,35,19},falloff[]={46,24,12},light[]={28,17,11};
                float face=ink?navy[c]-falloff[c]*t+light[c]*gleam:p[c]*(.91f-.20f*t)+12*gleam;
                face=face*(1-.34f*shade)+(249-face)*key*.46f+grain*(ink?12:20);
                p[c]=BYTE(std::clamp(face,0.f,255.f));
            }
        }
    }
    // A soft contact shadow anchors the ink to the film. Traverse bottom
    // up so each tap still reads the source alpha, never the shadow.
    for(int y=artH-1;y>=0;--y) {
        BYTE* p=buf+y*dest.Pitch;
        for(int x=0;x<int(w);++x,p+=4) {
            if(p[3]==255) continue;
            const float blur=alpha(x-2,y-8)*.4f+.15f*(alpha(x-5,y-8)+alpha(x+1,y-8)+
                                                        alpha(x-2,y-4)+alpha(x-2,y-12));
            const float a=blur*.22f*(255-p[3]);
            if(a<1) continue;
            for(int c=0;c<3;++c) p[c]=BYTE((p[c]*p[3]+a*18)/(p[3]+a));
            p[3]=BYTE(p[3]+a);
        }
    }
    if(FAILED(result->UnlockRect(0)) || FAILED(hr)) return {};
    log_line("NI_TITLE: EM2DX logo loaded");
    return result;
}
}
