#pragma once
#include <windows.h>
#include <d3d12.h>
#include <d3d9.h>
#include <d3d9on12.h>
#include <vector>
#include <wrl/client.h>
#include <cstring>
#include <atomic>
#include <cstdint>

// The 32-bit game's D3D9On12 translation worker builds its own pipelines,
// independently of the World renderer. A new PSO can block the next resource
// call on the game thread. Store the translated inputs locally, then warm
// the driver's own in-process cache when the same root signature returns.
namespace em2dx::scene::native_pso {
using Desc=D3D12_GRAPHICS_PIPELINE_STATE_DESC;
struct Hash {
    uint64_t value=14695981039346656037ull;
    void add(const void* data,size_t bytes) {
        auto* p=static_cast<const unsigned char*>(data);
        for (size_t i=0;i<bytes;++i) value=(value^p[i])*1099511628211ull;
    }
};

// Only index warm-up work. Confirm the live root identity and every byte
// of the normalized inputs before consuming a prepared object.
inline uint64_t key(const Desc& d) {
    if (d.StreamOutput.NumEntries || d.StreamOutput.NumStrides ||
        d.CachedPSO.CachedBlobSizeInBytes || d.InputLayout.NumElements>32 ||
        (d.InputLayout.NumElements && !d.InputLayout.pInputElementDescs)) return 0;
    Hash hash;
    auto state=d;
    state.pRootSignature=nullptr;
    for (auto* shader:{&state.VS,&state.PS,&state.GS,&state.HS,&state.DS}) {
        if (shader->BytecodeLength) {
            if (!shader->pShaderBytecode || shader->BytecodeLength>1u<<20) return 0;
            hash.add(shader->pShaderBytecode,shader->BytecodeLength);
        }
        shader->pShaderBytecode=nullptr;
    }
    state.InputLayout.pInputElementDescs=nullptr;
    state.StreamOutput={};
    state.CachedPSO={};
    hash.add(&state,sizeof(state));
    for (UINT i=0;i<d.InputLayout.NumElements;++i) {
        auto e=d.InputLayout.pInputElementDescs[i];
        if (!e.SemanticName) return 0;
        hash.add(e.SemanticName,strlen(e.SemanticName)+1);
        e.SemanticName=nullptr;
        hash.add(&e,sizeof(e));
    }
    return hash.value;
}

// Persist only the translated shader inputs and fixed-function state. All
// process addresses are stripped. Rebuild pointers only after bounds checks.
struct Recipe {
    Desc state;
    uint64_t root;
    struct Attribute { D3D12_INPUT_ELEMENT_DESC desc; char name[32]; };
    static bool encode(const Desc& d,uint64_t root,std::vector<unsigned char>& out) {
        if (!root || !key(d)) return false;
        Recipe r{d,root};
        auto& s=r.state;
        s.pRootSignature=nullptr;
        s.InputLayout.pInputElementDescs=nullptr;
        s.StreamOutput={};
        s.CachedPSO={};
        auto append=[&](const void* ptr,size_t n) {
            auto a=static_cast<const unsigned char*>(ptr);
            out.insert(out.end(),a,a+n);
        };
        out.resize(sizeof(r));
        for (UINT i=0;i<d.InputLayout.NumElements;++i) {
            Attribute a{d.InputLayout.pInputElementDescs[i],{}};
            if (strlen(a.desc.SemanticName)>=sizeof(a.name)) return false;
            strcpy_s(a.name,a.desc.SemanticName);
            a.desc.SemanticName=nullptr;
            append(&a,sizeof(a));
        }
        for (auto* code:{&s.VS,&s.PS,&s.GS,&s.HS,&s.DS}) {
            if (code->BytecodeLength) append(code->pShaderBytecode,code->BytecodeLength);
            code->pShaderBytecode=nullptr;
        }
        // Win32 aligns the 64-bit root after a 4-byte padding gap. Never
        // persist stack padding or compare it across processes.
        memcpy(out.data(),&s,sizeof(s));
        memcpy(out.data()+offsetof(Recipe,root),&root,sizeof(root));
        return true;
    }
    static bool decode(const void* data,size_t bytes,Desc& d,D3D12_INPUT_ELEMENT_DESC (&layout)[32]) {
        if (bytes<sizeof(Recipe)) return false;
        auto r=static_cast<const Recipe*>(data);
        d=r->state;
        if (d.InputLayout.NumElements>32 || d.NumRenderTargets>8) return false;
        auto n=sizeof(Recipe)+sizeof(Attribute)*d.InputLayout.NumElements;
        if (bytes<n) return false;
        d.StreamOutput={};
        d.CachedPSO={};
        d.pRootSignature=nullptr;
        d.InputLayout.pInputElementDescs=layout;
        auto a=reinterpret_cast<const Attribute*>(r+1);
        for (UINT i=0;i<d.InputLayout.NumElements;++i) {
            if (a[i].name[31]) return false;
            layout[i]=a[i].desc;
            layout[i].SemanticName=a[i].name;
        }
        for (auto* code:{&d.VS,&d.PS,&d.GS,&d.HS,&d.DS}) {
            if (code->BytecodeLength>bytes-n) return false;
            code->pShaderBytecode=code->BytecodeLength?static_cast<const unsigned char*>(data)+n:nullptr;
            n+=code->BytecodeLength;
        }
        return n==bytes;
    }
};

class Store {
    struct Record {
        uint64_t id,checksum;
        uint32_t bytes;
        LONG ready;
    };
    static constexpr size_t maxBlob=256u<<10;
    static constexpr unsigned buckets=4096;
    static constexpr LONG valid=0x100cace;
    Record* entries[buckets]{};
    unsigned char* next{};
    size_t left{};

