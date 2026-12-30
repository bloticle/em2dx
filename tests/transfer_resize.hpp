#pragma once
#include "../src/fixes/split_surfaces.hpp"

namespace em2dx::test_transfer {
// Exercise the retirement guard even when fullscreen play prevents
// creation of a second windowed D3D9 device.
static int delayedCopy() {
    GpuHandoffSlot slot;
    auto& g=*slot.gpu;
    OK(hardware->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&g.fence)));
    g.event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if (!g.event) return 92;
    g.submitted=2;
    g.serial=17;
    // An event for an earlier submission cannot authorize retirement.
    OK(g.fence->Signal(1));
    SetEvent(g.event);
    if (slot.retire() || slot.gpu->serial!=17 || !slot.gpu->fence || !slot.gpu->event) return 93;
    OK(slot.gpu->fence->Signal(2));
    if (!slot.retire() || slot.gpu->serial || slot.gpu->fence || slot.gpu->event) return 94;
    puts("Retained resources on stale notification and timeout, released at exact completion");
    return 0;
}

template<class T>
static int openExchange(const wchar_t* kind,UINT serial,ComPtr<T>& result) {
    wchar_t name[96];
    swprintf_s(name,L"Local\\em2dx.%s.%u.%u",kind,GetCurrentProcessId(),serial);
    HANDLE handle=nullptr;
    OK(hardware->OpenSharedHandleByName(name,GENERIC_ALL,&handle));
    ComPtr<T> next;
    auto status=hardware->OpenSharedHandle(handle,IID_PPV_ARGS(&next));
    CloseHandle(handle);
    OK(status);
    result.Swap(next);
    return 0;
}

template<class Expected>
static int pixels(IDirect3DDevice9* dev,IDirect3DSurface9* surface,UINT w,UINT h,DWORD mask,Expected expected) {
    D3DSURFACE_DESC desc{};
    OK(surface->GetDesc(&desc));
    if (desc.Width!=w || desc.Height!=h) return 81;
    ComPtr<IDirect3DSurface9> read;
    OK(dev->CreateOffscreenPlainSurface(w,h,desc.Format,D3DPOOL_SYSTEMMEM,&read,nullptr));
    OK(dev->GetRenderTargetData(surface,read.Get()));
    D3DLOCKED_RECT data{};
    OK(read->LockRect(&data,nullptr,D3DLOCK_READONLY));
    UINT bad=0;
    for (UINT y=0;y<h;++y) {
        auto row=reinterpret_cast<const DWORD*>(static_cast<const BYTE*>(data.pBits)+y*data.Pitch);
        for (UINT x=0;x<w;++x) bad+=((row[x]^expected(x,y))&mask)!=0;
    }
    OK(read->UnlockRect());
    if (bad) printf("Wrong pixels %u at %ux%u\n",bad,w,h);
    return bad?82:0;
}

struct ResizeProbe {
    GpuHandoffSlot slots[2];
    coop::SplitSurfaces panes;
    UINT last[2]{},requests{},resets{};
    // Retain the old resources across resize until their replacements open.
    ComPtr<ID3D12Resource> buffer[2];
    ComPtr<ID3D12Fence> ready[2];
    inline static ResizeProbe* active{};

    explicit ResizeProbe(IDirect3DDevice9* dev) {
        active=this;
        scene::OpaqueHooks::install(dev,[](IDirect3DDevice9*,IDirect3DSurface9*,bool){},
            [](IDirect3DDevice9* device){
                auto& p=*active;
                ++p.resets;
                if (p.panes.owner==device) p.panes.reset();
                for (auto& slot:p.slots) if (slot.owner==device) slot.retire();
            });
    }
    ~ResizeProbe() { scene::OpaqueHooks::uninstall(); active=nullptr; }

