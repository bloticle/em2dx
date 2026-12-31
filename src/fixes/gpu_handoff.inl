// The game and helper own separate D3D12 devices. Exchange one row-major
// buffer so neither side has to assume a vendor texture tile layout.
struct GpuHandoff {
    GpuHandoff()=default;
    GpuHandoff(const GpuHandoff&)=delete;
    GpuHandoff& operator=(const GpuHandoff&)=delete;
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    Ptr<IDirect3DDevice9On12> interop;
    Ptr<ID3D12Device> device;
    Ptr<ID3D12CommandQueue> queue;
    Ptr<ID3D12CommandAllocator> allocator;
    Ptr<ID3D12GraphicsCommandList> list;
    Ptr<ID3D12Resource> buffer;
    Ptr<ID3D12Fence> fence,produced;
    Ptr<IDirect3DTexture9> textures[2];
    HANDLE shared{},sharedFence{},event{};
    UINT width{},height{},pitch{},serial{};
    UINT64 plane{},submitted{};
    static constexpr UINT64 refreshInterval=1024;
    UINT64 nextRefresh=refreshInterval;
    unsigned refreshPlane{};
    bool disabled{};
    PTP_WORK work{};
    render_ipc::ShmTransport* producer{};
    UINT pending{};
    bool delivered{};
    bool lateReply{};
    Ptr<ID3D12Resource> targets[2];
    Ptr<ID3D12Resource> acquired[2];
    void releasePlanes() {
        for (unsigned i=0;i<2;++i) if(acquired[i]) {
            if(FAILED(interop->ReturnUnderlyingResource(textures[i].Get(),0,nullptr,nullptr))) disabled=true;
            acquired[i].Reset();
        }
    }
    void acquireNext() {
        if(!work || disabled || pending || !submitted || acquired[0] || submitted>=nextRefresh) return;
        // These private planes have no game bindings between Present and
        // the next opaque overlay. Ask 9On12 for them at the queue boundary
        // so it needn't flush the next frame's whole Z and scenery pass.
        for(unsigned i=0;i<2;++i) {
            if(FAILED(interop->UnwrapUnderlyingResource(textures[i].Get(),queue.Get(),IID_PPV_ARGS(&acquired[i])))) {
                releasePlanes();
                return;
            }
        }
    }
    // The translation queue can already be waiting for the copy fence by
    // the time we get a reply. Only a separate queue may submit the copy.
    static void CALLBACK submitCopy(PTP_CALLBACK_INSTANCE,void* context,PTP_WORK) {
        auto& g=*static_cast<GpuHandoff*>(context);
        const auto request=g.pending;
        auto& channel=*g.producer;
        const auto reply=channel.await_frame(request,g.submitted==1);
        g.lateReply=reply==render_ipc::ShmTransport::Reply::Late;
        bool ok=reply==render_ipc::ShmTransport::Reply::Ready && UINT(channel.channel()->gpu_reply)==request &&
            SUCCEEDED(g.queue->Wait(g.produced.Get(),request));
        if(ok) {
            ID3D12CommandList* commands[]={g.list.Get()};
            g.queue->ExecuteCommandLists(1,commands);
            ok=SUCCEEDED(g.queue->Signal(g.fence.Get(),g.submitted));
        }
        if(!ok) g.fence->Signal(g.submitted);
        g.delivered=ok;
    }
    bool join() {
        if(!pending) return true;
        WaitForThreadpoolWorkCallbacks(work,FALSE);
        pending=0;
        targets[0].Reset(); targets[1].Reset();
        // No copy was submitted on timeout. Its local fence was released
        // above, so the next request can reuse the planes. Never reuse a
        // failed device or a queue that failed to execute the copy.
        if(!delivered && !lateReply) disabled=true;
        return delivered;
    }
    ~GpuHandoff(){ releasePlanes();if(work){join();CloseThreadpoolWork(work);} if(sharedFence) CloseHandle(sharedFence); if(shared) CloseHandle(shared); if(event) CloseHandle(event); }

