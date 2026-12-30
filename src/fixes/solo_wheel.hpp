#pragma once
#include "solo_controls.hpp"
#include <d3d9.h>
#include <wrl/client.h>
#include <cmath>
#include <cstring>

namespace em2dx::coop::solo {
// Premultiplied artwork at a fixed resolution. Only rebuild when a sector
// changes. Keep no device resources alive across a lost device or reset.
inline bool raster(unsigned choice,DWORD* pixels) {
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),512,-512,1,32,BI_RGB};
    DWORD* mask{};
    auto dc=CreateCompatibleDC(nullptr);
    if(!dc) return false;
    auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,reinterpret_cast<void**>(&mask),nullptr,0);
    if(!bitmap) {DeleteDC(dc);return false;}
    auto old=SelectObject(dc,bitmap);
    memset(mask,0,512*512*4);
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,RGB(255,255,255));
    auto label=[&](int x,int y,int size,const wchar_t* title) {
        auto font=CreateFontW(-size,0,0,0,800,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        auto before=SelectObject(dc,font);
        RECT rect{x-96,y-30,x+96,y+30};
        DrawTextW(dc,title,-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        SelectObject(dc,before);DeleteObject(font);
    };
    if(choice>=32) {
        label(256,218,24,L"Restart room?");
        label(256,255,19,L"Unsaved progress");
        label(256,278,19,L"will be lost");
        label(256,317,19,L"Release to cancel");
    } else {
    label(256,84,30,L"Jump");label(427,256,29,choice&8?L"Locked":L"Shock");
    label(256,428,30,L"Spin");label(84,256,27,L"Recall");
    label(256,244,29,L"Oswald");label(256,278,20,(choice&7)==1?L"Cancel":L"Release");
    }
    GdiFlush();
    for(int j=0;j<512;++j) for(int i=0;i<512;++i) {
        float x=i-255.5f,y=j-255.5f,r=sqrtf(x*x+y*y);
        unsigned sector=fabsf(x)>fabsf(y)?(x>0?Shock:Recall):(y>0?Spin:Jump);
        bool active=sector+1==(choice&7);
        bool center=r<=92;
        bool wedge=r>=99 && r<=(active?249:239) && fabsf(fabsf(x)-fabsf(y))>4;
        auto index=j*512+i;
        if(choice>=32) {
            center=r<=151;
            wedge=r>=157 && r<168;
            float a=atan2f(x,-y);
            if(a<0) a+=6.2831853f;
            active=wedge && a<float(choice-32)*.62831853f;
        }
        if(!center && !wedge) {pixels[index]=0;continue;}
        bool edge=center?r>89:r>(active?244:236);
        if(choice>=32) edge=false;
        DWORD color=center?(edge?0xff73dcec:0xf0091b30):
            active?(edge?0xffffe7a2:0xfff5ad46):edge?0xff52b2ce:0xe2092942;
        DWORD ink=active&&!center?0xff172039:(sector==Shock && !center && (choice&8))?0xff8399a0:0xfff1f9f5;
        unsigned a=mask[index]&255;
        DWORD result=0;
        for(unsigned k=0;k<=24;k+=8)
            result|=((((color>>k)&255)*(255-a)+((ink>>k)&255)*a)/255)<<k;
        pixels[index]=result;
    }
    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
    return true;
}

inline void draw(IDirect3DDevice9* d) {
    auto choice=display.load();
    if(!choice) return;
    static DWORD image[512*512];
    static unsigned last{};
    if(last!=choice) {
        if(!raster(choice,image)) return;
        last=choice;
    }
    using Microsoft::WRL::ComPtr;
    ComPtr<IDirect3DSurface9> back,rt;
    ComPtr<IDirect3DStateBlock9> saved;
    ComPtr<IDirect3DTexture9> texture;
    D3DSURFACE_DESC desc{};
    if(FAILED(d->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back)) ||
       FAILED(back->GetDesc(&desc)) || FAILED(d->GetRenderTarget(0,&rt)) ||
       FAILED(d->CreateStateBlock(D3DSBT_ALL,&saved)) ||
       FAILED(d->CreateTexture(512,512,1,D3DUSAGE_DYNAMIC,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&texture,nullptr))) return;
    D3DLOCKED_RECT lock{};
    if(FAILED(texture->LockRect(0,&lock,nullptr,D3DLOCK_DISCARD))) return;
    for(int i=0;i<512;++i) memcpy(static_cast<BYTE*>(lock.pBits)+i*lock.Pitch,image+i*512,2048);
    texture->UnlockRect(0);
    if(FAILED(d->BeginScene())) return;
    if(SUCCEEDED(d->SetRenderTarget(0,back.Get()))) {
        const float cx=desc.Width*.5f-.5f,cy=desc.Height*.5f-.5f;
        const float r=.235f*float(desc.Width<desc.Height?desc.Width:desc.Height);
        struct V {float x,y,z,w,u,v;} v[]={{cx-r,cy-r,0,1,0,0},{cx+r,cy-r,0,1,1,0},
                                          {cx-r,cy+r,0,1,0,1},{cx+r,cy+r,0,1,1,1}};
        d->SetVertexShader(nullptr);d->SetPixelShader(nullptr);
        d->SetFVF(D3DFVF_XYZRHW|D3DFVF_TEX1);
        d->SetTexture(0,texture.Get());
        d->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);
        d->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1);
        d->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_TEXTURE);
        d->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_TEXTURE);
        d->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,0);
        d->SetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE);
        d->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE);
        d->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_LINEAR);
        d->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);
        for(auto s:{D3DRS_ZENABLE,D3DRS_ZWRITEENABLE,D3DRS_SCISSORTESTENABLE,D3DRS_ALPHATESTENABLE,
                    D3DRS_LIGHTING,D3DRS_FOGENABLE,D3DRS_STENCILENABLE,D3DRS_SEPARATEALPHABLENDENABLE})
            d->SetRenderState(s,FALSE);
        d->SetRenderState(D3DRS_COLORWRITEENABLE,7);
        d->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);
        d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
        d->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD);
        d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_ONE);
        d->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA);
        if(SUCCEEDED(d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,v,sizeof(V))) && choice>=32)
            warningAt=GetTickCount64();
        d->SetRenderTarget(0,rt.Get());
    }
    d->EndScene();saved->Apply();
}
}
