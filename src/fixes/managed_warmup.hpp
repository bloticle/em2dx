#pragma once
#include <windows.h>
#include <d3d9.h>
#include <d3d12.h>

namespace em2dx::scene {
// D3D9On12 can upload a mesh group and its textures at first draw. Queue only
// managed resources created on the device thread. The game must have a
// frame to populate them before we ask the runtime to prepare them.
class ManagedWarmup {
    // Limit the extra references held during streaming. Count logical
    // payload, not the driver's allocation alignment or backing store.
    static constexpr unsigned capacity=4096, maxBytes=128u<<20;
    struct Job { IDirect3DResource9* data; unsigned frame,bytes; };
    Job work[capacity]{};
    unsigned head{},size{},bytes{},epoch{};
    DWORD owner{};
    IDirect3DDevice9* device{};
    bool advanced{};

    IDirect3DResource9* pop() {
        const auto job=work[head];
        head=(head+1)%capacity;
        bytes-=job.bytes;
        --size;
        return job.data;
    }
    static LONGLONG now() {
        LARGE_INTEGER value;
        QueryPerformanceCounter(&value);
        return value.QuadPart;
    }
    void pump(bool loading,ID3D12Fence* fence=nullptr,UINT64 value=0) {
        if (!size || advanced || epoch==work[head].frame) return;
        // Prefer time that would be spent waiting for the previous copy.
        // Stop at completion, or after 5 ms even for a late fence. Allow
        // the same budget on loading screens, 0.25 ms in active gameplay.
        // An individual driver call cannot be preempted.
        static const LONGLONG frequency=[] {
            LARGE_INTEGER hz;
            QueryPerformanceFrequency(&hz);
            return hz.QuadPart;
        }();
        const auto until=now()+frequency/((loading || fence)?200:4000);
        const unsigned limit=loading?128:(fence?64:8);
        for (unsigned i=0;size && i<limit && epoch!=work[head].frame;++i) {
            if (fence && fence->GetCompletedValue()>=value) break;
            auto* resource=pop();
            resource->PreLoad();
            resource->Release();
            advanced=true;
            if (now()>=until) break;
        }
    }
public:
    ManagedWarmup()=default;
    ManagedWarmup(const ManagedWarmup&)=delete;
    ManagedWarmup& operator=(const ManagedWarmup&)=delete;
    void bind(IDirect3DDevice9* dev) {
        clear();
        device=dev;
        owner=GetCurrentThreadId();
    }
    unsigned pending() const { return size; }
    bool owns(IDirect3DDevice9* dev) const {
        return dev==device && GetCurrentThreadId()==owner;
    }
    void enqueue(IDirect3DDevice9* dev,IDirect3DResource9* data,unsigned length) {
        // A full queue is harmless. The normal first-use upload still works.
        if (!owns(dev) || size==capacity || length>maxBytes-bytes) return;
        // Keep space for geometry even if a group of textures arrives first.
        if (bytes+length>(96u<<20) && data->GetType()==D3DRTYPE_TEXTURE) return;
        data->AddRef();
        work[(head+size)%capacity]={data,epoch,length};
        bytes+=length;
        ++size;
    }
    void clear() {
        while (size) pop()->Release();
        advanced=false;
    }
    void reset(IDirect3DDevice9* dev) {
        if (dev==device) clear();
    }
    void beforeWait(IDirect3DDevice9* dev,ID3D12Fence* fence,UINT64 value) {
        if (dev==device && GetCurrentThreadId()==owner && fence && value)
            pump(false,fence,value);
    }
    void present(IDirect3DDevice9* dev,bool loading) {
        if (dev!=device || GetCurrentThreadId()!=owner) return;
        pump(loading);
        advanced=false;
        ++epoch;
    }
};
}