    Record*& find(uint64_t id) {
        unsigned slot=unsigned(id)%buckets;
        while (entries[slot] && entries[slot]->id!=id) slot=(slot+1)%buckets;
        return entries[slot];
    }
    static size_t stride(size_t bytes) {
        return sizeof(Record)+((bytes+7u)&~size_t(7));
    }
    static uint64_t digest(uint64_t id,const void* data,size_t size) {
        Hash h;
        h.add(&id,sizeof(id));
        h.add(data,size);
        return h.value;
    }
    unsigned count{};
    bool writable{};
public:
    template<class F> void visit(F f) const {
        for (auto* r:entries) if (r) f(r->id,r+1,r->bytes);
    }
    void open(void* data,size_t size,bool writer=true) {
        writable=writer;
        memset(entries,0,sizeof(entries));
        next=static_cast<unsigned char*>(data);
        left=next?size:0;
        count=0;
        while (left>=sizeof(Record) && count<buckets/2) {
            auto* r=reinterpret_cast<Record*>(next);
            if (r->ready!=valid || !r->id || !r->bytes || r->bytes>maxBlob || stride(r->bytes)>left ||
                digest(r->id,r+1,r->bytes)!=r->checksum) break;
            find(r->id)=r;
            ++count;
            left-=stride(r->bytes);
            next+=stride(r->bytes);
        }
    }
    D3D12_CACHED_PIPELINE_STATE get(uint64_t id) {
        auto* r=find(id);
        return r?D3D12_CACHED_PIPELINE_STATE{r+1,r->bytes}:D3D12_CACHED_PIPELINE_STATE{};
    }
    bool put(uint64_t id,const void* data,size_t size) {
        if (!writable || !id || !data || !size || size>maxBlob || left<stride(size) || count>=buckets/2) return false;
        auto* r=reinterpret_cast<Record*>(next);
        InterlockedExchange(&r->ready,0);
        r->id=id;
        r->bytes=uint32_t(size);
        memcpy(r+1,data,size);
        r->checksum=digest(id,data,size);
        left-=stride(size);
        next+=stride(size);
        // Stop a future scan here even if replacing a truncated tail.
        if (left>=sizeof(Record)) reinterpret_cast<Record*>(next)->ready=0;
        InterlockedExchange(&r->ready,valid);
        find(id)=r;
        ++count;
        return true;
    }
};

// Keep the writer handle until unmap. Concurrent readers index only the
// committed, checksummed prefix and cannot append. Older builds opened
// their files exclusively. Keep the new cache independent.
inline HANDLE openCache(const wchar_t* directory,unsigned& slot,bool& writer) {
    const wchar_t* files[]={L"\\warm-v2.bin",L"\\warm-v2-alt.bin",L"\\warm-v2-shared.bin"};
    writer=false;
    for(slot=0;slot<_countof(files);++slot) {
        wchar_t path[MAX_PATH]{};
        if(wcscpy_s(path,directory) || wcscat_s(path,files[slot])) break;
        auto file=CreateFileW(path,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ,nullptr,
                              OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file!=INVALID_HANDLE_VALUE) { writer=true; return file; }
        file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,
                         OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file!=INVALID_HANDLE_VALUE) {
            LARGE_INTEGER size{};
            if(GetFileSizeEx(file,&size) && size.QuadPart>0) return file;
            CloseHandle(file);
        }
    }
    return INVALID_HANDLE_VALUE;
}

