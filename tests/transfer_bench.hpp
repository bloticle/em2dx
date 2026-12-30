#pragma once
#include <optional>
#include "../src/render64/completion_wait.hpp"

namespace em2dx::test_transfer {
static struct { LONGLONG unwrap{},unwrapColor{},execute{},giveBack{}; } timings;
static LONGLONG ticks() {
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}
template<class... Args> static void log_line(const char* fmt,Args... args) {
    printf(fmt,args...);
    puts("");
}
#include "../src/fixes/gpu_handoff.inl"

// Use the same D3D12 queue for the D3D9On12 device and destination copies.
static ComPtr<ID3D12Device> hardware;
static ComPtr<ID3D12CommandQueue> ordered;
static int prepare(D3D9ON12_ARGS& opts) {
    auto lib=LoadLibraryExW(L"d3d12.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto create=lib?reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(lib,"D3D12CreateDevice")):nullptr;
    if (!create) return 77;
    OK(create(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&hardware)));
    D3D12_COMMAND_QUEUE_DESC desc{};
    OK(hardware->CreateCommandQueue(&desc,IID_PPV_ARGS(&ordered)));
    opts.pD3D12Device=hardware.Get();
    opts.ppD3D12Queues[0]=ordered.Get();
    opts.NumQueues=1;
    return 0;
}

static int run(IDirect3DDevice9* dev,IDirect3DSurface9* target,IDirect3DSurface9* read,UINT w,UINT h,bool soak) {
    GpuHandoff gpu;
    if (!gpu.prepare(dev,w,h) || hardware.Get()!=gpu.device.Get()) return 61;
    gpu.queue=ordered;
    puts("Transfer test uses the explicit D3D9On12 queue");
    // Seed the producer buffer once. Red on the left, blue on the right.
    // Only the red side may pass the half-depth prepass.
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_UPLOAD};
    auto desc=gpu.buffer->GetDesc();
    ComPtr<ID3D12Resource> staging;
    OK(hardware->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
        D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&staging)));
    void* mapped=nullptr;
    OK(staging->Map(0,nullptr,&mapped));
    for (UINT y=0;y<h;++y) {
        auto row=static_cast<unsigned char*>(mapped)+y*gpu.pitch;
        for (UINT x=0;x<w;++x) {
            reinterpret_cast<DWORD*>(row)[x]=x<w/2?0xff0000ff:0xffff0000;
            reinterpret_cast<float*>(row+gpu.plane)[x]=x<w/2?.25f:.75f;
        }
    }
    staging->Unmap(0,nullptr);
    OK(gpu.allocator->Reset());
    OK(gpu.list->Reset(gpu.allocator.Get(),nullptr));
    gpu.list->CopyResource(gpu.buffer.Get(),staging.Get());
    OK(gpu.list->Close());
    ID3D12CommandList* lists[]={gpu.list.Get()};
    ordered->ExecuteCommandLists(1,lists);
    OK(ordered->Signal(gpu.fence.Get(),++gpu.submitted));
    ComPtr<IDirect3DTexture9> spare[2];
    for (unsigned i=0;i<2;++i)
        OK(dev->CreateTexture(w,h,1,D3DUSAGE_RENDERTARGET,i?D3DFMT_R32F:D3DFMT_A8B8G8R8,
                              D3DPOOL_DEFAULT,&spare[i],nullptr));
    LARGE_INTEGER freq{};
    QueryPerformanceFrequency(&freq);
    unsigned seq=0,replacements=0;
    const auto serial=gpu.serial;
    LONGLONG maxRenew=0,maxReplaceFrame=0;
    const std::vector<int> trials=soak?std::vector<int>(24,1):std::vector<int>{1,2,2,1,2,1,1,2};
    for (int pairs:trials) {
        const int count=soak?1000:180;
        LONGLONG start=0;
        for (int frame=seq?-32:-240;frame<count;++frame) {
            if (!frame) {timings={};start=ticks();}
            const auto before=ticks();
            auto* color=gpu.textures[0].Get();
            auto* depth=gpu.textures[1].Get();
            if (gpu.prepare(dev,w,h)!=serial) return 62;
            const bool changed[]={color!=gpu.textures[0].Get(),depth!=gpu.textures[1].Get()};
            const bool due=gpu.submitted==(replacements+1)*GpuHandoff::refreshInterval;
            if (changed[replacements%2]!=due || changed[1-replacements%2]) return 71;
            if (due) {
                ++replacements;
                maxRenew=(std::max)(maxRenew,ticks()-before);
            }
            if (pairs==2) for (int i=0;i<2;++i) spare[i].Swap(gpu.textures[i]);
            OK(gpu.produced->Signal(++seq));
            if (!gpu.consume(seq,[]{return true;})) return 63;
            OK(dev->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0xff123456,.5f,0));
            OK(dev->BeginScene());
            if (!overlay_opaque(dev,gpu.textures[0].Get(),gpu.textures[1].Get(),w,h,true)) return 64;
            OK(dev->EndScene());
            if (due) maxReplaceFrame=(std::max)(maxReplaceFrame,ticks()-before);
        }
        auto stop=ticks();
        OK(dev->GetRenderTargetData(target,read));
        D3DLOCKED_RECT lock{};
        OK(read->LockRect(&lock,nullptr,D3DLOCK_READONLY));
        unsigned bad=0;
        for (UINT y=0;y<h;++y) {
            auto row=reinterpret_cast<DWORD*>(static_cast<char*>(lock.pBits)+y*lock.Pitch);
            for (UINT x=0;x<w;++x) bad+=row[x]!=(x<w/2?0xffff0000:0xff123456);
        }
        OK(read->UnlockRect());
        double ms=1000./(freq.QuadPart*count);
        printf("Transfer pairs=%d frames=%d interval=%.4f unwrap=%.4f execute=%.4f return=%.4f bad=%u\n",
               pairs,count,(stop-start)*ms,timings.unwrap*ms,timings.execute*ms,timings.giveBack*ms,bad);
        if (soak) {
            printf("Processed %u frames, first unwrap %.4f ms\n",seq,timings.unwrapColor*ms);
            fflush(stdout);
        }
        if (bad) return 65;
    }
    if (!replacements || (soak && replacements<24)) return 72;
    printf("Plane replacements=%u longest prepare including prior fence %.4f ms, through EndScene %.4f ms\n",
           replacements,1000.*maxRenew/freq.QuadPart,1000.*maxReplaceFrame/freq.QuadPart);
    // Use both production handoffs, including distinct named resources,
    // allocators and fences. Slot 1 must light only the right half blue.
    // Vary both the color and the depth, and read each output back.
    GpuHandoff other;
    if (!gpu.prepare(dev,w,h) || !other.prepare(dev,w,h,1) ||
        other.serial==gpu.serial || ((other.serial^gpu.serial)&2)==0) return 66;
    other.queue=ordered;
    OK(staging->Map(0,nullptr,&mapped));
    for (UINT y=0;y<h;++y) {
        auto row=static_cast<unsigned char*>(mapped)+y*other.pitch;
        for (UINT x=0;x<w;++x) {
            reinterpret_cast<DWORD*>(row)[x]=0xffff8040;
            reinterpret_cast<float*>(row+other.plane)[x]=x<w/2?.75f:.25f;
        }
    }
    staging->Unmap(0,nullptr);
    OK(other.allocator->Reset());
    OK(other.list->Reset(other.allocator.Get(),nullptr));
    other.list->CopyResource(other.buffer.Get(),staging.Get());
    OK(other.list->Close());
    lists[0]=other.list.Get();
    ordered->ExecuteCommandLists(1,lists);
    OK(ordered->Signal(other.fence.Get(),++other.submitted));
    // Force replacements in both slots while alternating incompatible images.
    // Cancel a producer request immediately after each replacement. A retry
    // must reuse the same new plane and completely populate both textures.
    for (unsigned i=0;i<16;++i) {
        unsigned slot=(i%4==1 || i%4==2);
        auto& use=slot?other:gpu;
        use.nextRefresh=use.submitted;
        const auto which=use.refreshPlane;
        auto* old=use.textures[which].Get();
        if (!use.prepare(dev,w,h,slot)) return 67;
        auto* fresh=use.textures[which].Get();
        if (old==fresh || !use.consume(++seq,[]{return false;})) return 73;
        if (!use.prepare(dev,w,h,slot) || use.textures[which].Get()!=fresh) return 74;
        OK(use.produced->Signal(++seq));
        if (!use.consume(seq,[]{return true;})) return 68;
        OK(dev->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0xff123456,.5f,0));
        OK(dev->BeginScene());
        if (!overlay_opaque(dev,use.textures[0].Get(),use.textures[1].Get(),w,h,true)) return 69;
        OK(dev->EndScene());
        OK(dev->GetRenderTargetData(target,read));
        D3DLOCKED_RECT lock{};
        OK(read->LockRect(&lock,nullptr,D3DLOCK_READONLY));
        unsigned bad=0;
        for (UINT y=0;y<h;++y) {
            auto* row=reinterpret_cast<DWORD*>(static_cast<char*>(lock.pBits)+y*lock.Pitch);
            for (UINT x=0;x<w;++x) {
                DWORD expected=slot?(x<w/2?0xff123456:0xff4080ff):(x<w/2?0xffff0000:0xff123456);
                bad+=row[x]!=expected;
            }
        }
        OK(read->UnlockRect());
        if (bad) { printf("Transfer slot %u mismatches %u\n",slot,bad); return 70; }
    }
    puts("Transfer 16 alternating color and depth readbacks matched after replacement and cancellation");
    return 0;
}
}