    HRESULT createPlane(IDirect3DDevice9* dev,unsigned i,Ptr<IDirect3DTexture9>& out) const {
        return dev->CreateTexture(width,height,1,D3DUSAGE_RENDERTARGET,i?D3DFMT_R32F:D3DFMT_A8B8G8R8,
                                  D3DPOOL_DEFAULT,out.GetAddressOf(),nullptr);
    }
    bool init(IDirect3DDevice9* dev,UINT w,UINT h,UINT slot) {
        if (FAILED(dev->QueryInterface(IID_PPV_ARGS(&interop))) ||
            FAILED(interop->GetD3D12Device(IID_PPV_ARGS(&device)))) return false;
        D3D12_COMMAND_QUEUE_DESC q{};
        using GetQueue=ID3D12CommandQueue*(WINAPI*)();
        auto get=reinterpret_cast<GetQueue>(GetProcAddress(GetModuleHandleW(L"d3d9.dll"),"EM2DXPresentationQueue"));
        // Creation may happen during startup before the first World pass.
        // The active view is checked at consume time on every submission.
        if(get && GetFileAttributesW(L"em2dx_serial_copy.flag")==INVALID_FILE_ATTRIBUTES)
            work=CreateThreadpoolWork(submitCopy,this,nullptr);
        // Never put a worker behind the very wait it must satisfy.
        if(work && FAILED(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)))) {
            CloseThreadpoolWork(work);
            work=nullptr;
        }
        if (get && !work) {
            Ptr<ID3D12Device> owner;
            auto* candidate=get();
            if (candidate && SUCCEEDED(candidate->GetDevice(IID_PPV_ARGS(&owner))) && owner.Get()==device.Get())
                queue=candidate;
        }
        log_line("NI_GPU: ordered presentation queue=%u async=%u",unsigned(queue && !work),unsigned(work!=nullptr));
        if ((!queue && FAILED(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)))) ||
            FAILED(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&allocator))) ||
            FAILED(device->CreateCommandList(0,q.Type,allocator.Get(),nullptr,IID_PPV_ARGS(&list))) ||
            FAILED(list->Close()) || FAILED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)))) return false;
        event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if (!event) return false;
        width=w; height=h; pitch=(4*w+255)&~255u;
        plane=(UINT64(pitch)*height+511)&~511ull;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width=2*plane; desc.Height=desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
        desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_SHARED,&desc,
            D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&buffer)))) return false;
        // Keep the names distinct even when both sets are opened on the same clock tick.
        static volatile LONG generation=LONG(GetTickCount()>>2);
        serial=(UINT(InterlockedIncrement(&generation))<<2)|1u|((slot&1u)<<1);
        wchar_t name[96];
        swprintf_s(name,L"Local\\em2dx.frame.%u.%u",GetCurrentProcessId(),serial);
        if (FAILED(device->CreateSharedHandle(buffer.Get(),nullptr,GENERIC_ALL,name,&shared))) return false;
        swprintf_s(name,L"Local\\em2dx.ready.%u.%u",GetCurrentProcessId(),serial);
        if (FAILED(device->CreateFence(0,D3D12_FENCE_FLAG_SHARED,IID_PPV_ARGS(&produced))) ||
            FAILED(device->CreateSharedHandle(produced.Get(),nullptr,GENERIC_ALL,name,&sharedFence))) return false;
        for(unsigned i=0;i<2;i++) {
            HRESULT hr=createPlane(dev,i,textures[i]);
            if (FAILED(hr)) {log_line("NI_GPU: texture %u hr=%08x",i,hr);return false;}
        }
        return true;
    }
    UINT prepare(IDirect3DDevice9* dev,UINT w,UINT h,UINT slot=0) {
        if (disabled) return 0;
        if (!width) {
            disabled=!init(dev,w,h,slot);
            log_line("NI_GPU: sharing=%d dimensions=%ux%u slot=%u",!disabled,w,h,slot);
        }
        if (disabled || w!=width || h!=height) return 0;
        // Never let the helper overwrite an in-flight copy.
        const auto result=render_ipc::await_fence(fence.Get(),event,submitted,80);
        if (result==render_ipc::Completion::Failed) {
            disabled=true;
            log_line("NI_GPU: presentation fence failed");
            return 0;
        }
        if (result==render_ipc::Completion::Pending) {
            log_line("NI_GPU: late fence, retry next frame");
            return 0;
        }
        // On D3D9On12 the time spent in ReturnUnderlyingResource grows with
        // the number of returns per texture. Retire one plane at a time after
        // its last copy has completed. Both planes are rewritten by consume()
        // before display. Keep the shared buffer, serial and fences intact.
        if (submitted>=nextRefresh) {
            nextRefresh=submitted+refreshInterval;
            Ptr<IDirect3DTexture9> fresh;
            HRESULT hr=createPlane(dev,refreshPlane,fresh);
            if (SUCCEEDED(hr)) textures[refreshPlane].Swap(fresh);
            else log_line("NI_GPU: keeping plane %u after refresh failure hr=%08x",refreshPlane,hr);
            refreshPlane^=1u;
        }
        return serial;
    }
    // Recording the destination copies can overlap helper command recording.
    // No GPU wait or execution until the exact producer request succeeds.
    template<class Await>
    bool consume(UINT request,Await&& awaitProducer,bool overlap=false) {
        if (FAILED(allocator->Reset()) || FAILED(list->Reset(allocator.Get(),nullptr))) return false;
        Ptr<ID3D12Resource> dst[2];
        unsigned count=0;
        const auto startUnwrap=ticks();
        if(acquired[0] && acquired[1]) {
            for(unsigned i=0;i<2;++i) dst[i].Swap(acquired[i]);
            count=2;
        }
        for (;count<2;count++) {
            HRESULT hr=interop->UnwrapUnderlyingResource(textures[count].Get(),queue.Get(),IID_PPV_ARGS(&dst[count]));
            if (!count) timings.unwrapColor+=ticks()-startUnwrap;
            if (FAILED(hr)) {log_line("NI_GPU: unwrap %u hr=%08x",count,hr);break;}
        }
        timings.unwrap+=ticks()-startUnwrap;
        bool ok=count==2;
        for(unsigned i=0;i<count && ok;i++) {
            auto fmt=dst[i]->GetDesc().Format;
            if (!(i ? (fmt==DXGI_FORMAT_R32_FLOAT || fmt==DXGI_FORMAT_R32_TYPELESS) :
                (fmt==DXGI_FORMAT_R8G8B8A8_UNORM || fmt==DXGI_FORMAT_R8G8B8A8_TYPELESS))) {
                log_line("NI_GPU: incompatible plane=%u fmt=%u",i,fmt); ok=false;break;
            }
            D3D12_TEXTURE_COPY_LOCATION src{buffer.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};
            src.PlacedFootprint={plane*i,{i?DXGI_FORMAT_R32_FLOAT:DXGI_FORMAT_R8G8B8A8_UNORM,width,height,1,pitch}};
            D3D12_TEXTURE_COPY_LOCATION target{dst[i].Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}};
            D3D12_RESOURCE_BARRIER b{};
            b.Transition={dst[i].Get(),0,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_DEST};
            list->ResourceBarrier(1,&b);
            list->CopyTextureRegion(&target,0,0,0,&src,nullptr);
            std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
            list->ResourceBarrier(1,&b);
        }
        ok=SUCCEEDED(list->Close()) && ok;
        if(ok && work && producer && overlap && !pending) {
            pending=request;
            ++submitted;
            for(unsigned i=0;i<2;++i) targets[i]=dst[i];
            SubmitThreadpoolWork(work);
            ID3D12Fence* done=fence.Get();
            for(unsigned i=0;i<2;++i)
                if(FAILED(interop->ReturnUnderlyingResource(textures[i].Get(),1,&submitted,&done))) ok=false;
            return ok;
        }
        const bool deliver=awaitProducer();
        const auto startExecute=ticks();
        if (ok && deliver) ok=SUCCEEDED(queue->Wait(produced.Get(),request));
        if(ok && deliver) {
            ID3D12CommandList* commands[]={list.Get()};
            queue->ExecuteCommandLists(1,commands);
            ok=SUCCEEDED(queue->Signal(fence.Get(),++submitted));
        }
        const auto startReturn=ticks();
        timings.execute+=startReturn-startExecute;
        ID3D12Fence* done=fence.Get();
        const bool queued=ok && deliver;
        for(unsigned i=0;i<count;i++)
            if (FAILED(interop->ReturnUnderlyingResource(textures[i].Get(),queued?1:0,&submitted,&done))) ok=false;
        timings.giveBack+=ticks()-startReturn;
        return ok;
    }
};

// The helper can retain an open handle to the old generation. Always
// advertise a new name after retiring the local pair, even at the same size.
struct GpuHandoffSlot {
    std::optional<GpuHandoff> gpu{std::in_place};
    IDirect3DDevice9* owner{};
    UINT width{},height{};

    bool matches(IDirect3DDevice9* dev,UINT w,UINT h) const {
        return owner==dev && width==w && height==h;
    }
    bool retire() {
        gpu->join();
        if (gpu->submitted) {
            render_ipc::await_fence(gpu->fence.Get(),gpu->event,gpu->submitted,200);
            // A wait registration can itself fail. Verify the actual value
            // before freeing resources. Device removal reports UINT64_MAX.
            if (gpu->fence->GetCompletedValue()<gpu->submitted) {
                log_line("NI_GPU: deferring retirement until destination copy completes");
                return false;
            }
        }
        gpu.emplace();
        owner=nullptr;
        return true;
    }
    UINT prepare(IDirect3DDevice9* dev,UINT w,UINT h,UINT slot=0) {
        if (owner && !matches(dev,w,h) && !retire()) return 0;
        owner=dev;
        width=w;
        height=h;
        return gpu->prepare(dev,w,h,slot);
    }
};