class Pipelines {
    using Create=HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*,const Desc*,REFIID,void**);
    inline static Create original{};
    inline static SRWLOCK lock=SRWLOCK_INIT;
    inline static Pipelines* owner{};
    ID3D12Device* device{};
    void** slot{};
    Store cache;
    struct Ready {
        uint64_t hash;
        Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> state;
    };
    Ready ready[1024]{};
    unsigned used{};
    ULONGLONG warmRemaining{};
    void* view{};
    HANDLE cacheFile=INVALID_HANDLE_VALUE;
    static constexpr size_t limit=16u<<20;
    using Root=HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*,UINT,const void*,SIZE_T,REFIID,void**);
    inline static Root rootOriginal{};
    static constexpr GUID signature{0xb7406c40,0x25bb,0x48ef,{0x84,0x56,0x1a,0x4b,0x69,0x63,0xd2,0x83}};
    void warm(ID3D12RootSignature* root,uint64_t rootHash) {
        if (warmRemaining && !playing.load()) {
            // One startup budget across all root signatures. Do not
            // restart the entire warm-up allowance for every root.
            const auto until=GetTickCount64()+warmRemaining;
            cache.visit([&](uint64_t hash,const void* ptr,size_t n) {
                if (used>=_countof(ready) || GetTickCount64()>=until || playing.load()) return;
                if (n<sizeof(Recipe) || static_cast<const Recipe*>(ptr)->root!=rootHash) return;
                for (unsigned i=0;i<used;++i)
                    if (ready[i].hash==hash && ready[i].root.Get()==root) return;
                Desc d;
                D3D12_INPUT_ELEMENT_DESC layout[32];
                if (!Recipe::decode(ptr,n,d,layout) || (key(d)^rootHash)!=hash) return;
                d.pRootSignature=root;
                Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline;
                if (SUCCEEDED(original(device,&d,IID_PPV_ARGS(&pipeline))) && pipeline) {
                    auto& item=ready[used++];
                    item.hash=hash;
                    item.root=root;
                    item.state.Swap(pipeline);
                    ++hits;
                }
                else ++rejected;
            });
            const auto now=GetTickCount64();
            warmRemaining=now<until?until-now:0;
        }
    }
    // Seed a fresh cache with relocatable recipes only. Earlier builds
    // also stored opaque driver blobs, which cannot be replayed here.
    void importRecipes(const wchar_t* directory,const wchar_t* suffix) {
        wchar_t path[MAX_PATH]{};
        if (wcscpy_s(path,directory) || wcscat_s(path,suffix)) return;
        auto file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,
                              OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (file==INVALID_HANDLE_VALUE) return;
        auto map=CreateFileMappingW(file,nullptr,PAGE_READONLY,0,0,nullptr);
        CloseHandle(file);
        if (!map) return;
        auto src=MapViewOfFile(map,FILE_MAP_READ,0,0,limit);
        CloseHandle(map);
        if (!src) return;
        Store legacy;
        legacy.open(src,limit,false);
        legacy.visit([&](uint64_t id,const void* ptr,size_t n) {
            if (n<sizeof(Recipe) || cache.get(id).CachedBlobSizeInBytes) return;
            auto root=static_cast<const Recipe*>(ptr)->root;
            auto blob=legacy.get(root);
            if (!blob.CachedBlobSizeInBytes || blob.CachedBlobSizeInBytes>65536) return;
            Desc d{};
            D3D12_INPUT_ELEMENT_DESC layout[32]{};
            if (!Recipe::decode(ptr,n,d,layout) || (key(d)^root)!=id) return;
            if (!cache.get(root).CachedBlobSizeInBytes &&
                !cache.put(root,blob.pCachedBlob,blob.CachedBlobSizeInBytes)) return;
            cache.put(id,ptr,n);
        });
        UnmapViewOfFile(src);
    }
    void preload() {
        // Only consider a serialized root referenced by a learned pipeline.
        // D3D12 interns identical root signatures. create() still checks
        // pointer identity and the complete recipe before serving a PSO.
        uint64_t seen[256]{};
        unsigned count=0;
        cache.visit([&](uint64_t,const void* ptr,size_t n) {
            if (!warmRemaining || n<sizeof(Recipe) || count>=_countof(seen)) return;
            const auto id=static_cast<const Recipe*>(ptr)->root;
            for (unsigned i=0;i<count;++i) if (seen[i]==id) return;
            const auto blob=cache.get(id);
            if (!blob.CachedBlobSizeInBytes || blob.CachedBlobSizeInBytes>65536) return;
            UINT node=0;
            Hash bytes;
            bytes.add(blob.pCachedBlob,blob.CachedBlobSizeInBytes);
            // Translation layers can pass either the default mask or an
            // explicit node. Never build with a different mask.
            for (;;) {
                Hash h=bytes;
                h.add(&node,sizeof(node));
                if (h.value==id) break;
                if (node==1) return;
                node=1;
            }
            seen[count++]=id;
            Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
            if (SUCCEEDED(rootOriginal(device,node,blob.pCachedBlob,blob.CachedBlobSizeInBytes,
                                      IID_PPV_ARGS(&root))) && root)
                warm(root.Get(),id);
        });
    }
    static HRESULT STDMETHODCALLTYPE makeRoot(ID3D12Device* dev,UINT node,const void* data,SIZE_T size,REFIID id,void** out) {
        auto hr=rootOriginal(dev,node,data,size,id,out);
        if (FAILED(hr) || id!=__uuidof(ID3D12RootSignature) || !out || !*out || !data || !size) return hr;
        auto root=static_cast<ID3D12RootSignature*>(*out);
        Hash h;
        h.add(data,size);
        h.add(&node,sizeof(node));
        if (FAILED(root->SetPrivateData(signature,sizeof(h.value),&h.value))) return hr;
        AcquireSRWLockExclusive(&lock);
        auto* p=owner;
        if (p && p->device==dev) {
            // Some root signatures first appear in gameplay. Remember their
            // serialized inputs so the next launch can prepare them in time.
            if (node<=1 && size<=65536 && !p->cache.get(h.value).CachedBlobSizeInBytes)
                p->cache.put(h.value,data,size);
            p->warm(root,h.value);
        }
        ReleaseSRWLockExclusive(&lock);
        return hr;
    }
    static HRESULT STDMETHODCALLTYPE create(ID3D12Device* dev,const Desc* desc,REFIID id,void** out) {
        auto run=[&] { return original(dev,desc,id,out); };
        if (!out || !desc || !desc->pRootSignature || id!=__uuidof(ID3D12PipelineState)) return run();
        uint64_t root{};
        UINT bytes=sizeof(root);
        if (FAILED(desc->pRootSignature->GetPrivateData(signature,&bytes,&root)) || !root) return run();
        auto hash=key(*desc);
        if (!hash) return run();
        hash^=root;
        AcquireSRWLockExclusive(&lock);
        auto* p=owner;
        if (p && p->device==dev) {
            for (unsigned i=0;i<p->used;++i) {
                auto& item=p->ready[i];
                if (item.hash!=hash || item.root.Get()!=desc->pRootSignature) continue;
                try {
                    std::vector<unsigned char> input;
                    auto bytes=p->cache.get(hash);
                    constexpr size_t tail=offsetof(Recipe,root);
                    if (Recipe::encode(*desc,root,input) && bytes.CachedBlobSizeInBytes==input.size() &&
                        !memcmp(bytes.pCachedBlob,input.data(),sizeof(Desc)) &&
                        !memcmp(static_cast<const unsigned char*>(bytes.pCachedBlob)+tail,input.data()+tail,input.size()-tail)) {
                        *out=item.state.Detach();
                        ++p->served;
                        --p->used;
                        if (i!=p->used) item=std::move(p->ready[p->used]);
                        p->ready[p->used]={};
                        ReleaseSRWLockExclusive(&lock);
                        return S_OK;
                    }
                } catch (...) {}
                break;
            }
        }
        ReleaseSRWLockExclusive(&lock);
        LARGE_INTEGER start{},end{},frequency{};
        QueryPerformanceCounter(&start);
        auto hr=run();
        QueryPerformanceCounter(&end);
        if (FAILED(hr)) return hr;
        AcquireSRWLockExclusive(&lock);
        p=owner;
        if (p && p->device==dev && p->playing.load() && QueryPerformanceFrequency(&frequency)) {
            const auto us=unsigned((end.QuadPart-start.QuadPart)*1000000/frequency.QuadPart);
            if (us>=2000) {
                ++slowBuilds;
                if (us>longestUs.load()) longestUs=us;
            }
        }
        if (p && p->device==dev && !p->cache.get(hash).CachedBlobSizeInBytes) {
            try {
                std::vector<unsigned char> input;
                if (Recipe::encode(*desc,root,input) && p->cache.put(hash,input.data(),input.size())) ++p->added;
            } catch (...) {} // Optional cache. The real pipeline is already valid.
        }
        ReleaseSRWLockExclusive(&lock);
        return hr;
    }
