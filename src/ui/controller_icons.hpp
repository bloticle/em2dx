#pragma once
#include "../core/prompt_style.hpp"
#include "keycap.hpp"
#include <cmath>

namespace em2dx::glyph {
using Microsoft::WRL::ComPtr;
using Texture=ComPtr<IDirect3DTexture9>;

// BC3 level zero, excluding driver padding. UIControllerButton and the
// gameplay PlatformPrompt strips are separate resources. Never classify a
// texture by size alone, especially the keyboard and localized prompt art.
inline Button recognize(uint32_t hash,int width,int height) {
    if (width==height && (height==32 || height==64)) {
        if (height==32) {
            if (hash==0x9bbd2be9) return X;
            if (hash==0x50046e5f) return Y;
            if (hash==0xfbff796d) return A;
            if (hash==0x824882d8) return B;
        } else {
            if (hash==0xe1db8d7b) return LB;
            if (hash==0x8681c5e4) return RB;
        }
        constexpr uint32_t button[]={0x60230838,0x82e3aff8,0xb2229551,0x17f3a649,
            0xda1ccfef,0x0e9156b9,0xa2115927,0xade9f2ce,0xaedaef4c,
            0xfbcca51d,0xaa3cf89e,0x242b9428,0xe43d9561,0x4f8de381};
        for (unsigned i=0;i<std::size(button);++i)
            if (button[i]==hash && height==(i<LS?32:64)) return Button(i);
    } else if (width==height*8 && (height==128 || height==64 || height==32)) {
        struct Strip {Button code;uint32_t hashes[3];};
        constexpr Strip strips[]={
            {A,{0xd59cc593,0x2e1687ea,0xa6b8efb8}}, {B,{0x6ff476ea,0xd6ee7f90,0x59a1bf4a}},
            {X,{0x5ee1a203,0x383a773a,0xcab5a89d}}, {Y,{0x7d69a38e,0x353a94a0,0x622ef10c}},
            {RB,{0xae9fe722,0xccb67fa9,0xe09ed39e}},
            // The stock filename describes the mouse side. The icon in
            // lt_lm is RT and the icon in rt_rm is LT.
            {RT,{0x27154611,0xf8e27886,0x8500f3f5}}, {LT,{0x72dfc446,0x8b766df3,0x032c38de}},
            {RS,{0x78fb72c2,0xc0e287a2,0xa303110d}}, {R3,{0x689c9c9d,0x03d45997,0x1237400f}},
            {DPad,{0xe88929b7,0x25897d97,0xcf312564}}};
        for(auto& item:strips) if(item.hashes[height==128?0:height==64?1:2]==hash) return item.code;
    }
    return Unknown;
}

inline float line(float x,float y,float a,float b,float c,float d) {
    const float u=c-a,v=d-b;
    const float t=std::clamp(((x-a)*u+(y-b)*v)/(u*u+v*v),0.f,1.f);
    const float dx=x-a-u*t,dy=y-b-v*t;
    return std::sqrt(dx*dx+dy*dy);
}
inline float symbol(Button b,float x,float y) {
    switch(b) {
    case A:return std::min(line(x,y,-24,-24,24,24),line(x,y,24,-24,-24,24));
    case B:return std::abs(std::sqrt(x*x+y*y)-30.f);
    case X:return std::abs(std::max(std::abs(x),std::abs(y))-25.f);
    case Y:return std::min(line(std::abs(x),y,0,-31,32,24),line(x,y,-32,24,32,24));
    default:return 100;
    }
}

// Draw at 128 px once per source and style. Average the coverage of
// the same artwork for every mip, including the distant overhead hints.
struct Art {
    uint8_t pixels[128][128][4]{};
    bool build(Style family,Button b) {
        if (family<=Auto || family>=Count || b>=Unknown) return false;
        const bool ps=family==DualShock || family==DualSense;
        const bool shape=ps && b<=Y,bar=b>=LB && b<=RT;
        const bool dpad=b>=DPad;
        const bool menu=b==Start && family!=Switch;
        const bool stick=b>=LS && b<=R3;
        int shift=0;
        hud::keycap::Mask mask;
        if (!shape && !menu && !dpad) {
            wchar_t text[16]{};
            const char* s=label(family,b);
            for(int i=0;s[i] && i<15;++i) text[i]=wchar_t(s[i]);
            if(!mask.text(text,bar?58:stick?59:82,bar?96:stick?68:84)) return false;
            int top=128,bottom=-1;
            for(int row=0;row<128;++row) for(auto a:mask.ink[row]) if(a>64) {
                top=std::min(top,row);
                bottom=row;
            }
            if (bottom<0) return false;
            shift=(top+bottom)/2-62;
        }
        constexpr unsigned colors[]={0x75bcff,0xff7276,0xffa0dc,0x64efd0};
        constexpr unsigned xbox[]={0x64ca36,0xfb4441,0x51adff,0xffcb38};
        const unsigned ink=shape && family==DualShock?colors[b]:
                           family==Xbox && b<=Y?xbox[b]:0xfffcf2;
        for(int j=0;j<128;++j) for(int i=0;i<128;++i) {
            float x=i-63.5f,y=j-62.5f;
            float dx=std::abs(x),dy=std::abs(y);
            float r=std::sqrt(x*x+y*y);
            float edge=59-r;
            if (bar) {
                float a=std::max(0.f,dx-43),c=std::max(0.f,dy-20);
                edge=18-std::sqrt(a*a+c*c);
            }
            if (dpad) edge=std::min(56-std::max(dx,dy),19-std::min(dx,dy));
            if(edge<=-.5f) continue;
            float coverage=j+shift>=0 && j+shift<128 ? mask.ink[j+shift][i]/255.f : 0;
            if (shape) coverage=std::clamp(5.f-symbol(b,x,y),0.f,1.f);
            if (menu) coverage=std::clamp(4.f-std::max(dx-23,std::min(dy,std::abs(dy-16))),0.f,1.f);
            if (b==DPad) coverage=std::clamp(std::min(43-std::max(dx,dy),5-std::min(dx,dy)),0.f,1.f);
            if (b>=Up) {
                float along=b==Up?-y:b==Down?y:b==Left?-x:x;
                const float across=b==Up || b==Down?dx:dy;
                coverage=std::clamp(std::min(along-12,49-along-2*across),0.f,1.f);
            }
            const float glint=std::max(0.f,1-((x+24)*(x+24)+(y+36)*(y+36))/1900.f);
            float shade=edge<4?9:edge<7?105-y*.65f:38-y*.32f+glint*glint*52;
            if(stick && r>42 && r<51) shade=r<46?113-y:12;
            auto* p=pixels[j][i];
            for(int k=0;k<3;++k)
                p[k]=hud::Tile::byte((shade+float(2-k)*4)*(1-coverage)+float((ink>>(8*k))&255)*coverage);
            p[3]=hud::Tile::byte((edge+.5f)*255);
        }
        return true;
    }
    void write(uint8_t* dst,int pitch,int side) const {
        const int step=128/side;
        for(int j=0;j<side;++j) for(int i=0;i<side;++i) {
            unsigned sum[4]{};
            for(int y=j*step;y<(j+1)*step;++y) for(int x=i*step;x<(i+1)*step;++x) {
                auto p=pixels[y][x];
                for(int k=0;k<3;++k) sum[k]+=p[k]*p[3];
                sum[3]+=p[3];
            }
            auto out=dst+j*pitch+i*4;
            for(int k=0;k<3;++k) out[k]=uint8_t(sum[k]/std::max(1u,sum[3]));
            out[3]=uint8_t(sum[3]/unsigned(step*step));
        }
    }
};

inline Button inspect(IDirect3DTexture9* src) {
    constexpr GUID id={0x164cb7d3,0x7f56,0x431d,{0x98,0x18,0xaa,0x32,0x53,0x77,0x29,0xcb}};
    Button result=Unknown;
    DWORD bytes=sizeof(result);
    if(SUCCEEDED(src->GetPrivateData(id,&result,&bytes))) return result;
    D3DSURFACE_DESC d{};
    if(FAILED(src->GetLevelDesc(0,&d))) return Unknown;
    if (d.Format==D3DFMT_DXT5 && d.Pool==D3DPOOL_MANAGED && !d.Usage &&
        ((d.Width==d.Height && d.Height<=64) || d.Width==8*d.Height) &&
        (d.Height==32 || d.Height==64 || d.Height==128)) {
        D3DLOCKED_RECT r{};
        if(FAILED(src->LockRect(0,&r,nullptr,D3DLOCK_READONLY))) return Unknown;
        if(r.pBits && r.Pitch>=int(4*d.Width)) {
            uint32_t hash=2166136261u;
            for(unsigned y=0;y<d.Height/4;++y) for(unsigned x=0;x<4*d.Width;++x)
                hash=(hash^static_cast<const uint8_t*>(r.pBits)[y*r.Pitch+x])*16777619u;
            result=recognize(hash,d.Width,d.Height);
        }
        if(FAILED(src->UnlockRect(0))) return Unknown;
    }
    src->SetPrivateData(id,&result,sizeof(result),0);
    return result;
}

inline Texture icon(IDirect3DDevice9* dev,IDirect3DTexture9* src,Button logical,
                    unsigned pad,bool world,int vk=0,bool second=false) {
    const auto family=style(pad);
    const auto b=world?physical(logical,pad):logical;
    if(!src || b>=Unknown || (family==Xbox && b==logical)) return {};
    // One cached replacement per pane. Cycling through styles or rebinding
    // jump replaces the previous texture instead of accumulating variants.
    GUID key={0x4ab701b2,0x5a16,0x421d,{0x88,0x55,0x7c,0x90,0x11,0,0,0}};
    key.Data4[7]=uint8_t(second);
    GUID tag=key;
    tag.Data4[6]=1;
    if(logical!=A) vk=0;
    const unsigned wanted=(unsigned(family)<<16)|(unsigned(b)<<8)|uint8_t(vk);
    unsigned cached=0;
    Texture out;
    DWORD bytes=sizeof(cached);
    if(SUCCEEDED(src->GetPrivateData(tag,&cached,&bytes)) && cached==wanted) {
        bytes=sizeof(IDirect3DTexture9*);
        if(SUCCEEDED(src->GetPrivateData(key,out.GetAddressOf(),&bytes))) return out;
    }
    auto art=std::unique_ptr<Art>(new(std::nothrow) Art);
    if(!art || !art->build(family,b)) return {};
    D3DSURFACE_DESC desc{};
    if(FAILED(src->GetLevelDesc(0,&desc))) return {};
    const bool strip=desc.Width==8*desc.Height;
    if(strip) {
        // Preserve every localized keyboard cell and the current jump binding.
        out=hud::keycap::create(dev,src,logical==A?vk:0,true);
        if(!out) return {};
    } else if(FAILED(dev->CreateTexture(128,128,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,
                                        out.GetAddressOf(),nullptr))) return {};
    for(unsigned level=0;level<out->GetLevelCount();++level) {
        D3DLOCKED_RECT r{};
        if(FAILED(out->LockRect(level,&r,nullptr,0))) return {};
        const int side=strip?int(desc.Height>>level):128;
        const bool valid=r.pBits && side>0 && side<=128 && r.Pitch>=side*(strip?32:4);
        if(valid) {
            auto dst=static_cast<uint8_t*>(r.pBits);
            art->write(dst+(strip?side*4:0),r.Pitch,side);
            if(strip) art->write(dst+side*12,r.Pitch,side);
        }
        if(FAILED(out->UnlockRect(level)) || !valid) return {};
    }
    src->FreePrivateData(tag);
    if(SUCCEEDED(src->SetPrivateData(key,static_cast<IUnknown*>(out.Get()),sizeof(IUnknown*),D3DSPD_IUNKNOWN)))
        src->SetPrivateData(tag,&wanted,sizeof(wanted),0);
    return out;
}
}
