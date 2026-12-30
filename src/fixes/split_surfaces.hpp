#pragma once
#include <d3d9.h>
#include <wrl/client.h>

namespace em2dx::coop {
struct SplitSurfaces {
    IDirect3DDevice9* owner{};
    D3DSURFACE_DESC frameDesc{};
    bool horizontal{};
    unsigned validViews{};
    Microsoft::WRL::ComPtr<IDirect3DSurface9> surfaces[2];

    void reset() {
        surfaces[0].Reset();
        surfaces[1].Reset();
        validViews=0;
        owner=nullptr;
    }
    bool collect(IDirect3DDevice9* dev,unsigned index,bool across) {
        Microsoft::WRL::ComPtr<IDirect3DSurface9> back;
        D3DSURFACE_DESC desc{};
        if (!dev || index>1 || FAILED(dev->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back)) ||
            FAILED(back->GetDesc(&desc)) || desc.Width<2 || desc.Height<2) return false;
        if (owner!=dev || horizontal!=across || frameDesc.Width!=desc.Width ||
            frameDesc.Height!=desc.Height || frameDesc.Format!=desc.Format) {
            reset();
            owner=dev;
            horizontal=across;
            frameDesc=desc;
        }
        const LONG w=desc.Width,h=desc.Height;
        const LONG x=horizontal?w:w/2,y=horizontal?h/2:h;
        // Give the second pane the extra pixel for odd dimensions.
        const RECT dst[2]={{0,0,x,y},{horizontal?0:x,horizontal?y:0,w,h}};
        const auto& rect=dst[index];
        auto& pane=surfaces[index];
        validViews&=~(1u<<index);
        if (!pane && FAILED(dev->CreateRenderTarget(rect.right-rect.left,rect.bottom-rect.top,
            desc.Format,D3DMULTISAMPLE_NONE,0,FALSE,&pane,nullptr))) return false;
        if (FAILED(dev->StretchRect(back.Get(),nullptr,pane.Get(),nullptr,D3DTEXF_LINEAR))) return false;
        validViews|=1u<<index;
        if (validViews==3) {
            for (int i=0;i<2;++i)
                if (FAILED(dev->StretchRect(surfaces[i].Get(),nullptr,back.Get(),&dst[i],D3DTEXF_NONE))) return false;
        }
        return true;
    }
};
}