public:
    inline static std::atomic<unsigned> slowBuilds{},longestUs{};
    unsigned cacheSlot{};
    std::atomic<unsigned> hits{},rejected{},added{},served{};
    std::atomic<bool> playing{};
    bool install(IDirect3DDevice9On12* interop) {
        Microsoft::WRL::ComPtr<ID3D12Device> d;
        if (slot || !interop || FAILED(interop->GetD3D12Device(IID_PPV_ARGS(&d)))) return false;
        wchar_t name[MAX_PATH]{};
        auto n=GetEnvironmentVariableW(L"LOCALAPPDATA",name,MAX_PATH);
        if (!n || n>=MAX_PATH-60) return false;
        wcscat_s(name,L"\\EM2DX");
        CreateDirectoryW(name,nullptr);
        bool writer{};
        HANDLE file=openCache(name,cacheSlot,writer);
        if (file==INVALID_HANDLE_VALUE) return false;
        HANDLE map=CreateFileMappingW(file,nullptr,writer?PAGE_READWRITE:PAGE_READONLY,0,DWORD(limit),nullptr);
        if (map) {
            view=MapViewOfFile(map,writer?FILE_MAP_WRITE:FILE_MAP_READ,0,0,limit);
            CloseHandle(map);
        }
        if (!view) { CloseHandle(file); return false; }
        cacheFile=file;
        cache.open(view,limit,writer);
        if (writer && !*static_cast<const uint64_t*>(view)) {
            importRecipes(name,L"\\warm-v1-alt.bin");
            importRecipes(name,L"\\warm-v1.bin");
        }
        // A cold driver cache can take several hundred milliseconds for
        // one PSO. Spend that time before the first playable frame.
        warmRemaining=8000;
        playing=false;
        auto entry=*reinterpret_cast<void***>(d.Get())+10; // CreateGraphicsPipelineState
        device=d.Get();
        original=reinterpret_cast<Create>(*entry);
        rootOriginal=reinterpret_cast<Root>(entry[6]);
        preload();
        DWORD old;
        if (VirtualProtect(entry,7*sizeof(void*),PAGE_READWRITE,&old)) {
            AcquireSRWLockExclusive(&lock);
            original=reinterpret_cast<Create>(*entry);
            device=d.Get();
            auto expected=reinterpret_cast<void*>(original);
            if (InterlockedCompareExchangePointer(entry,reinterpret_cast<void*>(&create),expected)==expected) {
                rootOriginal=reinterpret_cast<Root>(entry[6]);
                InterlockedExchangePointer(entry+6,reinterpret_cast<void*>(&makeRoot));
                slot=entry;
                owner=this;
            }
            ReleaseSRWLockExclusive(&lock);
            VirtualProtect(entry,7*sizeof(void*),old,&old);
        }
        if (!slot) uninstall();
        return slot!=nullptr;
    }
    void uninstall() {
        AcquireSRWLockExclusive(&lock);
        owner=nullptr;
        while (used) ready[--used]={};
        DWORD old;
        if (slot && VirtualProtect(slot,7*sizeof(void*),PAGE_READWRITE,&old)) {
            InterlockedCompareExchangePointer(slot+6,reinterpret_cast<void*>(rootOriginal),reinterpret_cast<void*>(&makeRoot));
            InterlockedCompareExchangePointer(slot,reinterpret_cast<void*>(original),reinterpret_cast<void*>(&create));
            VirtualProtect(slot,7*sizeof(void*),old,&old);
            slot=nullptr;
        }
        if (view) UnmapViewOfFile(view);
        if(cacheFile!=INVALID_HANDLE_VALUE) CloseHandle(cacheFile);
        cacheFile=INVALID_HANDLE_VALUE;
        view=nullptr;
        ReleaseSRWLockExclusive(&lock);
    }
};
}

