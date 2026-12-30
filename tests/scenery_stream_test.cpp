// Exercise the real Lock/Unlock observer without requiring a second D3D9
// device while the game owns the display.
#include "../src/fixes/skin_stream.hpp"
#include <cstdio>

using namespace em2dx::skin;
using ObserverTest=Observer<2>;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)

struct Stream final : VB {
    unsigned char bytes[128]{};
    Microsoft::WRL::ComPtr<Pose> pose;
    ResourceTag tag{42,1};
    HRESULT unlockResult=S_OK;
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID id,void* dst,DWORD* size) override {
        if (id==ResourceTag::key && *size==sizeof(tag)) {
            memcpy(dst,&tag,sizeof(tag));
            return S_OK;
        }
        if (id!=key || !pose || *size!=sizeof(Pose*)) return D3DERR_NOTFOUND;
        return pose.CopyTo(static_cast<Pose**>(dst));
    }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID id,const void* src,DWORD size,DWORD) override {
        if (id!=ResourceTag::key || size!=sizeof(tag)) return E_FAIL;
        memcpy(&tag,src,size);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Lock(UINT start,UINT n,void** out,DWORD flags) override {
        return ObserverTest::begin(this,start,n,out,flags);
    }
    HRESULT STDMETHODCALLTYPE Unlock() override { return ObserverTest::end(this); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID,void**) override { return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE FreePrivateData(REFGUID) override { return E_NOTIMPL; }
    DWORD STDMETHODCALLTYPE SetPriority(DWORD) override { return 0; }
    DWORD STDMETHODCALLTYPE GetPriority() override { return 0; }
    void STDMETHODCALLTYPE PreLoad() override {}
    D3DRESOURCETYPE STDMETHODCALLTYPE GetType() override { return D3DRTYPE_VERTEXBUFFER; }
    HRESULT STDMETHODCALLTYPE GetDesc(D3DVERTEXBUFFER_DESC*) override { return E_NOTIMPL; }
};

static HRESULT STDMETHODCALLTYPE mapStream(VB* vb,UINT offset,UINT n,void** data,DWORD) {
    auto& stream=*static_cast<Stream*>(vb);
    if (offset>=sizeof(stream.bytes) || n>sizeof(stream.bytes)-offset) return D3DERR_INVALIDCALL;
    *data=stream.bytes+offset;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE unmapStream(VB* vb) { return static_cast<Stream*>(vb)->unlockResult; }

int main() {
    ObserverTest::lockBuffer=mapStream;
    ObserverTest::unlockBuffer=unmapStream;
    Stream vb;
    constexpr UINT size=sizeof(vb.bytes);
    vb.pose.Attach(new Pose(size));
    auto* p=vb.pose.Get();
    CHECK(p->reserveScenery());
    p->monitorRange=true;
    p->seedSnapshot(vb.bytes);
    CHECK(!p->completeSnapshot(size));
    p->rangeValid=true;
    CHECK(p->completeSnapshot(size) && !p->completeSnapshot(size-1));
    void* dst=nullptr;
    CHECK(FAILED(vb.Lock(size,4,&dst,0)) && p->completeSnapshot(size));
    CHECK(SUCCEEDED(vb.Lock(0,0,&dst,D3DLOCK_READONLY)) && SUCCEEDED(vb.Unlock()));
    CHECK(vb.tag.revision==1 && p->completeSnapshot(size));
    unsigned hits=0,misses=0;
    for (unsigned i=1;i<=2048;++i) {
        bool partial=i%5==0, fail=i%13==0;
        auto before=vb.tag.revision;
        CHECK(SUCCEEDED(vb.Lock(partial?4:0,partial?4:i%2?size:0,&dst,0)));
        CHECK(!p->completeSnapshot(size) && vb.tag.revision>before);
        memset(dst,i,partial?4:size);
        vb.unlockResult=fail?E_FAIL:S_OK;
        CHECK(bool(FAILED(vb.Unlock()))==fail);
        CHECK(p->completeSnapshot(size)==(!partial && !fail));
        if (p->completeSnapshot(size)) {
            CHECK(!memcmp(vb.bytes,p->data,size));
            ++hits;
        } else ++misses;
    }
    {
        Pose full(Pose::sceneryLimit-size),extra(1);
        CHECK(full.reserveScenery() && !extra.reserveScenery());
        CHECK(Pose::sceneryBytes==Pose::sceneryLimit);
    }
    vb.pose.Reset();
    CHECK(Pose::sceneryBytes==0);
    // The game often omits DISCARD for managed, write-only geometry.
    // Only a successful first whole-buffer write may seed a new snapshot.
    for (unsigned mode=0;mode<5;++mode) {
        vb.pose.Attach(new Pose(size));
        p=vb.pose.Get();
        CHECK(p->reserveUpload() && !p->reserveUpload());
        CHECK(Pose::uploadBytes==size);
        CHECK(FAILED(vb.Lock(size,4,&dst,0)) && p->awaitingFirstWrite);
        CHECK(SUCCEEDED(vb.Lock(0,0,&dst,D3DLOCK_READONLY)) && dst==vb.bytes);
        vb.unlockResult=S_OK;
        CHECK(SUCCEEDED(vb.Unlock()) && p->awaitingFirstWrite);
        const bool partial=mode==1, shared=mode==2, fail=mode==3;
        CHECK(SUCCEEDED(vb.Lock(partial?4:0,partial?8:mode==4?size:0,&dst,shared?D3DLOCK_NOOVERWRITE:0)));
        CHECK((dst==p->data)==(!partial && !shared));
        CHECK(!p->completeSnapshot(size) && !p->awaitingFirstWrite);
        memset(dst,0xa0+mode,partial?8:size);
        vb.unlockResult=fail?E_FAIL:S_OK;
        CHECK(bool(FAILED(vb.Unlock()))==fail);
        CHECK(p->completeSnapshot(size)==(!partial && !shared && !fail));
        if (p->completeSnapshot(size)) CHECK(!memcmp(p->data,vb.bytes,size));
        vb.unlockResult=S_OK;
        CHECK(SUCCEEDED(vb.Lock(0,size,&dst,0)) && dst==vb.bytes);
        CHECK(SUCCEEDED(vb.Unlock()) && !p->completeSnapshot(size));
        vb.pose.Reset();
        CHECK(Pose::uploadBytes==0);
    }
    {
        Pose full(Pose::uploadLimit),extra(1);
        CHECK(full.reserveUpload() && !extra.reserveUpload());
        CHECK(Pose::uploadBytes==Pose::uploadLimit);
    }
    CHECK(Pose::uploadBytes==0);
    std::printf("Scenery mirrors: %u full copies, %u rejected partial or failed writes, budget released\n",hits,misses);
}
