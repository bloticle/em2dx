#pragma once
#include "scenery_guard.hpp"
#include <windows.h>
#include <d3d9.h>
#include <wrl/client.h>
#include <atomic>
#include <cstdint>
#include <malloc.h>
#include <new>
#include <cstring>

namespace em2dx::skin {
// NiDX9DataStream::DX9Lock writes the CPU-skinned pose through a whole
// DISCARD mapping. Keep the CPU copy there, before it reaches write-combined
// driver memory. The resource owns the copy, even across scene changes.
inline constexpr GUID key{0xe143ae03,0x2ff2,0x4920,{0x91,0xa3,0xad,0x03,0x47,0x92,0x81,0xa1}};
// Restrict timestamp reads to an explicitly requested pass trace.
inline std::atomic<bool> traceWrites{false};
struct Pose final : IUnknown {
    LONG refs=1;
    unsigned size;
    unsigned char* data;
    void* destination=nullptr;
    bool valid=false, clothAdjusted=false;
    // The first full upload of a new managed WRITEONLY stream can be
    // captured before the driver starts using it. Never redirect a later
    // non-discard write, even if the caller maps the entire range again.
    bool firstUpload=false, awaitingFirstWrite=false;
    // An uploaded range belongs to a single dynamic-buffer allocation.
    // Discard replaces that allocation even if its COM identity survives.
    uint64_t decalPage{};
    unsigned decalOffset{};
    static constexpr unsigned uploadLimit=16u<<20;
    inline static std::atomic<unsigned> uploadBytes{};
    bool reserveUpload() {
        if (firstUpload || !data || !size) return false;
        unsigned used=uploadBytes.load(std::memory_order_relaxed);
        do {
            if (size>uploadLimit-used) return false;
        } while (!uploadBytes.compare_exchange_weak(used,used+size,std::memory_order_relaxed));
        memset(data,0,size);
        firstUpload=awaitingFirstWrite=true;
        return true;
    }
    // Mutable ribbon buffers may be written without DISCARD. Observe only
    // a fully covered range, without redirecting a partial driver mapping.
    bool monitorRange=false,rangeValid=false;
    const void* mapped=nullptr;
    unsigned mappedStart=0,mappedBytes=0;
    long long writeTick=0;
    explicit Pose(unsigned n):size(n),data(static_cast<unsigned char*>(_aligned_malloc(n,64))) {}
    // Keep optional managed scenery mirrors bounded in the 32-bit game.
    static constexpr unsigned sceneryLimit=8u*1024u*1024u;
    inline static std::atomic<unsigned> sceneryBytes{};
    bool sceneryOwned=false;
    bool reserveScenery() {
        unsigned used=sceneryBytes.load(std::memory_order_relaxed);
        do {
            if (size>sceneryLimit-used) return false;
        } while (!sceneryBytes.compare_exchange_weak(used,used+size,std::memory_order_relaxed));
        return sceneryOwned=true;
    }
    ~Pose() {
        _aligned_free(data);
        if (firstUpload) uploadBytes.fetch_sub(size,std::memory_order_relaxed);
        if (sceneryOwned) sceneryBytes.fetch_sub(size,std::memory_order_relaxed);
    }
    // Scenery needs every attribute in the buffer. A ribbon-style partial
    // observation must never be used as the rest of a mesh.
    bool completeSnapshot(unsigned bytes) const {
        return size==bytes && !mapped && !destination &&
            (valid || (rangeValid && !mappedStart && mappedBytes==size));
    }
    void seedSnapshot(const void* source) {
        decalPage=0;
        memcpy(data,source,size);
        // Publish only after the driver accepts Unlock.
        valid=rangeValid=false;
        mappedStart=0;
        mappedBytes=size;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out) override {
        if (!out) return E_POINTER;
        *out=nullptr;
        if (id!=__uuidof(IUnknown)) return E_NOINTERFACE;
        *out=static_cast<IUnknown*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        const auto n=InterlockedDecrement(&refs);
        if (!n) delete this;
        return n;
    }
};
using VB=IDirect3DVertexBuffer9;
using IB=IDirect3DIndexBuffer9;
inline Microsoft::WRL::ComPtr<Pose> lookup(IDirect3DResource9* vb) {
    Microsoft::WRL::ComPtr<Pose> pose;
    DWORD bytes=sizeof(Pose*);
    vb->GetPrivateData(key,pose.GetAddressOf(),&bytes);
    return pose;
}
// The driver can recycle an address, and Gamebryo can rewrite an existing
// managed VB without D3DUSAGE_DYNAMIC. Keep lifetime and content separate.
// The revision is a write ticket shared by all streams. A binding's latest
// ticket changes whenever ANY stream changes, even if an earlier writer had
// already modified the other streams many times.
struct ResourceTag {
    inline static scene::StreamWrites writes{};
    inline static constexpr GUID key{0x91a34ae0,0xf6e9,0x4d6a,{0xa5,0x74,0x08,0x61,0x32,0x3b,0x68,0x90}};
    uint32_t id{};
    uint64_t revision{}; // zero until vertex tracking is armed