    int exchange(IDirect3DDevice9* dev,UINT w,UINT h,UINT index) {
        auto& slot=slots[index];
        UINT serial=slot.prepare(dev,w,h,index);
        if (!serial || serial==last[index] || ((serial>>1)&1)!=index) return 83;
        last[index]=serial;
        auto& gpu=*slot.gpu;
        gpu.queue=ordered;
        if (openExchange(L"frame",serial,buffer[index]) || openExchange(L"ready",serial,ready[index])) return 84;
        auto desc=buffer[index]->GetDesc();
        if (gpu.pitch!=((4*w+255)&~255u) || gpu.plane!=((UINT64(gpu.pitch)*h+511)&~511ull) ||
            desc.Width!=2*gpu.plane || ready[index]->GetCompletedValue()!=0) return 85;

        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_UPLOAD};
        ComPtr<ID3D12Resource> staging;
        OK(hardware->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
            D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&staging)));
        void* mapped=nullptr;
        OK(staging->Map(0,nullptr,&mapped));
        const UINT seq=++requests;
        auto color=[=](UINT x,UINT y){return 0xff000000u|(seq<<16)|((x&255)<<8)|(y&255);};
        auto depth=[=](UINT x,UINT y){return (x+y+seq)%2?0x3e800000u:0x3f400000u;};
        for (UINT y=0;y<h;++y) {
            auto row=static_cast<BYTE*>(mapped)+y*gpu.pitch;
            for (UINT x=0;x<w;++x) {
                reinterpret_cast<DWORD*>(row)[x]=color(x,y);
                reinterpret_cast<DWORD*>(row+gpu.plane)[x]=depth(x,y);
            }
        }
        staging->Unmap(0,nullptr);
        OK(gpu.allocator->Reset());
        OK(gpu.list->Reset(gpu.allocator.Get(),nullptr));
        gpu.list->CopyResource(buffer[index].Get(),staging.Get());
        OK(gpu.list->Close());
        ID3D12CommandList* lists[]={gpu.list.Get()};
        ordered->ExecuteCommandLists(1,lists);
        OK(ordered->Signal(ready[index].Get(),seq));
        OK(ordered->Signal(gpu.fence.Get(),++gpu.submitted));
        if (slot.prepare(dev,w,h,index)!=serial || !gpu.consume(seq,[]{return true;})) return 86;
        ComPtr<IDirect3DSurface9> a,b;
        OK(gpu.textures[0]->GetSurfaceLevel(0,&a));
        OK(gpu.textures[1]->GetSurfaceLevel(0,&b));
        if (int rc=pixels(dev,a.Get(),w,h,~0u,color)) return rc;
        return pixels(dev,b.Get(),w,h,~0u,depth);
    }

    int pending(IDirect3DDevice9* dev) {
        // Hold back the completion signal without stalling the display queue.
        auto& slot=slots[0];
        auto& gpu=*slot.gpu;
        const auto serial=slot.prepare(dev,gpu.width,gpu.height);
        if (!serial) return 90;
        const auto fenceValue=++gpu.submitted;
        if (slot.prepare(dev,333,179) || slot.gpu->serial!=serial ||
            !slot.gpu->textures[0] || !slot.gpu->textures[1]) return 91;
        OK(gpu.fence->Signal(fenceValue));
        if (int rc=exchange(dev,333,179,0)) return rc;
        puts("Deferred pending resize and verified both planes after retry");
        return 0;
    }

    int layout(IDirect3DDevice9* dev,UINT w,UINT h,bool horizontal,unsigned first) {
        const DWORD colors[2]={0xff00ff00,0xffff0000};
        ComPtr<IDirect3DSurface9> back;
        OK(dev->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back));
        for (unsigned step=0;step<2;++step) {
            const auto eye=first^step;
            OK(dev->Clear(0,nullptr,D3DCLEAR_TARGET,colors[eye],1,0));
            if (!panes.collect(dev,eye,horizontal) || panes.validViews!=(step?3u:1u<<eye)) return 87;
            if (int rc=pixels(dev,back.Get(),w,h,0x00ffffff,[&](UINT x,UINT y){
                return colors[step?(horizontal?y>=h/2:x>=w/2):eye];
            })) return rc;
        }
        return 0;
    }
};

static int resize(IDirect3DDevice9* dev,D3DPRESENT_PARAMETERS pp,bool native) {
    ResizeProbe probe(dev);
    if (!scene::OpaqueHooks::resetReady()) {
        auto t=static_cast<const BYTE*>((*reinterpret_cast<void***>(dev))[16]);
        printf("Unsupported reset entry %02x %02x %02x %02x %02x %02x %02x\n",t[0],t[1],t[2],t[3],t[4],t[5],t[6]);
        return 88;
    }
    const UINT sizes[][2]={{320,180},{641,359},{641,359},{320,180},{853,480}};
    for (unsigned i=0;i<5;++i) {
        auto params=pp;
        const UINT w=params.BackBufferWidth=sizes[i][0],h=params.BackBufferHeight=sizes[i][1];
        OK(dev->Reset(&params));
        if (probe.resets!=i+1 || probe.panes.validViews || probe.slots[0].owner || probe.slots[1].owner) return 89;
        if (!native) for (UINT j=0;j<2;++j) {
            if (int rc=probe.exchange(dev,w,h,j)) return rc;
            if (int rc=probe.exchange(dev,w+3,h+1,j)) return rc;
        }
        if (!native && !i) {
            if (int rc=probe.pending(dev)) return rc;
        }
        if (int rc=probe.layout(dev,w,h,false,0)) return rc;
        if (int rc=probe.layout(dev,w,h,true,1)) return rc;
        if (int rc=probe.layout(dev,w,h,false,1)) return rc;
    }
    printf("Passed %u resets, %u transfer generations, 15 pane pairs, full pixel readback\n",
        probe.resets,probe.requests);
    return 0;
}
}
