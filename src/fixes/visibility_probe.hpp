#pragma once
#include <d3d9.h>
#include <intrin.h>
#include <cstdint>

namespace em2dx::scene {
// World lighting needs offscreen contributors. Split views cannot
// share the game's single occlusion history, even in Classic mode.
struct VisibilityQueries {
    unsigned ready{},pending{},failed{},flush{},hidden{},other{};
    long long ticks{},retryTicks{};
    unsigned retries{},resolved{};
};
inline bool preserveSceneColor(HRESULT hr,void* data,DWORD bytes) {
    if (hr!=S_OK || !data || bytes!=sizeof(DWORD)) return false;
    DWORD samples;
    memcpy(&samples,data,sizeof(samples));
    if (samples) return false;
    samples=1;
    memcpy(data,&samples,sizeof(samples));
    return true;
}
// Return addresses relative to DEM2.exe in the supported PC build.
// The visibility check requests a single DWORD with no driver flush.
constexpr bool worldVisibilityBegin(uintptr_t site,DWORD flags,bool world,bool split) {
    return world && !split && site==0x97baaa && flags==D3DISSUE_BEGIN;
}
constexpr bool worldVisibilityRead(uintptr_t site,DWORD flags,DWORD bytes,bool world,bool split) {
    return world && !split && site==0x97b730 && flags==0 && bytes==sizeof(DWORD);
}
class VisibilityProbe {
    using GetData=HRESULT(STDMETHODCALLTYPE*)(IDirect3DQuery9*,void*,DWORD,DWORD);
    inline static void** slot{};
    inline static GetData original{};
    inline static thread_local bool active{},split{},world{};
    inline static thread_local unsigned kept{};
    inline static thread_local VisibilityQueries counts{};
    inline static thread_local long long budget{};
    // NiDX9's World mesh loop tests only whether a sample exists. An
    // offscreen caster must already pass that test for enhanced lighting.
    // Avoid hundreds of query brackets there. Other query users (including
    // effects that need actual pixel counts) keep their original results.
    using Issue=HRESULT(STDMETHODCALLTYPE*)(IDirect3DQuery9*,DWORD);
    inline static Issue originalIssue{};
    inline static bool hookedIssue{};
    inline static uintptr_t image{};
    inline static thread_local IDirect3DQuery9* openQuery{};
    static HRESULT STDMETHODCALLTYPE issue(IDirect3DQuery9* query,DWORD flags) {
        const auto caller=uintptr_t(_ReturnAddress())-image;
        if (!openQuery && worldVisibilityBegin(caller,flags,world,split) &&
            query->GetType()==D3DQUERYTYPE_OCCLUSION) {
            openQuery=query;
            return S_OK;
        }
        if (query==openQuery && flags==D3DISSUE_END) {
            openQuery=nullptr;
            return S_OK;
        }
        return originalIssue(query,flags);
    }
    static HRESULT STDMETHODCALLTYPE read(IDirect3DQuery9* query,void* data,DWORD bytes,DWORD flags) {
        if (hookedIssue && data && worldVisibilityRead(uintptr_t(_ReturnAddress())-image,flags,bytes,world,split) &&
            query->GetType()==D3DQUERYTYPE_OCCLUSION) {
            const DWORD visible=1;
            memcpy(data,&visible,sizeof(visible));
            return S_OK;
        }
        if ((world || split) && data && bytes==sizeof(DWORD) && query->GetType()==D3DQUERYTYPE_OCCLUSION) {
            HRESULT hr=original(query,data,bytes,flags);
            // A zero from another camera cannot veto the color pass for
            // a mesh that has already populated this camera's depth.
            if (preserveSceneColor(hr,data,bytes) && split) ++kept;
            return hr;
        }
        if (!active) return original(query,data,bytes,flags);
        if (query->GetType()!=D3DQUERYTYPE_OCCLUSION) {
            ++counts.other;
            return original(query,data,bytes,flags);
        }
        LARGE_INTEGER a{},b{};
        QueryPerformanceCounter(&a);
        HRESULT hr=original(query,data,bytes,flags);
        QueryPerformanceCounter(&b);
        // Leave occasional misses alone. For a sustained backlog give just
        // one outstanding query a bounded chance to finish. Preserve the
        // device's exact HRESULT, data, flags and query object. Never flush.
        if (hr==S_FALSE && budget && counts.pending>=8 && !counts.retries &&
            !flags && !counts.failed && ((bytes==sizeof(DWORD) && data) || (!bytes && !data))) {
            const auto start=b.QuadPart;
            LARGE_INTEGER now=b;
            for (unsigned i=0;i<96 && hr==S_FALSE;i++) {
                const auto delay=budget/96;
                do {
                    for (int spin=0;spin<16;++spin) YieldProcessor();
                    QueryPerformanceCounter(&now);
                } while (now.QuadPart-b.QuadPart<delay);
                if (now.QuadPart-start>=budget) break;
                hr=original(query,data,bytes,flags);
                ++counts.retries;
                QueryPerformanceCounter(&b);
            }
            budget=0;
            // Include the last spin if the budget expired before another read.
            if (now.QuadPart>b.QuadPart) b=now;
            counts.retryTicks=b.QuadPart-start;
            counts.resolved=hr==S_OK;
        }
        counts.ticks+=b.QuadPart-a.QuadPart;
        if (flags&D3DGETDATA_FLUSH) ++counts.flush;
        if (hr==S_FALSE) ++counts.pending;
        else if (hr==S_OK) {
            ++counts.ready;
            if (data && bytes==sizeof(DWORD)) {
                DWORD samples;
                memcpy(&samples,data,sizeof(samples));
                if (!samples) ++counts.hidden;
            }
        } else ++counts.failed;
        return hr;
    }
    static bool setMode(IDirect3DDevice9* dev,bool& mode) {
        if (!dev) { mode=false; return true; }
        if (mode) return true;
        const bool timing=active;
        mode=slot || install(dev);
        active=timing;
        return mode;
    }
public:
    // The World pass also needs occluded surfaces for shadow casters
    // and light selection. A pending query includes the draw, so allowing
    // ready zeroes to drop it makes shading depend on GPU scheduling.
    static bool worldView(IDirect3DDevice9* dev) {
        return setMode(dev,world);
    }
    static bool splitViews(IDirect3DDevice9* dev) {
        if (!dev) kept=0;
        return setMode(dev,split);
    }
    static unsigned retained() { return kept; }
    static void setBudget(long long ticks) { budget=ticks; }
    static bool install(IDirect3DDevice9* dev) {
        counts={};
        if (slot) return active=true;
        IDirect3DQuery9* q=nullptr;
        if (FAILED(dev->CreateQuery(D3DQUERYTYPE_OCCLUSION,&q)) || !q) return false;
        auto target=*reinterpret_cast<void***>(q)+7;
        DWORD old;
        if (VirtualProtect(target-1,2*sizeof(void*),PAGE_READWRITE,&old)) {
            auto prior=*target;
            if (!original) original=reinterpret_cast<GetData>(prior);
            if (prior==reinterpret_cast<void*>(original) &&
                InterlockedCompareExchangePointer(target,reinterpret_cast<void*>(&read),prior)==prior)
                slot=target;
            if (slot) {
                image=uintptr_t(GetModuleHandleW(nullptr));
                if (!originalIssue) originalIssue=reinterpret_cast<Issue>(target[-1]);
                auto expected=reinterpret_cast<void*>(originalIssue);
                hookedIssue=InterlockedCompareExchangePointer(target-1,reinterpret_cast<void*>(&issue),expected)==expected;
            }
            VirtualProtect(target-1,2*sizeof(void*),old,&old);
        }
        q->Release();
        active=slot!=nullptr;
        return active;
    }
    static VisibilityQueries take() {
        auto row=counts;
        counts={};
        return row;
    }
    static void uninstall() {
        active=false;
        budget=0;
        if (split || world) return;
        DWORD old;
        if (slot && VirtualProtect(slot-1,2*sizeof(void*),PAGE_READWRITE,&old)) {
            if (hookedIssue) {
                InterlockedCompareExchangePointer(slot-1,reinterpret_cast<void*>(originalIssue),reinterpret_cast<void*>(&issue));
                hookedIssue=false;
                openQuery=nullptr;
            }
            InterlockedCompareExchangePointer(slot,reinterpret_cast<void*>(original),reinterpret_cast<void*>(&read));
            VirtualProtect(slot-1,2*sizeof(void*),old,&old);
            slot=nullptr;
        }
    }
};
} // namespace em2dx::scene