    static ResourceTag read(IDirect3DResource9* resource) {
        ResourceTag tag{};
        DWORD size=sizeof(tag);
        if (FAILED(resource->GetPrivateData(key,&tag,&size)) || size!=sizeof(tag)) return {};
        return tag;
    }
    bool store(IDirect3DResource9* resource) const {
        return SUCCEEDED(resource->SetPrivateData(key,this,sizeof(*this),0));
    }
    static void written(IDirect3DResource9* vb) {
        auto tag=read(vb);
        if (!tag.revision) return;
        writes.write(tag.id);
        static std::atomic<uint64_t> next{2};
        tag.revision=next.fetch_add(1,std::memory_order_relaxed);
        // Never let an old revision survive a failed metadata write.
        if (!tag.store(vb)) vb->FreePrivateData(key);
    }
};

inline bool observe(VB* vb);

struct StreamRevision {
    uint64_t latest=0;
    bool complete=true;
    scene::StreamWrites::Ticket ticket{};
    bool matches(uint64_t version) const { return complete && latest && latest==version; }
};

inline uint32_t resource_identity(IDirect3DResource9* resource,StreamRevision* streams=nullptr) {
    auto tag=ResourceTag::read(resource);
    bool save=!tag.id;
    if (save) {
        static std::atomic<uint32_t> next{1};
        tag.id=next.fetch_add(1,std::memory_order_relaxed);
    }
    if (streams) {
        if (!tag.revision) {
            if (observe(static_cast<VB*>(resource))) {
                tag.revision=1;
                save=true;
            } else streams->complete=false;
        }
        if (tag.revision>streams->latest) streams->latest=tag.revision;
        streams->ticket.track(ResourceTag::writes,tag.id);
    }
    if (save && !tag.store(resource)) return 0;
    return tag.id;
}

// D3D9On12 has separate managed and default-pool implementations. Each
// must call its own original Lock/Unlock pair. Never assume identical slots
// contain identical function pointers, even on a single device.
template<unsigned Index,class Buffer=VB>
struct Observer {
    using Lock=HRESULT(STDMETHODCALLTYPE*)(Buffer*,UINT,UINT,void**,DWORD);
    using Unlock=HRESULT(STDMETHODCALLTYPE*)(Buffer*);
    inline static Lock lockBuffer{};
    inline static Unlock unlockBuffer{};
    inline static void** table{};
    static HRESULT STDMETHODCALLTYPE begin(Buffer* vb,UINT offset,UINT count,void** dst,DWORD flags) {
        auto hr=lockBuffer(vb,offset,count,dst,flags);
        if (FAILED(hr) || (flags&D3DLOCK_READONLY)) return hr;
        ResourceTag::written(vb);
        if (auto pose=lookup(vb)) {
            // Partial writes and shared NOOVERWRITE allocations invalidate the
            // snapshot. Never copy an untouched prefix over live driver bytes.
            pose->valid=false;
            pose->decalPage=0;
            pose->rangeValid=false;
            if (pose->monitorRange && dst && *dst && offset<pose->size && count<=pose->size-offset) {
                pose->mapped=*dst;
                pose->mappedStart=offset;
                pose->mappedBytes=count?count:pose->size-offset;
            }
            pose->clothAdjusted=false;
            pose->writeTick=0;
            const bool first=pose->awaitingFirstWrite;
            pose->awaitingFirstWrite=false;
            if ((first || (flags&D3DLOCK_DISCARD)) && !(flags&D3DLOCK_NOOVERWRITE) &&
                !offset && (!count || count==pose->size) && dst && *dst && !pose->destination) {
                pose->destination=*dst;
                *dst=pose->data;
            }
        }
        return hr;
    }
    static HRESULT STDMETHODCALLTYPE end(Buffer* vb) {
        auto pose=lookup(vb);
        const bool written=pose && pose->destination;
        if (written) {
            memcpy(pose->destination,pose->data,pose->size);
            pose->destination=nullptr;
        }
        const bool observed=pose && pose->mapped;
        if (observed) {
            if (!written) memcpy(pose->data+pose->mappedStart,pose->mapped,pose->mappedBytes);
            pose->mapped=nullptr;
        }
        auto hr=unlockBuffer(vb);
        if (observed) pose->rangeValid=SUCCEEDED(hr);
        if (written) {
            pose->valid=SUCCEEDED(hr);
            if (pose->valid && traceWrites.load(std::memory_order_relaxed)) {
                LARGE_INTEGER now{};
                QueryPerformanceCounter(&now);
                pose->writeTick=now.QuadPart;
            }
        }
        return hr;
    }
    static bool observe(Buffer* vb) {
        auto vt=*reinterpret_cast<void***>(vb);
        if (table) return table==vt && vt[11]==reinterpret_cast<void*>(&begin) && vt[12]==reinterpret_cast<void*>(&end);
        DWORD old{};
        if (!VirtualProtect(vt+11,2*sizeof(void*),PAGE_READWRITE,&old)) return false;
        lockBuffer=reinterpret_cast<Lock>(vt[11]);
        unlockBuffer=reinterpret_cast<Unlock>(vt[12]);
        InterlockedExchangePointer(vt+12,reinterpret_cast<void*>(&end));
        InterlockedExchangePointer(vt+11,reinterpret_cast<void*>(&begin));
        VirtualProtect(vt+11,2*sizeof(void*),old,&old);
        table=vt;
        return true;
    }
    static void uninstall() {
        DWORD old{};
        if (!table || !VirtualProtect(table+11,2*sizeof(void*),PAGE_READWRITE,&old)) return;
        InterlockedCompareExchangePointer(table+11,reinterpret_cast<void*>(lockBuffer),reinterpret_cast<void*>(&begin));
        InterlockedCompareExchangePointer(table+12,reinterpret_cast<void*>(unlockBuffer),reinterpret_cast<void*>(&end));
        VirtualProtect(table+11,2*sizeof(void*),old,&old);
        table=nullptr;
    }
};

inline bool observe(VB* vb) {
    const auto vt=*reinterpret_cast<void***>(vb);
    if (vt==Observer<0>::table || !Observer<0>::table) return Observer<0>::observe(vb);
    return Observer<1>::observe(vb);
}
inline void uninstall() {
    Observer<0,IB>::uninstall();
    Observer<1>::uninstall();
    Observer<0>::uninstall();
}
inline Microsoft::WRL::ComPtr<Pose> track(VB* vb,unsigned size,bool scenery=false) {
    if (size>1024*1024 || !observe(vb)) return {};
    auto pose=lookup(vb);
    if (!pose) {
        if (scenery && size>Pose::sceneryLimit-Pose::sceneryBytes.load(std::memory_order_relaxed)) return {};
        pose.Attach(new(std::nothrow) Pose(size));
        if (scenery && pose && !pose->reserveScenery()) return {};
        if (!pose || !pose->data || FAILED(vb->SetPrivateData(key,static_cast<IUnknown*>(pose.Get()),
                sizeof(IUnknown*),D3DSPD_IUNKNOWN))) return {};
    }
    return pose;
}

// Called only during resource creation, before the game has seen the buffer.
// Use the existing write observer. The buffer owns its snapshot, never
// the other way around, so it can still be unloaded by the game.
inline void prepareUpload(IDirect3DResource9* resource,unsigned bytes) {
    if (!bytes || bytes>256u*1024u || bytes>Pose::uploadLimit-Pose::uploadBytes.load(std::memory_order_relaxed)) return;
    const auto eligible=[&](const auto& desc) {
        return desc.Pool==D3DPOOL_MANAGED && desc.Size==bytes &&
            (desc.Usage&(D3DUSAGE_WRITEONLY|D3DUSAGE_DYNAMIC))==D3DUSAGE_WRITEONLY;
    };
    const auto type=resource->GetType();
    if (type==D3DRTYPE_VERTEXBUFFER) {
        auto* vb=static_cast<VB*>(resource);
        D3DVERTEXBUFFER_DESC desc{};
        if (FAILED(vb->GetDesc(&desc)) || !eligible(desc) || !observe(vb)) return;
    } else if (type==D3DRTYPE_INDEXBUFFER) {
        auto* ib=static_cast<IB*>(resource);
        D3DINDEXBUFFER_DESC desc{};
        if (FAILED(ib->GetDesc(&desc)) || !eligible(desc) || !Observer<0,IB>::observe(ib)) return;
    } else return;
    Microsoft::WRL::ComPtr<Pose> pose;
    pose.Attach(new(std::nothrow) Pose(bytes));
    if (pose && pose->data && pose->reserveUpload())
        resource->SetPrivateData(key,static_cast<IUnknown*>(pose.Get()),sizeof(IUnknown*),D3DSPD_IUNKNOWN);
}
}
