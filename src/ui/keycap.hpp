#pragma once
#include "hud_reconstruction.hpp"
#include <windows.h>
#include <d3d9.h>
#include <wrl/client.h>
#include <memory>

namespace em2dx::hud::keycap {
// The PC "space" tile really is an empty key. Match only the retail A
// action atlas. Other keycaps can represent different actions.
inline bool matches(const uint8_t* p,int pitch,int w,int h) {
    if (!p || pitch<4*w) return false;
    uint32_t expected=0;
    if (w==1024 && h==128) expected=0xd59cc593;
    if (w==512 && h==64) expected=0x2e1687ea;
    if (w==256 && h==32) expected=0xa6b8efb8;
    if (!expected) return false;
    uint32_t hash=2166136261u;
    for (int y=0;y<h/4;++y)
        for (int x=0;x<4*w;++x) hash=(hash^p[y*pitch+x])*16777619u;
    return hash==expected;
}

struct Mask {
    uint8_t ink[128][128]{};
    bool draw(int vk) {
        wchar_t label[64]{};
        if (vk==VK_LBUTTON || vk==VK_RBUTTON || vk==VK_MBUTTON)
            wcscpy_s(label,vk==VK_LBUTTON?L"LMB":vk==VK_RBUTTON?L"RMB":L"MMB");
        else {
            auto scan=MapVirtualKeyW(vk,MAPVK_VK_TO_VSC_EX);
            if (!scan || !GetKeyNameTextW(((scan&255)<<16) | (scan&0xff00?1<<24:0),label,64))
                return false;
            CharUpperBuffW(label,DWORD(wcslen(label)));
        }
        return text(label,52,108);
    }
    bool text(const wchar_t* label,int maxHeight,int maxWidth) {
        BITMAPINFO info{};
        info.bmiHeader={sizeof(BITMAPINFOHEADER),128,-128,1,32,BI_RGB};
        void* bits=nullptr;
        HDC dc=CreateCompatibleDC(nullptr);
        if (!dc) return false;
        HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        bool ok=false;
        if (bitmap && bits) {
            auto old=SelectObject(dc,bitmap);
            memset(bits,0,128*128*4);
            SetBkMode(dc,TRANSPARENT);
            SetTextColor(dc,RGB(255,255,255));
            for (int height=maxHeight;height>=10;height-=2) {
                auto font=CreateFontW(-height,0,0,0,FW_HEAVY,0,0,0,DEFAULT_CHARSET,0,0,
                                      ANTIALIASED_QUALITY,0,L"Segoe UI");
                if (!font) break;
                auto prev=SelectObject(dc,font);
                SIZE size{};
                if (GetTextExtentPoint32W(dc,label,int(wcslen(label)),&size) && size.cx<=maxWidth) {
                    RECT bounds{0,24,128,104};
                    ok=DrawTextW(dc,label,-1,&bounds,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX)>0;
                }
                SelectObject(dc,prev);
                DeleteObject(font);
                if (ok) break;
            }
            GdiFlush();
            for (int y=0;y<128;y++) for(int x=0;x<128;x++)
                ink[y][x]=static_cast<uint8_t*>(bits)[(128*y+x)*4];
            SelectObject(dc,old);
        }
        if (bitmap) DeleteObject(bitmap);
        DeleteDC(dc);
        return ok;
    }
    // Average coverage over the exact footprint of each mip texel.
    void blend(uint8_t* pixel,int x,int y,int edge) const {
        if (x>=edge) return;
        int scale=128/edge, sum=0;
        for (int j=0;j<scale;j++) for (int i=0;i<scale;i++)
            sum+=ink[y*scale+j][x*scale+i];
        int a=sum/(scale*scale);
        for(int k=0;k<3;k++) pixel[k]=uint8_t(pixel[k]+((255-pixel[k])*a+127)/255);
    }
};

inline Microsoft::WRL::ComPtr<IDirect3DTexture9> create(IDirect3DDevice9* dev,IDirect3DTexture9* src,
                                                        int vk,bool verifiedStrip=false) {
    D3DSURFACE_DESC d{};
    if ((!vk && !verifiedStrip) || FAILED(src->GetLevelDesc(0,&d)) || d.Format!=D3DFMT_DXT5 || d.Pool!=D3DPOOL_MANAGED ||
        d.Usage || d.Width!=8*d.Height || d.Height<32 || d.Height>128) return {};
    const auto levels=src->GetLevelCount();
    auto mask=std::unique_ptr<Mask>(new(std::nothrow) Mask);
    auto tile=std::unique_ptr<Tile>(new(std::nothrow) Tile);
    if(!tile || !mask) return {};
    Microsoft::WRL::ComPtr<IDirect3DTexture9> out;
    for (unsigned level=0;level<levels;level++) {
        D3DLOCKED_RECT in{},dst{};
        if (FAILED(src->GetLevelDesc(level,&d)) || d.Height<4 || d.Width%4 || d.Height%4 ||
            FAILED(src->LockRect(level,&in,nullptr,D3DLOCK_READONLY))) return {};
        auto base=static_cast<const uint8_t*>(in.pBits);
        bool ok=base && in.Pitch>=int(4*d.Width);
        if (!level) ok=ok && (verifiedStrip || matches(base,in.Pitch,d.Width,d.Height)) && (!vk || mask->draw(vk)) &&
            SUCCEEDED(dev->CreateTexture(d.Width,d.Height,levels,0,D3DFMT_A8R8G8B8,
                                         D3DPOOL_MANAGED,out.GetAddressOf(),nullptr));
        if (ok && SUCCEEDED(out->LockRect(level,&dst,nullptr,0))) {
            ok=dst.pBits && dst.Pitch>=int(d.Width*4);
            for (int y=0;ok && y<int(d.Height);y+=extent) for (int x=0;x<int(d.Width);x+=extent) {
                int w=std::min(extent,int(d.Width)-x),h=std::min(extent,int(d.Height)-y);
                tile->decode(base+y/4*in.Pitch+x*4,in.Pitch,w,h);
                for (int j=0;j<h;j++) for (int i=0;i<w;i++) {
                    auto p=static_cast<uint8_t*>(dst.pBits)+(y+j)*dst.Pitch+(x+i)*4;
                    Tile::encode(tile->pixels[j][i],p);
                    if(vk) mask->blend(p,x+i,y+j,d.Height);
                }
            }
            if (FAILED(out->UnlockRect(level))) ok=false;
        } else ok=false;
        if (FAILED(src->UnlockRect(level)) || !ok) return {};
    }
    return out;
}
}
