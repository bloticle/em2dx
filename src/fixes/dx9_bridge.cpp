#include "../core/twin_test.hpp"
#include <optional>
#include <string>
#include "paint_sampler.hpp"
#include "ngp_tv_render.hpp"
#include "solo_wheel.hpp"
#include "scene_location.hpp"
#include "gamebryo_scene.hpp"
#include "scenery_guard.hpp"
#include "retail_shaders.hpp"
#include "vertex_cache.hpp"
#include "fragment_shaders.hpp"
#include "mesh_binding.hpp"
#include "static_basis.hpp"
#include "skin_stream.hpp"
#include "tube_lighting.hpp"
#include "shore_lighting.hpp"
#include "hose_lighting.hpp"
#include "remote_light.hpp"
#include "fire_light.hpp"
#include "actor_pack.hpp"
#include "actor_batch.hpp"
#include "../render64/vertex_packet.hpp"
#include "mesh_residency.hpp"
#include "actor_ink.hpp"
#include "cloth_probe.hpp"
#include "actor_curve_probe.hpp"
#include "dx9_bridge.hpp"
#include "opaque_overlay.hpp"
#include "static_color.hpp"
#include "opaque_hooks.hpp"
#include "decal_stream.hpp"
#include "managed_warmup.hpp"
#include "native_pipeline_cache.hpp"
#include "depth_binding.hpp"
#include "draw_reads.hpp"
#include "visibility_probe.hpp"
#include "host_actions.hpp"
#include "../ui/hud_textures.hpp"
#include "../core/simulation_landmarks.hpp"
#include "../core/flight_recorder.hpp"
#include "../core/hook.hpp"
#include "../core/settings.hpp"
#include "../core/tuning.hpp"
#include "../core/live_hooks.hpp"
#include "../core/verified_addrs.hpp"
#include "../render64/asset_arena.hpp"
#include "../render64/transition_pair.hpp"
#include "../render64/sketch_history.hpp"
#include "../render64/shm_transport.hpp"
#include "../render64/completion_wait.hpp"
#include "../render64/tex_arena.hpp"
#include <windows.h>
#include <d3d9.h>
#include <d3d9on12.h>
#include <emmintrin.h>
#include <smmintrin.h>
#include <intrin.h>
#include "arcade_loading.hpp"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <string_view>
#include <vector>
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <cstring>
#include <unordered_map>

namespace em2dx {
namespace ui { extern std::atomic<bool> titleLoaded,renderEffects; }
namespace coop { extern thread_local bool splitPass; extern thread_local unsigned fluidPane; void beforeDeviceReset(IDirect3DDevice9*); }

namespace {
skin::ClothPose cloth;
skin::ActorBatch actorBatch;
unsigned actorPackets{},staticPackets{},packetChecks{},packetErrors{};
unsigned clothIndex{};

// Transparent draws arrive after opaque lighting. Publish the preceding
// completed frame only, including an empty set as soon as spraying ends.
struct FluidCapture {
    using Source=render_ipc::FluidSource;
    Source sources[render_ipc::kMaxFluids]{};
    uint32_t count{},mesh{},texture{};
    Source spray[2]{},remote{};
    shore::Nearby shorelines{};
    float score[2]{};
    void append(const float* a,const float* b,const float* rgb,float radius,float gain,bool brush,bool shore=false) {
        if (radius<=0 || gain<=0 || count>=render_ipc::kMaxFluids-(brush?0:3)) return;
        auto& s=sources[count++];
        memcpy(s.a,a,12); memcpy(s.b,b,12); memcpy(s.rgb,rgb,12);
        tuning::tint(s.rgb,brush?tuning::brushColor:shore?tuning::shoreColor:tuning::fixtureColor);
        s.radius=radius; s.gain=gain; s.brush=brush?1.f:0.f;
    }
    void observe(const scene::HoseLight& h) {
        const unsigned i=h.thinner;
        float len2=0;
        for (unsigned j=0;j<3;++j) {
            float d=h.start[j]-h.end[j];
            len2+=d*d;
        }
        float rank=len2*h.weight;
        if (rank<=score[i]) return;
        score[i]=rank;
        auto& s=spray[i];
        memcpy(s.a,h.start,12); memcpy(s.b,h.end,12); memcpy(s.rgb,h.color,12);
        s.gain=h.weight;
    }
    void finish(uint32_t m,uint32_t t) {
        for (unsigned i=0;i<shorelines.count;++i) {
            const auto& c=shorelines.candidates[i];
            auto a=c.edge.a,b=c.edge.b;
            const float start[]={a.x,a.y+.13f,a.z}, end[]={b.x,b.y+.13f,b.z};
            constexpr float fire[]={1,.205f,.012f},pool[]={.03f,.44f,1};
            append(start,end,c.lava?fire:pool,(c.lava?.47f:.31f)*tuning::gain(tuning::shoreRange),
                   (c.lava?.72f:.40f)*tuning::gain(c.lava?tuning::lava:tuning::guardian),false,true);
        }
        for (unsigned i=0;i<2;++i) if (score[i]>0)
            append(spray[i].a,spray[i].b,spray[i].rgb,.32f*tuning::gain(tuning::brushRange),
                   spray[i].gain*tuning::gain(i?tuning::thinner:tuning::paint),true);
        mesh=m; texture=t;
    }
    void clear() { count=0; shorelines.count=0; remote={}; score[0]=score[1]=0; }
};
// Sources arrive after opaque lighting. Reuse the last complete sample
// from this camera only, even when the other player cannot see the arc.
FluidCapture collectingFluids,fluidHistory[3];
uint64_t fluidFrame[3]{};

Dx9FrameStats g_stats{};
render_ipc::ShmTransport g_shm;
render_ipc::AssetArenaHandle g_arena;
render_ipc::TexArenaHandle g_tex_arena;
std::unordered_map<uint64_t, uint32_t> g_mesh_cache; // (vb << 32 | ib) -> mesh_id (1-based)
std::unordered_map<uintptr_t, uint32_t> g_tex_cache; // IDirect3DTexture9* -> tex_id (1-based)
uint32_t g_captured_meshes = 0;
scene::MeshResidency residency;
uint32_t g_captured_texs = 0;


scene::DeviceMethod g_hook_present;
scene::DeviceMethod g_hook_dip;
thread_local scene::OpaqueBoundary opaqueBoundary;
render_ipc::SharedSlot* writing = nullptr;

LARGE_INTEGER g_qpc_freq{};
LARGE_INTEGER g_last_present{};
struct RenderTimes {
    long long actorLocks{},skinRead{},locks{},packing{},effects{}, present{}, original{}, bridge{};
    struct LayerCost { unsigned program{}, draws{},direct{}; long long elapsed{},directTime{}; };
    LayerCost layers[64]{};
    unsigned poseHits{},poseChecks{},poseErrors{},poseMisses{};
    unsigned sceneryHits{},sceneryReads{},sceneryChecks{},sceneryErrors{};
    long long sceneryLocks{};
    unsigned layerCount{}, casterCount{}, projected{};
    void layer(unsigned program,long long dt,bool native=false) {
        unsigned i=0;
        while (i<layerCount && layers[i].program!=program) ++i;
        if (i==64) return;
        if (i==layerCount) { layers[i].program=program; ++layerCount; }
        if (native) {
            ++layers[i].direct;
            layers[i].directTime+=dt;
            return;
        }
        ++layers[i].draws;
        layers[i].elapsed+=dt;
    }
    unsigned fragments{},accumulate{},fragmentHose{},fragmentParticles{},fragmentDepth{},fragmentFail{};
    unsigned attempts{},shaded{}, mask{},edge{},outline{},distort{},batches{},reused{},sketch{},sketch_hits{},sketch_requests{},hose{},glow{},glow_hits{},glow_requests{},particles{},soft_particles{},alpha_masks{},paint_screens{},scroll_layers{},environment_hits{},environment_requests{};
    long long mesh{}, shadow{}, response{}, upload{}, transfer{}, unwrap{}, unwrapColor{}, execute{}, giveBack{},prepareFence{};
    double total{};
    unsigned frames{}, binds{};
} timings;
long long ticks() {
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}
scene::ManagedWarmup warmup;

struct Sample {
    long long& counter;
    long long start=ticks();
    ~Sample() { counter+=ticks()-start; }
};

uint32_t resource_id(IDirect3DResource9* resource) {
    return skin::resource_identity(resource);
}
bool g_device_hooked = false;
bool verifyPoses = false;
// A normal game has no capture requests. Avoid a burst of failed file
// opens/deletes on the same Present every 120 frames. Watch names only:
// the steady stream of writes to the game log must not wake the probe.
struct CaptureRequests {
    HANDLE changed=INVALID_HANDLE_VALUE;
    bool available=true;
    ~CaptureRequests() {
        if (changed!=INVALID_HANDLE_VALUE) FindCloseChangeNotification(changed);
    }
    void refresh() {
        if (changed==INVALID_HANDLE_VALUE) {
            changed=FindFirstChangeNotificationW(L".",FALSE,FILE_NOTIFY_CHANGE_FILE_NAME);
            if (changed==INVALID_HANDLE_VALUE) { available=true; return; }
        } else {
            const auto status=WaitForSingleObject(changed,0);
            if (status==WAIT_TIMEOUT) return;
            if (status!=WAIT_OBJECT_0 || !FindNextChangeNotification(changed)) {
                FindCloseChangeNotification(changed);
                changed=INVALID_HANDLE_VALUE;
                available=true;
                return;
            }
        }
        WIN32_FIND_DATAW data{};
        HANDLE files=FindFirstFileExW(L"em2dx_*.flag",FindExInfoBasic,&data,FindExSearchNameMatch,nullptr,0);
        available=files!=INVALID_HANDLE_VALUE || GetLastError()!=ERROR_FILE_NOT_FOUND;
        if (files!=INVALID_HANDLE_VALUE) {
            // A persistent shader warmup switch isn't a capture request.
            // Keep scanning so a simultaneous pacing/trace request still runs.
            while (!_wcsicmp(data.cFileName,L"em2dx_pipeline_warmup.flag") ||
                   !_wcsicmp(data.cFileName,L"em2dx_disable_pipeline_warmup.flag")) {
                if (!FindNextFileW(files,&data)) {
                    available=GetLastError()!=ERROR_NO_MORE_FILES;
                    break;
                }
            }
            FindClose(files);
        }
    }
} captureRequests;
uint32_t g_frame_draws = 0;
long long firstDrawDelay = 0, beforePresent = 0;
SimulationLandmarks simulation;
// Subtract the cumulative indexed-draw time at both endpoints. This
// reuses the bridge timer even for early returns, with no extra QPC calls.
struct DrawGaps {
    long long mark{}, beforePublish{}, afterPublish{}, longest{};
    unsigned nextDraw{},zDraws{},zReuse{};
    long long zGap{},zBridge{},previousBridge{},lastGap{};
    bool zPending{};
    void finish() {
        if (zPending) zBridge+=timings.bridge-previousBridge;
        zPending=false;
    }
    void depth() {
        ++zDraws;
        zPending=true;
        zGap+=lastGap;
    }
    void begin(long long start, bool sent) {
        const auto outside=start-timings.bridge;
        if (!g_frame_draws) *this={};
        else {
            finish();
            const auto gap=lastGap=outside-mark;
            (sent?afterPublish:beforePublish)+=gap;
            if (gap>longest) { longest=gap; nextDraw=g_frame_draws+1; }
        }
        previousBridge=timings.bridge;
        mark=outside;
    }
} drawGaps;
uint32_t g_recorded_draws = 0;
uint32_t g_frame_tris = 0;

using Direct3DCreate9_t = IDirect3D9*(WINAPI*)(UINT SDKVersion);
using CreateDevice_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3D9*, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS*, IDirect3DDevice9**);
using Present_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
using DrawIndexedPrimitive_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);

Present_t g_hook_present_orig = nullptr;

render_ipc::TexFormat map_d3d_format(D3DFORMAT fmt) {
    switch (fmt) {
        case D3DFMT_A4R4G4B4: // Expanded per mip below.
        case D3DFMT_A8R8G8B8:
        case D3DFMT_X8R8G8B8: return render_ipc::TexFormat::BGRA8;
        case D3DFMT_A8B8G8R8:
        case D3DFMT_X8B8G8R8: return render_ipc::TexFormat::RGBA8;
        case D3DFMT_DXT1:     return render_ipc::TexFormat::BC1;
        case D3DFMT_DXT3:     return render_ipc::TexFormat::BC2;
        case D3DFMT_DXT5:     return render_ipc::TexFormat::BC3;
        default:              return render_ipc::TexFormat::Unknown;
    }
}

template<class T>
struct FrameIdCache {
    struct Slot { Microsoft::WRL::ComPtr<T> keep; uint32_t id{}; };
    Slot slots[256]{};
    uint16_t dirty[256]{};
    unsigned dirtyCount{};
    static unsigned index(T* ptr) {
        return unsigned((reinterpret_cast<uintptr_t>(ptr) >> 5) ^ (reinterpret_cast<uintptr_t>(ptr) >> 13)) & 255u;
    }
    bool lookup(T* ptr, uint32_t& out) const {
        const auto& s = slots[index(ptr)];
        if (s.keep.Get() == ptr) { out = s.id; return true; }
        return false;
    }
    void store(T* ptr, uint32_t id) {
        const unsigned i = index(ptr);
        if (!slots[i].keep) dirty[dirtyCount++] = uint16_t(i);
        slots[i].keep = ptr;
        slots[i].id = id;
    }
    void clear() {
        for (unsigned i = 0; i < dirtyCount; ++i) {
            slots[dirty[i]].keep.Reset();
            slots[dirty[i]].id = 0;
        }
        dirtyCount = 0;
    }
};
FrameIdCache<IDirect3DBaseTexture9> g_frame_tex_cache;
FrameIdCache<IDirect3DIndexBuffer9> g_frame_ib_cache;

uint32_t capture_tex_if_new(IDirect3DDevice9* dev, UINT stage = 0) {
    if (!g_tex_arena.is_open()) return 0;

    IDirect3DBaseTexture9* base_tex = nullptr;
    if (FAILED(dev->GetTexture(stage, &base_tex)) || !base_tex) return 0;
    uint32_t cached_id = 0;
    if (g_frame_tex_cache.lookup(base_tex, cached_id)) {
        base_tex->Release();
        return cached_id;
    }
    if (base_tex->GetType() != D3DRTYPE_TEXTURE) {
        g_frame_tex_cache.store(base_tex, 0);
        base_tex->Release();
        return 0;
    }

    auto* tex = static_cast<IDirect3DTexture9*>(base_tex);
    uintptr_t key = resource_id(tex);
    if (!key) { tex->Release(); return 0; }
    auto it = g_tex_cache.find(key);
    if (it != g_tex_cache.end()) {
        g_frame_tex_cache.store(base_tex, it->second);
        tex->Release();
        return it->second;
    }

    if (g_captured_texs >= render_ipc::kMaxTexAssets-1) { tex->Release(); return 0; }
    D3DSURFACE_DESC desc{};
    if (FAILED(tex->GetLevelDesc(0, &desc)) || desc.Width == 0 || desc.Height == 0 ||
        desc.Width > 2048 || desc.Height > 2048 || desc.Pool == D3DPOOL_DEFAULT) {
        tex->Release();
        return 0;
    }

    render_ipc::TexFormat tf = map_d3d_format(desc.Format);
    if (tf == render_ipc::TexFormat::Unknown) {
        tex->Release();
        return 0;
    }

    bool is_bc = (tf == render_ipc::TexFormat::BC1 || tf == render_ipc::TexFormat::BC2 || tf == render_ipc::TexFormat::BC3);
    uint32_t bpp_block = (tf == render_ipc::TexFormat::BC1) ? 8u : 16u;
    uint32_t dst_pitch = is_bc ? (((desc.Width + 3u) / 4u) * bpp_block) : (desc.Width * 4u);
    const UINT levels=tex->GetLevelCount();
    // Single writer. Keep the tail private until the entire chain is ready.
    auto* arena=g_tex_arena.get();
    if (!arena) { tex->Release(); return 0; }
    const uint32_t tail=arena->data_write_cursor;
    if (tail>=render_ipc::kTexDataBytes) { tex->Release(); return 0; }
    uint8_t* packed=arena->data+tail;
    UINT captured=0,total_bytes=0;
    for (UINT level=0;level<levels && level<12;++level) {
        D3DSURFACE_DESC mip{};
        D3DLOCKED_RECT lr{};
        if (FAILED(tex->GetLevelDesc(level,&mip)) ||
            FAILED(tex->LockRect(level,&lr,nullptr,D3DLOCK_READONLY))) break;
        const UINT pitch=is_bc ? ((mip.Width+3)/4)*bpp_block : mip.Width*4;
        const UINT rows=is_bc ? (mip.Height+3)/4 : mip.Height;
        const bool argb4444=mip.Format==D3DFMT_A4R4G4B4;
        const UINT srcPitch=argb4444?mip.Width*2:pitch;
        if (!lr.pBits || lr.Pitch<int(srcPitch)) { tex->UnlockRect(level); break; }
        const UINT offset=total_bytes;
        if (uint64_t(rows)*pitch > render_ipc::kTexDataBytes-tail-offset) {
            tex->UnlockRect(level);
            tex->Release();
            return 0;
        }
        total_bytes+=rows*pitch;
        if (!g_tex_arena.ensure_data(tail+total_bytes)) {
            tex->UnlockRect(level);
            tex->Release();
            return 0;
        }
        if (!argb4444 && UINT(lr.Pitch)==pitch) {
            memcpy(packed+offset,lr.pBits,size_t(rows)*pitch);
        } else for (UINT r=0;r<rows;++r) {
            auto* dst=packed+offset+r*pitch;
            auto* src=static_cast<const uint8_t*>(lr.pBits)+size_t(r)*lr.Pitch;
            if (argb4444) scene::unpack_argb4444(dst,src,mip.Width);
            else memcpy(dst,src,pitch);
        }
        tex->UnlockRect(level);
        ++captured;
    }
    uint32_t slice=0;
    if (!captured || !g_tex_arena.alloc_slice(total_bytes,slice) || slice!=tail) { tex->Release(); return 0; }
    if (desc.Format==D3DFMT_A4R4G4B4) {
        static unsigned reports=0;
        if (++reports<=8) log_line("NI_TEXTURE: expanded ARGB4444 %ux%u levels=%u",desc.Width,desc.Height,captured);
    }
    if (desc.Format==D3DFMT_X8R8G8B8 || desc.Format==D3DFMT_X8B8G8R8)
        for (size_t i=3;i<total_bytes;i+=4) packed[i]=255;
    tex->Release();

    uint32_t idx = g_captured_texs++;
    uint32_t tex_id = idx + 1;
    auto& e = g_tex_arena.get()->textures[idx];
    e.ready = 1;
    e.tex_id = tex_id;
    e.mip_count=captured;
    e.width = desc.Width;
    e.height = desc.Height;
    e.row_pitch = dst_pitch;
    e.data_bytes = total_bytes;
    e.format = tf;
    e.data_offset = slice;
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&e.ready), 2);
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&g_tex_arena.get()->tex_count), static_cast<LONG>(g_captured_texs));
    g_tex_cache.emplace(key, tex_id);

    if (g_captured_texs <= 8 || (g_captured_texs % 32) == 0) {
        log_line("TEX_ARENA: captured tex_id=%u %ux%u fmt=%u bytes=%u",
                 tex_id, desc.Width, desc.Height, static_cast<unsigned>(tf), total_bytes);
    }
    return tex_id;
}

using vertex::attr_bytes;
using vertex::decode_attr_f;
using vertex::half_to_float;

// Driver mappings of streaming skin buffers can be write-combined. Fetch
// whole cache lines before decoding interleaved attributes. Scalar reads
// from the mapping can otherwise make a bus transaction per component.
static const uint8_t* stage_skin(const uint8_t* src, unsigned bytes, unsigned slot) {
    static const bool streamLoads=[]{
        int cpu[4]; __cpuid(cpu,1); return (cpu[2]&(1<<19))!=0;
    }();
    if (!streamLoads || (uintptr_t(src)&15) || bytes<256 || bytes>1024*1024) return src;
    static std::vector<uint8_t> scratch[8];
    auto& buf=scratch[slot];
    if (buf.size()<bytes) buf.resize(bytes);
    unsigned i=0;
    _mm_mfence();
    for (;i+64<=bytes;i+=64) {
        auto* p=reinterpret_cast<__m128i*>(const_cast<uint8_t*>(src+i));
        auto* q=reinterpret_cast<__m128i*>(buf.data()+i);
        auto a=_mm_stream_load_si128(p), b=_mm_stream_load_si128(p+1);
        auto c=_mm_stream_load_si128(p+2), d=_mm_stream_load_si128(p+3);
        _mm_storeu_si128(q,a); _mm_storeu_si128(q+1,b);
        _mm_storeu_si128(q+2,c); _mm_storeu_si128(q+3,d);
    }
    _mm_mfence();
    memcpy(buf.data()+i,src+i,bytes-i);
    return buf.data();
}

// Remember the newest observed write separately from the arena mesh ID.
// A revision change updates the same arena slot instead of consuming a new
// one per animation frame. Both the full and shortcut lookup consult it.
uint64_t meshRevisions[render_ipc::kMaxMeshAssets]{};
scene::StreamWrites::Ticket meshStreams[render_ipc::kMaxMeshAssets]{};
bool trackedScenery(uint64_t id) {
    const auto* arena=g_arena.get();
    if (!arena || !id || id>render_ipc::kMaxMeshAssets || id>arena->mesh_count || !meshRevisions[id-1]) return false;
    const auto& e=arena->meshes[id-1];
    return e.ready==2 && e.mesh_id==id && !e.flags && e.vb_stride==render_ipc::kStaticBasisStride;
}
// Only shortcut the declaration walk for previously validated scenery.
// Hold the declaration (which has no resource tag), never the vertex buffers.
// Every secondary binding must still match by lifetime, offset and stride.
struct StaticLookup {
    Microsoft::WRL::ComPtr<IDirect3DVertexDeclaration9> layout;
    uint64_t primary{};
    UINT offset{},stride{},mesh{},count{};
    scene::TangentRange range{};
    struct Extra { UINT slot,id,offset,stride; } extra[4]{};
    bool matches(IDirect3DDevice9* dev,skin::StreamRevision& revision) const {
        for (UINT i=0;i<count;++i) {
            const auto& e=extra[i];
            UINT off=0,step=0;
            Microsoft::WRL::ComPtr<IDirect3DVertexBuffer9> vb;
            if (FAILED(dev->GetStreamSource(e.slot,&vb,&off,&step)) || !vb ||
                off!=e.offset || step!=e.stride || skin::resource_identity(vb.Get(),&revision)!=e.id) return false;
        }
        return true;
    }
};
StaticLookup staticLookups[512][4];
unsigned char nextLookup[512]{};
void clearStaticLookups() {
    for (auto& bucket:staticLookups) for (auto& entry:bucket) entry=StaticLookup{};
}
unsigned fastHits=0,fastChecked=0,fastErrors=0;
bool checkStatic=false;
static bool async_actor_allowed();
uint32_t capture_mesh_if_new(IDirect3DDevice9* dev,uint32_t program=0,int depthLayout=-1,bool actor=false,bool metalProp=false,scene::TangentRange range={}) {
    const bool glow=(program&render_ipc::kGlow)!=0;
    const bool alpha=render_ipc::alpha_surface(program);
    const bool wave=(alpha && (program&render_ipc::kWave)) || depthLayout>=2;
    const bool reflection=program==render_ipc::glow_program(13) || program==render_ipc::scroll_program(20);
    const bool sprite=(program&render_ipc::kParticle)!=0;
    const bool hose=(program&render_ipc::kHose)!=0 || sprite;
    const bool prop=render_ipc::prop_surface(program);
    const unsigned extraCount=prop?1u:(program&render_ipc::kRibbon)?2u:3u;
    const bool billboard=(program&render_ipc::kHoseBillboard)!=0;
    Sample measure{timings.mesh};
    if (!g_arena.is_open()) return 0;

    IDirect3DVertexBuffer9* vb0 = nullptr;
    UINT stream0_off = 0, stream0_stride = 0;
    if (FAILED(dev->GetStreamSource(0, &vb0, &stream0_off, &stream0_stride)) || !vb0) return 0;

    IDirect3DIndexBuffer9* ib = nullptr;
    if (FAILED(dev->GetIndices(&ib)) || !ib) {
        vb0->Release();
        return 0;
    }

    const bool scenery=!actor && !program;
    skin::StreamRevision revision{};
    auto* watch=scenery?&revision:nullptr;
    const auto vid=skin::resource_identity(vb0,watch);
    uint32_t iid=0;
    if (!g_frame_ib_cache.lookup(ib,iid)) {
        iid=resource_id(ib);
        if (iid) g_frame_ib_cache.store(ib,iid);
    }
    if (!vid || !iid) { vb0->Release(); ib->Release(); return 0; }
    uint64_t key=(uint64_t(vid)<<32)|iid;
    key ^= uint64_t(stream0_stride)*0x85ebca77;
    key ^= static_cast<uint64_t>(stream0_off) * 0x9E3779B185EBCA87ull;
    Microsoft::WRL::ComPtr<IDirect3DVertexDeclaration9> layout;
    dev->GetVertexDeclaration(&layout);
    const uint64_t primary=(uint64_t(vid)<<32)|iid;
    const UINT bucket=((vid*2654435761u)^(iid*0x85ebca77u)^(stream0_off*0xc2b2ae35u))>>23;
    StaticLookup* match=nullptr;
    if (scenery && depthLayout<0 && layout) {
        for (auto& entry:staticLookups[bucket]) {
            auto candidate=revision;
            if (entry.primary!=primary || entry.offset!=stream0_off || entry.stride!=stream0_stride ||
                entry.layout.Get()!=layout.Get() || entry.range!=range || !entry.matches(dev,candidate)) continue;
            if (!entry.mesh || g_arena.get()->meshes[entry.mesh-1].ready!=2 ||
                !candidate.matches(meshRevisions[entry.mesh-1])) break;
            residency.touch(entry.mesh,g_stats.frame_index);
            meshStreams[entry.mesh-1]=candidate.ticket;
            ++fastHits;
            if (!checkStatic) {
                ib->Release(); vb0->Release();
                return entry.mesh;
            }
            match=&entry;
            break;
        }
    }
    D3DVERTEXBUFFER_DESC vbd0{};
    D3DINDEXBUFFER_DESC ibd{};
    if (FAILED(vb0->GetDesc(&vbd0)) || FAILED(ib->GetDesc(&ibd)) || vbd0.Size == 0 || ibd.Size == 0 ||
        vbd0.Size > 8u * 1024u * 1024u || ibd.Size > 4u * 1024u * 1024u) {
        ib->Release();
        vb0->Release();
        return 0;
    }

    struct ParticleInput { int stream=-1,offset=0,type=0; };
    ParticleInput particle[3]{};
    int uv2_stream=-1, uv2_off=0, uv2_type=0;
    int color_stream = -1, color_off = 0, color_type = 0;
    int32_t pos_stream = -1, nrm_stream = -1, uv_stream = -1, bi_stream = -1, bw_stream = -1;
    int32_t pos_off = -1, nrm_off = -1, uv_off = -1, bi_off = -1, bw_off = -1;
    uint32_t pos_type = 0, nrm_type = 0, uv_type = 0, bi_type = 0, bw_type = 0;
    if (auto* decl=layout.Get()) {
        D3DVERTEXELEMENT9 elems[MAXD3DDECLLENGTH+1]{};
        UINT count = MAXD3DDECLLENGTH+1;
        if (SUCCEEDED(decl->GetDeclaration(elems, &count))) {
            // A single VB/IB pair can have separate depth and shaded declarations.
            for (UINT i=0;i<count && i<=MAXD3DDECLLENGTH;++i) {
                const auto* bytes=reinterpret_cast<const uint8_t*>(&elems[i]);
                for (unsigned j=0;j<sizeof(elems[i]);++j) key=(key^bytes[j])*1099511628211ull;
            }
            for (UINT i = 0; i < count && i<=MAXD3DDECLLENGTH; ++i) {
                if ((prop || actor || scenery) && elems[i].Usage==D3DDECLUSAGE_TANGENT && !elems[i].UsageIndex)
                    particle[0]={elems[i].Stream,elems[i].Offset,elems[i].Type};
                if (!prop && billboard && elems[i].Usage==D3DDECLUSAGE_TEXCOORD &&
                    elems[i].UsageIndex>=1 && elems[i].UsageIndex<=3)
                    particle[elems[i].UsageIndex-1]={elems[i].Stream,elems[i].Offset,elems[i].Type};
                if (elems[i].Usage==D3DDECLUSAGE_TEXCOORD && elems[i].UsageIndex==1) {
                    uv2_stream=elems[i].Stream;
                    uv2_off=elems[i].Offset;
                    uv2_type=elems[i].Type;
                }
                if (elems[i].Stream == 0xFF) break;
                // The reflected glow declaration has no COLOR. Carry the signed
                // tangent in that float4 without widening the common vertex.
                if (elems[i].Usage == (reflection?D3DDECLUSAGE_TANGENT:D3DDECLUSAGE_COLOR) && !elems[i].UsageIndex) {
                    color_stream = elems[i].Stream;
                    color_off = elems[i].Offset;
                    color_type = elems[i].Type;
                }
                if (elems[i].Usage == D3DDECLUSAGE_POSITION && elems[i].UsageIndex == 0 && pos_stream < 0) {
                    pos_stream = elems[i].Stream;
                    pos_off = elems[i].Offset;
                    pos_type = elems[i].Type;
                } else if (elems[i].Usage == D3DDECLUSAGE_NORMAL && elems[i].UsageIndex == 0 && nrm_stream < 0) {
                    nrm_stream = elems[i].Stream;
                    nrm_off = elems[i].Offset;
                    nrm_type = elems[i].Type;
                } else if (elems[i].Usage == D3DDECLUSAGE_TEXCOORD && elems[i].UsageIndex == 0 && uv_stream < 0) {
                    uv_stream = elems[i].Stream;
                    uv_off = elems[i].Offset;
                    uv_type = elems[i].Type;
                } else if (elems[i].Usage == D3DDECLUSAGE_BLENDINDICES && elems[i].UsageIndex == 0 && bi_stream < 0) {
                    bi_stream = elems[i].Stream;
                    bi_off = elems[i].Offset;
                    bi_type = elems[i].Type;
                } else if (elems[i].Usage == D3DDECLUSAGE_BLENDWEIGHT && elems[i].UsageIndex == 0 && bw_stream < 0) {
                    bw_stream = elems[i].Stream;
                    bw_off = elems[i].Offset;
                    bw_type = elems[i].Type;
                }
            }
        }
    }

    if (pos_stream < 0 || pos_off < 0 || (pos_stream == 0 && stream0_stride < 12)) {
        ib->Release();
        vb0->Release();
        return 0;
    }

    if (alpha && (uv_stream<0 || color_stream<0 || (wave && nrm_stream<0))) {
        ib->Release(); vb0->Release(); return 0;
    }
    if (prop) {
        if (particle[0].stream<0 || (!metalProp && color_stream<0) || uv_stream<0 || nrm_stream<0) {
            ib->Release(); vb0->Release(); return 0;
        }
        key^=0x39fe563c4e1d76bfull;
    }
    if (wave) key^=0x173861193bc30c19ull;
    if (reflection) key^=0xff138bd835040e7bull;
    if (sprite) key^=(extraCount==2?0x87581cc349efb7b1ull:0xb7d582dad979595eull);
    if (hose) key^=billboard?0xd4ae54796ba243cdULL:0x730caf752c16e5a9ULL;
    // Secondary streams may change independently of the primary VB.
    const bool screen=program==render_ipc::kPaintScreen;
    if (screen && uv_stream<0) { ib->Release(); vb0->Release(); return 0; }
    const bool scroll=render_ipc::scroll_surface(program);
    scene::MeshBinding binding{key,(vbd0.Usage&D3DUSAGE_DYNAMIC)!=0,(ibd.Usage&D3DUSAGE_DYNAMIC)!=0};
    // Gather unique stream buffers we need to lock (pos, nrm, uv, color).
    struct StreamInfo {
        int32_t stream_idx = -1;
        IDirect3DVertexBuffer9* vb = nullptr;
        UINT off = 0;
        UINT stride = 0;
        uint32_t size = 0;
        const uint8_t* ptr = nullptr;
        bool locked = false, readableManaged=false, seed=false, initial=false;
        Microsoft::WRL::ComPtr<skin::Pose> pose;
    };
    StreamInfo streams[8]{};
    int stream_count = 0;
    StaticLookup::Extra secondary[4];
    UINT secondaryCount=0;
    auto ensure_stream = [&](int32_t sidx) -> int {
        if (sidx < 0 || sidx >= 16) return -1;
        for (int i = 0; i < stream_count; ++i) {
            if (streams[i].stream_idx == sidx) return i;
        }
        if (stream_count >= 8) return -1;
        IDirect3DVertexBuffer9* vb = nullptr;
        UINT off = 0, stride = 0;
        if (sidx == 0) {
            vb0->AddRef();
            vb = vb0;
            off = stream0_off;
            stride = stream0_stride;
        } else if (FAILED(dev->GetStreamSource(static_cast<UINT>(sidx), &vb, &off, &stride)) || !vb || stride == 0) {
            if (vb) vb->Release();
            return -1;
        }
        D3DVERTEXBUFFER_DESC d{};
        if (FAILED(vb->GetDesc(&d)) || d.Size == 0 || d.Size > 8u * 1024u * 1024u) {
            vb->Release();
            return -1;
        }
        if (sidx!=0) {
            const auto id=skin::resource_identity(vb,watch);
            if (!id) { vb->Release(); return -1; }
            if (secondaryCount<4) secondary[secondaryCount]={UINT(sidx),id,off,stride};
            ++secondaryCount;
            binding.stream(sidx,id,off,stride,(d.Usage&D3DUSAGE_DYNAMIC)!=0);
        }
        int slot = stream_count++;
        streams[slot].stream_idx = sidx;
        streams[slot].vb = vb;
        streams[slot].off = off;
        streams[slot].stride = stride;
        streams[slot].size = d.Size;
        streams[slot].readableManaged=d.Pool==D3DPOOL_MANAGED &&
            !(d.Usage&(D3DUSAGE_WRITEONLY|D3DUSAGE_DYNAMIC)) && d.Size<=256*1024;
        streams[slot].initial=scenery && d.Pool==D3DPOOL_MANAGED &&
            (d.Usage&(D3DUSAGE_WRITEONLY|D3DUSAGE_DYNAMIC))==D3DUSAGE_WRITEONLY && d.Size<=256*1024;
        return slot;
    };

    auto release_streams = [&]() {
        for (int i = 0; i < stream_count; ++i) {
            if (streams[i].locked && streams[i].vb) {
                const HRESULT hr=streams[i].vb->Unlock();
                if (streams[i].seed) streams[i].pose->rangeValid=SUCCEEDED(hr);
            }
            // Other parts of the scene can use this same VB with a
            // different index buffer or vertex declaration, even minutes
            // later. Keep small complete streams under the shared cap.
            const auto& stream=streams[i];
            if (stream.initial && stream.pose && stream.pose->firstUpload &&
                !stream.pose->destination && !stream.pose->mapped &&
                (stream.size>32u*1024 || !stream.pose->completeSnapshot(stream.size)))
                stream.vb->FreePrivateData(skin::key);
            if (streams[i].vb) streams[i].vb->Release();
            streams[i] = {};
        }
        stream_count = 0;
    };

    int ps = ensure_stream(pos_stream);
    if (ps < 0 || streams[ps].stride == 0) {
        release_streams();
        ib->Release();
        vb0->Release();
        return 0;
    }
    int second=billboard?-1:ensure_stream(uv2_stream);
    const auto& tangent=particle[0];
    const bool staticBasis=scenery && nrm_stream>=0 && tangent.stream>=0 &&
        (tangent.type==D3DDECLTYPE_FLOAT4 || tangent.type==D3DDECLTYPE_FLOAT16_4 || tangent.type==D3DDECLTYPE_SHORT4N);
    const int ts=(staticBasis || (actor && tangent.type==D3DDECLTYPE_FLOAT4))?ensure_stream(tangent.stream):-1;
    int cs = ensure_stream(color_stream);
    int ns = (nrm_stream >= 0) ? ensure_stream(nrm_stream) : -1;
    int us = (uv_stream >= 0) ? ensure_stream(uv_stream) : -1;

    int extras[3]{};
    if (billboard) for (unsigned j=0;j<extraCount;++j) {
        const auto& attr=particle[j];
        extras[j]=ensure_stream(attr.stream);
        if (extras[j]<0 || (attr.type!=D3DDECLTYPE_FLOAT4 && attr.type!=D3DDECLTYPE_FLOAT16_4)) {
            release_streams(); ib->Release(); vb0->Release(); return 0;
        }
    }
    if ((program==render_ipc::kProjectorScreen && us<0) || (program==render_ipc::kVertexColor && cs<0) || (color_stream>=0 && cs<0) || (!billboard && uv2_stream>=0 && second<0) ||
        (prop && (ns<0 || us<0 || (!metalProp && cs<0)))) {
        release_streams(); ib->Release(); vb0->Release(); return 0;
    }
    if (depthLayout>=1 && (cs<0 || (depthLayout>=2 && (ns<0 || us<0)))) {
        release_streams(); ib->Release(); vb0->Release(); return 0;
    }
    if (scroll && depthLayout<0 && (cs<0 || ((program>>27)!=15 && (program>>27)!=18 && us<0) ||
                   (((program>>27)>=17 || ((program>>27)>=1 && (program>>27)<=13)) && ns<0))) {
        release_streams(); ib->Release(); vb0->Release(); return 0;
    }
    if (glow && ((render_ipc::glow_textures(program) && us<0) ||
        (color_stream>=0 && cs<0) || (reflection && (ns<0 || cs<0)))) {
        release_streams(); ib->Release(); vb0->Release(); return 0;
    }
    if ((alpha && (cs<0 || us<0 || (wave && ns<0))) || (hose && ((cs<0 && render_ipc::needs_vertex_color(program)) || (!sprite && ns<0) || us<0))) {
        release_streams(); ib->Release(); vb0->Release(); return 0;
    }

    const uint32_t pos_avail = (streams[ps].size > streams[ps].off) ? (streams[ps].size - streams[ps].off) : 0;
    const uint32_t vtx_count = pos_avail / streams[ps].stride;
    if (!vtx_count || (uv_stream>=0 && us<0) || (nrm_stream>=0 && ns<0)) {
        release_streams();
        ib->Release();
        vb0->Release();
        return 0;
    }

    if (staticBasis && ts>=0) binding.mix(0x54414e47);
    if (actor) { binding.dynamicVertex=true; binding.mix(0x41435452); }
    const bool dynamic=binding.dynamicVertex, dynamic_ib=binding.dynamicIndex;
    if (dynamic || dynamic_ib) {
        // An immediate layer must never rewrite an opaque submission waiting
        // for the same buffers. Separate independently deforming NiMeshes too.
        const bool deferred=prop || !program || program==render_ipc::kVertexColor || program==render_ipc::kProjectorScreen;
        binding.mix(deferred?1u:0u);
        if (deferred) binding.mix(uint32_t(scene::current_mesh(dev)));
    }
    key=binding.key;
    // Authored tangents are shared by every draw of a binding. A repaired
    // tangent depends on the incident triangles of this particular range.
    const bool repairable=staticBasis && ts>=0 && !dynamic && !dynamic_ib;
    auto it=g_mesh_cache.find(key);
    if (repairable && it==g_mesh_cache.end()) it=g_mesh_cache.find(range.key(key));
    auto* cached=it==g_mesh_cache.end()?nullptr:&g_arena.get()->meshes[it->second-1];
    if(cached) residency.touch(it->second,g_stats.frame_index);
    // A CPU-skinned NiMesh can be submitted to depth and color targets
    // with the very same streams in one frame. Its deferred commands all
    // reference the same arena entry. Never reuse it across animation ticks.
    const bool samePose=actor && !dynamic_ib && scene::current_mesh(dev) && cached &&
                        cached->_pad0==uint32_t(g_stats.frame_index);
    if (match) {
        ++fastChecked;
        if (!cached || it->second!=match->mesh || !binding.reusable(hose)) {
            ++fastErrors;
            *match=StaticLookup{};
        }
    }
    auto remember=[&](UINT mesh) {
        if (scenery) meshStreams[mesh-1]=revision.ticket;
        if (!scenery || !revision.complete || depthLayout>=0 || !layout || !binding.reusable(hose) || secondaryCount>4 ||
            (staticBasis && ts<0)) return;
        if (match) return;
        auto& shortcut=staticLookups[bucket][nextLookup[bucket]++ & 3];
        shortcut.layout=layout;
        shortcut.primary=primary;
        shortcut.offset=stream0_off;
        shortcut.stride=stream0_stride;
        shortcut.mesh=mesh;
        shortcut.range=range;
        shortcut.count=secondaryCount;
        for (UINT i=0;i<secondaryCount;++i) shortcut.extra[i]=secondary[i];
    };
    const bool changed=scenery && cached && !revision.matches(meshRevisions[it->second-1]);
    if (cached && (samePose || (binding.reusable(hose) && !changed))) {
        remember(it->second);
        release_streams(); ib->Release(); vb0->Release();
        return it->second;
    }
    if (!cached && g_captured_meshes>=render_ipc::kMaxMeshAssets) {
        release_streams(); ib->Release(); vb0->Release(); return 0;
    }
    // Only confirmed in-place edits need a persistent snapshot after packing.
    const bool rewrite=changed && revision.complete && binding.reusable(hose);
    auto lockStart=ticks();
    // Only lock after a miss. Multiple streams may reference the same buffer.
    for (int i=0;i<stream_count;++i) {
        auto& stream=streams[i];
        for (int j=0;j<i;++j)
            if (streams[j].vb==stream.vb) { stream.ptr=streams[j].ptr; break; }
        if (stream.ptr) continue;
        if (actor) {
            stream.pose=skin::track(stream.vb,stream.size);
            if (stream.pose && stream.pose->valid) {
                ++timings.poseHits;
                // Spread validation across frames instead of forcing a full
                // driver readback of every actor at the same instant.
                if (!verifyPoses || g_stats.frame_index%240!=(resource_id(stream.vb)*97u)%240u) {
                    stream.ptr=stream.pose->data;
                    continue;
                }
            } else ++timings.poseMisses;
        } else if (stream.initial) {
            stream.pose=skin::lookup(stream.vb);
            if (stream.pose && stream.pose->firstUpload && stream.pose->completeSnapshot(stream.size) && !checkStatic) {
                ++timings.sceneryHits;
                stream.ptr=stream.pose->data;
                continue;
            }
        } else if (rewrite && stream.readableManaged) {
            stream.pose=skin::track(stream.vb,stream.size,true);
            if (stream.pose && stream.pose->size==stream.size) {
                stream.pose->monitorRange=true;
                if (stream.pose->completeSnapshot(stream.size) && !checkStatic) {
                    ++timings.sceneryHits;
                    stream.ptr=stream.pose->data;
                    continue;
                }
                ++timings.sceneryReads;
            }
        }
        void* p=nullptr;
        stream.locked=SUCCEEDED(stream.vb->Lock(0,stream.size,&p,D3DLOCK_READONLY));
        if (!stream.locked || !p) {
            release_streams(); ib->Release(); vb0->Release(); return 0;
        }
        stream.ptr=static_cast<const uint8_t*>(p);
        if (checkStatic && stream.initial && stream.pose && stream.pose->firstUpload &&
            stream.pose->completeSnapshot(stream.size)) {
            ++timings.sceneryChecks;
            if (memcmp(stream.pose->data,p,stream.size)) ++timings.sceneryErrors;
        }
        if (rewrite && stream.pose && stream.pose->size==stream.size &&
            !stream.pose->mapped && !stream.pose->destination) {
            if (checkStatic && stream.pose->completeSnapshot(stream.size)) {
                ++timings.sceneryChecks;
                if (memcmp(stream.pose->data,p,stream.size)) ++timings.sceneryErrors;
            }
            stream.pose->seedSnapshot(p);
            stream.seed=true;
        }
        if (actor) {
            Sample read{timings.skinRead};
            stream.ptr=stage_skin(stream.ptr,stream.size,i);
            if (stream.pose && !stream.pose->destination) {
                if (stream.pose->valid) {
                    ++timings.poseChecks;
                    if (memcmp(stream.pose->data,stream.ptr,stream.size)) ++timings.poseErrors;
                }
                memcpy(stream.pose->data,stream.ptr,stream.size);
                stream.pose->valid=true;
            }
        }
    }

    const auto lockTime=ticks()-lockStart;
    timings.locks+=lockTime;
    if (rewrite) timings.sceneryLocks+=lockTime;
    if (actor) timings.actorLocks+=lockTime;
    Sample packTime{timings.packing};
    static uint32_t s_skin_logs = 0;
    (void)bi_stream; (void)bw_stream; (void)bi_off; (void)bw_off; (void)bi_type; (void)bw_type;
    (void)s_skin_logs;

    const uint32_t packed_stride = billboard?render_ipc::kHoseStride:(staticBasis && ts>=0)?render_ipc::kStaticBasisStride:56u;
    if (vtx_count>render_ipc::kAssetDataBytes/packed_stride) {
        release_streams(); ib->Release(); vb0->Release(); return 0;
    }
    if (billboard) for (unsigned j=0;j<extraCount;++j) {
        const auto& attr=particle[j];
        const auto& stream=streams[extras[j]];
        const unsigned bytes=attr.type==D3DDECLTYPE_FLOAT4?16:8;
        if (uint64_t(stream.off)+uint64_t(vtx_count-1)*stream.stride+attr.offset+bytes>stream.size) {
            release_streams(); ib->Release(); vb0->Release(); return 0;
        }
    }
    const auto pos_bytes=attr_bytes(pos_type),nrm_bytes=attr_bytes(nrm_type);
    const auto uv_bytes=attr_bytes(uv_type),color_bytes=attr_bytes(color_type);
    if (program==render_ipc::kProjectorScreen) {
        const auto& uv=streams[us];
        if (!uv_bytes || uint64_t(uv.off)+uint64_t(vtx_count-1)*uv.stride+uv_off+uv_bytes>uv.size) {
            release_streams(); ib->Release(); vb0->Release(); return 0;
        }
    }
    if (program==render_ipc::kVertexColor) {
        const auto& color=streams[cs];
        if (!color_bytes || uint64_t(color.off)+uint64_t(vtx_count-1)*color.stride+color_off+color_bytes>color.size) {
            release_streams(); ib->Release(); vb0->Release(); return 0;
        }
    }
    if (hose || prop) {
        auto fits=[&](int index,unsigned offset,unsigned bytes) {
            const auto& s=streams[index];
            return bytes && uint64_t(s.off)+uint64_t(vtx_count-1)*s.stride+offset+bytes<=s.size;
        };
        if (!fits(ps,pos_off,pos_bytes) || (!sprite && !fits(ns,nrm_off,nrm_bytes)) ||
            !fits(us,uv_off,uv_bytes) || (cs>=0 && !fits(cs,color_off,color_bytes))) {
            release_streams(); ib->Release(); vb0->Release(); return 0;
        }
    }
    const uint32_t packed_vb_bytes = vtx_count * packed_stride;

    uint32_t vb_slice = 0, ib_slice = 0;
    if (cached) {
        if (cached->vb_bytes!=packed_vb_bytes || cached->ib_bytes!=ibd.Size) {
            release_streams(); ib->Release(); vb0->Release(); return 0;
        }
        vb_slice=cached->vb_data_offset;
        ib_slice=cached->ib_data_offset;
        if (dynamic_ib) {
            void* data=nullptr;
            if (FAILED(ib->Lock(0,ibd.Size,&data,D3DLOCK_READONLY)) || !data) {
                release_streams(); ib->Release(); vb0->Release(); return 0;
            }
            memcpy(g_arena.get()->data+ib_slice,data,ibd.Size);
            ib->Unlock();
        }
    } else {
        auto snapshot=skin::lookup(ib);
        const bool captured=snapshot && snapshot->firstUpload && snapshot->completeSnapshot(ibd.Size);
        const bool read=!captured || checkStatic;
        void* ib_src=nullptr;
        if (read && (FAILED(ib->Lock(0,ibd.Size,&ib_src,D3DLOCK_READONLY)) || !ib_src)) {
            release_streams(); ib->Release(); vb0->Release(); return 0;
        }
        if (!read) {
            ib_src=snapshot->data;
            ++timings.sceneryHits;
        } else if (captured) {
            ++timings.sceneryChecks;
            if (memcmp(snapshot->data,ib_src,ibd.Size)) ++timings.sceneryErrors;
        }
        uint32_t aligned_vb=(packed_vb_bytes+15u)&~15u;
        if (!residency.take(aligned_vb+ibd.Size,vb_slice) &&
            !g_arena.alloc_slice(aligned_vb+ibd.Size,vb_slice)) {
            if (read) ib->Unlock();
            release_streams(); ib->Release(); vb0->Release(); return 0;
        }
        ib_slice=vb_slice+aligned_vb;
        memcpy(g_arena.get()->data+ib_slice,ib_src,ibd.Size);
        if (read) ib->Unlock();
        if (snapshot && snapshot->firstUpload && !snapshot->destination) ib->FreePrivateData(skin::key);
    }

    auto* dst_verts = reinterpret_cast<float*>(g_arena.get()->data + vb_slice);
    // A later pass can fall back to inline decoding for the same allocation.
    if (cached) actorBatch.beforeWrite(dst_verts);
    const bool use_nrm = (ns >= 0 && nrm_off >= 0 && streams[ns].stride > 0);
    const bool use_uv  = (us >= 0 && uv_off >= 0 && streams[us].stride > 0);
    bool missingTangent=false;
    int32_t final_nrm_off = -1;
    int32_t final_uv_off  = -1;

    if (cached) cached->_pad1=0;
    const bool streamCandidate=(actor && !dynamic_ib && packed_stride==56 && iid && iid!=clothIndex) ||
        (repairable && depthLayout<0 && packed_stride==72);
    bool packet=false;
#ifdef EM2DX_ALLY_TEST
    static const bool comparePackets=GetFileAttributesW(L"qa-vertex-compare.flag")!=INVALID_FILE_ATTRIBUTES;
    static thread_local std::vector<float> check;
#else
    constexpr bool comparePackets=false;
#endif
    if (streamCandidate && async_actor_allowed() && !checkStatic && scene::current_mesh(dev)) {
        packet=vertex::encode(reinterpret_cast<uint8_t*>(dst_verts),vtx_count,actor,streams,
            {{{ps,pos_off,unsigned(pos_type)},{ns,nrm_off,unsigned(nrm_type)},{us,uv_off,unsigned(uv_type)},
              {cs,color_off,unsigned(color_type)},{ts,tangent.offset,unsigned(tangent.type)},
              {actor?-1:second,uv2_off,unsigned(uv2_type)}}});
        if (packet) {
            ++(actor?actorPackets:staticPackets);
#ifdef EM2DX_ALLY_TEST
            if (comparePackets) {
                check.resize(packed_vb_bytes/4);
                if(!vertex::expand(reinterpret_cast<const uint8_t*>(dst_verts),packed_vb_bytes,packed_stride,check.data()))
                    ++packetErrors;
            }
#endif
        }
    }
    static const bool parallelActors=GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)>=4;
    if (!packet && parallelActors && actor && cached && !dynamic_ib && packed_stride==56 &&
        iid && iid!=clothIndex && !checkStatic && async_actor_allowed() &&
        scene::current_mesh(dev) &&
        actorBatch.submit(dst_verts,vtx_count,streams,reinterpret_cast<volatile LONG*>(&cached->update_seq),
            {ps,pos_off,pos_type},{ns,nrm_off,nrm_type},{us,uv_off,uv_type},
            {cs,color_off,unsigned(color_type)},{ts,tangent.offset,unsigned(tangent.type)})) {
        release_streams();
        ib->Release();
        vb0->Release();
        cached->_pad0=uint32_t(g_stats.frame_index);
        return cached->mesh_id;
    }
    if ((packet && !comparePackets) || (actor && skin::pack_actor(dst_verts,vtx_count,packed_stride,streams,
            {ps,pos_off,pos_type},{ns,nrm_off,nrm_type},{us,uv_off,uv_type},
            {cs,color_off,unsigned(color_type)},{ts,tangent.offset,unsigned(tangent.type)}))) {
        final_nrm_off=12;
        final_uv_off=24;
    } else for (uint32_t i = 0; i < vtx_count; ++i) {
        float* dv = dst_verts + static_cast<size_t>(i) * (packed_stride/sizeof(float));
        dv[0] = dv[1] = dv[2] = 0.0f;
        dv[3] = 0.0f; dv[4] = 1.0f; dv[5] = 0.0f;
        dv[6] = 0.0f; dv[7] = 0.0f;

        dv[8] = dv[9] = dv[10] = dv[11] = 1;
        if (cs >= 0) {
            const auto& c = streams[cs];
            size_t offset = c.off + size_t(i)*c.stride + color_off;
            if (color_bytes && offset+color_bytes<=c.size) {
                decode_attr_f(c.ptr+offset,color_type,false,4,dv+8);
                if (color_type==D3DDECLTYPE_FLOAT3 || color_type==D3DDECLTYPE_FLOAT2 ||
                    color_type==D3DDECLTYPE_FLOAT1 || color_type==D3DDECLTYPE_FLOAT16_2 ||
                    color_type==D3DDECLTYPE_SHORT2 || color_type==D3DDECLTYPE_SHORT2N) dv[11]=1;
            }
        }
        uint32_t poff = streams[ps].off + i * streams[ps].stride + static_cast<uint32_t>(pos_off);
        if (pos_bytes && poff + pos_bytes <= streams[ps].size) {
            decode_attr_f(streams[ps].ptr + poff, pos_type, false, 3, &dv[0]);
        }
        if (use_nrm) {
            uint32_t noff = streams[ns].off + i * streams[ns].stride + static_cast<uint32_t>(nrm_off);
            if (nrm_bytes && noff + nrm_bytes <= streams[ns].size) {
                if (decode_attr_f(streams[ns].ptr + noff, nrm_type, !hose && !wave, 3, &dv[3])) {
                    final_nrm_off = 12;
                }
            }
        }
        if (use_uv) {
            uint32_t uoff = streams[us].off + i * streams[us].stride + static_cast<uint32_t>(uv_off);
            if (uv_bytes && uoff + uv_bytes <= streams[us].size) {
                if (decode_attr_f(streams[us].ptr + uoff, uv_type, false, 2, &dv[6])) {
                    final_uv_off = 24;
                }
            }
        }
        dv[12]=dv[6]; dv[13]=dv[7];
        if (packed_stride==render_ipc::kStaticBasisStride) {
            const auto& stream=streams[ts];
            size_t offset=stream.off+size_t(i)*stream.stride+tangent.offset;
            memset(dv+14,0,16);
            if (offset+attr_bytes(tangent.type)<=stream.size)
                decode_attr_f(stream.ptr+offset,tangent.type,false,4,dv+14);
            if (!(dv[14]*dv[14]+dv[15]*dv[15]+dv[16]*dv[16]>.001f)) missingTangent=true;
        }
        if (actor) {
            // Mickey reads only COLOR.g for ear selection. Keep the signed,
            // animated tangent intact in the four other free components.
            dv[12]=0; dv[13]=0;
            if (ts>=0) {
                const auto& stream=streams[ts];
                size_t offset=stream.off+size_t(i)*stream.stride+particle[0].offset;
                if (offset+16<=stream.size) {
                    float tangent[4];
                    memcpy(tangent,stream.ptr+offset,sizeof(tangent));
                    dv[8]=tangent[0]; dv[10]=tangent[1]; dv[11]=tangent[2];
                    dv[12]=tangent[3]; dv[13]=2.f;
                }
            }
            continue;
        }
        if (billboard) {
            if (extraCount<3) memset(dv+12+4*extraCount,0,16*(3-extraCount));
            for (unsigned j=0;j<extraCount;++j) {
                const auto& stream=streams[extras[j]];
                auto src=stream.ptr+stream.off+size_t(i)*stream.stride+particle[j].offset;
                decode_attr_f(src,particle[j].type,false,4,dv+12+4*j);
            }
        } else if (second>=0) {
            auto& stream=streams[second];
            const size_t off=stream.off+size_t(i)*stream.stride+uv2_off;
            if (off+attr_bytes(uv2_type)<=stream.size) decode_attr_f(stream.ptr+off,uv2_type,false,2,dv+12);
        }
    }

#ifdef EM2DX_ALLY_TEST
    if (packet && comparePackets) {
        ++packetChecks;
        if(memcmp(check.data(),dst_verts,packed_vb_bytes)) ++packetErrors;
        packet=false;
    }
#endif
    if (cached && packet) cached->_pad1=vertex::streamTag;
    if (actor && iid && iid==clothIndex && vtx_count==skin::ClothPose::count && packed_stride==56)
        cloth.updateBasis(dst_verts);
    release_streams();
    ib->Release();
    vb0->Release();
    if (missingTangent && repairable && final_nrm_off>=0 && final_uv_off>=0) {
        static_assert(render_ipc::kStaticBasisStride==18*sizeof(float));
        const bool wide=ibd.Format==D3DFMT_INDEX32;
        key=range.key(key);
        scene::repair_static_tangents(dst_verts,vtx_count,g_arena.get()->data+ib_slice,
                                      ibd.Size/(wide?4:2),wide,range);
    }
    if (cached) {
        if (scenery) {
            meshRevisions[cached->mesh_id-1]=revision.complete?revision.latest:0;
            meshStreams[cached->mesh_id-1]=revision.ticket;
            if (changed && binding.reusable(hose)) {
                static unsigned samples=0;
                if (samples++<24 || checkStatic)
                    log_line("NI_REWRITE: mesh=%u vertices=%u ticket=%llu seq=%u",
                        cached->mesh_id,vtx_count,revision.latest,cached->update_seq+1);
            }
        }
        cached->_pad0=uint32_t(g_stats.frame_index);
        InterlockedIncrement(reinterpret_cast<volatile LONG*>(&cached->update_seq));
        return cached->mesh_id;
    }

    uint32_t idx = g_captured_meshes++;
    uint32_t mesh_id = idx + 1;
    auto& e = g_arena.get()->meshes[idx];
    meshRevisions[idx]=revision.complete?revision.latest:0;
    e.ready = 1;
    e.mesh_id = mesh_id;
    e._pad1=packet?vertex::streamTag:0;
    e.vb_stride = packed_stride;
    e.vb_bytes = packed_vb_bytes;
    e.ib_bytes = ibd.Size;
    e.ib_is_32bit = (ibd.Format == D3DFMT_INDEX32) ? 1u : 0u;
    e.pos_offset = 0;
    e.nrm_offset = final_nrm_off;
    e.uv_offset = final_uv_off;
    e.pos_type = D3DDECLTYPE_FLOAT3;
    e.vb_data_offset = vb_slice;
    e.ib_data_offset = ib_slice;
    e.update_seq = 1;
    e.flags = (dynamic?1u:0u)|((prop || hose || wave)?2u:0u)|(dynamic_ib?4u:0u);
    e._pad0 = static_cast<uint32_t>(g_stats.frame_index);
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&e.ready), 2);
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&g_arena.get()->mesh_count), static_cast<LONG>(g_captured_meshes));

    g_mesh_cache.emplace(key, mesh_id);
    residency.keys[idx]=key;
    residency.touch(mesh_id,g_stats.frame_index);
    remember(mesh_id);
    if (g_captured_meshes <= 12 || (g_captured_meshes % 50) == 0) {
        log_line("ASSET_ARENA: captured mesh_id=%u vtx=%u ib=%uB(%s) pos=s%d+%d(t%u) nrm=s%d+%d(t%u->%d) uv=s%d+%d(t%u->%d)",
                 mesh_id, vtx_count, ibd.Size, e.ib_is_32bit ? "R32" : "R16",
                 pos_stream, pos_off, pos_type,
                 nrm_stream, nrm_off, nrm_type, final_nrm_off,
                 uv_stream, uv_off, uv_type, final_uv_off);
    }
    return mesh_id;
}

// Read only the stage CTAB. A second table belongs to the preshader.
template<class Callback>
void shader_bindings(std::string_view data,Callback visit) {
    auto pos=data.find("CTAB");
    if (pos==data.npos || data.size()-pos<32) return;
    auto c=data.substr(pos+4);
    auto u32=[&](size_t off){ uint32_t x; memcpy(&x,c.data()+off,4); return x; };
    size_t first=u32(16), num=u32(12);
    if (first>=c.size() || num>(c.size()-first)/20) return;
    for (size_t j=0;j<num;++j) {
        size_t offset=first+20*j;
        auto name=u32(offset),binding=u32(offset+4);
        if (name>=c.size()) continue;
        visit(c.substr(name,c.find(char(0),name)-name),binding&65535,int(binding>>16));
    }
}

// Trace only. Compare the captured scene transform with the matrix that the
// bound retail VS actually consumes. Ear variants can move WVP past c0.
static void trace_projection(FILE* trace,IDirect3DDevice9* dev,unsigned draw,
                             const render_ipc::SceneDrawCmd& cmd) {
    Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vs;
    if (FAILED(dev->GetVertexShader(&vs)) || !vs) return;
    UINT n=0;
    if (FAILED(vs->GetFunction(nullptr,&n)) || !n || n>65536) return;
    std::vector<char> bytes(n);
    if (FAILED(vs->GetFunction(bytes.data(),&n))) return;
    int first=-1;
    shader_bindings({bytes.data(),n},[&](std::string_view name,unsigned bank,int index) {
        if (bank==2 && name=="WorldViewProjection" && index<=252) first=index;
    });
    float live[16]{};
    if (first<0 || FAILED(dev->GetVertexShaderConstantF(UINT(first),live,4))) {
        fprintf(trace,"projection draw=%u unavailable\n",draw);
        return;
    }
    float row=0,col=0;
    for (unsigned i=0;i<16;++i) {
        if (!std::isfinite(live[i]) || !std::isfinite(cmd.object_clip[i])) {
            fprintf(trace,"projection draw=%u invalid\n",draw);
            return;
        }
        const float a=std::abs(cmd.object_clip[i]-live[i]);
        const float b=std::abs(cmd.object_clip[i]-live[(i%4)*4+i/4]);
        if (a>row) row=a;
        if (b>col) col=b;
    }
    fprintf(trace,"projection draw=%u reg=%d rowError=%.9g columnError=%.9g\n",draw,first,row,col);
}

static bool paired_scene_vertex(IDirect3DDevice9* dev,uint64_t expected) {
    Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vs;
    if (FAILED(dev->GetVertexShader(&vs)) || !vs) return false;
    return scene::vertex_program(dev,vs.Get())==expected;
}

static bool vca_vertex(IDirect3DDevice9* dev,uint64_t expected) {
    if (!paired_scene_vertex(dev,expected)) return false;
    // Never substitute the static packer's default white vertex alpha or
    // default UV1. Both inputs are part of the VCA material equation.
    Microsoft::WRL::ComPtr<IDirect3DVertexDeclaration9> layout;
    if (FAILED(dev->GetVertexDeclaration(&layout)) || !layout) return false;
    D3DVERTEXELEMENT9 elements[MAXD3DDECLLENGTH+1];
    UINT count=MAXD3DDECLLENGTH+1;
    if (FAILED(layout->GetDeclaration(elements,&count))) return false;
    unsigned found=0;
    for (UINT i=0;i<count && i<MAXD3DDECLLENGTH;++i) {
        const auto& e=elements[i];
        if (e.Stream==0xff) break;
        if (e.Usage==D3DDECLUSAGE_COLOR && !e.UsageIndex && e.Type==D3DDECLTYPE_UBYTE4N) found|=1;
        if (e.Usage==D3DDECLUSAGE_TEXCOORD && e.UsageIndex<2 && e.Type==D3DDECLTYPE_FLOAT2) found|=2u<<e.UsageIndex;
        if (e.Usage==D3DDECLUSAGE_TANGENT && !e.UsageIndex && e.Type==D3DDECLTYPE_FLOAT4) found|=8;
        if (e.Usage==D3DDECLUSAGE_NORMAL && !e.UsageIndex && e.Type==D3DDECLTYPE_FLOAT3) found|=16;
    }
    return found==31;
}

bool emission_tint(IDirect3DDevice9* dev,float* tint) {
    constexpr auto decode=[](std::string_view data) {
        if (data.find("Gen3_StaticEnv_EmissMask_DL_CommonShaders.fxh")==data.npos) return -2;
        int slot=-1;
        shader_bindings(data,[&](std::string_view id,unsigned type,int reg) {
            if (type==2 && reg<256 && (id=="ColorTinting" || id=="Constant_Color_1"))
                slot=reg;
        });
        return slot;
    };
    int slot;
    if (!scene::vertex_metadata<decode>(dev,slot) || slot==-2) return false;
    if (slot>=0) return SUCCEEDED(dev->GetVertexShaderConstantF(slot,tint,1));
    for (int i=0;i<4;++i) tint[i]=1.f;
    return true;
}

struct ShaderInfo {
    const char* fragment{};
    bool paired{},glass{},depthCandidate{},actionPrompt{};
    // Raw pointer kept alive by the cache entry's ComPtr while cached.
    // Keeping ShaderInfo trivially copyable avoids AddRef/Release per draw.
    IDirect3DPixelShader9* owner{};
    uint64_t pixelId{},fadeVS{},vcaVS{},kon1VS{};
    char name[72]{};
    bool supported{}, copy{}, auxiliary{}, composite{}, normal{}, specular{}, actorColor{}, inlineShells{};
    unsigned flags{}, transition{};
    scene::ExtraSurface extra{};
    int fadeColor=-1, diffuseStrength=-1, viewRows=-1, envTint=-1, emissiveColour=-1;
    int prop=-1, shadow=-1, tiling=-1, kon1Tint=-1;
    scene::SpecularRegisters spec;
};

// Accept the reference returned by GetPixelShader. Release it after lookup.
ShaderInfo shader_info(IDirect3DPixelShader9* ps) {
    struct CachedShader {
        Microsoft::WRL::ComPtr<IDirect3DPixelShader9> keep;
        ShaderInfo info;
    };
    static std::unordered_map<IDirect3DPixelShader9*,CachedShader> cache;
    static IDirect3DPixelShader9* lastPs=nullptr;
    static const ShaderInfo* lastInfo=nullptr;
    if (!ps) return {};
    if (ps==lastPs && lastInfo) {
        ps->Release();
        return *lastInfo;
    }
    if (cache.size()>=2048) {
        cache.clear();
        lastPs=nullptr;
        lastInfo=nullptr;
    }
    auto [it,fresh] = cache.try_emplace(ps);
    auto& entry=it->second;
    auto& info=entry.info;
    if (fresh) {
        entry.keep=ps;
        info.owner=ps;
        UINT n=0;
        if (SUCCEEDED(ps->GetFunction(nullptr,&n)) && n && n<1024*1024) {
            std::vector<char> bytes(n);
            if (SUCCEEDED(ps->GetFunction(bytes.data(),&n))) {
                std::string_view data(bytes.data(),n);
                auto filename=scene::shader_name(data);
                if (!filename.empty()) memcpy(info.name,filename.data(),filename.size());
                auto has=[&](const char* name){return data.find(name)!=std::string_view::npos;};
                // CTAB entries bind named constants independently for each variant.
                bool maskAt2=false;
                shader_bindings(data,[&](std::string_view id,unsigned type,int reg) {
                    if (type==3 && reg<16 && id=="screenShadowMapSampler") info.shadow=reg;
                    if (type==3 && reg==2 && id=="maskMapSampler") maskAt2=true;
                    if (type!=2 || reg>=224) return;
                    if (id=="fadeToColor") info.fadeColor=reg;
                    if (id=="Constant_Color_1") info.kon1Tint=reg;
                    if (id=="MinimumColourLevel") info.spec.minimum=reg;
                    if (id=="StaticLightingSpecularDirection") info.spec.direction=reg;
                    if (id=="diffuseStrength") info.diffuseStrength=reg;
                    if (id=="envTint") info.envTint=reg;
                    if (id=="emissiveColour1") info.emissiveColour=reg;
                    if (id=="View" && reg<=222) info.viewRows=reg;
                    if (id=="specPower") info.spec.power=reg;
                    if (id=="specStrength") info.spec.strength=reg;
                    if (id=="emissionMapTiling") info.tiling=reg;
                });
                // Strict allowlist. A static-environment substring also occurs
                // in emissive, projected, masked and animated shader variants.
                info.supported=scene::supports_opaque(info.name);
                info.inlineShells=scene::inline_shells(info.name);
                info.extra=scene::extra_surface(info.name);
                if (info.extra==scene::ExtraSurface::Metal)
                    info.supported=!scene::metal_fade(data) && info.viewRows>=0 && info.diffuseStrength>=0 && has("specMapSampler") && has("environmentMapSampler");
                if (info.extra==scene::ExtraSurface::Detail)
                    info.supported=has("diffuseDetailMapSampler") && has("normalDetailMapSampler");
                if (info.tiling>=0 && info.shadow==4 && scene::emission_program(data)) {
                    info.supported=true;
                    info.flags|=render_ipc::kEmission;
                }
                info.prop=scene::prop_variant(data);
                if (info.prop>=0 && info.shadow==int(scene::prop_shadow(scene::prop_kind(info.prop)))) {
                    info.supported=true;
                    info.flags=render_ipc::kProp;
                }
                info.transition=scene::transition_program(data);
                const auto pixelId=info.pixelId=scene::instruction_id(data);
                info.actionPrompt=pixelId==0x38d32caf024aad8aull ||
                    filename=="Gen3_FX_ButtonIcons.fx" || filename=="Gen3_FX_PlatformPrompt.fx";
                if (filename=="Gen3_StaticEnv_FadeOut_DL.fx" && info.shadow==2 && has("normalMapSampler")) {
                    info.fadeVS=scene::fadeStaticVertex(pixelId,info.fadeColor);
                    info.supported=info.fadeVS!=0;
                    info.flags=4;
                }
                if (pixelId==scene::vertexColorPS && filename=="Gen3_VertexColor.fx") {
                    info.supported=true;
                    info.flags=render_ipc::kVertexColor;
                }
                const auto material=scene::static_color(pixelId);
                if (material!=scene::ExtraSurface::None) {
                    info.extra=material;
                    info.flags=4;
                    info.supported=material!=scene::ExtraSurface::EnvMask || (info.envTint>=0 && info.viewRows>=0);
                    if (material==scene::ExtraSurface::FloorMetal || material==scene::ExtraSurface::FloorCheap)
                        info.supported=info.spec.minimum>=0 && info.diffuseStrength>=0 && info.shadow==4 &&
                            has("normalMapSampler") && has("specMapSampler") && has("environmentMapSampler") &&
                            (material==scene::ExtraSurface::FloorCheap || (info.spec.direction>=0 && info.spec.power>=0 && info.spec.strength>=0));
                    if (material==scene::ExtraSurface::EnvEmissive)
                        info.supported=info.emissiveColour>=0 && info.viewRows>=0 && info.shadow==4;
                }
                info.fragment=scene::fragment_entry(pixelId);
                if (info.fragment) {
                    info.paired=scene::paired_pixel(pixelId);
                    info.glass=info.paired && std::string_view(info.fragment).starts_with("glass");
                    info.depthCandidate=scene::depthCandidate(pixelId,filename,info.fragment,info.paired);
                }
                // Opaque Generic / Os_Remote and Mickey / Oswald, including
                // LOD0, LODP1 and LP1S1. All bind diffuse, normal, specular
                // at s0..2. Exclude ghost, alpha and depth-only signatures.
                switch (pixelId) {
                case 0x7d2fac8743908e0dull: case 0x21d6a09e70135feaull:
                case 0xbcd58161d1b872c3ull: case 0xc247529334c3c5e5ull:
                case 0x2b47d338c4391e2dull: case 0xc016ea1c3082c8abull:
                case 0xb8abf014a7479511ull: case 0x95a610485d417356ull:
                    info.actorColor=true;
                }
                info.copy=has("PP_CopyBackBuffer.fx");
                info.composite=has("g_bloomSceneIntensity") && has("g_bloomGlowIntensity");
                info.auxiliary=has("ZPrepass.fx") || has("SpotLight_ShadowWrite") ||
                    has("Gen3_GroundingShadow") || has("PlatformPrompt") || has("ButtonIcons");
                info.normal=has("normalMapSampler");
                info.specular=has("specularMapSampler");
                if (has("Gen3_Char_Mickey.fx") && has("SHCoeff8") && has("spotLight2Posn")) info.flags|=1;
                if (has("Gen3_FX_AlphaBlend_sc.fx") || has("Gen3_FX_AddBlend_sc.fx")) info.flags|=2;
                if (has("diffuseMapSamplerTwo") || has("decalNormalTexture")) {
                    info.flags|=8;
                    if (has("blendMaskSampler")) info.flags|=16;
                    if (has("Gen3_StaticEnv_DecalMask")) info.flags|=32;
                }
                if (has("Gen3_StaticEnv") || has("Gen3_StatEnv")) info.flags|=4;
                info.spec.prepare((info.flags&4)!=0,filename);
                if (filename=="Gen3_StaticEnv_Mask_Colorize_Kon1.fx" && info.shadow==3 &&
                    info.spec.active && info.spec.minimum>=0 && info.flags==4 && info.normal && maskAt2)
                    info.kon1VS=scene::kon1Vertex(pixelId,info.kon1Tint);
                if (filename=="Gen3_StatEnv_VCABlend_EmisMsk.fx" && info.shadow==8 &&
                    info.spec.active && info.spec.minimum>=0 && info.flags==12) {
                    info.vcaVS=scene::vcaEmissiveVertex(pixelId);
                    if (info.vcaVS) info.flags|=16; // blendMapSampler is s6 in this family
                }
            }
        }
    }
    lastPs=ps;
    lastInfo=&info;
    ps->Release();
    return info;
}

// Overlapping triangles need a separate pixel result for each fragment.
// Compile once per device and entry, never read back or flatten the draw.
// The rigid Z pass often arrives in runs of several hundred calls. The
// bound PS and EM2DX depthColor can have identical machine instructions.
// Pin both immutable shader objects so a recycled address never inherits
// the result. No binding or constant state is cached between draw calls.
struct DepthBinding {
    Microsoft::WRL::ComPtr<IDirect3DPixelShader9> current, replacement;
    bool identical{};
    static std::string_view load(IDirect3DPixelShader9* shader,DWORD (&code)[256]) {
        UINT size=0;
        if (FAILED(shader->GetFunction(nullptr,&size)) || !size || size>sizeof(code)) return {};
        UINT bytes=size;
        if (FAILED(shader->GetFunction(code,&bytes)) || bytes!=size) return {};
        return {reinterpret_cast<const char*>(code),size};
    }
    bool matches(IDirect3DPixelShader9* ps,IDirect3DPixelShader9* kernel) {
        if (!ps || !kernel) return false;
        if (current.Get()==ps && replacement.Get()==kernel) return identical;
        current=ps;
        replacement=kernel;
        DWORD a[256],b[256];
        identical=scene::sameDepthProgram(load(ps,a),load(kernel,b));
        return identical;
    }
} depthBinding;
bool compareDepth=false,disableDepthReuse=false,depthControl=false;
bool compareReads=false,disableReads=false,readControl=false;
bool compareHandoff=false,dualHandoff=true;
unsigned handoffSlot=0;
scene::DrawReadAudit readAudit;

#include "fragment_bytecode.inc"
static IDirect3DPixelShader9* fragment_shader(IDirect3DDevice9* dev,const char* entry) {
    using Shader=Microsoft::WRL::ComPtr<IDirect3DPixelShader9>;
    static IDirect3DDevice9* device=nullptr;
    static std::unordered_map<std::string_view,Shader> kernels;
    if (dev!=device) { kernels.clear(); device=dev; }
    auto [it,fresh]=kernels.try_emplace(entry);
    if (fresh) {
        const DWORD* code=fragment_code(entry);
        HRESULT hr=code?dev->CreatePixelShader(code,&it->second):E_INVALIDARG;
        log_line("NI_FRAGMENT: kernel=%s hr=%08x",entry,hr);
        // A failed early creation must not poison the on-demand path.
        if (FAILED(hr)) { kernels.erase(it); return nullptr; }
    }
    return it->second.Get();
}

static IDirect3DVertexShader9* paired_shader(IDirect3DDevice9* dev,unsigned slot) {
    // Several material pairs use exactly the same compiled vertex entry.
    // Share the immutable object, leaving constants and bindings per draw.
    static constexpr auto canonical=[] {
        std::array<unsigned,1+std::size(scene::stagePairs)> slots{};
        for (unsigned i=1;i<slots.size();++i) {
            slots[i]=i;
            for (unsigned j=1;j<i;++j)
                if (std::string_view(scene::stagePairs[i-1].entry)==scene::stagePairs[j-1].entry) {
                    slots[i]=j;
                    break;
                }
        }
        return slots;
    }();
    slot=canonical[slot];
    static Microsoft::WRL::ComPtr<IDirect3DVertexShader9> kernels[1+std::size(scene::stagePairs)];
    static IDirect3DDevice9* device=nullptr;
    if (dev!=device) {
        device=dev;
        for (auto& shader:kernels) shader.Reset();
    }
    auto& kernel=kernels[slot];
    if (!kernel) {
        const char* name=slot?scene::stagePairs[slot-1].entry:"positionOnlyVS";
        const auto* code=fragment_code(name);
        HRESULT hr=code?dev->CreateVertexShader(code,&kernel):E_INVALIDARG;
        log_line("NI_FRAGMENT: kernel=%s hr=%08x",name,hr);
    }
    return kernel.Get();
}

// Painting a toon can hit depth, distortion, mask, edge and outline
// programs in one frame. Create the objects at startup on the device
// thread. No draws, state changes or guesses about material bindings.
static void prepare_paint_programs(IDirect3DDevice9* dev) {
    for (auto name:{"toonDepth","distort","toonMask","worldPaintEdge","worldOutline",
                   "distortionMap","accumulate","screenDistortion","paintScreen","splatDecal","worldSpray"})
        fragment_shader(dev,name);
    for (unsigned i=0;i<std::size(scene::stagePairs);++i) {
        std::string_view name=scene::stagePairs[i].entry;
        if (name.starts_with("toon") || name.starts_with("ink") || name=="distortionVS")
            paired_shader(dev,i+1);
    }
}

static bool floor_constants(IDirect3DDevice9* dev,const ShaderInfo& shader,render_ipc::SceneDrawCmd& cmd) {
    Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vs;
    if (FAILED(dev->GetVertexShader(&vs)) || !vs) return false;
    const uint64_t id=scene::vertex_program(dev,vs.Get());
    const bool cheap=shader.extra==scene::ExtraSurface::FloorCheap;
    int count=scene::floor_light_count(id,shader.diffuseStrength,cheap);
    if (count<0) return false;
    float v[16][4]{},p[18][4]{};
    if (count && (FAILED(dev->GetVertexShaderConstantF(7,v[0],count==1?3:4*count)) ||
                  FAILED(dev->GetPixelShaderConstantF(2,p[0],shader.diffuseStrength+1)))) return false;
    scene::pack_floor_lights(cmd,count,v,p,cheap);
    return true;
}

static bool prop_constants(IDirect3DDevice9* dev,int variant,render_ipc::SceneDrawCmd& cmd) {
    auto& surface=cmd.surface;
    int bank;
    if (!scene::vertex_metadata<scene::prop_vertex>(dev,bank)) return false;
    if (bank!=scene::prop_bank(variant)) return false;
    const bool maskedGlint=scene::prop_kind(variant)==9;
    variant%=7;
    float v[33][4]{},p[27][4]{};
    constexpr unsigned vertexRows[]={15,20,25,33}, pixelExtras[]={0,1,4,10};
    constexpr unsigned counts[]={7,9,8,9,9,16,17};
    if (bank>=8) variant=8;
    else if (bank>=4) {
        const auto layout=scene::prop_light_layout(bank);
        DWORD filter=0,u=0,w=0;
        const unsigned glintSlot=maskedGlint?3:2;
        if (FAILED(dev->GetSamplerState(glintSlot,D3DSAMP_MINFILTER,&filter)) ||
            FAILED(dev->GetSamplerState(glintSlot,D3DSAMP_ADDRESSU,&u)) ||
            FAILED(dev->GetSamplerState(glintSlot,D3DSAMP_ADDRESSV,&w)) ||
            FAILED(dev->GetVertexShaderConstantF(4,v[0],vertexRows[layout])) ||
            FAILED(dev->GetPixelShaderConstantF(0,p[0],11+pixelExtras[layout]))) return false;
        scene::pack_glint_prop(cmd,layout,v,p,maskedGlint);
        surface.specular[3]=float((filter==D3DTEXF_POINT)+2*(u==D3DTADDRESS_CLAMP && w==D3DTADDRESS_CLAMP));
        return true;
    }
    if (variant>=5) {
        const unsigned env=variant==8?3:2;
        DWORD filter=0,u=0,w=0;
        if (FAILED(dev->GetSamplerState(env,D3DSAMP_MINFILTER,&filter)) ||
            FAILED(dev->GetSamplerState(env,D3DSAMP_ADDRESSU,&u)) ||
            FAILED(dev->GetSamplerState(env,D3DSAMP_ADDRESSV,&w)) ||
            (u!=D3DTADDRESS_WRAP && u!=D3DTADDRESS_CLAMP) ||
            (w!=D3DTADDRESS_WRAP && w!=D3DTADDRESS_CLAMP)) return false;
        auto& state=surface.lights[1].attenuation;
        state[0]=float(filter==D3DTEXF_POINT);
        state[1]=float(u==D3DTADDRESS_CLAMP);
        state[2]=float(w==D3DTADDRESS_CLAMP);
    }
    const unsigned layout=bank>=8?scene::prop_light_layout(bank):bank;
    const unsigned rows=bank>=8?(layout?17:15)+pixelExtras[layout]:counts[variant]+pixelExtras[bank];
    if (FAILED(dev->GetVertexShaderConstantF(4,v[0],vertexRows[layout])) ||
        FAILED(dev->GetPixelShaderConstantF(0,p[0],rows))) return false;
    if (bank>=8) scene::pack_metal_prop(cmd,layout,v,p);
    else if (bank>=2) scene::pack_spot_prop(cmd,variant,v,p,bank==3?3:1);
    else if (bank) scene::pack_lit_prop(surface,variant,v,p);
    else scene::pack_prop(surface,variant,v,p);
    return true;
}

UINT shadow_width=0, shadow_height=0;
bool shadow_attempted=false;
void capture_shadow(IDirect3DDevice9* dev,UINT stage) {
    Sample measure{timings.shadow};
    shadow_attempted=true;
    IDirect3DBaseTexture9* base=nullptr;
    if (FAILED(dev->GetTexture(stage,&base)) || !base) return;
    IDirect3DSurface9* src=nullptr;
    if (base->GetType()==D3DRTYPE_TEXTURE) static_cast<IDirect3DTexture9*>(base)->GetSurfaceLevel(0,&src);
    base->Release();
    if (!src) return;
    D3DSURFACE_DESC d{};
    src->GetDesc(&d);
    static IDirect3DSurface9* sys=nullptr;
    static UINT w=0,h=0;
    static D3DFORMAT fmt=D3DFMT_UNKNOWN;
    if (w!=d.Width || h!=d.Height || fmt!=d.Format) {
        if (sys) sys->Release();
        sys=nullptr;
        w=d.Width; h=d.Height; fmt=d.Format;
        if (render_ipc::screen_fits(w,h) && fmt==D3DFMT_A8R8G8B8)
            dev->CreateOffscreenPlainSurface(w,h,fmt,D3DPOOL_SYSTEMMEM,&sys,nullptr);
        log_line("NI_SHADOW: %ux%u fmt=%u staging=%p",w,h,fmt,sys);
    }
    D3DLOCKED_RECT rect{};
    if (sys && SUCCEEDED(dev->GetRenderTargetData(src,sys)) &&
        SUCCEEDED(sys->LockRect(&rect,nullptr,D3DLOCK_READONLY))) {
        for (UINT y=0;y<h;++y)
            memcpy(writing->shadow+y*w,static_cast<uint8_t*>(rect.pBits)+y*rect.Pitch,w*4);
        sys->UnlockRect();
        shadow_width=w; shadow_height=h;
    }
    src->Release();
}

uint32_t mesh_generation=1, texture_generation=1, scene_target=0;
bool returned=false;
// Recycle only after a matching response. The helper has finished reading
// this frame and its resources before we reuse any IDs or data slices.
void recycle_arenas() {
    actorBatch.drain();
    using namespace render_ipc;
    if (auto* a=g_arena.get()) residency.collect(*a,g_mesh_cache,g_stats.frame_index);
    if (auto* a=g_arena.get(); a && (a->mesh_count>=kMaxMeshAssets-64 ||
            a->data_write_cursor>kAssetDataBytes-12*1024*1024)) {
        g_mesh_cache.clear();
        residency.reset();
        clearStaticLookups();
        a->mesh_count=0;
        a->data_write_cursor=0;
        g_captured_meshes=0;
        log_line("NI_CACHE: mesh generation=%u",++mesh_generation);
    }
    if (auto* a=g_tex_arena.get(); a && (a->tex_count>=kMaxTexAssets-32 ||
            a->data_write_cursor>kTexDataBytes-12*1024*1024)) {
        g_tex_cache.clear();
        a->tex_count=0;
        a->data_write_cursor=0;
        g_captured_texs=0;
        log_line("NI_CACHE: texture generation=%u",++texture_generation);
    }
}
scene::curves::LiveProbe curveProbe;
skin::ClothProbe clothProbe;
bool sawEarActor=false;
FILE* pass_trace=nullptr;
bool glassCapture=false;
Microsoft::WRL::ComPtr<IDirect3DTexture9> traceCarpetTexture;
Microsoft::WRL::ComPtr<IDirect3DSurface9> traceCarpetDepth;
struct {
    unsigned count;
    uintptr_t ids[8];
    float bounds[8][4];
} actors{};

// Short opt-in physics traces. Sample at Present, with no per-frame file IO.
// Track the largest Mickey draw and report identity changes and missing frames.
static struct {
    struct Row { float dt,x,y,z; unsigned mesh,triangles; bool space; };
    Row rows[4096];
    unsigned count,mesh,triangles,limit;
    float xyz[3],elapsed,saved;
    bool active;

    void update(float& period) {
        if (!active) {
            if (g_stats.frame_index%16 || !captureRequests.available || GetFileAttributesW(L"em2dx_jump.flag")==INVALID_FILE_ATTRIBUTES) return;
            auto in=fopen("em2dx_jump.flag","r");
            if (!in) return;
            unsigned fps=0;
            bool ok=fscanf(in,"%u",&fps)==1 && (fps==0 || (fps>=30 && fps<=240));
            fclose(in);
            if (!DeleteFileW(L"em2dx_jump.flag") || !ok || (native_timing_probe() && fps!=30)) return;
            saved=period;
            limit=fps;
            count=0;
            elapsed=0;
            active=true;
            if (auto ready=fopen("em2dx-jump.ready","w")) fclose(ready);
        } else {
            rows[count++]={g_stats.last_dt_ms,xyz[0],xyz[1],xyz[2],mesh,triangles,
                           (GetAsyncKeyState(VK_SPACE)&0x8000)!=0};
            elapsed+=g_stats.last_dt_ms;
        }
        triangles=mesh=0;
        motion_trace_frame(count,elapsed>=8000 || count>=4096);
        if (elapsed<8000 && count<4096) {
            period=limit ? 1.f/limit : 0.f;
            return;
        }
        period=saved;
        active=false;
        DeleteFileW(L"em2dx-jump.ready");
        if (auto out=fopen("em2dx-jump.tmp","w")) {
            fprintf(out,"limit,dt,x,y,z,mesh,triangles,space\n");
            for (unsigned i=0;i<count;i++) {
                auto& s=rows[i];
                fprintf(out,"%u,%.6f,%.7f,%.7f,%.7f,%08X,%u,%d\n",
                        limit,s.dt,s.x,s.y,s.z,s.mesh,s.triangles,s.space);
            }
            if (!fclose(out)) MoveFileExW(L"em2dx-jump.tmp",L"em2dx-jump.csv",MOVEFILE_REPLACE_EXISTING);
        }
    }
} jumpTrace{};
bool published = false;
bool capture_frame = false;
bool worldGrounding=false;

uint32_t request_seq=0, pacing_sample=0;
uint32_t next_request() {
    // One outstanding request. Invalidate the previous publication before
    // releasing this slot, including when the helper survives a game restart.
    if (++request_seq==0) ++request_seq; // Zero means observer-only.
    InterlockedCompareExchange(&g_shm.channel()->completed,0,LONG(request_seq));
    return request_seq;
}
bool publish(IDirect3DDevice9* dev, uint64_t frame, UINT width, UINT height, bool request) {
    actorBatch.drain();
    const uint32_t idx = (frame-1)%render_ipc::kRingSlots;
    auto* slot = writing ? writing : g_shm.begin_write(idx);
    if (!slot) return false;
    writing = nullptr;
    auto& h=slot->header;
    h=render_ipc::SceneSnapshotHeader{};
    D3DDEVICE_CREATION_PARAMETERS cp{};
    if (SUCCEEDED(dev->GetCreationParameters(&cp))) {
        h.game_hwnd=HandleToULong(cp.hFocusWindow);
        h.game_pid=GetCurrentProcessId();
    }
    if (g_recorded_draws) {
        h.views[0]=slot->draws[0].camera;
        // Upper word in the header view only. Keep each draw's flags intact.
        h.views[0].flags |= art::currentTag.load(std::memory_order_relaxed);
        h.views[0].guardian_ink=art::currentInk.load(std::memory_order_relaxed);
        auto remoteJump=art::hostJump.load(std::memory_order_relaxed);
        h.views[0].jump_serial=remoteJump ? remoteJump : art::localJump.load(std::memory_order_relaxed);
    }
    h.mesh_generation=mesh_generation;
    h.texture_generation=texture_generation;
    h.scene_target=scene_target;
    memcpy(h.casters,actors.bounds,actors.count*sizeof(actors.bounds[0]));
    h.frame_index=frame;
    h.frame_dt=g_stats.last_dt_ms*0.001f;
    h.draw_count=g_recorded_draws;
    h.shadow_width=shadow_width; h.shadow_height=shadow_height;
    h.width=width; h.height=height; h.request=request ? next_request() : 0;
    if (request && pacing_sample) {
        h.pacing_sample=pacing_sample;
        h.published_qpc=ticks();
    }
    const unsigned pane=coop::fluidPane;
    // Keep the lighting history on the correct camera even when neither
    // player is visible or imported geometry precedes the actor pass.
    if (pane==1 || pane==2)
        for (unsigned i=0;i<h.draw_count;++i) slot->draws[i].view_mask=uint8_t(pane);
    const auto& batch=fluidHistory[pane];
    // Only the bolt has a shared world-space lifetime. One player may
    // be looking away from the ribbon but still see the illuminated wall.
    const auto current=[&](unsigned index) {
        const auto& f=fluidHistory[index];
        return g_stats.frame_index-fluidFrame[index]<=(pane?2u:1u) &&
            f.mesh==mesh_generation && f.texture==texture_generation;
    };
    const auto& arc=fluidHistory[pane?3-pane:0].remote;
    const bool latest=pane && current(3-pane) && arc.gain;
    const auto& bolt=latest?arc:batch.remote;
    const bool lit=latest || (current(pane) && bolt.gain);
    const unsigned count=current(pane)?batch.count:0;
    if ((count || lit) && h.draw_count<=render_ipc::kFluidBase && g_shm.channel()->world_lighting) {
        slot->fluidTag=render_ipc::kFluidTag;
        slot->fluidBase=render_ipc::kFluidBase;
        slot->fluidCount=count;
        auto* output=reinterpret_cast<unsigned char*>(slot->draws+slot->fluidBase);
        memcpy(output,batch.sources,count*sizeof(batch.sources[0]));
        if (lit && count<render_ipc::kMaxFluids) {
            memcpy(output+count*sizeof(bolt),&bolt,sizeof(bolt));
            ++slot->fluidCount;
        }
    }
    g_shm.end_write(idx);
    return true;
}

// Read the same target before and after the opaque replacement on diagnostic frames.
enum class PairStage { Idle, Retail, Scene };
PairStage final_pair=PairStage::Idle;
bool drew_opaque=false;
scene::StaticColorRoute staticColor;
bool compareStatic=false;
// Coverage probes keep the native reference unless explicitly requested.
// Live draws must still pass trackedScenery and the full state checks.
bool probeStaticOwner=false;
void compare_frame(IDirect3DDevice9* dev, IDirect3DSurface9* src,const D3DSURFACE_DESC& d,
                   bool before, uint64_t frame, bool final=false, const char* burst=nullptr) {
    if (!final && ((frame%30) || !captureRequests.available || GetFileAttributesW(L"em2dx_compare.flag")==INVALID_FILE_ATTRIBUTES)) return;
    if (d.Format!=D3DFMT_A8R8G8B8 && d.Format!=D3DFMT_X8R8G8B8) return;
    IDirect3DSurface9* copy=nullptr;
    D3DLOCKED_RECT locked{};
    if (SUCCEEDED(dev->CreateOffscreenPlainSurface(d.Width,d.Height,d.Format,D3DPOOL_SYSTEMMEM,&copy,nullptr)) &&
        SUCCEEDED(dev->GetRenderTargetData(src,copy)) && SUCCEEDED(copy->LockRect(&locked,nullptr,D3DLOCK_READONLY))) {
        auto save=[&](const char* name) {
            FILE* f=fopen(name,"wb");
            if (!f) return false;
            BITMAPFILEHEADER file{};
            BITMAPINFOHEADER info{};
            file.bfType=0x4d42;
            file.bfOffBits=sizeof(file)+sizeof(info);
            file.bfSize=file.bfOffBits+d.Width*d.Height*4;
            info.biSize=sizeof(info); info.biWidth=d.Width; info.biHeight=-LONG(d.Height);
            info.biPlanes=1; info.biBitCount=32;
            fwrite(&file,sizeof(file),1,f); fwrite(&info,sizeof(info),1,f);
            bool ok=true;
            for (UINT y=0;y<d.Height;++y)
                ok &= fwrite(static_cast<uint8_t*>(locked.pBits)+y*locked.Pitch,4,d.Width,f)==d.Width;
            return fclose(f)==0 && ok;
        };
        static uint64_t saved=0;
        if (burst) save(burst);
        else if (final) {
            if (before && save("em2dx-final-retail.bmp")) final_pair=PairStage::Scene;
            if (!before && save("em2dx-final-scene.bmp")) {
                log_line("NI_COMPARE: final adjacent frames=%llu,%llu",frame-1,frame);
                DeleteFileW(L"em2dx_final.flag");
                final_pair=PairStage::Idle;
            }
        }
        else if (before) saved=save("em2dx-retail.bmp") ? frame : 0;
        else if (saved==frame && save("em2dx-scene.bmp")) {
            log_line("NI_COMPARE: opaque pair frame=%llu",frame);
            DeleteFileW(L"em2dx_compare.flag");
        }
        copy->UnlockRect();
    }
    if (copy) copy->Release();
}

// The helper returns alpha=1 for shaded samples and zero for uncovered pixels.
// Preserve the game's destination alpha, depth and all subsequent effects.
// One-shot coverage check. Rasterize eligible color-only meshes to a
// private RT sharing the game's depth. Alpha marks their footprint and
// survives overlay_opaque's RGB-only writes. Never bind it for presentation.
struct CoverageProbe {
    Microsoft::WRL::ComPtr<IDirect3DSurface9> target;
    Microsoft::WRL::ComPtr<IDirect3DPixelShader9> marker;
    unsigned draws{},seen{},matched{},pipeline{},attempts{};
    uint64_t vsID{},psID{};
    bool active{};
    void reset(bool enable) {
        target.Reset();
        marker.Reset();
        if (active) log_line("NI_COVERAGE: candidates=%u matched=%u eligible=%u attempted=%u drawn=%u vs=%016llx ps=%016llx",
            seen,matched,pipeline,attempts,draws,vsID,psID);
        draws=seen=matched=pipeline=attempts=0;
        vsID=psID=0;
        active=enable;
    }
    // Compare the original inputs directly on explicit probes. Looking up
    // the same cache key twice cannot detect an in-place buffer rewrite.
    void verify(IDirect3DDevice9* dev,const render_ipc::SceneDrawCmd& dc) {
        if (!dc.mesh_hash || dc.mesh_hash>g_captured_meshes) return;
        const auto& entry=g_arena.get()->meshes[dc.mesh_hash-1];
        Microsoft::WRL::ComPtr<IDirect3DVertexBuffer9> vb;
        Microsoft::WRL::ComPtr<IDirect3DIndexBuffer9> ib;
        Microsoft::WRL::ComPtr<IDirect3DVertexDeclaration9> layout;
        D3DVERTEXELEMENT9 elements[MAXD3DDECLLENGTH+1]{};
        UINT n=MAXD3DDECLLENGTH+1;
        D3DVERTEXBUFFER_DESC vd{};
        D3DINDEXBUFFER_DESC id{};
        UINT offset=0,stride=0;
        if (FAILED(dev->GetVertexDeclaration(&layout)) || !layout ||
            FAILED(layout->GetDeclaration(elements,&n)) || !n ||
            elements[0].Usage!=D3DDECLUSAGE_POSITION || elements[0].Type!=D3DDECLTYPE_FLOAT3 ||
            FAILED(dev->GetStreamSource(elements[0].Stream,&vb,&offset,&stride)) || !vb ||
            FAILED(vb->GetDesc(&vd)) || !stride || !entry.vb_stride ||
            FAILED(dev->GetIndices(&ib)) || !ib || FAILED(ib->GetDesc(&id))) return;
        const unsigned count=entry.vb_bytes/entry.vb_stride;
        if (!count || uint64_t(offset)+elements[0].Offset+uint64_t(count-1)*stride+12>vd.Size ||
            entry.ib_bytes!=id.Size) return;
        void* mem=nullptr;
        if (FAILED(vb->Lock(0,vd.Size,&mem,D3DLOCK_READONLY))) return;
        unsigned changed=0;
        auto* data=g_arena.get()->data;
        for (UINT i=0;i<count;i++)
            changed+=memcmp(static_cast<const unsigned char*>(mem)+offset+elements[0].Offset+i*stride,
                            data+entry.vb_data_offset+entry.pos_offset+i*entry.vb_stride,12)!=0;
        vb->Unlock();
        if (FAILED(ib->Lock(0,id.Size,&mem,D3DLOCK_READONLY))) return;
        const bool indices=memcmp(mem,data+entry.ib_data_offset,id.Size)!=0;
        ib->Unlock();
        float vs[16]{};
        bool projection=FAILED(dev->GetVertexShaderConstantF(0,vs,4));
        for (unsigned i=0;i<16;i++) projection|=vs[(i%4)*4+i/4]!=dc.object_clip[i];
        log_line("NI_FOOTPRINT: draw=%u mesh=%u pos=%u/%u indices=%u projection=%u",
                 g_frame_draws,entry.mesh_id,changed,count,unsigned(indices),unsigned(projection));
    }
    void mark(IDirect3DDevice9* dev, const ShaderInfo& shader,const render_ipc::SceneDrawCmd& dc, INT base,
              UINT first, UINT vertices, UINT index, UINT triangles) {
        auto* original=shader.owner;
        Microsoft::WRL::ComPtr<IDirect3DSurface9> rt,extra;
        D3DVIEWPORT9 viewport{};
        if (!original || FAILED(dev->GetRenderTarget(0,&rt)) || !rt ||
            reinterpret_cast<uintptr_t>(rt.Get())!=scene_target ||
            (SUCCEEDED(dev->GetRenderTarget(1,&extra)) && extra) ||
            FAILED(dev->GetViewport(&viewport))) return;
        ++seen;
        Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vs;
        if (FAILED(dev->GetVertexShader(&vs)) || !vs) return;
        psID=shader.pixelId;
        vsID=scene::vertex_program(dev,vs.Get());
        if (!scene::staticVertexFor(psID) || vsID!=scene::staticVertexFor(psID)) return;
        ++matched;
        for (auto key:{D3DRS_ZWRITEENABLE,D3DRS_ALPHATESTENABLE,D3DRS_ALPHABLENDENABLE,D3DRS_STENCILENABLE}) {
            DWORD value=1;
            if (FAILED(dev->GetRenderState(key,&value)) || value) {
                if (matched==1) log_line("NI_COVERAGE: skipped state=%u value=%u",unsigned(key),value);
                return;
            }
        }
        ++pipeline;
        verify(dev,dc);
        if (!target) {
            D3DSURFACE_DESC d{};
            Microsoft::WRL::ComPtr<ID3DBlob> code;
            constexpr char src[]="float4 main():COLOR0{return float4(1,0,1,1);}";
            if (FAILED(rt->GetDesc(&d)) || d.MultiSampleType!=D3DMULTISAMPLE_NONE ||
                FAILED(D3DCompile(src,sizeof(src)-1,nullptr,nullptr,nullptr,"main","ps_3_0",0,0,&code,nullptr)) ||
                FAILED(dev->CreatePixelShader(static_cast<DWORD*>(code->GetBufferPointer()),&marker)) ||
                FAILED(dev->CreateRenderTarget(d.Width,d.Height,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&target,nullptr)) ||
                FAILED(dev->ColorFill(target.Get(),nullptr,0))) {
                reset(false);
                return;
            }
        }
        if (FAILED(dev->SetRenderTarget(0,target.Get()))) return;
        ++attempts;
        if (SUCCEEDED(dev->SetViewport(&viewport)) && SUCCEEDED(dev->SetPixelShader(marker.Get())) &&
            SUCCEEDED(g_hook_dip.original<DrawIndexedPrimitive_t>()(dev,D3DPT_TRIANGLELIST,base,first,vertices,index,triangles))) ++draws;
        dev->SetPixelShader(original);
        dev->SetRenderTarget(0,rt.Get());
        dev->SetViewport(&viewport);
    }
    void finish(IDirect3DDevice9* dev,IDirect3DSurface9* rt,IDirect3DTexture9* color,IDirect3DTexture9* depth,uint64_t frame) {
        D3DSURFACE_DESC d{};
        D3DVIEWPORT9 viewport{};
        if (!draws || !target || FAILED(target->GetDesc(&d)) || FAILED(dev->GetViewport(&viewport)) ||
            FAILED(dev->SetRenderTarget(0,target.Get()))) return;
        const bool ok=overlay_opaque(dev,color,depth,d.Width,d.Height,true);
        dev->SetRenderTarget(0,rt);
        dev->SetViewport(&viewport);
        if (ok) {
            compare_frame(dev,target.Get(),d,false,frame,true,"em2dx-footprint.bmp");
            log_line("NI_COVERAGE: frame=%llu marked=%u owned=%u StaticEnv_DL",frame,draws,staticColor.owned);
        }
    }
} coverage;

static bool async_actor_allowed() {
    return !coverage.active && !curveProbe.active() && !published && !coop::splitPass && worldGrounding;
}

// This driver's managed textures only support BGRA, while the staging
// surface is RGBA. Work in four-pixel blocks and honor arbitrary row pitch.
void upload_row(uint32_t* dst,const uint32_t* src,UINT width,bool direct) {
    if (direct) { memcpy(dst,src,width*4); return; }
    const __m128i rb=_mm_set1_epi32(0x00ff00ff);
    UINT x=0;
    for (; x+4<=width; x+=4) {
        auto pixels=_mm_loadu_si128(reinterpret_cast<const __m128i*>(src+x));
        auto pair=_mm_and_si128(pixels,rb);
        auto swapped=_mm_or_si128(_mm_slli_epi32(pair,16),_mm_srli_epi32(pair,16));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst+x),_mm_or_si128(swapped,_mm_andnot_si128(rb,pixels)));
    }
    for (;x<width;++x) {
        uint32_t c=src[x];
        dst[x]=(c&0xff00ff00u)|((c&255)<<16)|((c>>16)&255);
    }
}

#include "gpu_handoff.inl"
GpuHandoffSlot handoffs[2];
GpuHandoff* waitingForScene{};
bool failedSceneReply{};
void finishSceneReply() {
    auto* gpu=waitingForScene;
    if(!gpu) return;
    waitingForScene=nullptr;
    Sample measure{timings.response};
    if(!(returned=gpu->join()) || gpu->disabled) {
        // The overlay can already be in the translation queue. A failed
        // producer releases the queue fence to prevent a hang, but the
        // destination may still contain the previous view. Withhold that
        // presentation even when the native renderer drew all the scenery.
        failedSceneReply=true;
        drew_opaque=false;
        staticColor.ready=0;
        log_line("NI_MISS: asynchronous producer failed");
    }
}

// D3D9 Reset requires all DEFAULT pool references to be released first.
// Ignore unrelated devices that happen to share the runtime entry point.
statue::Renderer statueTV;
// Keep the game's own loading card through the interior stream. The
// engine dismisses it as soon as the outdoor part of North is ready.
struct ArcadeCard {
    IDirect3DDevice9* owner{};
    Microsoft::WRL::ComPtr<IDirect3DSurface9> card;
    uint64_t request{};
    void reset() {card.Reset();owner=nullptr;request=0;}
    void present(IDirect3DDevice9* dev,uint64_t until,bool joining=false) {
        if(!until || GetTickCount64()>=until) {
            if(request) reset();
            return;
        }
        if(request!=until) {reset();request=until;}
        if(owner && owner!=dev) return;
        // The stock loading movie draws two quads with no world geometry.
        bool loading=g_frame_draws==2 && g_frame_tris==4 && !g_recorded_draws;
        if(!loading && !card) return;
        Microsoft::WRL::ComPtr<IDirect3DSurface9> back;
        if(FAILED(dev->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back))) return;
        if(loading) {
            if(!card) {
                D3DSURFACE_DESC d{};
                if(FAILED(back->GetDesc(&d)) ||
                   FAILED(dev->CreateRenderTarget(d.Width,d.Height,d.Format,d.MultiSampleType,
                       d.MultiSampleQuality,FALSE,&card,nullptr))) return;
                owner=dev;
                if(joining) log_line("ONLINE: retaining native loading card %ux%u",d.Width,d.Height);
            }
            if(FAILED(dev->StretchRect(back.Get(),nullptr,card.Get(),nullptr,D3DTEXF_NONE))) reset();
        } else if(FAILED(dev->StretchRect(card.Get(),nullptr,back.Get(),nullptr,D3DTEXF_NONE))) reset();
    }
} arcadeCard,guestCard;
scene::native_pso::Pipelines nativePipelines;
scene::DecalStream decals;
void beforeDeviceReset(IDirect3DDevice9* dev) {
    decals.reset(dev);
    finishSceneReply();
    warmup.reset(dev);
    if (arcadeCard.owner==dev) arcadeCard.reset();
    if (guestCard.owner==dev) guestCard.reset();
    if (statueTV.owner==dev) statueTV.reset();
    coop::beforeDeviceReset(dev);
    bool ours=opaqueBoundary.device==dev;
    for (auto& slot:handoffs) {
        if (slot.owner!=dev) continue;
        ours=true;
        slot.retire();
    }
    if (!ours) return;
    failedSceneReply=false;
    opaqueBoundary={};
    staticColor={};
    scene_target=0;
    coverage.reset(false);
    traceCarpetTexture.Reset();
    traceCarpetDepth.Reset();
    depthBinding={};
    drew_opaque=false;
    g_recorded_draws=0;
}

void composite(IDirect3DDevice9* dev,IDirect3DSurface9* source) {
    auto* channel=g_shm.channel();
    if (!g_shm.live() || final_pair==PairStage::Retail) return;
    D3DSURFACE_DESC desc{};
    if (FAILED(source->GetDesc(&desc)) || uint64_t(desc.Width)*desc.Height>channel->max_pixels) return;
    if (pass_trace) {
        DWORD coords=0,wrap=0,fill=0,mask=0,transform=0;
        dev->GetTextureStageState(0,D3DTSS_TEXCOORDINDEX,&coords);
        dev->GetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,&transform);
        dev->GetRenderState(D3DRS_WRAP0,&wrap);
        dev->GetRenderState(D3DRS_FILLMODE,&fill);
        dev->GetRenderState(D3DRS_MULTISAMPLEMASK,&mask);
        fprintf(pass_trace,"overlay draw=%u coords=%u transform=%u wrap=%x fill=%u mask=%08x\n",
                g_frame_draws,coords,transform,wrap,fill,mask);
    }
    const UINT width=desc.Width,height=desc.Height;
    static Microsoft::WRL::ComPtr<IDirect3DTexture9> upload,depth;
    static UINT cachedWidth=0,cachedHeight=0;
    static bool direct=false;
    // A successful GPU handoff never touches the managed full-screen pair.
    auto ensureUpload=[&]() {
        static IDirect3DDevice9* uploadOwner=nullptr;
        if (uploadOwner==dev && upload && depth && cachedWidth==width && cachedHeight==height) return true;
        uploadOwner=dev;
        upload.Reset();
        depth.Reset();
        HRESULT result=dev->CreateTexture(width,height,1,0,D3DFMT_A8B8G8R8,D3DPOOL_MANAGED,upload.GetAddressOf(),nullptr);
        direct=SUCCEEDED(result);
        if (!direct) result=dev->CreateTexture(width,height,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,upload.ReleaseAndGetAddressOf(),nullptr);
        if (SUCCEEDED(result)) result=dev->CreateTexture(width,height,1,0,D3DFMT_R32F,D3DPOOL_MANAGED,depth.GetAddressOf(),nullptr);
        if (FAILED(result)) {
            upload.Reset();
            depth.Reset();
            static bool warned=false;
            if (!warned) log_line("NI_COMPOSITE: upload failed %08x",result);
            warned=true;
            return false;
        }
        cachedWidth=width;
        cachedHeight=height;
        log_line("NI_COMPOSITE: %ux%u source_fmt=%u upload=%p",width,height,desc.Format,upload.Get());
        return true;
    };
    uint64_t frame=g_stats.frame_index+1;
    bool bound=false;
    // No extra frame of latency. Publish a single request and present its
    // exact reply. Only the resources behind it rotate. Each set owns its
    // command allocator, copy fence, producer fence, color and depth.
    static unsigned next=0;
    auto& slots=handoffs;
    const bool secondDisabled=slots[1].gpu->disabled && slots[1].matches(dev,width,height);
    handoffSlot=dualHandoff && !secondDisabled ? next : 0;
    next=handoffSlot^1u;
    auto& previous=*slots[handoffSlot].gpu;
    if (warmup.pending() && !previous.disabled)
        warmup.beforeWait(dev,previous.fence.Get(),previous.submitted);
    UINT serial;
    {
        Sample wait{timings.prepareFence};
        serial=slots[handoffSlot].prepare(dev,width,height,handoffSlot);
        if (!serial && handoffSlot) {
            handoffSlot=0;
            serial=slots[0].prepare(dev,width,height);
        }
    }
    auto& gpu=*slots[handoffSlot].gpu;
    InterlockedExchange(&channel->ink_depth_request,0);
    InterlockedExchange(&channel->gpu_serial,LONG(serial));
    // The helper owns the frame after publication. Copy the current eye
    // before handing it off and draw into that eye's depth buffer.
    render_ipc::SceneView tvView{};
    if (statue::visible && writing && g_recorded_draws &&
        art::currentTag.load()==art::locationTag("meanstreet_north"))
        tvView=writing->draws[0].camera;
    if ((published=publish(dev,frame,width,height,true))) {
        ResetEvent(g_shm.ready());
        SetEvent(g_shm.requested());
        bool received=false,waited=false;
        auto awaitProducer=[&]() {
            Sample wait{timings.response};
            waited=true;
            received=g_shm.await_frame(request_seq,serial && !gpu.submitted)==render_ipc::ShmTransport::Reply::Ready;
            return received && serial && UINT(channel->gpu_reply)==request_seq;
        };
        if (serial) {
            const auto before=ticks(),previousWait=timings.response;
            gpu.producer=&g_shm;
            if (!gpu.consume(request_seq,awaitProducer,worldGrounding && !coverage.active &&
                             !coop::splitPass && !pass_trace && !glassCapture && final_pair==PairStage::Idle)) gpu.disabled=true;
            if(gpu.pending) {
                waitingForScene=&gpu;
                waited=received=true;
            }
            const auto transfer=ticks()-before-(timings.response-previousWait);
            timings.upload+=transfer;
            timings.transfer+=transfer;
        }
        // A failed allocator reset can exit before the wait. Always retire the
        // submission, even if the GPU exchange failed or was unavailable.
        if (!waited) awaitProducer();
        if (received) {
            returned=!gpu.pending;
            const bool inkDepth=gpu.pending || UINT(channel->ink_depth_request)==request_seq;
            compare_frame(dev,source,desc,true,frame);
            Sample measure{timings.upload};
            D3DLOCKED_RECT dst{};
            if (serial && (gpu.pending || UINT(channel->gpu_reply)==request_seq)) {
                const bool probe=coverage.active && coverage.draws && !gpu.disabled;
                if (probe) compare_frame(dev,source,desc,true,frame,true,"em2dx-footprint-before.bmp");
                if (!gpu.disabled) bound=overlay_opaque(dev,gpu.textures[0].Get(),gpu.textures[1].Get(),width,height,true,inkDepth);
                if (bound && probe) {
                    compare_frame(dev,source,desc,false,frame,true,"em2dx-footprint-after.bmp");
                    coverage.finish(dev,source,gpu.textures[0].Get(),gpu.textures[1].Get(),frame);
                }
                if (bound && glassCapture)
                    compare_frame(dev,source,desc,false,frame,true,"em2dx-glass-composite.bmp");
                if (bound) compare_frame(dev,source,desc,false,frame);
            } else if (ensureUpload() && SUCCEEDED(upload->LockRect(0,&dst,nullptr,0))) {
                for (UINT y=0;y<height;++y) {
                    auto* row=reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(dst.pBits)+y*dst.Pitch);
                    upload_row(row,channel->rgba+y*width,width,direct);
                }
                upload->UnlockRect(0);
                if (SUCCEEDED(depth->LockRect(0,&dst,nullptr,0))) {
                    for (UINT y=0;y<height;++y)
                        memcpy(static_cast<uint8_t*>(dst.pBits)+y*dst.Pitch,channel->depth+y*width,width*4);
                    depth->UnlockRect(0);
                    bound=overlay_opaque(dev,upload.Get(),depth.Get(),width,height,false,inkDepth);
                }
                if(bound) compare_frame(dev,source,desc,false,frame);
            }
        }
        if (!(frame%120)) log_line("NI_COMPOSITE: frame=%llu bound=%d",frame,bound);
    }
    if (bound) {
        if (tvView.flags) {
            static bool reported=false;
            if (statueTV.draw(dev,tvView,width,height,statue::hint.load())) {
                statue::drawnAt=GetTickCount64();
                reported=false;
            } else if (!reported) {
                log_line("NGP_TV: draw failed, renderer ready=%d",int(statueTV.ready));
                reported=true;
            }
        }
        staticColor.ready=reinterpret_cast<uintptr_t>(source);
        drew_opaque=true;
        ++timings.binds;
    }
}

// Keep the game's rasterization, stencil, Z test and exact blend ordering.
// D3D12 supplies the projected mask and edge shading. D3D9 just fetches that
// result at the current fragment, with the original mesh still bound.
// Soft-particle draws own a separate snapshot slot, so its atlas storage
// can transport linear float samples without touching the opaque list.
template<bool Paint>
static bool layer_snapshot(IDirect3DDevice9* dev,IDirect3DTexture9* tex,render_ipc::SharedSlot& slot) {
    using Microsoft::WRL::ComPtr;
    D3DSURFACE_DESC desc{};
    ComPtr<IDirect3DSurface9> src;
    if (FAILED(tex->GetSurfaceLevel(0,&src)) || FAILED(src->GetDesc(&desc)) ||
        !render_ipc::screen_fits(desc.Width,desc.Height)) return false;
    if constexpr (Paint) {
        if (desc.Format!=D3DFMT_A8R8G8B8 && desc.Format!=D3DFMT_X8R8G8B8) return false;
    }
    static ComPtr<IDirect3DSurface9> sys;
    static D3DSURFACE_DESC prev{};
    if (!sys || prev.Width!=desc.Width || prev.Height!=desc.Height || prev.Format!=desc.Format) {
        sys.Reset();
        prev=desc;
        auto fmt=desc.Format;
        if (fmt!=D3DFMT_R32F && fmt!=D3DFMT_R16F && fmt!=D3DFMT_G16R16F &&
            fmt!=D3DFMT_A8R8G8B8 && fmt!=D3DFMT_X8R8G8B8) return false;
        if (FAILED(dev->CreateOffscreenPlainSurface(desc.Width,desc.Height,fmt,D3DPOOL_SYSTEMMEM,&sys,nullptr))) return false;
        log_line(Paint?"NI_PAINT_SCREEN: %ux%u format=%u":"NI_PARTICLE_DEPTH: %ux%u format=%u",desc.Width,desc.Height,fmt);
    }
    D3DLOCKED_RECT rect{};
    if (FAILED(dev->GetRenderTargetData(src.Get(),sys.Get())) ||
        FAILED(sys->LockRect(&rect,nullptr,D3DLOCK_READONLY))) return false;
    for (UINT y=0;y<desc.Height;++y) {
        auto* row=static_cast<const uint8_t*>(rect.pBits)+y*rect.Pitch;
        auto* dst=slot.shadow+y*desc.Width;
        if (Paint || desc.Format==D3DFMT_R32F) memcpy(dst,row,desc.Width*4);
        else for (UINT x=0;x<desc.Width;++x) {
            const float z=desc.Format==D3DFMT_R16F || desc.Format==D3DFMT_G16R16F?
                half_to_float(reinterpret_cast<const uint16_t*>(row)[x*(desc.Format==D3DFMT_R16F?1:2)]):
                row[x*4+2]/255.f;
            memcpy(dst+x,&z,4);
        }
    }
    sys->UnlockRect();
    slot.header.shadow_width=desc.Width;
    slot.header.shadow_height=desc.Height;
    return true;
}

// The same projected edge appears in the stencil, the color cutout,
// the animated rim and the distortion map. Preserve each draw's own sampler.
bool transition_layer(IDirect3DDevice9* dev,const render_ipc::SceneDrawCmd& scene,
                      uint32_t program,INT base,UINT min,UINT count,UINT first,UINT prim) {
    if (!g_shm.live() || final_pair==PairStage::Retail || !scene.camera.flags) return false;
    IDirect3DSurface9* rt=nullptr;
    if (FAILED(dev->GetRenderTarget(0,&rt)) || !rt) return false;
    const auto target=reinterpret_cast<uintptr_t>(rt);
    D3DSURFACE_DESC d{};
    const auto hr=rt->GetDesc(&d);
    rt->Release();
    auto* channel=g_shm.channel();
    if (FAILED(hr) || !d.Width || !d.Height || uint64_t(d.Width)*d.Height>channel->max_pixels) return false;
    const bool sketch=program==render_ipc::kSketch;
    auto cmd=scene;
    const bool glow=(program&render_ipc::kGlow)!=0;
    const bool alpha=render_ipc::alpha_surface(program);
    const unsigned maskMode=program>>29;
    const bool scroll=render_ipc::scroll_surface(program);
    const unsigned scrollMode=program>>27;
    int depthLayout=-1;
    const bool alphaDepth=render_ipc::depth_layer(program);
    const bool projected=alpha && maskMode!=2 && maskMode!=5;
    if (alpha) {
        int bank;
        if (!scene::vertex_metadata<scene::alpha_vertex>(dev,bank)) return false;
        if (projected ? !(bank==0 ? (maskMode<=3 || maskMode==6) : bank==13 && (maskMode==1 || maskMode==4))
                      : (maskMode==2 ? bank!=-2 : bank<=0 || bank==13)) return false;
        auto& rows=cmd.surface.harmonics;
        memset(rows,0,sizeof(rows));
        memset(cmd.ear_rows,0,sizeof(cmd.ear_rows));
        if (projected && FAILED(dev->GetPixelShaderConstantF(0,rows[0],maskMode==0?6:maskMode==1?7:8))) return false;
        if (bank>0) {
            program|=render_ipc::kWave;
            float phases[6][4], params[19][4];
            if (FAILED(dev->GetVertexShaderConstantF(0,phases[0],6)) ||
                FAILED(dev->GetVertexShaderConstantF(bank,params[0],19))) return false;
            render_ipc::pack_waves(cmd,phases,params);
        }
    }
    const bool screen=program==render_ipc::kPaintScreen;
    const unsigned slots=scroll?render_ipc::scroll_textures(scrollMode):screen?2u:projected?2u:glow?render_ipc::glow_textures(program):render_ipc::particle_textures(program);
    const auto mode=render_ipc::particle_mode(program);
    const bool palette=(program&render_ipc::kSpritePalette)!=0;
    const unsigned depthStage=mode==render_ipc::ParticleMode::Color && !palette?1:0;
    if (glow) {
        int vertex;
        if (!scene::vertex_metadata<scene::glow_vertex_id>(dev,vertex)) return false;
        // Each bit selects one of the verified vertex layouts for this PS.
        constexpr unsigned layouts[]={1,2,1,1,5,8,1,2,2,16,32,8,16,64,128,8};
        const unsigned variant=program>>19;
        if (variant>=16 || vertex<0 || !(layouts[variant]&(1u<<vertex))) return false;
        auto& rows=cmd.surface.harmonics;
        // Exclude unrelated scene lighting from the layer cache key.
        memset(rows,0,sizeof(rows));
        // Register counts include scroll offsets computed by the preshader.
        constexpr unsigned constants[]={3,1,1,1,2,1,2,2,1,1,2,1,3,6,1,0};
        if (constants[variant] && FAILED(dev->GetPixelShaderConstantF(0,rows[0],constants[variant]))) return false;
        for (unsigned i=0;i<4;++i) rows[6][i]=1.f;
        if ((vertex==2 || vertex==7) &&
            FAILED(dev->GetVertexShaderConstantF(4,rows[6],vertex==7?3:1))) return false;
    }
    const bool sprite=(program&render_ipc::kParticle)!=0;
    const bool soft=(program&render_ipc::kSoft)!=0;
    Microsoft::WRL::ComPtr<IDirect3DTexture9> depthMap;
    if (screen) {
        Microsoft::WRL::ComPtr<IDirect3DBaseTexture9> source;
        bool valid;
        if (!scene::vertex_metadata<scene::paint_screen_vertex>(dev,valid) || !valid ||
            FAILED(dev->GetTexture(0,&source)) || !source || FAILED(source.As(&depthMap))) return false;
        D3DVIEWPORT9 viewport{};
        if (FAILED(dev->GetViewport(&viewport))) return false;
        auto& port=cmd.camera.viewport;
        port[0]=float(viewport.X)/d.Width; port[1]=float(viewport.Y)/d.Height;
        port[2]=float(viewport.Width)/d.Width; port[3]=float(viewport.Height)/d.Height;
        auto& rows=cmd.surface.harmonics;
        float offsets[2][4];
        if (FAILED(dev->GetVertexShaderConstantF(0,rows[0],1)) ||
            FAILED(dev->GetPixelShaderConstantF(0,offsets[0],2))) return false;
        rows[0][2]=offsets[0][0]; rows[0][3]=offsets[1][0];
        for (UINT stage=0;stage<3;++stage) {
            DWORD filter=0,u=0,v=0;
            if (FAILED(dev->GetSamplerState(stage,D3DSAMP_MINFILTER,&filter)) ||
                FAILED(dev->GetSamplerState(stage,D3DSAMP_ADDRESSU,&u)) ||
                FAILED(dev->GetSamplerState(stage,D3DSAMP_ADDRESSV,&v)) ||
                u!=v || (u!=D3DTADDRESS_CLAMP && u!=D3DTADDRESS_WRAP)) return false;
            rows[stage+1][0]=filter==D3DTEXF_POINT?1.f:0.f;
            rows[stage+1][1]=u==D3DTADDRESS_CLAMP?1.f:0.f;
        }
    }
    if (scroll) {
        Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vs;
        if (FAILED(dev->GetVertexShader(&vs)) || !vs) return false;
        const auto id=scene::vertex_program(dev,vs.Get());
        if (!scene::scroll_vertex_id(id,scrollMode)) return false;
        auto& rows=cmd.surface.harmonics;
        memset(rows,0,sizeof(rows));
        memset(cmd.ear_rows,0,sizeof(cmd.ear_rows));
        if (scrollMode==19) {
            depthLayout=scene::depth_layout_id(id);
            rows[8][0]=float(depthLayout);
            // Read only ear transforms or oscillation controls. Projection
            // remains the camera and world transform from Gamebryo.
            if (depthLayout==1 && FAILED(dev->GetVertexShaderConstantF(0,cmd.ear_rows[0],6))) return false;
            if (depthLayout>=2 && FAILED(dev->GetVertexShaderConstantF(4,rows[0],4))) return false;
        }
        constexpr unsigned constants[]={1,2,6,5,3,4,3,6,4,5,1,4,2,3,0,0,0,3,1,0,9,8};
        if (scrollMode==20) {
            if (FAILED(dev->GetVertexShaderConstantF(4,cmd.ear_rows[0],2)) ||
                FAILED(dev->GetVertexShaderConstantF(6,cmd.surface.emissive,1)) ||
                FAILED(dev->GetPixelShaderConstantF(9,cmd.surface.diffuse,1)) ||
                FAILED(dev->GetPixelShaderConstantF(10,cmd.surface.ambient,1))) return false;
        }
        if (constants[scrollMode] && FAILED(dev->GetPixelShaderConstantF(0,rows[0],constants[scrollMode]))) return false;
        if ((scrollMode>=1 && scrollMode<=13) || scrollMode==17) {
            float controls[4][4];
            if (FAILED(dev->GetVertexShaderConstantF((scrollMode==6 || scrollMode==17)?10:4,controls[0],4))) return false;
            memcpy(rows[6],controls[0],16);
            for (int i=0;i<3;++i) rows[7][i]=controls[i+1][0];
        }
        if (scrollMode==17 && FAILED(dev->GetVertexShaderConstantF(4,cmd.ear_rows[0],6))) return false;
        if (scrollMode==18 && FAILED(dev->GetVertexShaderConstantF(4,rows[1],3))) return false;
        if ((scrollMode==6 || scrollMode==14 || scrollMode==16 || scrollMode==21) &&
            FAILED(dev->GetVertexShaderConstantF(4,cmd.ear_rows[0],scrollMode==16?1:2))) return false;
        for (UINT i=0;i<slots;++i) {
            DWORD u=0,v=0,filter=0;
            if (FAILED(dev->GetSamplerState(i,D3DSAMP_MINFILTER,&filter)) ||
                FAILED(dev->GetSamplerState(i,D3DSAMP_ADDRESSU,&u)) ||
                FAILED(dev->GetSamplerState(i,D3DSAMP_ADDRESSV,&v)) ||
                u!=v || (u!=D3DTADDRESS_CLAMP && u!=D3DTADDRESS_WRAP)) return false;
            auto* state=scrollMode==17?rows[3+i]:cmd.ear_rows[i+2];
            state[0]=float(filter==D3DTEXF_POINT);
            state[1]=float(u==D3DTADDRESS_CLAMP);
        }
    }
    if (render_ipc::masked_particle(program)) {
        using scene::MaskUV;
        scene::MaskLayout layout;
        if (!scene::vertex_metadata<scene::mask_layout>(dev,layout)) return false;
        const unsigned variant=render_ipc::mask_mode(program);
        constexpr unsigned counts[]={1,1,3,1,1,3,1,3,2,1,1,0,2,2,0,1,1,2,4,2,2,2,4,7,1,3,5,2,4,0,0,1,1,2};
        if (variant>=std::size(counts) || !(layout.modes&(1ull<<variant))) return false;
        auto& rows=cmd.surface.harmonics;
        memset(rows,0,sizeof(rows));
        // Three transformed coordinate pairs use the material slots for
        // the third UV matrix. Keep those PS constants in sh[2..3].
        if (variant>=16 && variant!=27 && counts[variant]) {
            float ps[7][4]{};
            if (FAILED(dev->GetPixelShaderConstantF(0,ps[0],counts[variant]))) return false;
            scene::pack_mask_constants(cmd.surface,ps);
            if (variant==18 || variant==19) {
                float phase[3][4]{};
                if (FAILED(dev->GetVertexShaderConstantF(layout.uv+4,phase[0],variant==18?3:2))) return false;
                for (int j=0;j<3;++j) rows[4][j]=phase[j][0];
            }
        } else if (counts[variant] && FAILED(dev->GetPixelShaderConstantF(0,rows[2],counts[variant]))) return false;
        float data[6][4]{};
        if (layout.mapping==MaskUV::Beam || layout.mapping==MaskUV::Caustics) {
            if (FAILED(dev->GetVertexShaderConstantF(layout.uv,data[0],6))) return false;
        } else if (layout.mapping==MaskUV::ScaleOffset) {
            if (FAILED(dev->GetVertexShaderConstantF(layout.uv,data[0],2)) ||
                FAILED(dev->GetVertexShaderConstantF(layout.controls>=0?12:6,data[2],2))) return false;
        } else if (layout.uv>=0 && FAILED(dev->GetVertexShaderConstantF(layout.uv,data[0],
                  layout.mapping==MaskUV::CenterScale?1:layout.mapping==MaskUV::Dual || layout.mapping==MaskUV::Reversed?4:2))) return false;
        scene::pack_mask_uv(cmd.surface,layout.mapping,data);
        rows[6][2]=float(layout.fade);
        for (UINT i=0;i<slots;++i) {
            DWORD u=0,v=0,filter=0;
            if (FAILED(dev->GetSamplerState(i,D3DSAMP_MINFILTER,&filter)) ||
                FAILED(dev->GetSamplerState(i,D3DSAMP_ADDRESSU,&u)) ||
                FAILED(dev->GetSamplerState(i,D3DSAMP_ADDRESSV,&v)) ||
                u!=v || (u!=D3DTADDRESS_CLAMP && u!=D3DTADDRESS_WRAP)) return false;
            auto* state=i==2?cmd.surface.specular:rows[5]+2*i;
            state[0]=float(filter==D3DTEXF_POINT);
            state[1]=float(u==D3DTADDRESS_CLAMP);
        }
        if (layout.eye>=0) {
            if (FAILED(dev->GetVertexShaderConstantF(layout.eye,rows[4],1))) return false;
            program|=render_ipc::kHoseBillboard|render_ipc::kRibbon;
        } else if (layout.controls>=0) {
            float controls[2][4];
            if (FAILED(dev->GetVertexShaderConstantF(0,cmd.ear_rows[0],6)) ||
                FAILED(dev->GetVertexShaderConstantF(layout.controls,controls[0],2))) return false;
            rows[6][0]=controls[0][0]; rows[6][1]=controls[1][0];
            program|=render_ipc::kHoseBillboard;
        }
    } else if (sprite) {
        scene::ParticleLayout layout;
        if (!scene::vertex_metadata<scene::particle_layout>(dev,layout)) return false;
        using Mode=render_ipc::ParticleMode;
        if (layout.uv==-1 || layout.accumulate!=(mode==Mode::Accumulate) || layout.palette!=palette || soft!=(layout.z>=0) ||
            (layout.tint>=0)!=(mode==Mode::Single)) return false;
        auto& rows=cmd.surface.harmonics;
        memset(rows,0,sizeof(rows));
        rows[0][0]=rows[1][1]=1.f;
        const bool fire=mode==Mode::FierySmoke;
        if (palette) {
            float scale[4];
            if (FAILED(dev->GetVertexShaderConstantF(layout.uv,scale,1))) return false;
            rows[0][0]=scale[0]; rows[1][1]=scale[1];
        } else if (layout.uv>=0 && FAILED(dev->GetVertexShaderConstantF(layout.uv,rows[0],2))) return false;
        if (fire) {
            // Secondary UV rows and the smoke color delta are independent
            // of the soft-depth projection rows.
            if (layout.uv<0 || FAILED(dev->GetVertexShaderConstantF(layout.uv+2,cmd.surface.diffuse,1)) ||
                FAILED(dev->GetVertexShaderConstantF(layout.uv+3,cmd.surface.ambient,1)) ||
                FAILED(dev->GetPixelShaderConstantF(soft?8:0,rows[2],1)) ||
                FAILED(dev->GetPixelShaderConstantF(soft?9:1,rows[8],1)) ||
                FAILED(dev->GetPixelShaderConstantF(soft?4:2,cmd.surface.emissive,1))) return false;
        }
        if (layout.tint>=0 && FAILED(dev->GetVertexShaderConstantF(layout.tint,rows[2],1))) return false;
        if (mode==Mode::DualUV) {
            if (layout.uv<0 || FAILED(dev->GetVertexShaderConstantF(layout.uv+2,rows[7],2))) return false;
            rows[6][3]=layout.xyzOnly?1.f:0.f;
        }
        const bool gradient=mode==Mode::TwoColor || mode==Mode::TwoColorAdd;
        if (gradient && !soft) {
            const bool add=mode==Mode::TwoColorAdd;
            if ((add && FAILED(dev->GetPixelShaderConstantF(0,rows[0],2))) ||
                FAILED(dev->GetPixelShaderConstantF(add?2:0,rows[2],1)) ||
                FAILED(dev->GetPixelShaderConstantF(add?3:1,rows[8],1))) return false;
        }
        if (mode!=Mode::Single) {
            const unsigned constants=(gradient || fire)?0:(mode==Mode::Color || mode==Mode::Depth)?0:
                (mode==Mode::Smooth || mode==Mode::Accumulate || render_ipc::dual_mask(program)?2:1);
            if (constants && FAILED(dev->GetPixelShaderConstantF(soft?7:0,rows[2],constants))) return false;
            for (unsigned i=0;i<slots;++i) {
                DWORD u=0,v=0;
                const UINT stage=render_ipc::particle_stage(program,i);
                if (FAILED(dev->GetSamplerState(stage,D3DSAMP_ADDRESSU,&u)) ||
                    FAILED(dev->GetSamplerState(stage,D3DSAMP_ADDRESSV,&v))) return false;
                if (i==0 && u==D3DTADDRESS_CLAMP && v==D3DTADDRESS_CLAMP) program|=render_ipc::kClampParticle;
                if (i==1) {
                    float& clamp=(fire || palette)?rows[6][3]:rows[5][3];
                    clamp=u==D3DTADDRESS_CLAMP && v==D3DTADDRESS_CLAMP?1.f:0.f;
                }
            }
        }
        if (program&render_ipc::kTube) {
            float params[5][4];
            if (mode!=Mode::DualUV || layout.xyzOnly ||
                FAILED(dev->GetPixelShaderConstantF(2,params[0],5))) return false;
            auto& ramp=cmd.surface.diffuse;
            ramp[0]=params[0][0]; ramp[1]=params[1][0]; ramp[2]=params[2][0];
            ramp[3]=params[3][3]*params[4][3];
        }
        if (layout.controls>=0) {
            float controls[2][4];
            if (FAILED(dev->GetVertexShaderConstantF(0,cmd.ear_rows[0],6)) ||
                FAILED(dev->GetVertexShaderConstantF(layout.controls,controls[0],2))) return false;
            rows[6][0]=controls[0][0]; rows[6][1]=controls[1][0];
            program|=render_ipc::kHoseBillboard;
        } else if (layout.eye>=0) {
            if (FAILED(dev->GetVertexShaderConstantF(layout.eye,rows[8],1))) return false;
            program|=render_ipc::kHoseBillboard|render_ipc::kRibbon;
        }
        if (soft) {
            float projection[9][4];
            const bool add=mode==Mode::TwoColorAdd;
            Microsoft::WRL::ComPtr<IDirect3DBaseTexture9> baseMap;
            if (FAILED(dev->GetTexture(depthStage,&baseMap)) || !baseMap || FAILED(baseMap.As(&depthMap)) ||
                !(cmd.surface.depth_source=resource_id(depthMap.Get())) ||
                FAILED(dev->GetVertexShaderConstantF(layout.z,rows[7],1)) ||
                FAILED(dev->GetPixelShaderConstantF(2,projection[0],add?9:(gradient || fire)?7:5))) return false;
            DWORD filter=0;
            if (FAILED(dev->GetSamplerState(depthStage,D3DSAMP_MINFILTER,&filter))) return false;
            rows[6][2]=filter==D3DTEXF_POINT?1.f:0.f;
            memcpy(rows[3],projection,32);
            // The two-color preshader inserts a color delta ahead of the viewport.
            const unsigned scale=(gradient || fire)?3:2;
            rows[5][0]=projection[scale][0]; rows[5][1]=projection[add?7:scale+2][2];
            memcpy(rows[5]+2,projection[scale+1],8);
            if (gradient) {
                memcpy(rows[8],projection[2],16);
                memcpy(rows[2],projection[add?8:6],16);
                if (add) memcpy(rows[0],projection[5],32);
            }
        }
    }
    if (program&render_ipc::kHose) {
        unsigned layout;
        if (!scene::vertex_metadata<scene::hose_vertex>(dev,layout)) return false;
        if ((layout&~render_ipc::kHoseBillboard)!=program) return false;
        program=layout;
    }
    cmd.mesh_hash=capture_mesh_if_new(dev,program,depthLayout);
    cmd.material_hash=(sketch || !slots)?0:capture_tex_if_new(dev,screen?1:render_ipc::particle_stage(program,0));
    for (unsigned i=1;i<slots;++i) {
        const unsigned tex=capture_tex_if_new(dev,screen?2:render_ipc::particle_stage(program,i));
        if (!tex) return false;
        cmd.material_hash|=uint64_t(tex)<<(16*i);
    }
    if (!cmd.mesh_hash || (!sketch && slots && !(cmd.material_hash&65535u))) {
        static int misses=0;
        if (++misses<=4) {
            IDirect3DBaseTexture9* base_tex=nullptr;
            dev->GetTexture(0,&base_tex);
            D3DSURFACE_DESC desc{};
            if (base_tex && base_tex->GetType()==D3DRTYPE_TEXTURE)
                static_cast<IDirect3DTexture9*>(base_tex)->GetLevelDesc(0,&desc);
            log_line("NI_EFFECT: missing mesh=%llu tex=%llu format=%u pool=%u %ux%u",cmd.mesh_hash,
                cmd.material_hash,desc.Format,desc.Pool,desc.Width,desc.Height);
            if (base_tex) base_tex->Release();
        }
        return false;
    }
    cmd.surface.shader_flags=program;
    cmd.start_index=first; cmd.index_count=prim*3; cmd.base_vertex=base;
    cmd.target=target; cmd.blend=0; cmd.color_mask=15;
    cmd.depth=3|(D3DCMP_LESSEQUAL<<2);
    dev->GetRenderState(D3DRS_CULLMODE,reinterpret_cast<DWORD*>(&cmd.cull));
    if (program&render_ipc::kHose) {
        const auto env=capture_tex_if_new(dev,1);
        if (!env || FAILED(dev->GetPixelShaderConstantF(0,cmd.surface.harmonics[0],(program&render_ipc::kHoseAdd)?4:6))) return false;
        cmd.material_hash|=uint64_t(env)<<16;
        if (program&render_ipc::kHoseBillboard) {
            // ParticlesScreenAlign preshader. Projection still comes from NiCamera.
            float controls[2][4];
            if (FAILED(dev->GetVertexShaderConstantF(0,cmd.ear_rows[0],6)) ||
                FAILED(dev->GetVertexShaderConstantF(10,controls[0],2))) return false;
            cmd.surface.harmonics[6][0]=controls[0][0];
            cmd.surface.harmonics[6][1]=controls[1][0];
        }
    } else if (program==8192) {
        const auto noise=capture_tex_if_new(dev,1);
        if (!noise) return false;
        cmd.material_hash|=uint64_t(noise)<<16;
        // Projector c8..11, preshader c0..2 and c6..7. Pack the two
        // scroll offsets from the distortion vertex shader separately.
        float constants[12][4],offsets[2][4];
        if (FAILED(dev->GetPixelShaderConstantF(0,constants[0],12)) ||
            FAILED(dev->GetVertexShaderConstantF(7,offsets[0],2))) return false;
        auto& rows=cmd.surface.harmonics;
        memcpy(rows,constants+8,4*16);
        memcpy(rows+4,constants,3*16);
        rows[7][0]=constants[6][0]; rows[7][1]=constants[7][0];
        memcpy(rows[8],offsets[0],8); memcpy(rows[8]+2,offsets[1],8);
    } else if (!sprite && !glow && !alpha && !screen && !scroll && FAILED(dev->GetPixelShaderConstantF(0,cmd.surface.harmonics[0],sketch?2:9))) return false;
    if (alpha || program==512 || program==1024 || program==2048 || program==8192) {
        const auto firstSampler=projection_sampler(dev,0);
        const auto secondSampler=projected || program==8192 ? projection_sampler(dev,1) : 0;
        cmd.surface.projection_samplers(firstSampler,secondSampler);
        if (!alpha) {
            for (UINT stage=0;stage<(program==8192?2u:1u);++stage) {
                const auto state=projection_details(dev,stage,stage?secondSampler:firstSampler);
                state.store(cmd,stage);
                if (pass_trace) fprintf(pass_trace,"edgeSampling draw=%u stage=%u level=%u bias=%.5f border=%08x\n",
                    g_frame_draws,stage,state.level,state.bias,state.border);
            }
        }
        if (pass_trace) fprintf(pass_trace,"paintSampler draw=%u program=%x s0=%u s1=%u\n",
            g_frame_draws,program,firstSampler,secondSampler);
    }
    using Pairs=render_ipc::TransitionPairs;
    static thread_local Pairs pairs;
    render_ipc::SceneDrawCmd second{};
    const auto action=pairs.observe(cmd,scene::current_mesh(dev),g_stats.frame_index,g_frame_draws,
                                    mesh_generation,d.Width,d.Height,request_seq,second);
    const bool reuse=action==Pairs::Action::Reuse;
    render_ipc::SketchTile tile{};
    auto stable=[](uint64_t id) {
        return id && id<=g_arena.get()->mesh_count && !(g_arena.get()->meshes[id-1].flags&5);
    };
    const bool packedLayer=render_ipc::rgba_layer(program) && stable(cmd.mesh_hash);
    const bool atlas=sketch || packedLayer;
    // Mirror the two alternating small render targets without allocating a
    // managed texture on each switch. Atlas tiles belong to their own texture.
    struct Layer {
        IDirect3DTexture9* color{};
        bool direct{};
        UINT width{},height{};
        render_ipc::SketchHistory history;
    };
    struct LayerSet {
        IDirect3DPixelShader9* ps{};
        render_ipc::LayerCache<Layer> cache;
    };
    static LayerSet layers[5]{};
    auto& set=layers[packedLayer?(alphaDepth?4:2):alphaDepth?3:unsigned(sketch)];
    auto& ps=set.ps;
    auto& [color,direct,width,height,history]=set.cache.select(d.Width,d.Height);
    if (!ps) {
        ID3DBlob* bytecode=nullptr;
        const char* source=alphaDepth?render_ipc::depthLayerCode:sketch?render_ipc::sketchCode:render_ipc::layerCode;
        if (FAILED(D3DCompile(source,strlen(source),nullptr,nullptr,nullptr,"main","ps_3_0",0,0,&bytecode,nullptr)))
            return false;
        auto result=dev->CreatePixelShader(static_cast<DWORD*>(bytecode->GetBufferPointer()),&ps);
        bytecode->Release();
        if (FAILED(result)) return false;
    }
    if (!color || width!=d.Width || height!=d.Height) {
        if (atlas) history=render_ipc::SketchHistory{};
        if (color) color->Release();
        color=nullptr; width=d.Width; height=d.Height;
        direct=SUCCEEDED(dev->CreateTexture(width,height,1,0,D3DFMT_A8B8G8R8,D3DPOOL_MANAGED,&color,nullptr));
        if (!direct && FAILED(dev->CreateTexture(width,height,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&color,nullptr))) return false;
        log_line("NI_EFFECT: layer=%ux%u direct=%d slot=%u",width,height,direct,set.cache.recent);
    }
    if (atlas) tile=history.observe(cmd,g_stats.frame_index,mesh_generation,width,height,
                                    packedLayer?texture_generation:0);
    if (!reuse && !tile.channel) {
        // A different dynamic declaration can change before the next draw.
        const bool batch=action==Pairs::Action::Batch &&
            (second.mesh_hash==cmd.mesh_hash || !(g_arena.get()->meshes[second.mesh_hash-1].flags&1));
        // Use a separate slot so a mask draw before the opaque handoff never
        // overwrites the pending opaque list.
        const auto idx=(g_stats.frame_index+1)%render_ipc::kRingSlots;
        finishSceneReply();
        auto* slot=g_shm.begin_write(idx);
        if (!slot) return false;
        auto& h=slot->header;
        h=render_ipc::SceneSnapshotHeader{};
        D3DDEVICE_CREATION_PARAMETERS cp{};
        dev->GetCreationParameters(&cp);
        h.game_hwnd=HandleToULong(cp.hFocusWindow); h.game_pid=GetCurrentProcessId();
        h.frame_index=g_stats.frame_index+1;
        h.request=next_request();
        h.mesh_generation=mesh_generation; h.texture_generation=texture_generation;
        h.scene_target=target; h.draw_count=1; h.width=width; h.height=height;
        h.views[0]=cmd.camera;
        static uint64_t depthFrame{};
        static uint32_t depthSource{},depthGeneration{};
        if ((screen && !layer_snapshot<true>(dev,depthMap.Get(),*slot)) ||
            (soft && (depthFrame!=h.frame_index || depthSource!=cmd.surface.depth_source ||
                     depthGeneration!=texture_generation) && !layer_snapshot<false>(dev,depthMap.Get(),*slot))) {
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&slot->state),0);
            return false;
        }
        slot->draws[0]=cmd;
        if (atlas) {
            h.draw_count=history.prepare(cmd,slot->draws,stable);
            if (sketch) ++timings.sketch_requests;
        } else if (batch) {
            slot->draws[1]=second;
            h.draw_count=2;
            ++timings.batches;
        }
        if (glow) ++timings.glow_requests;
        if (alpha || scroll) ++timings.environment_requests;
        g_shm.end_write(idx);
        ResetEvent(g_shm.ready());
        SetEvent(g_shm.requested());
        returned=false;
        if (!g_shm.await_response(request_seq,16)) {
            if (soft) depthSource=0;
            return false;
        }
        if (soft) {
            depthFrame=h.frame_index; depthSource=cmd.surface.depth_source; depthGeneration=texture_generation;
        }
        returned=true;
        if (batch && channel->companion_region.right>0) pairs.delivered(request_seq);
    } else if (tile.channel) {
        if (glow) ++timings.glow_hits;
        else if (alpha || scroll) ++timings.environment_hits;
        else ++timings.sketch_hits;
    }
    else ++timings.reused;
    if (!tile.channel) {
        const auto* pixels=reuse?channel->companion:channel->rgba;
        D3DLOCKED_RECT dst{};
        const RECT box=reuse?channel->companion_region:channel->color_region;
        if (box.left<0 || box.top<0 || box.right<=box.left || box.bottom<=box.top ||
            UINT(box.right)>width || UINT(box.bottom)>height) return false;
        if (FAILED(color->LockRect(0,&dst,&box,0))) return false;
        for (LONG y=box.top;y<box.bottom;++y) {
            auto* row=reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(dst.pBits)+dst.Pitch*(y-box.top));
            upload_row(row,pixels+y*width+box.left,box.right-box.left,direct);
        }
        if (FAILED(color->UnlockRect(0))) return false;
        if (atlas) {
            tile=channel->sketches[0];
            if (!tile.channel || tile.channel>4) return false;
            history.uploaded(channel->sketches,stable);
        }
    }
    // Only stage 0 and the compositor constants change. Avoid cloning all
    // transform, resource, light and stream state for every sketch object.
    Microsoft::WRL::ComPtr<IDirect3DPixelShader9> original_ps;
    Microsoft::WRL::ComPtr<IDirect3DBaseTexture9> original_tex;
    const UINT registers=sketch?2:1;
    float constants[8];
    if (FAILED(dev->GetPixelShader(&original_ps)) || FAILED(dev->GetTexture(0,&original_tex)) ||
        FAILED(dev->GetPixelShaderConstantF(0,constants,registers))) return false;
    struct SamplerSetting { D3DSAMPLERSTATETYPE key; DWORD value,old; };
    SamplerSetting settings[]={{D3DSAMP_SRGBTEXTURE,0},{D3DSAMP_MINFILTER,D3DTEXF_POINT},
                               {D3DSAMP_MAGFILTER,D3DTEXF_POINT},{D3DSAMP_MIPFILTER,D3DTEXF_NONE}};
    for (auto& setting:settings)
        if (FAILED(dev->GetSamplerState(0,setting.key,&setting.old))) return false;
    float scale[8]={1.f/width,1.f/height,float(tile.dx),float(tile.dy)};
    if (sketch) scale[3+tile.channel]=1;
    bool ok=SUCCEEDED(dev->SetPixelShader(ps)) && SUCCEEDED(dev->SetTexture(0,color)) &&
        SUCCEEDED(dev->SetPixelShaderConstantF(0,scale,registers));
    for (const auto& setting:settings)
        if (setting.value!=setting.old && FAILED(dev->SetSamplerState(0,setting.key,setting.value))) ok=false;
    if (ok) ok=SUCCEEDED(g_hook_dip.original<DrawIndexedPrimitive_t>()(
        dev,D3DPT_TRIANGLELIST,base,min,count,first,prim));
    for (const auto& setting:settings)
        if (setting.value!=setting.old) dev->SetSamplerState(0,setting.key,setting.old);
    dev->SetPixelShaderConstantF(0,constants,registers);
    dev->SetTexture(0,original_tex.Get());
    dev->SetPixelShader(original_ps.Get());
    return ok;
}

// The color-disabled stencil draw immediately precedes its material draw.
// Preserve that association through D3D12 shading, including in the pre-copy target.
struct ToonMask {
    uintptr_t mesh{}, target{};
    uint32_t draw{}, texture{}, prim{}, first{}, sampler{};
    int base{};
    uint64_t frame{};
    float rows[7][4]{};
    render_ipc::MaskSampling sampling{};
} mask;

// ProjectorScreen uses the shared prepass for visibility. The D3D12 overlay
// writes RGB only, so retain a constant-one alpha write on the live target.
bool record_projector(IDirect3DDevice9* dev,const render_ipc::SceneDrawCmd& sceneDraw,
                      INT base,UINT minVertex,UINT vertices,UINT first,UINT triangles) {
    using namespace render_ipc;
    if (!scene_target || !sceneDraw.camera.flags || !triangles || g_recorded_draws>=kMaxDrawCommands)
        return false;
    Microsoft::WRL::ComPtr<IDirect3DSurface9> rt;
    if (FAILED(dev->GetRenderTarget(0,&rt)) || reinterpret_cast<uintptr_t>(rt.Get())!=scene_target)
        return false;
    auto state=[&](D3DRENDERSTATETYPE key,DWORD expected) {
        DWORD value=0;
        return SUCCEEDED(dev->GetRenderState(key,&value)) && value==expected;
    };
    if (!state(D3DRS_COLORWRITEENABLE,15) || !state(D3DRS_ZENABLE,1) ||
        !state(D3DRS_ZFUNC,D3DCMP_LESSEQUAL) || !state(D3DRS_ZWRITEENABLE,0) ||
        !state(D3DRS_STENCILENABLE,0) || !state(D3DRS_ALPHATESTENABLE,0) ||
        !state(D3DRS_SRGBWRITEENABLE,0)) return false;
    SceneDrawCmd dc=sceneDraw;
    dc.target=scene_target;
    dc.start_index=first;
    dc.base_vertex=base;
    dc.index_count=triangles*3;
    dc.color_mask=15;
    dc.depth=1|(D3DCMP_LESSEQUAL<<2);
    dc.blend=0;
    dc.srgb=0;
    DWORD cull=0;
    if (FAILED(dev->GetRenderState(D3DRS_CULLMODE,&cull))) return false;
    dc.cull=cull;
    dc.surface=SceneSurface{};
    dc.surface.shader_flags=kProjectorScreen;
    dc.material_hash=0;
    dc.map_mask=0;
    if (FAILED(dev->GetPixelShaderConstantF(0,dc.surface.harmonics[0],3))) return false;
    for (unsigned s=0;s<5;++s) {
        DWORD u=0,v=0,filter=0,srgb=0;
        const DWORD address=s==2?D3DTADDRESS_CLAMP:D3DTADDRESS_WRAP;
        if (FAILED(dev->GetSamplerState(s,D3DSAMP_ADDRESSU,&u)) || u!=address ||
            FAILED(dev->GetSamplerState(s,D3DSAMP_ADDRESSV,&v)) || v!=address ||
            FAILED(dev->GetSamplerState(s,D3DSAMP_MINFILTER,&filter)) || filter!=D3DTEXF_LINEAR ||
            FAILED(dev->GetSamplerState(s,D3DSAMP_SRGBTEXTURE,&srgb)) || srgb) return false;
        UINT tex=capture_tex_if_new(dev,s);
        if (!tex) return false;
        if (s==4) dc.surface.emission_texture=tex;
        else dc.material_hash|=uint64_t(tex)<<(16*s);
    }
    dc.mesh_hash=capture_mesh_if_new(dev,kProjectorScreen);
    if (!dc.mesh_hash) return false;
    if (!writing) writing=g_shm.begin_write(g_stats.frame_index%kRingSlots);
    if (!writing) return false;
    auto* alpha=fragment_shader(dev,"opaqueBlack");
    Microsoft::WRL::ComPtr<IDirect3DPixelShader9> saved;
    if (!alpha || FAILED(dev->GetPixelShader(&saved)) || FAILED(dev->SetPixelShader(alpha))) return false;
    HRESULT hr=dev->SetRenderState(D3DRS_COLORWRITEENABLE,D3DCOLORWRITEENABLE_ALPHA);
    if (SUCCEEDED(hr))
        hr=g_hook_dip.original<DrawIndexedPrimitive_t>()(dev,D3DPT_TRIANGLELIST,base,minVertex,vertices,first,triangles);
    dev->SetRenderState(D3DRS_COLORWRITEENABLE,15);
    dev->SetPixelShader(saved.Get());
    if (FAILED(hr)) return false;
    writing->draws[g_recorded_draws++]=dc;
    if (pass_trace)
        fprintf(pass_trace,"route draw=%u scene mesh=%llu flags=%x tex=%llx extra=%u projector=1 alphaOnly=1\n",
            g_frame_draws,(unsigned long long)dc.mesh_hash,kProjectorScreen,
            (unsigned long long)dc.material_hash,dc.surface.emission_texture);
    return true;
}

// Fix the deformed seam in the render stream before either pass reads it.
// The depth and color draws may use distinct DISCARD allocations. Never
// edit game simulation data or assume a VB remains bound to one model.
static void correct_cloth(IDirect3DDevice9* dev,bool depthPass) {
    using namespace skin;
    Microsoft::WRL::ComPtr<IDirect3DIndexBuffer9> ib;
    if (FAILED(dev->GetIndices(&ib)) || !ib) return;
    auto& known=clothIndex;
    const auto id=resource_id(ib.Get());
    if (!id) return;
    if (id!=known) {
        D3DINDEXBUFFER_DESC desc{};
        if (FAILED(ib->GetDesc(&desc)) || (desc.Usage&D3DUSAGE_DYNAMIC) ||
            (desc.Format!=D3DFMT_INDEX16 && desc.Format!=D3DFMT_INDEX32) ||
            desc.Size!=ClothPose::indices*(desc.Format==D3DFMT_INDEX16?2:4)) return;
        void* data=nullptr;
        if (FAILED(ib->Lock(0,0,&data,D3DLOCK_READONLY))) return;
        ClothPose candidate;
        bool ok=data && (desc.Format==D3DFMT_INDEX16
            ? candidate.bind(static_cast<const uint16_t*>(data),ClothPose::indices)
            : candidate.bind(static_cast<const uint32_t*>(data),ClothPose::indices));
        ib->Unlock();
        if (!ok) return;
        cloth=candidate;
        known=id;
    }
    Microsoft::WRL::ComPtr<VB> vb;
    UINT offset{},stride{};
    D3DVERTEXBUFFER_DESC desc{};
    constexpr UINT bytes=ClothPose::count*sizeof(ClothPose::Point);
    if (FAILED(dev->GetStreamSource(0,&vb,&offset,&stride)) || !vb || offset || stride!=12 ||
        FAILED(vb->GetDesc(&desc)) || desc.Size!=bytes || !(desc.Usage&D3DUSAGE_DYNAMIC)) return;
    auto pose=track(vb.Get(),bytes);
    if (!pose || !pose->valid || pose->clothAdjusted || pose->destination) return;
    // The two DISCARD uploads usually contain identical positions. Reuse
    // the fitted surface and tangent frames only on a byte-exact match.
    // Rebinding the topology invalidates fittedPose even if an ID is reused.
    static ClothPose::Point previous[ClothPose::count],corrected[ClothPose::count];
    if (!cloth.fittedPose || memcmp(pose->data,previous,bytes)) {
        memcpy(previous,pose->data,bytes);
        memcpy(corrected,previous,bytes);
        if (!cloth.apply(corrected,ClothPose::count)) return;
    }
    void* output=nullptr;
    if (FAILED(vb->Lock(0,0,&output,D3DLOCK_DISCARD))) return;
    if (clothProbe.active()) clothProbe.record(pose->data,corrected,depthPass);
    memcpy(output,corrected,bytes);
    if (FAILED(vb->Unlock())) return;
    pose->clothAdjusted=true;
    static unsigned reports[2]{};
    if (reports[depthPass]++<3)
        log_line("NI_CLOTH: depth=%d indices=%u stream=%u",depthPass,id,resource_id(vb.Get()));
}

}
#include "scenery_replay.inl"
namespace {
#ifdef EM2DX_ALLY_TEST
// Keep slow-effect diagnostics in memory until the capture is complete.
struct EffectTrace {
    struct Row { uint64_t frame,pixel; long long elapsed; unsigned draw; char name[72]; long long setup,bind,drawTime; };
    static inline Row rows[256];
    static inline unsigned count;
    const ShaderInfo* shader;
    long long start;
    long long setup{},bound{},drawn{};
    ~EffectTrace() {
        if (!pacing_sample || count>=std::size(rows)) return;
        auto elapsed=ticks()-start;
        if(elapsed<g_qpc_freq.QuadPart/2000) return;
        auto& r=rows[count++];
        r={g_stats.frame_index+1,shader?shader->pixelId:0,elapsed,g_frame_draws};
        if(drawn) {r.setup=setup-start;r.bind=bound-setup;r.drawTime=drawn-bound;}
        if(shader) memcpy(r.name,shader->name,sizeof(r.name));
    }
    static void flush(double ms) {
        for(unsigned i=0;i<count;++i) {
            const auto& r=rows[i];
            log_line("SLOW_FX frame=%llu draw=%u ms=%.3f setup=%.3f bind=%.3f submit=%.3f pixel=%llx %s",
                     r.frame,r.draw,r.elapsed*ms,r.setup*ms,r.bind*ms,r.drawTime*ms,r.pixel,r.name);
        }
        count=0;
    }
};
#endif
HRESULT STDMETHODCALLTYPE detour_dip(IDirect3DDevice9* dev, D3DPRIMITIVETYPE prim_type, INT base_vtx,
                                     UINT min_vtx_idx, UINT num_verts, UINT start_idx, UINT prim_count) {
    Sample all{timings.bridge};
    // The GFx title quad also runs before the enhanced renderer connects.
    const bool movie=hud::movie_draw(_ReturnAddress());
    const bool enhancedHud=movie && final_pair!=PairStage::Retail && g_shm.live();
    hud::Binding hudTexture(dev,movie && (enhancedHud || (num_verts==8 && prim_count==10) ||
        glyph::style(glyph::menuPad())!=glyph::Xbox),0,!enhancedHud);
    if (pacing_sample) {
        if (!g_frame_draws) {
            firstDrawDelay=all.start-g_last_present.QuadPart;
            simulation=take_simulation_landmarks(g_last_present.QuadPart,all.start,1000.0/g_qpc_freq.QuadPart);
        }
        drawGaps.begin(all.start,published);
    }
    ++g_frame_draws;
    if (prim_type == D3DPT_TRIANGLELIST || prim_type == D3DPT_TRIANGLESTRIP || prim_type == D3DPT_TRIANGLEFAN) {
        g_frame_tris += prim_count;
    }

    // Bound streams are finalized inside the shader pass. Only accept batches
    // belonging to the current NiDX9Renderer::Do_RenderMesh invocation.
    if (!capture_frame) {
        auto original = g_hook_dip.original<DrawIndexedPrimitive_t>();
        // Native fallback has no scene capture or shader table. Only test
        // billboard quads here, and still require an exact BC3 strip match.
        if (!movie && num_verts==4 && prim_count==2) {
            hud::Binding prompt(dev,true,coop::mapping::hostActions.jumpKey(),false,
                                coop::fluidPane==2?2:1);
            return original(dev,prim_type,base_vtx,min_vtx_idx,num_verts,start_idx,prim_count);
        }
        return original(dev,prim_type,base_vtx,min_vtx_idx,num_verts,start_idx,prim_count);
    }
    auto* scene_draw = scene::current(dev);
    IDirect3DPixelShader9* bound=nullptr;
    if (FAILED(dev->GetPixelShader(&bound))) bound=nullptr;
    // In the batched depth pass there is no mesh callback or per-object
    // capture. A pinned COM identity proves this is the same immutable
    // ZPrepass program we already compared with the compiled depth kernel.
    // Query the actual binding on *every* draw. Never assume draw order.
    if (!scene_draw && bound && bound==depthBinding.current.Get() &&
        depthBinding.identical && !depthControl && !pass_trace &&
        final_pair!=PairStage::Retail && g_shm.live()) {
        bound->Release();
        Sample measure{timings.effects};
#ifdef EM2DX_ALLY_TEST
        EffectTrace trace{nullptr,measure.start};
#endif
        if (pacing_sample) {
            scene::mark_depth_pass();
            drawGaps.depth();
            ++drawGaps.zReuse;
        }
        ++timings.attempts;
        ++timings.fragments;
        ++timings.fragmentDepth;
        HRESULT hr=g_hook_dip.original<DrawIndexedPrimitive_t>()(
            dev,prim_type,base_vtx,min_vtx_idx,num_verts,start_idx,prim_count);
        if (SUCCEEDED(hr)) ++timings.shaded;
        else ++timings.fragmentFail;
        return hr;
    }
    auto shader = shader_info(bound);
    const bool actionPrompt=shader.actionPrompt;
    hud::Binding promptTexture(dev,actionPrompt,actionPrompt?coop::mapping::hostActions.jumpKey():0,
                               false,coop::fluidPane==2?2:1);
#ifdef EM2DX_COOP_INPUT_TEST
    if (coop::fluidPane && shader.name && (!strcmp(shader.name,"Gen3_FX_ButtonIcons.fx") ||
                                          !strcmp(shader.name,"Gen3_FX_PlatformPrompt.fx"))) {
        static unsigned samples=0;
        if (samples++<18 || !(samples%121)) {
            float vs[20]{};
            dev->GetVertexShaderConstantF(0,vs,5);
            log_line("COOP_PROMPT: pane=%u main=%d shader=%s mesh=%08x wvp=%.2f %.2f %.2f %.2f c4=%.3f %.3f %.3f %.3f",
                coop::fluidPane,coop::splitPass,shader.name,unsigned(scene::current_mesh(dev)),
                vs[3],vs[7],vs[11],vs[15],vs[16],vs[17],vs[18],vs[19]);
        }
    }
#endif
    scene::ActorInk ink=scene::ActorInk::None;
    uint64_t inkVS=0;
    if (scene::ink_pixel(shader.pixelId)!=scene::ActorInk::None) {
        Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vs;
        if (SUCCEEDED(dev->GetVertexShader(&vs))) inkVS=scene::vertex_program(dev,vs.Get());
        ink=scene::actor_ink(shader.pixelId,inkVS);
        shader.actorColor=ink!=scene::ActorInk::None;
        // Record late, blended and rejected draws too. They never reach
        // the opaque-capture branch below.
        static unsigned seen[3]{};
        if (pass_trace || seen[unsigned(ink)]++<4) {
            auto state=[&](D3DRENDERSTATETYPE k){DWORD x=0;dev->GetRenderState(k,&x);return x;};
            log_line("NI_INK: draw=%u vs=%016llx ps=%016llx scene=%d published=%d blend=%u src=%u dst=%u alpha=%u func=%u ref=%u write=%u",
                g_frame_draws,inkVS,shader.pixelId,scene_draw!=nullptr,published,
                state(D3DRS_ALPHABLENDENABLE),state(D3DRS_SRCBLEND),state(D3DRS_DESTBLEND),
                state(D3DRS_ALPHATESTENABLE),state(D3DRS_ALPHAFUNC),state(D3DRS_ALPHAREF),
                state(D3DRS_COLORWRITEENABLE));
        }
    }
    if (pacing_sample && shader.auxiliary && !strcmp(shader.name,"ZPrepass.fx")) {
        scene::mark_depth_pass();
        drawGaps.depth();  // Includes batched submissions outside Do_RenderMesh.
    }
    if (worldGrounding && scene_draw && num_verts==skin::ClothPose::count &&
        prim_count==skin::ClothPose::indices/3 && prim_type==D3DPT_TRIANGLELIST &&
        !base_vtx && !start_idx && !min_vtx_idx) {
        const bool depth=shader.pixelId==0x22244c27919ae8e6ull;
        if ((depth && paired_scene_vertex(dev,0x5b295425ae623eb8ull)) ||
            (ink!=scene::ActorInk::None && inkVS==scene::inkEarVS) ||
            (shader.actorColor && !strcmp(shader.name,"Gen3_Char_Mickey.fx") &&
             paired_scene_vertex(dev,0xfd241dd2bf1b5860ull)))
            correct_cloth(dev,depth);
    }
    if (curveProbe.active() && scene_draw && shader.pixelId==0x22244c27919ae8e6ull &&
        prim_type==D3DPT_TRIANGLELIST && !base_vtx && !start_idx && !min_vtx_idx) {
        Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vs;
        if (SUCCEEDED(dev->GetVertexShader(&vs)) && vs &&
            scene::vertex_program(dev,vs.Get())==0x5b295425ae623eb8ull)
            curveProbe.observe(dev,resource_id,uint32_t(scene::current_mesh(dev)),num_verts,prim_count*3);
    }
    if (jumpTrace.active && !published && scene_target && scene_draw && prim_count>jumpTrace.triangles &&
        !strcmp(shader.name,"Gen3_Char_Mickey.fx")) {
        jumpTrace.mesh=scene::current_mesh(dev);
        jumpTrace.triangles=prim_count;
        memcpy(jumpTrace.xyz,scene_draw->world+12,sizeof(jumpTrace.xyz));
    }
    if (!published && scene_target && scene_draw && actors.count<8 && !strncmp(shader.name,"Gen3_Char_",10)) {
        auto id=scene::current_mesh(dev);
        unsigned i=0;
        while (i<actors.count && actors.ids[i]!=id) ++i;
        if (i==actors.count && scene::current_bound(dev,actors.bounds[i])) {
            actors.ids[actors.count++]=id;
            static unsigned logged=0;
            if (logged++<12) {
                const auto& p=actors.bounds[i];
                log_line("NI_CASTER: %s %.3f %.3f %.3f radius=%.3f",shader.name,p[0],p[1],p[2],p[3]);
            }
        }
    }
    if (pass_trace) {
        IDirect3DSurface9* rt=nullptr;
        dev->GetRenderTarget(0,&rt);
        auto rs=[&](D3DRENDERSTATETYPE key){DWORD x=0;dev->GetRenderState(key,&x);return x;};
        fprintf(pass_trace,"%u %p %d %u %u %u %u %u %u %s\tmesh=%p zfunc=%u stencil=%u func=%u ref=%u base=%d first=%u\n",g_frame_draws,rt,scene_draw!=nullptr,
            rs(D3DRS_COLORWRITEENABLE),rs(D3DRS_ZENABLE),rs(D3DRS_ZWRITEENABLE),rs(D3DRS_ALPHABLENDENABLE),
            prim_count,shader.flags,shader.transition==512?"PaintToSketch":shader.transition==1024?
            "SketchTransition":shader.transition==2048?"ToonMask":shader.transition==8192?"SketchDistort":shader.transition==render_ipc::kSketch?"SketchOpaque":shader.name,
            reinterpret_cast<void*>(scene::current_mesh(dev)),rs(D3DRS_ZFUNC),rs(D3DRS_STENCILENABLE),
            rs(D3DRS_STENCILFUNC),rs(D3DRS_STENCILREF),base_vtx,start_idx);
        if (shader.transition==2048) {
            Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vs;
            dev->GetVertexShader(&vs);
            fprintf(pass_trace,"toonStencil draw=%u vs=%016llx ps=%016llx test=%u func=%u alphaRef=%u pass=%u fail=%u zfail=%u readMask=%08x writeMask=%08x twoSided=%u cull=%u\n",
                g_frame_draws,scene::vertex_program(dev,vs.Get()),shader.pixelId,
                rs(D3DRS_ALPHATESTENABLE),rs(D3DRS_ALPHAFUNC),rs(D3DRS_ALPHAREF),
                rs(D3DRS_STENCILPASS),rs(D3DRS_STENCILFAIL),rs(D3DRS_STENCILZFAIL),
                rs(D3DRS_STENCILMASK),rs(D3DRS_STENCILWRITEMASK),
                rs(D3DRS_TWOSIDEDSTENCILMODE),rs(D3DRS_CULLMODE));
        }
        if (!strcmp(shader.name,"Gen3_StatEnv_RefractGlass_DL.fx")) {
            Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vs;
            dev->GetVertexShader(&vs);
            fprintf(pass_trace,"glassInput draw=%u vs=%016llx ps=%016llx\n",g_frame_draws,scene::vertex_program(dev,vs.Get()),shader.pixelId);
        }
        if (rt && !strcmp(shader.name,"Gen3_StaticEnv_CarpetShells.fx")) {
            Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vs;
            dev->GetVertexShader(&vs);
            traceCarpetTexture.Reset();
            traceCarpetDepth.Reset();
            rt->GetContainer(IID_PPV_ARGS(&traceCarpetTexture));
            dev->GetDepthStencilSurface(&traceCarpetDepth);
            D3DSURFACE_DESC desc{};
            rt->GetDesc(&desc);
            fprintf(pass_trace,"carpet draw=%u ps=%016llx vs=%016llx rt=%p tex=%p depth=%p size=%ux%u format=%u\n",
                g_frame_draws,shader.pixelId,scene::vertex_program(dev,vs.Get()),rt,traceCarpetTexture.Get(),
                traceCarpetDepth.Get(),desc.Width,desc.Height,unsigned(desc.Format));
        } else if (traceCarpetDepth || traceCarpetTexture) {
            Microsoft::WRL::ComPtr<IDirect3DSurface9> depth;
            dev->GetDepthStencilSurface(&depth);
            unsigned slots=0;
            if (traceCarpetTexture) for (unsigned s=0;s<16;++s) {
                Microsoft::WRL::ComPtr<IDirect3DBaseTexture9> tex;
                if (SUCCEEDED(dev->GetTexture(s,&tex)) && tex.Get()==traceCarpetTexture.Get()) slots|=1u<<s;
            }
            const bool shared=depth && depth.Get()==traceCarpetDepth.Get();
            if (slots || shared) fprintf(pass_trace,"binding draw=%u carpetSlots=%x sharedDepth=%d rt=%p effect=%s\n",
                g_frame_draws,slots,shared,rt,shader.name);
        }
        if(rt)rt->Release();
        // Include prepasses and unlit draws even if no mesh is uploaded.
        Microsoft::WRL::ComPtr<IDirect3DVertexDeclaration9> decl;
        D3DVERTEXELEMENT9 elements[MAXD3DDECLLENGTH+1]{};
        UINT count=MAXD3DDECLLENGTH+1;
        if (SUCCEEDED(dev->GetVertexDeclaration(&decl)) && decl &&
            SUCCEEDED(decl->GetDeclaration(elements,&count))) {
            // The prepass omits normals. Check whether the later color
            // stream was already updated at prepass time, without locking it.
            if (!strncmp(shader.name,"Gen3_Char_",10)) {
                Microsoft::WRL::ComPtr<IDirect3DIndexBuffer9> ib;
                Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vs;
                dev->GetIndices(&ib);
                dev->GetVertexShader(&vs);
                fprintf(pass_trace,"actorPose draw=%u tick=%lld ib=%u vs=%016llx ps=%016llx",
                    g_frame_draws,ticks(),ib?resource_id(ib.Get()):0,
                    vs?scene::vertex_program(dev,vs.Get()):0ull,shader.pixelId);
                for (UINT k=0;k<count && k<=MAXD3DDECLLENGTH && elements[k].Stream!=0xff;++k) {
                    const auto& e=elements[k];
                    if (e.UsageIndex || (e.Usage!=D3DDECLUSAGE_POSITION && e.Usage!=D3DDECLUSAGE_NORMAL)) continue;
                    Microsoft::WRL::ComPtr<IDirect3DVertexBuffer9> vb;
                    UINT offset=0,stride=0;
                    if (FAILED(dev->GetStreamSource(e.Stream,&vb,&offset,&stride)) || !vb) continue;
                    auto pose=skin::lookup(vb.Get());
                    fprintf(pass_trace," %s=%u,%u,%u,%lld",e.Usage==D3DDECLUSAGE_POSITION?"pos":"normal",
                        resource_id(vb.Get()),offset+e.Offset,stride,pose && pose->valid?pose->writeTick:0LL);
                }
                fputc('\n',pass_trace);
            }
            fprintf(pass_trace,"decl draw=%u vertices=%u",g_frame_draws,num_verts);
            for (UINT k=0;k<count && k<=MAXD3DDECLLENGTH && elements[k].Stream!=0xff;++k) {
                const auto& e=elements[k];
                fprintf(pass_trace," u%u.%u=%u,%u,%u",e.Usage,e.UsageIndex,e.Stream,e.Offset,e.Type);
            }
            fputc('\n',pass_trace);
        }
    }
    // The World atlas projects the skinned meshes onto receivers in D3D12.
    // The legacy projection textures feed only the old grounding blend.
    // Preserve shared Z prepasses and the separate scene shadow texture.
    const bool project=(shader.pixelId==0xed664a7ace98ec25ull || shader.pixelId==0x1e16120b1411e8e6ull)
        && !strcmp(shader.name,"Gen3_GroundingShadowProject.fx");
    const bool ground=shader.pixelId==0x6a9518190aad2698ull && !strcmp(shader.name,"Gen3_GroundingShadow.fx");
    if (project || ground) {
        if (pass_trace)
            fprintf(pass_trace,"grounding draw=%u phase=%s route=%s ps=%016llx\n",
                g_frame_draws,project?"project":"blend",worldGrounding?"atlas":"classic",shader.pixelId);
        if (worldGrounding) return D3D_OK;
    }
    if (shader.transition==2048 && scene_draw && !published) {
        DWORD write=15;
        dev->GetRenderState(D3DRS_COLORWRITEENABLE,&write);
        if (!write && SUCCEEDED(dev->GetPixelShaderConstantF(0,mask.rows[0],7))) {
            IDirect3DSurface9* rt=nullptr;
            mask.target=0;
            if (SUCCEEDED(dev->GetRenderTarget(0,&rt)) && rt) {
                mask.target=reinterpret_cast<uintptr_t>(rt);
                rt->Release();
            }
            mask.mesh=scene::current_mesh(dev);
            mask.draw=g_frame_draws; mask.frame=g_stats.frame_index;
            mask.prim=prim_count; mask.first=start_idx; mask.base=base_vtx;
            mask.texture=capture_tex_if_new(dev,0);
            mask.sampler=projection_sampler(dev,0);
            mask.sampling=projection_details(dev,0,mask.sampler);
            if (pass_trace) fprintf(pass_trace,"paintSampler draw=%u program=800 s0=%u s1=0\n",
                g_frame_draws,mask.sampler);
        }
    }
    // The copy starts the main color pass. The first blend on that same
    // surface starts liquids, paint, particles and transparent geometry.
    if (!published && shader.copy) {
        IDirect3DSurface9* rt=nullptr;
        if (SUCCEEDED(dev->GetRenderTarget(0,&rt)) && rt) {
            scene_target=reinterpret_cast<uintptr_t>(rt);
            opaqueBoundary={dev,g_recorded_draws};
            D3DSURFACE_DESC destination{};
            // Imported paint layers are separate targets. Only take
            // ownership after the verified copy to the main color target.
            // Alternating cameras share an RT identity, never a visibility guarantee.
            const bool main=worldGrounding && !coop::splitPass && final_pair==PairStage::Idle &&
                // An ordinary coverage probe needs the original color for comparison.
                (!coverage.active || probeStaticOwner) &&
                staticColor.previous==scene_target && SUCCEEDED(rt->GetDesc(&destination)) &&
                uint64_t(destination.Width)*destination.Height<=g_shm.channel()->max_pixels;
            staticColor.beginTarget(scene_target,destination,main);
            // A paintable room may be assembled on a separate color target
            // and copied into the opaque scene. Only import that exact input.
            if (writing && g_shm.live() && g_shm.channel()->world_lighting) {
                Microsoft::WRL::ComPtr<IDirect3DBaseTexture9> base;
                Microsoft::WRL::ComPtr<IDirect3DTexture9> texture;
                Microsoft::WRL::ComPtr<IDirect3DSurface9> src;
                if (SUCCEEDED(dev->GetTexture(0,&base)) && base && SUCCEEDED(base.As(&texture)) &&
                    SUCCEEDED(texture->GetSurfaceLevel(0,&src))) {
                    UINT included=0;
                    for (UINT i=0;i<g_recorded_draws;i++) {
                        auto& draw=writing->draws[i];
                        if (draw.target!=reinterpret_cast<uintptr_t>(src.Get())) continue;
                        draw.target=scene_target;
                        ++included;
                    }
                    if (!(g_stats.frame_index%120))
                        log_line("NI_COPY: source=%p target=%p imported=%u/%u",src.Get(),rt,included,g_recorded_draws);
                }
            }
            rt->Release();
        }
    }
    scene::DrawFlag<D3DRS_ALPHABLENDENABLE> firstBlend;
    // Some rooms go directly from opaque meshes to batched effects.
    // Wait for recorded geometry and verify RT identity before handing off.
    const bool pendingScene=!published && scene_target && writing && g_recorded_draws;
    if (!published && (scene_draw || pendingScene)) firstBlend.sample(dev);
    const DWORD blend=firstBlend.value;
    // Leave all shell layers on the native path without sealing the scene.
    // The first scene blend (or confirmed target switch) closes it instead.
    if (pendingScene && blend && !shader.inlineShells) {
        IDirect3DSurface9* rt=nullptr;
        if (SUCCEEDED(dev->GetRenderTarget(0,&rt)) && rt) {
            if (scene_target==reinterpret_cast<uintptr_t>(rt) && writing && g_recorded_draws)
                composite(dev,rt);
            rt->Release();
        }
    }
    // Composite opaque geometry before *any* transparent early return.
    // Exact pixel signatures also cover strips and batched FX outside NiMesh.
    if (scene_draw && prim_type==D3DPT_TRIANGLELIST && g_shm.live() &&
        final_pair!=PairStage::Retail && g_shm.channel()->world_lighting) {
        if (shader.pixelId==0x5fac0aed87ff7f7eull || shader.pixelId==0xf9bf54942987bd6dull ||
            shader.pixelId==0x2cb77da7907a5ca7ull || shader.pixelId==0x445c948f6faa2434ull ||
            shader.pixelId==0x135dd9b9f04eb931ull || shader.pixelId==0x28846b3bd3b69708ull ||
            shader.pixelId==0xacdf1b6c642ff9f0ull) {
            Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vs;
            const auto id=SUCCEEDED(dev->GetVertexShader(&vs))?scene::vertex_program(dev,vs.Get()):0;
            if (auto* effect=scene::world_surface(shader.pixelId,id)) {
                shader.fragment=effect;
                if (pass_trace) fprintf(pass_trace,"worldSurface draw=%u vs=%016llx ps=%016llx kernel=%s\n",
                    g_frame_draws,id,shader.pixelId,effect);
            }
        }
        const bool lava=shader.pixelId==0x5fac0aed87ff7f7eull && shader.fragment &&
            !strcmp(shader.fragment,"worldLava");
        if (lava || shader.pixelId==0x80b88fda0cb46330ull) {
            shore::Cached cache{};
            auto& nearby=collectingFluids.shorelines;
            if (shore::load(dev,base_vtx,min_vtx_idx,num_verts,start_idx,prim_count,cache))
                nearby.add(cache.outline,scene_draw->world,scene_draw->camera.camera_pos,lava);
            if (pass_trace) fprintf(pass_trace,"shore draw=%u lava=%u edges=%u nearby=%u\n",
                g_frame_draws,unsigned(lava),cache.outline.count,nearby.count);
        }
        // FierySmoke and its soft-depth variant, excluding SmokePuff.
        if (shader.pixelId==0xfd7a225f06b4e33bull || shader.pixelId==0xe4b956bac9de96fdull) {
            render_ipc::FluidSource fire{};
            auto& batch=collectingFluids;
            if (scene::fire::capture(dev,base_vtx,min_vtx_idx,num_verts,scene_draw->world,
                                    shader.pixelId==0xfd7a225f06b4e33bull,fire)) {
                bool duplicate=false;
                for (unsigned i=0;i<batch.count;++i) {
                    const auto* a=batch.sources[i].a;
                    if (fabsf(a[0]-fire.a[0])+fabsf(a[1]-fire.a[1])+fabsf(a[2]-fire.a[2])<.05f) {
                        duplicate=true;
                        break;
                    }
                }
                if (!duplicate) batch.append(fire.a,fire.b,fire.rgb,fire.radius*tuning::gain(tuning::fixtureRange),
                                            fire.gain*tuning::gain(tuning::flame),false);
            }
        }
        if (scene::pipe_glass_candidate(shader.pixelId)) {
            float r[2][4]{};
            if (SUCCEEDED(dev->GetPixelShaderConstantF(8,r[0],2)) &&
                (scene::pipe_glass_material(r[0][0],r[1][0]) ||
                 scene::electric_shell(prim_count,num_verts,r[0][0],r[1][0]))) {
                Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vs;
                const auto id=SUCCEEDED(dev->GetVertexShader(&vs))?scene::vertex_program(dev,vs.Get()):0;
                if (scene::electric_shell(prim_count,num_verts,r[0][0],r[1][0])) {
                    if (auto* ball=scene::ball_glass(shader.pixelId,id)) {
                        shader.fragment=ball;
                        // Transform the nucleus with the moving prop. Avoid
                        // duplicate glow on repeated color submissions.
                        const auto* m=scene_draw->world;
                        const float radius=7.64f*sqrtf(m[0]*m[0]+m[1]*m[1]+m[2]*m[2]);
                        float fade=1;
                        const int slot=id==0x45dbd68a0cb562caull?25:id==0xf171ff75f959a010ull?13:
                            id==0x19e5c46aebaff81eull?16:19;
                        float tint[4]{};
                        if (strcmp(ball,"worldBall"))
                            fade=SUCCEEDED(dev->GetPixelShaderConstantF(slot,tint,1))?tint[3]:0;
                        if (radius>.08f && radius<4.f && fade>0 && fade<=1) {
                            float h=radius*.26f;
                            float a[]={m[12],m[13]-h,m[14]},b[]={m[12],m[13]+h,m[14]};
                            float blue[]={.055f,.82f,1.f};
                            bool duplicate=false;
                            for (unsigned j=0;j<collectingFluids.count;++j) {
                                const auto* q=collectingFluids.sources[j].a;
                                if (fabsf(q[0]-a[0])+fabsf(q[1]-a[1])+fabsf(q[2]-a[2])<.01f)
                                    duplicate=true;
                            }
                            if (!duplicate) collectingFluids.append(a,b,blue,h*tuning::gain(tuning::fixtureRange),
                                                               .66f*fade*tuning::gain(tuning::sphere),false);
                        }
                        if (pass_trace) fprintf(pass_trace,"ballGlass draw=%u kernel=%s radius=%g fade=%g\n",
                            g_frame_draws,ball,radius,fade);
                    }
                } else if (auto* pipe=scene::pipe_glass(shader.pixelId,id,prim_count,num_verts)) {
                    shader.fragment=pipe;
                    if (pass_trace) fprintf(pass_trace,"pipeGlass draw=%u vs=%016llx ps=%016llx kernel=%s\n",
                        g_frame_draws,id,shader.pixelId,pipe);
                }
            }
        }
        if (shader.pixelId==0x1343d7cda9240f57ull) {
            auto& batch=collectingFluids;
            auto first=batch.count;
            tube::extract(dev,scene_draw->world,base_vtx,min_vtx_idx,num_verts,start_idx,prim_count,
                [&](const tube::Light& l){batch.append(l.a,l.b,l.rgb,l.radius*tuning::gain(tuning::fixtureRange),
                                                       l.gain*tuning::gain(tuning::pipe),false);});
            if (pass_trace) {
                float p[7][4]{};
                dev->GetPixelShaderConstantF(0,p[0],7);
                fprintf(pass_trace,"pipeFlow draw=%u lights=%u c0=%g,%g,%g c1=%g,%g,%g masks=%g,%g,%g,%g,%g\n",
                    g_frame_draws,batch.count-first,p[0][0],p[0][1],p[0][2],p[1][0],p[1][1],p[1][2],
                    p[2][0],p[3][0],p[4][0],p[5][3],p[6][3]);
            }
        }
    }
    if (shader.fragment && g_shm.live() && final_pair!=PairStage::Retail) {
        Sample measure{timings.effects};
#ifdef EM2DX_ALLY_TEST
        EffectTrace trace{&shader,measure.start};
#endif
        ++timings.attempts;
        const char* activeFragment=scene::lighting_fragment(shader.pixelId,shader.fragment,g_shm.channel()->world_lighting);
        if (g_shm.channel()->world_lighting && shader.pixelId==0xe0d9c78d06dae03eull &&
            art::currentTag.load(std::memory_order_relaxed)==art::locationTag("mst_newride"))
            activeFragment=scene::ride_glass_fragment(shader.pixelId,activeFragment);
        if (scene_draw && prim_type==D3DPT_TRIANGLELIST && g_shm.channel()->world_lighting &&
            scene::particle_candidate(shader.pixelId)) {
            Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vs;
            const auto id=SUCCEEDED(dev->GetVertexShader(&vs))?scene::vertex_program(dev,vs.Get()):0;
            if (auto* fx=scene::world_particle(shader.pixelId,id,prim_count,num_verts)) {
                if (shader.pixelId==0x8f6a428cfcdc90eeull) {
                    // Variable coverage requires straight alpha. Never feed a
                    // translucent film to cutout/depth or ONE/ONE passes.
                    auto state=[&](D3DRENDERSTATETYPE key) {
                        DWORD value=0;
                        return SUCCEEDED(dev->GetRenderState(key,&value)) ? value : ~DWORD(0);
                    };
                    const auto blend=state(D3DRS_ALPHABLENDENABLE),write=state(D3DRS_ZWRITEENABLE),
                        src=state(D3DRS_SRCBLEND),dst=state(D3DRS_DESTBLEND),
                        test=state(D3DRS_ALPHATESTENABLE),func=state(D3DRS_ALPHAFUNC),ref=state(D3DRS_ALPHAREF);
                    const bool coverage=!test || func==D3DCMP_ALWAYS ||
                        ((func==D3DCMP_GREATER || func==D3DCMP_GREATEREQUAL) && ref<=1);
                    if (blend==TRUE && !write && src==D3DBLEND_SRCALPHA && coverage &&
                        (dst==D3DBLEND_INVSRCALPHA || dst==D3DBLEND_ONE)) activeFragment=fx;
                    if(pass_trace) fprintf(pass_trace,
                        "spray draw=%u blend=%u src=%u dst=%u zwrite=%u test=%u func=%u ref=%u\n",
                        g_frame_draws,blend,src,dst,write,test,func,ref);
                } else activeFragment=fx;
            }
            if (pass_trace) fprintf(pass_trace,"particle draw=%u vs=%016llx ps=%016llx kernel=%s\n",
                g_frame_draws,id,shader.pixelId,activeFragment);
        }
        activeFragment=tuning::select(activeFragment,shader.fragment);
        auto* kernel=fragment_shader(dev,activeFragment);
        Microsoft::WRL::ComPtr<IDirect3DVertexShader9> previousVS;
        bool replacedVS=false;
        const bool paired=shader.paired;
        const bool projector=shader.pixelId==scene::projectorScreenPS;
        const bool glass=shader.glass;
        if (kernel && (paired || shader.pixelId==0xe26dd200a9b2d047ull)) {
            const auto id=SUCCEEDED(dev->GetVertexShader(&previousVS))?scene::vertex_program(dev,previousVS.Get()):0;
            // Environment masks can use either rigid or billboard geometry
            // with the same PS. Match both instruction IDs before binding.
            if (shader.pixelId==0x6ca9ed60f43702bdull && g_shm.channel()->world_lighting) {
                scene::HoseLight h{};
                const bool active=scene::hose_light(dev,scene_draw,id,shader.pixelId,base_vtx,min_vtx_idx,num_verts,h);
                if (active) collectingFluids.observe(h);
                if (pass_trace) {
                    Microsoft::WRL::ComPtr<IDirect3DVertexBuffer9> vb;
                    D3DVERTEXBUFFER_DESC d{};
                    UINT offset=0,stride=0;
                    if (SUCCEEDED(dev->GetStreamSource(0,&vb,&offset,&stride)) && vb) vb->GetDesc(&d);
                    fprintf(pass_trace,"hose draw=%u vs=%016llx mesh=%d camera=%d active=%u thinner=%u weight=%g vb=%u usage=%x offset=%u stride=%u\n",
                        g_frame_draws,id,scene_draw!=nullptr,scene_draw?scene_draw->camera.flags:0,unsigned(active),
                        unsigned(h.thinner),h.weight,d.Size,d.Usage,offset,stride);
                }
            }
            const unsigned pairSlot=paired?scene::paired_slot(shader.pixelId,id):0;
            if (pairSlot && shader.pixelId==0xe948c28b67b14bf8ull && scene_draw &&
                (prim_type==D3DPT_TRIANGLELIST || prim_type==D3DPT_TRIANGLESTRIP) &&
                scene::remote::ribbon(num_verts) && prim_count==num_verts-2 &&
                g_shm.channel()->world_lighting && !collectingFluids.remote.gain) {
                render_ipc::FluidSource arc{};
                bool ok=scene::remote::capture(dev,base_vtx,min_vtx_idx,num_verts,scene_draw->world,arc);
                if (ok) {
                    tuning::tint(arc.rgb,tuning::electricColor);
                    arc.gain*=tuning::gain(tuning::electricity);
                    arc.radius*=tuning::gain(tuning::electricRange);
                    if(arc.radius>0) collectingFluids.remote=arc;
                }
                static unsigned hits{};
                if (pass_trace || hits++<8 || hits%120==0) {
                    if (!ok) {
                        Microsoft::WRL::ComPtr<IDirect3DVertexBuffer9> vb;
                        D3DVERTEXBUFFER_DESC desc{};
                        UINT off=0,stride=0;
                        if (SUCCEEDED(dev->GetStreamSource(0,&vb,&off,&stride)) && vb) {
                            vb->GetDesc(&desc);
                            auto p=skin::lookup(vb.Get());
                            log_line("NI_BEAM: size=%u usage=%x offset=%u stride=%u start=%d mapped=%u+%u valid=%d",
                                desc.Size,desc.Usage,off,stride,int(base_vtx+min_vtx_idx),
                                p?p->mappedStart:0,p?p->mappedBytes:0,p?p->rangeValid:-1);
                        }
                    }
                    log_line("NI_REMOTE: source=%u a=%.2f,%.2f,%.2f b=%.2f,%.2f,%.2f",ok,
                        arc.a[0],arc.a[1],arc.a[2],arc.b[0],arc.b[1],arc.b[2]);
                }
            }
            if (auto* falls=scene::falls_fragment(shader.pixelId,id,prim_count,num_verts,g_shm.channel()->world_lighting && tuning::enabled(tuning::falls))) {
                float offset[4]{};
                if (SUCCEEDED(dev->GetPixelShaderConstantF(23,offset,1)) && offset[0]>.282f && offset[0]<.287f) {
                    if (auto* program=fragment_shader(dev,falls)) {
                        activeFragment=falls;
                        kernel=program;
                    }
                }
            }
            if (paired ? pairSlot!=0 : id==scene::positionOnlyId) {
                if (auto* vertex=paired_shader(dev,pairSlot))
                    replacedVS=SUCCEEDED(dev->SetVertexShader(vertex));
            }
            if (paired && !projector && !glass && pass_trace)
                fprintf(pass_trace,"effectPair draw=%u vs=%016llx ps=%016llx kernel=%s paired=%u\n",
                    g_frame_draws,id,shader.pixelId,activeFragment,unsigned(replacedVS));
            if (projector && pass_trace) {
                float params[3][4]{};
                dev->GetPixelShaderConstantF(0,params[0],3);
                fprintf(pass_trace,"screenParams draw=%u mix=%f fade=%f gain=%f image=%f warp=%f\n",
                    g_frame_draws,params[0][0],params[0][1],params[0][3],params[1][0],params[2][0]);
                for (unsigned slot=0;slot<5;++slot) {
                    Microsoft::WRL::ComPtr<IDirect3DBaseTexture9> base;
                    Microsoft::WRL::ComPtr<IDirect3DTexture9> tex;
                    D3DSURFACE_DESC d{};
                    if (SUCCEEDED(dev->GetTexture(slot,&base)) && base && SUCCEEDED(base.As(&tex)))
                        tex->GetLevelDesc(0,&d);
                    DWORD u=0,v=0,filter=0,srgb=0;
                    dev->GetSamplerState(slot,D3DSAMP_ADDRESSU,&u);
                    dev->GetSamplerState(slot,D3DSAMP_ADDRESSV,&v);
                    dev->GetSamplerState(slot,D3DSAMP_MINFILTER,&filter);
                    dev->GetSamplerState(slot,D3DSAMP_SRGBTEXTURE,&srgb);
                    fprintf(pass_trace,"screenMap slot=%u size=%ux%u fmt=%u pool=%u usage=%x u=%u v=%u filter=%u srgb=%u id=%u\n",
                        slot,d.Width,d.Height,unsigned(d.Format),unsigned(d.Pool),d.Usage,u,v,filter,srgb,capture_tex_if_new(dev,slot));
                }
            }
            // The shared scene copy cannot supply fallback RGB for a split
            // projector. Run the full paired material in the current view.
            if (projector && !coop::splitPass && replacedVS && !published && !blend && scene_draw &&
                prim_type==D3DPT_TRIANGLELIST &&
                record_projector(dev,*scene_draw,base_vtx,min_vtx_idx,num_verts,start_idx,prim_count)) {
                dev->SetVertexShader(previousVS.Get());
                ++timings.shaded;
                return D3D_OK;
            }
            if (projector && pass_trace)
                fprintf(pass_trace,"projector draw=%u vs=%016llx ps=%016llx paired=%u published=%u\n",
                    g_frame_draws,id,shader.pixelId,unsigned(replacedVS),unsigned(published));
            if (glass) {
                if (pass_trace) {
                    fprintf(pass_trace,"glass draw=%u vs=%016llx ps=%016llx paired=%u published=%u\n",
                        g_frame_draws,id,shader.pixelId,unsigned(replacedVS),unsigned(published));
                    for (UINT slot=0;slot<6;++slot) {
                        Microsoft::WRL::ComPtr<IDirect3DBaseTexture9> base;
                        Microsoft::WRL::ComPtr<IDirect3DTexture9> tex;
                        D3DSURFACE_DESC desc{};
                        if (SUCCEEDED(dev->GetTexture(slot,&base)) && base && SUCCEEDED(base.As(&tex)))
                            tex->GetLevelDesc(0,&desc);
                        fprintf(pass_trace,"glassMap draw=%u slot=%u width=%u height=%u format=%u\n",
                            g_frame_draws,slot,desc.Width,desc.Height,UINT(desc.Format));
                    }
                }
            }
            if (paired && !replacedVS) kernel=nullptr;
        }
        // Only paired World color draws use these extra rows. Retain the
        // native displacement, animation, depth, shadow and glow programs.
        const bool forge=kernel && scene_draw && (!strcmp(activeFragment,"foundryArmor") ||
            !strcmp(activeFragment,"foundryArmorSingle") || !strcmp(activeFragment,"foundryDeckSingle") ||
            !strcmp(activeFragment,"foundryDeck") || !strcmp(activeFragment,"moltenLake"));
        float savedForge[5][4]{};
        bool boundForge=false;
        if (forge) {
            const auto* w=scene_draw->world;
            const auto* c=scene_draw->camera.camera_pos;
            const float rows[5][4]={{w[0],w[4],w[8],w[12]},{w[1],w[5],w[9],w[13]},{w[2],w[6],w[10],w[14]},
                {c[0],c[1],c[2],float(GetTickCount64()%60000)*.001f},{tuning::gain(tuning::lava),0,0,0}};
            boundForge=SUCCEEDED(dev->GetPixelShaderConstantF(37,savedForge[0],5)) &&
                       SUCCEEDED(dev->SetPixelShaderConstantF(37,rows[0],5));
            if (!boundForge) kernel=nullptr;
            if (pass_trace) fprintf(pass_trace,"foundry draw=%u kernel=%s bound=%u xyz=%.2f %.2f %.2f eye=%.2f %.2f %.2f\n",
                g_frame_draws,activeFragment,unsigned(boundForge),w[12],w[13],w[14],c[0],c[1],c[2]);
        }
        const bool reuseDepth=!depthControl && shader.depthCandidate && activeFragment==shader.fragment &&
            !replacedVS && depthBinding.matches(shader.owner,kernel);
#ifdef EM2DX_ALLY_TEST
        trace.setup=ticks();
#endif
        const bool ready=kernel && (reuseDepth || SUCCEEDED(dev->SetPixelShader(kernel)));
        if (boundForge && !ready) dev->SetPixelShaderConstantF(37,savedForge[0],5);
        if (ready) {
            if (reuseDepth && pacing_sample) ++drawGaps.zReuse;
            // Readbacks are opt-in on a single trace frame only.
            Microsoft::WRL::ComPtr<IDirect3DSurface9> pane;
            D3DSURFACE_DESC paneDesc{};
            if (glass && pass_trace && !glassCapture && DeleteFileW(L"em2dx_glass.flag") &&
                SUCCEEDED(dev->GetRenderTarget(0,&pane)) && pane && SUCCEEDED(pane->GetDesc(&paneDesc))) {
                glassCapture=true;
                compare_frame(dev,pane.Get(),paneDesc,false,g_stats.frame_index,true,"em2dx-glass-before.bmp");
            }
#ifdef EM2DX_ALLY_TEST
            trace.bound=ticks();
#endif
            auto submit=[&](UINT first) {return g_hook_dip.original<DrawIndexedPrimitive_t>()(
                dev,prim_type,base_vtx,min_vtx_idx,num_verts,first,prim_count);};
            HRESULT hr;
            if(shader.pixelId!=0x78bb837178b9856bull || prim_type!=D3DPT_TRIANGLELIST ||
               start_idx || base_vtx || min_vtx_idx || !scene::OpaqueHooks::resetReady() ||
               !decals.draw(dev,num_verts,prim_count,submit,hr))
                hr=submit(start_idx);
#ifdef EM2DX_ALLY_TEST
            trace.drawn=ticks();
#endif
            if (boundForge) dev->SetPixelShaderConstantF(37,savedForge[0],5);
            if (pass_trace && forge) fprintf(pass_trace,"foundryResult draw=%u kernel=%s hr=%08x\n",g_frame_draws,activeFragment,hr);
            if (!reuseDepth) dev->SetPixelShader(shader.owner);
            if (replacedVS) dev->SetVertexShader(previousVS.Get());
            if (pane && glassCapture)
                compare_frame(dev,pane.Get(),paneDesc,false,g_stats.frame_index,true,"em2dx-glass-after.bmp");
            if (pass_trace && paired && !projector && !glass)
                fprintf(pass_trace,"effectResult draw=%u kernel=%s bound=1 hr=%08x\n",g_frame_draws,activeFragment,hr);
            if (pass_trace && projector)
                fprintf(pass_trace,"projectorResult draw=%u kernel=%s hr=%08x\n",g_frame_draws,shader.fragment,hr);
            if (pass_trace && glass)
                fprintf(pass_trace,"glassResult draw=%u kernel=%s hr=%08x\n",g_frame_draws,shader.fragment,hr);
            if (pass_trace && shader.pixelId==0xe26dd200a9b2d047ull)
                fprintf(pass_trace,"coverage draw=%u kernel=%s position=%u hr=%08x\n",
                    g_frame_draws,shader.fragment,unsigned(replacedVS),hr);
            ++timings.fragments;
            if (SUCCEEDED(hr)) ++timings.shaded;
            else ++timings.fragmentFail;
            // Keep glow, particle and alpha timings comparable with the
            // former per-layer round trips. Never count failed submissions.
            if (SUCCEEDED(hr) && ((shader.transition&render_ipc::kGlow) ||
                (shader.transition&render_ipc::kParticle) || render_ipc::alpha_surface(shader.transition) ||
                render_ipc::scroll_surface(shader.transition)))
                timings.layer(shader.transition,ticks()-measure.start,true);
            if (shader.transition&render_ipc::kGlow) ++timings.glow;
            if (shader.transition==render_ipc::kPaintScreen) ++timings.paint_screens;
            else if (shader.transition==0xe0800000u) ++timings.accumulate;
            else if (shader.transition&render_ipc::kHose) { ++timings.fragmentHose; ++timings.hose; }
            else if (shader.transition&render_ipc::kParticle) { ++timings.fragmentParticles; ++timings.particles; }
            else if (render_ipc::depth_layer(shader.transition)) ++timings.fragmentDepth;
            else if (shader.transition==512) ++timings.edge;
            else if (shader.transition==1024) ++timings.outline;
            else if (shader.transition==8192) ++timings.distort;
            else if (shader.transition==render_ipc::kSketch) ++timings.sketch;
            return hr;
        }
        if (replacedVS) dev->SetVertexShader(previousVS.Get());
        if (pass_trace && paired && !projector && !glass)
            fprintf(pass_trace,"effectResult draw=%u kernel=%s bound=0 vertex=%u\n",
                g_frame_draws,shader.fragment,unsigned(replacedVS));
        ++timings.fragmentFail;
    }
    // A fullscreen pass carries its own clip-space transform and may run outside NiMesh.
    static constexpr auto screenDraw=[] {
        render_ipc::SceneDrawCmd dc{};
        dc.camera.flags=1;
        return dc;
    }();
    const auto* layerDraw=shader.transition==render_ipc::kPaintScreen ? (prim_count==2?&screenDraw:nullptr) : scene_draw;
    if ((render_ipc::scroll_surface(shader.transition) || shader.transition==render_ipc::kPaintScreen || shader.transition==512 || shader.transition==1024 || shader.transition==8192 || shader.transition==render_ipc::kSketch || (shader.transition&render_ipc::kHose) || render_ipc::alpha_surface(shader.transition) || (shader.transition&(render_ipc::kGlow|render_ipc::kParticle))) && layerDraw &&
        prim_type==D3DPT_TRIANGLELIST && prim_count && final_pair!=PairStage::Retail) {
        auto start=ticks();
#ifdef EM2DX_ALLY_TEST
        EffectTrace trace{&shader,start};
#endif
        bool ok=transition_layer(dev,*layerDraw,shader.transition,base_vtx,min_vtx_idx,num_verts,start_idx,prim_count);
        const auto elapsed=ticks()-start;
        timings.effects+=elapsed;
        timings.layer(shader.transition,elapsed);
        ++timings.attempts;
        if (ok) {
            ++timings.shaded;
            if (render_ipc::scroll_surface(shader.transition)) ++timings.scroll_layers;
            else if (shader.transition==render_ipc::kPaintScreen) ++timings.paint_screens;
            else if (shader.transition==512) ++timings.edge;
            else if (shader.transition==8192) ++timings.distort;
            else if (shader.transition==render_ipc::kSketch) ++timings.sketch;
            else if ((shader.transition&render_ipc::kHose)) ++timings.hose;
            else if (render_ipc::alpha_surface(shader.transition)) ++timings.alpha_masks;
            else if (shader.transition&render_ipc::kGlow) ++timings.glow;
            else if (shader.transition&render_ipc::kParticle) {
                ++timings.particles;
                if (shader.transition&render_ipc::kSoft) ++timings.soft_particles;
            } else ++timings.outline;
        }
        if (timings.attempts<=2) log_line("NI_EFFECT: program=%u native=%d prim=%u",shader.transition,ok,prim_count);
        if (ok) return D3D_OK;
    }
    if (published)
        return g_hook_dip.original<DrawIndexedPrimitive_t>()(dev,prim_type,base_vtx,min_vtx_idx,num_verts,start_idx,prim_count);
    DWORD write = 0;
    const auto beforeCapture=g_recorded_draws;
    scene::DrawFlag<D3DRS_ALPHATESTENABLE> firstAlpha;
    auto* audit=pass_trace?&readAudit:nullptr;
    // Character body positions are CPU-skinned before submission.
    const bool actor=scene_target && scene_draw && !strncmp(shader.name,"Gen3_Char_",10) &&
        g_shm.live() && g_shm.channel()->world_lighting;
    const bool vca=shader.vcaVS && worldGrounding;
    const bool kon1=shader.kon1VS && worldGrounding;
    // DEC 5 exit. The four Flash_DL main passes share samplers, but their
    // vertex preshaders store the scroll phase in different registers.
    // Keep the separate bloom-only pass and the Dragon's armour untouched.
    const auto flash=scene::exitFlash(shader.pixelId);
    bool marquee=false;
    unsigned flashMaps[5]{};
    float flashRows[3][4]{};
    if (flash.vertex && worldGrounding && !published && !blend && scene_draw &&
        prim_type==D3DPT_TRIANGLELIST && prim_count==1120 && paired_scene_vertex(dev,flash.vertex)) {
        flashMaps[0]=capture_tex_if_new(dev,0);
        const auto* arena=g_tex_arena.get();
        if (arena && flashMaps[0] && flashMaps[0]<=render_ipc::kMaxTexAssets) {
            auto& tex=arena->textures[flashMaps[0]-1];
            if (tex.width==512 && tex.height==64 && tex.format==render_ipc::TexFormat::BC3 &&
                tex.data_bytes>=32768 && tex.data_offset<=render_ipc::kTexDataBytes-32768 &&
                scene::exitBulbs(arena->data+tex.data_offset)) {
                float tile[4]{};
                marquee=SUCCEEDED(dev->GetVertexShaderConstantF(flash.uv,flashRows[1],2)) &&
                    SUCCEEDED(dev->GetVertexShaderConstantF(flash.phase,flashRows[0],1)) &&
                    SUCCEEDED(dev->GetPixelShaderConstantF(flash.tile,tile,1));
                flashRows[0][2]=tile[0];
                for(unsigned slot=1;marquee && slot<5;++slot)
                    marquee=(flashMaps[slot]=capture_tex_if_new(dev,slot))!=0;
            }
        }
    }
    if (!published && (shader.supported || actor || vca || kon1 || marquee) && !blend && scene_draw && !shader.auxiliary && prim_type == D3DPT_TRIANGLELIST && prim_count &&
        g_recorded_draws < render_ipc::kMaxDrawCommands &&
        SUCCEEDED(dev->GetRenderState(D3DRS_COLORWRITEENABLE,&write)) && (write&7) ) {
        if (!writing) writing = g_shm.begin_write(g_stats.frame_index % render_ipc::kRingSlots);
        const bool prop=render_ipc::prop_surface(shader.flags);
        const bool vertexColor=shader.flags==render_ipc::kVertexColor;
        uint32_t id = writing && (!vertexColor || paired_scene_vertex(dev,scene::vertexColorVS)) &&
            (!kon1 || paired_scene_vertex(dev,shader.kon1VS)) &&
            (!shader.fadeVS || paired_scene_vertex(dev,shader.fadeVS)) && (!vca || vca_vertex(dev,shader.vcaVS)) ?
            capture_mesh_if_new(dev,(prop || vertexColor)?shader.flags:0,-1,actor,prop && scene::prop_kind(shader.prop)==8,{start_idx,prim_count*3,base_vtx}) : 0;
        uint32_t vcaTextures[8];
        scene::Kon1Bindings kon1Bindings;
        if (id && kon1 && !kon1Bindings.capture(shader.kon1Tint,
                [&](UINT slot){return capture_tex_if_new(dev,slot);},
                [&](UINT reg,float* tint){return SUCCEEDED(dev->GetPixelShaderConstantF(reg,tint,1));}))
            id=0;
        if (id && vca) {
            for (UINT slot=0;slot<8;++slot) {
                vcaTextures[slot]=capture_tex_if_new(dev,slot);
                if (!vcaTextures[slot]) { id=0; break; }
            }
        }
        if (id) {
            auto& cmd = writing->draws[g_recorded_draws++];
            cmd = *scene_draw;
            cmd.mesh_hash = id;
            cmd.start_index = start_idx;
            cmd.index_count = prim_count*3;
            cmd.base_vertex = base_vtx;
            auto state = [&](D3DRENDERSTATETYPE key) {
                DWORD value = 0;
                dev->GetRenderState(key,&value);
                return value;
            };
            cmd.color_mask = write & 15;
            cmd.srgb = state(D3DRS_SRGBWRITEENABLE) ? 1 : 0;
            IDirect3DSurface9* target = nullptr;
            if (SUCCEEDED(dev->GetRenderTarget(0,&target)) && target) {
                cmd.target = reinterpret_cast<uintptr_t>(target);
                target->Release();
            }
            cmd.cull = state(D3DRS_CULLMODE);
            cmd.depth = (state(D3DRS_ZENABLE)?1:0) | (state(D3DRS_ZWRITEENABLE)?2:0) | (state(D3DRS_ZFUNC)<<2);
            // A fragment or transition may have tried an intervening draw.
            if (firstBlend.again(dev,!readControl && !shader.fragment && !shader.transition,audit)) {
                cmd.material_kind = render_ipc::MaterialKind::Transparent;
                cmd.blend = state(D3DRS_SRCBLEND) | (state(D3DRS_DESTBLEND)<<8);
            }
            firstAlpha.sample(dev);
            if (firstAlpha.value) {
                // D3DCMP_NEVER..ALWAYS -> NiAlphaProperty TEST_NEVER..ALWAYS
                static constexpr unsigned test[] = {0,7,1,2,3,4,5,6,0};
                cmd.surface.alpha_flags = (cmd.surface.alpha_flags & ~0x1e00u) | 512 |
                    (test[state(D3DRS_ALPHAFUNC)%9]<<10);
                cmd.surface.alpha_ref = state(D3DRS_ALPHAREF);
            }
            cmd.surface.shader_flags = actor?1:shader.flags;
            if (actor) {
                cmd.material_kind=render_ipc::MaterialKind::ActorCaster;
                if (coop::fluidPane==1 || coop::fluidPane==2) cmd.view_mask=uint8_t(coop::fluidPane);
                cmd.surface.alpha_flags=0;
                cmd.surface.light_count=0;
                cmd.depth=3|(4<<2);
            }
            const bool world=g_shm.live() && g_shm.channel()->world_lighting;
            if (shader.shadow>=0 && !world) {
                if (!shadow_attempted && g_shm.wants_scene())
                    capture_shadow(dev,shader.shadow);
                if (shadow_width) cmd.surface.shader_flags|=128;
            }
            shader.spec.read(dev,cmd.surface.harmonics,!readControl,audit);
            if (shader.spec.active) cmd.surface.shader_flags|=256;
            if (actor || (shader.flags & 1)) {
                // Only the identified retail ear-skinning program uses this palette.
                // Its preshader outputs right-ear rows followed by left minus right.
                constexpr auto ear=[](std::string_view code) {
                    return code.find("MickeyEarTransformLeftPlayer1")!=code.npos &&
                           code.find("MickeyEarSkinning.fxh")!=code.npos;
                };
                bool usesEars;
                if (scene::vertex_metadata<ear>(dev,usesEars) && usesEars &&
                    SUCCEEDED(dev->GetVertexShaderConstantF(0,cmd.ear_rows[0],6)))
                    cmd.surface.shader_flags|=64;
                if (actor) {
                    // Bind the color-pass material only. Earlier character
                    // passes can have the same filename with a depth texture.
                    if (ink!=scene::ActorInk::None) {
                        unsigned sampler=0;
                        if (ink==scene::ActorInk::Indelible) {
                            DWORD u=0,v=0,filter=0;
                            if (SUCCEEDED(dev->GetSamplerState(3,D3DSAMP_ADDRESSU,&u)) &&
                                SUCCEEDED(dev->GetSamplerState(3,D3DSAMP_ADDRESSV,&v)) &&
                                SUCCEEDED(dev->GetSamplerState(3,D3DSAMP_MINFILTER,&filter)) &&
                                (u==D3DTADDRESS_WRAP || u==D3DTADDRESS_CLAMP) &&
                                (v==D3DTADDRESS_WRAP || v==D3DTADDRESS_CLAMP))
                                sampler=100+(u==D3DTADDRESS_CLAMP)+2*(v==D3DTADDRESS_CLAMP)+4*(filter==D3DTEXF_POINT);
                        }
                        auto read=[&](UINT reg,float* dst,UINT count) {
                            return SUCCEEDED(dev->GetPixelShaderConstantF(reg,dst,count));
                        };
                        const bool alpha=firstAlpha.valid && (!firstAlpha.value ||
                            scene::ink_alpha_pass(true,state(D3DRS_ALPHAFUNC),cmd.surface.alpha_ref));
                        const bool ok=alpha && !cmd.blend &&
                            ((inkVS==scene::inkEarVS)==bool(cmd.surface.shader_flags&64)) &&
                            scene::capture_ink(cmd,ink,read,[&](UINT slot){return capture_tex_if_new(dev,slot);},sampler);
                        if (!ok) cmd.material_hash=0;
                        const auto& params=cmd.surface.harmonics[0];
                        if (pass_trace) fprintf(pass_trace,"actorInk draw=%u type=%u captured=%d phase=%.6f offset=%.6f envSampler=%u maps=%llx threshold=%u\n",
                            g_frame_draws,unsigned(ink),ok,params[0],params[1],sampler,cmd.material_hash,cmd.surface.emission_texture);
                        static unsigned loggedInk[3][2]{};
                        if (loggedInk[unsigned(ink)][ok]++<8)
                            log_line("NI_INK: mesh=%u type=%u captured=%d phase=%.6f offset=%.6f envSampler=%u maps=%llx threshold=%u",
                                id,unsigned(ink),ok,params[0],params[1],sampler,cmd.material_hash,cmd.surface.emission_texture);
                    } else if (shader.actorColor && shader.normal && shader.specular) {
                        cmd.material_hash=capture_tex_if_new(dev,0);
                        cmd.material_hash|=uint64_t(capture_tex_if_new(dev,1))<<16;
                        cmd.material_hash|=uint64_t(capture_tex_if_new(dev,2))<<32;
                    }
                    if (shader.actorColor && (cmd.surface.shader_flags&64)) {
                        sawEarActor=true;
                        if (cmd.index_count==25344 && !base_vtx && !start_idx)
                            art::localJump.store(ink_launch(cmd.world+12),std::memory_order_relaxed);
                    }
                    if (clothProbe.active() && shader.actorColor && (cmd.surface.shader_flags&64) &&
                        id && id<=render_ipc::kMaxMeshAssets && num_verts==skin::ClothPose::count &&
                        prim_count*3==skin::ClothPose::indices && !start_idx && !base_vtx && !min_vtx_idx) {
                        if (auto* arena=g_arena.get()) {
                            const auto& m=arena->meshes[id-1];
                            if (m.vb_stride==56 && m.vb_bytes==56*num_verts)
                                clothProbe.emit(cmd,arena->data+m.vb_data_offset);
                        }
                    }
                    if (curveProbe.active() && shader.actorColor && (cmd.surface.shader_flags&64) &&
                        !start_idx && !base_vtx && !min_vtx_idx && id<=render_ipc::kMaxMeshAssets) {
                        auto* arena=g_arena.get();
                        if (arena) curveProbe.observe(dev,resource_id,uint32_t(scene::current_mesh(dev)),
                            num_verts,prim_count*3,&arena->meshes[id-1],arena->data,cmd.object_clip,cmd.ear_rows[0]);
                    }
                    ++timings.casterCount;
                    static unsigned logged=0;
                    if (logged++<8) log_line("NI_SKIN: mesh=%u indices=%u ears=%u maps=%llx shader=%s",id,cmd.index_count,cmd.surface.shader_flags&64,cmd.material_hash,shader.name);
                    return g_hook_dip.original<DrawIndexedPrimitive_t>()(dev,prim_type,base_vtx,min_vtx_idx,num_verts,start_idx,prim_count);
                }
                // This shader's preshader computes the constant SH band in c0.x..c2.x.
                // Read c0..34 under a single device lock.
                float regs[35][4]{};
                if (FAILED(dev->GetPixelShaderConstantF(0,regs[0],35))) {
                    // Discard the reserved command before falling back to native color.
                    --g_recorded_draws;
                    return g_hook_dip.original<DrawIndexedPrimitive_t>()(dev,prim_type,base_vtx,min_vtx_idx,num_verts,start_idx,prim_count);
                }
                for (unsigned j=0;j<3;++j) cmd.surface.harmonics[0][j]=regs[j][0];
                memcpy(cmd.surface.harmonics[1],regs[23],8*sizeof(regs[0]));
                for (unsigned i=0;i<4;++i) cmd.surface.lights[3].color[i]=regs[31+i][0];
                memcpy(cmd.surface.lights[3].vector,regs[21],1*sizeof(regs[0]));
                memcpy(cmd.surface.lights[3].attenuation,regs[22],1*sizeof(regs[0]));
                memcpy(cmd.surface.lights[0].attenuation,regs[19],1*sizeof(regs[0]));
                memcpy(cmd.surface.lights[1].attenuation,regs[20],1*sizeof(regs[0]));
                for (unsigned i=0;i<3;++i) {
                    auto& light = cmd.surface.lights[i];
                    memcpy(light.vector,regs[12+2*i],1*sizeof(regs[0]));
                    memcpy(light.color,regs[13+2*i],1*sizeof(regs[0]));
                }
            }
            if (cmd.object_clip[3] || cmd.object_clip[7] || cmd.object_clip[11]) ++timings.projected;
            cmd.material_hash = (vertexColor || vca || kon1)?0:capture_tex_if_new(dev,0);
            DWORD srgb = 0;
            if (SUCCEEDED(dev->GetSamplerState(0,D3DSAMP_SRGBTEXTURE,&srgb)) && srgb) cmd.srgb |= 2;
            if (vertexColor) {
                cmd.surface.light_count=0;
                cmd.surface.alpha_flags=0;
                cmd.map_mask=0;
            } else if (marquee) {
                cmd.surface.shader_flags=0x104;
                cmd.material_hash=flashMaps[0] | (uint64_t(flashMaps[1])<<16) |
                    (uint64_t(flashMaps[2])<<32) | (uint64_t(flashMaps[3])<<48);
                cmd.surface.emission_texture=flashMaps[4];
                memcpy(cmd.surface.harmonics[4],flashRows,sizeof(flashRows));
                cmd.surface.harmonics[7][2]=13;
                if(pass_trace) fprintf(pass_trace,"DEC5 marquee draw=%u phase=%g,%g tiling=%g\n",
                    g_frame_draws,flashRows[0][0],flashRows[0][1],flashRows[0][2]);
            } else if (vca) {
                scene::packVcaEmissive(cmd,vcaTextures);
                if (pass_trace) fprintf(pass_trace,"vca draw=%u vertex=%llx pixel=%llx masks=%u,%u emissive=%u\n",
                    g_frame_draws,shader.vcaVS,shader.pixelId,vcaTextures[4],vcaTextures[5],vcaTextures[7]);
            } else if (kon1) {
                kon1Bindings.pack(cmd);
                if (pass_trace) fprintf(pass_trace,"kon1 draw=%u vertex=%llx pixel=%llx tint=c%d mask=%u\n",
                    g_frame_draws,shader.kon1VS,shader.pixelId,shader.kon1Tint,kon1Bindings.maps[2]);
            } else if (prop) {
                cmd.material_hash|=uint64_t(capture_tex_if_new(dev,1))<<16;
                const int kind=scene::prop_kind(shader.prop);
                if (kind>=2) cmd.material_hash|=uint64_t(capture_tex_if_new(dev,kind==8?3:2))<<32;
                if (kind>=5) cmd.surface.emission_texture=capture_tex_if_new(dev,kind==8?2:3);
                if (!prop_constants(dev,shader.prop,cmd) || (!world && !shadow_width))
                    cmd.camera.flags=0;
                else scene::attach_prop_nodes(cmd,scene_draw->surface);
                if (!firstAlpha.again(dev,!readControl,audit)) cmd.surface.alpha_flags&=~512u;
            } else if (shader.fadeVS) {
                // Vertex alpha blends shaded RGB toward fadeToColor before grounding.
                cmd.material_hash|=uint64_t(capture_tex_if_new(dev,1))<<16;
                cmd.surface.harmonics[7][2]=10;
                if (pass_trace) fprintf(pass_trace,"fade draw=%u vertex=%llx pixel=%llx tint=c%d\n",
                    g_frame_draws,shader.fadeVS,shader.pixelId,shader.fadeColor);
                if (FAILED(dev->GetPixelShaderConstantF(shader.fadeColor,cmd.surface.harmonics[6],1)))
                    cmd.camera.flags=0;
            } else if (shader.extra!=scene::ExtraSurface::None) {
                auto& surface=cmd.surface;
                using Extra=scene::ExtraSurface;
                if (shader.extra!=Extra::InteriorTint)
                    cmd.material_hash|=uint64_t(capture_tex_if_new(dev,1))<<16;
                if (shader.extra==Extra::Interior || shader.extra==Extra::InteriorTint) {
                    // The noise coordinates come from the projected clip position
                    // and two animated offsets computed by the VS preshader.
                    dev->GetPixelShaderConstantF(0,surface.harmonics[0],shader.extra==Extra::Interior?4:5);
                    dev->GetVertexShaderConstantF(4,surface.harmonics[5],1);
                    for (unsigned stage=0;stage<2;stage++) {
                        DWORD filter=0,u=0,v=0;
                        dev->GetSamplerState(stage,D3DSAMP_MINFILTER,&filter);
                        dev->GetSamplerState(stage,D3DSAMP_ADDRESSU,&u);
                        dev->GetSamplerState(stage,D3DSAMP_ADDRESSV,&v);
                        surface.harmonics[6][2*stage]=filter==D3DTEXF_POINT;
                        surface.harmonics[6][2*stage+1]=u==D3DTADDRESS_CLAMP && v==D3DTADDRESS_CLAMP;
                    }
                } else {
                    cmd.material_hash|=uint64_t(capture_tex_if_new(dev,2))<<32;
                    if (shader.extra!=Extra::Stencil) surface.emission_texture=capture_tex_if_new(dev,3);
                }
                if (shader.extra==Extra::EnvMask || shader.extra==Extra::EnvEmissive) {
                    dev->GetPixelShaderConstantF(shader.viewRows,surface.harmonics[4],2);
                    dev->GetPixelShaderConstantF(shader.extra==Extra::EnvMask?shader.envTint:shader.emissiveColour,surface.harmonics[6],1);
                }
                if (!firstAlpha.again(dev,!readControl,audit)) surface.alpha_flags&=~512u;
                surface.harmonics[7][2]=float(unsigned(shader.extra));
                if (shader.extra==Extra::Stencil) {
                    DWORD u=0,v=0,minify=0,mag=0,mip=0,aniso=1,level=0,bias=0,border=0;
                    auto read=[&](D3DSAMPLERSTATETYPE state,DWORD& out) {
                        return SUCCEEDED(dev->GetSamplerState(2,state,&out));
                    };
                    if (read(D3DSAMP_ADDRESSU,u) && read(D3DSAMP_ADDRESSV,v) &&
                        read(D3DSAMP_MINFILTER,minify) && read(D3DSAMP_MAGFILTER,mag) &&
                        read(D3DSAMP_MIPFILTER,mip) && read(D3DSAMP_MAXMIPLEVEL,level) &&
                        read(D3DSAMP_MIPMAPLODBIAS,bias) &&
                        ((minify!=D3DTEXF_ANISOTROPIC && mag!=D3DTEXF_ANISOTROPIC) || read(D3DSAMP_MAXANISOTROPY,aniso)) &&
                        ((u!=D3DTADDRESS_BORDER && v!=D3DTADDRESS_BORDER) || read(D3DSAMP_BORDERCOLOR,border))) {
                        DWORD bits=u|(v<<3)|(minify<<6)|(mag<<8)|(mip<<10)|
                            ((std::min)(level,15ul)<<12)|(((std::clamp)(aniso,1ul,16ul)-1)<<16);
                        auto& row=surface.harmonics[6];
                        memcpy(&row[0],&border,4);
                        row[1]=float(bits);
                        row[2]=6;
                        memcpy(&row[3],&bias,4);
                        if (pass_trace) fprintf(pass_trace,"cutout draw=%u u=%u v=%u min=%u mag=%u mip=%u aniso=%u level=%u bias=%g\n",
                            g_frame_draws,u,v,minify,mag,mip,aniso,level,row[3]);
                    }
                }
                const bool floorMetal=shader.extra==Extra::FloorMetal || shader.extra==Extra::FloorCheap;
                if (shader.extra==Extra::Metal || floorMetal) {
                    if (!floorMetal) dev->GetPixelShaderConstantF(shader.viewRows,surface.harmonics[4],2);
                    dev->GetPixelShaderConstantF(shader.diffuseStrength,surface.harmonics[6],1);
                }
                if (floorMetal || shader.extra==Extra::Metal || shader.extra==Extra::EnvMask || shader.extra==Extra::EnvEmissive) {
                    const unsigned slot=(floorMetal || shader.extra==Extra::Metal)?3:2;
                    DWORD u=0,v=0,filter=0;
                    // These variants use at most RGB from row 6. Negative Y
                    // on the sphere map makes wrap and clamp visibly different.
                    surface.harmonics[6][3]=0;
                    if (SUCCEEDED(dev->GetSamplerState(slot,D3DSAMP_ADDRESSU,&u)) &&
                        SUCCEEDED(dev->GetSamplerState(slot,D3DSAMP_ADDRESSV,&v)) &&
                        SUCCEEDED(dev->GetSamplerState(slot,D3DSAMP_MINFILTER,&filter)) &&
                        (u==D3DTADDRESS_WRAP || u==D3DTADDRESS_CLAMP) &&
                        (v==D3DTADDRESS_WRAP || v==D3DTADDRESS_CLAMP))
                        surface.harmonics[6][3]=float(100+(u==D3DTADDRESS_CLAMP)+
                            2*(v==D3DTADDRESS_CLAMP)+4*(filter==D3DTEXF_POINT));
                    if (pass_trace)
                        fprintf(pass_trace,"sphere draw=%u slot=%u u=%u v=%u filter=%u strength=%.4f\n",
                            g_frame_draws,slot,u,v,filter,surface.harmonics[6][0]);
                }
                if (floorMetal && !world && !floor_constants(dev,shader,cmd)) cmd.camera.flags=0;
            } else if (shader.flags & render_ipc::kEmission) {
                cmd.material_hash |= uint64_t(capture_tex_if_new(dev,1))<<16;
                cmd.material_hash |= uint64_t(capture_tex_if_new(dev,2))<<32;
                auto& surface=cmd.surface;
                float tiling[4]{};
                // This specific PS preshader writes the U/V scroll offsets to c0.xy.
                if (SUCCEEDED(dev->GetPixelShaderConstantF(0,surface.harmonics[4],1)) &&
                    SUCCEEDED(dev->GetPixelShaderConstantF(shader.tiling,tiling,1)) &&
                    emission_tint(dev,surface.harmonics[5])) {
                    surface.harmonics[4][2]=tiling[0];
                    surface.emission_texture=capture_tex_if_new(dev,3);
                }
            } else if (shader.flags & 8) {
                cmd.material_hash |= uint64_t(capture_tex_if_new(dev,2))<<16;
                if (shader.flags & 16) cmd.material_hash |= uint64_t(capture_tex_if_new(dev,4))<<32;
                // s0/s2 are pigments, s1/s3 are their tangent normals.
                // The projection packer preserves s3 when it attaches a mask.
                if (world && !(shader.flags&32)) {
                    cmd.surface.emission_texture=capture_tex_if_new(dev,1);
                    auto secondNormal=capture_tex_if_new(dev,3);
                    cmd.material_hash |= uint64_t(secondNormal)<<48;
                    cmd.surface.harmonics[7][0]=secondNormal && cmd.surface.emission_texture ? 1.f : 0.f;
                    cmd.surface.harmonics[7][1]=strstr(shader.name,"2UV") ? 1.f : 0.f;
                }
            } else {
                if (shader.normal || (cmd.map_mask & (1u<<6))) cmd.material_hash |= uint64_t(capture_tex_if_new(dev,1))<<16;
                if (shader.specular || (cmd.map_mask & (1u<<3))) cmd.material_hash |= uint64_t(capture_tex_if_new(dev,2))<<32;
            }
            if (!marquee && mask.frame==g_stats.frame_index && mask.draw+1==g_frame_draws &&
                mask.mesh && mask.mesh==scene::current_mesh(dev) && mask.target && mask.target==cmd.target &&
                mask.prim==prim_count && mask.first==start_idx && mask.base==base_vtx && mask.draw) {
                if (!mask.texture) {
                    --g_recorded_draws;
                } else {
                    render_ipc::attach_projection(cmd,uint16_t(mask.texture));
                    cmd.surface.projection_samplers(mask.sampler);
                    if (pass_trace) fprintf(pass_trace,"paintSampler draw=%u program=%x s0=%u s1=0\n",
                        g_frame_draws,cmd.surface.shader_flags,cmd.surface.depth_source);
                    memcpy(cmd.ear_rows,mask.rows,sizeof(cmd.ear_rows));
                    mask.sampling.store(cmd);
                    if (pass_trace) fprintf(pass_trace,"maskSampling draw=%u level=%u bias=%.5f border=%08x\n",
                        g_frame_draws,mask.sampling.level,mask.sampling.bias,mask.sampling.border);
                    if (prop) cmd.surface.harmonics[8][3]=mask.rows[6][0];
                    else memcpy(cmd.surface.harmonics[8],mask.rows[6],16);
                    ++timings.mask;
                }
            }
            if (!((g_stats.frame_index+1)%120) && g_recorded_draws==1)
                log_line("NI_DRAW: maps=%x alpha=%x diffuse=%.3f lights=%u viewport=%.2f,%.2f",
                    cmd.map_mask,cmd.surface.alpha_flags,cmd.surface.diffuse[0],cmd.surface.light_count,
                    cmd.camera.viewport[2],cmd.camera.viewport[3]);
        }
    }

    if (coverage.active && g_recorded_draws>beforeCapture && writing && write==15 &&
        scene::StaticColorRoute::material(writing->draws[beforeCapture],shader.pixelId))
        coverage.mark(dev,shader,writing->draws[beforeCapture],base_vtx,min_vtx_idx,num_verts,start_idx,prim_count);
    if (pass_trace && scene_draw && !blend && !shader.auxiliary) {
        if (g_recorded_draws>beforeCapture && writing) {
            const auto& draw=writing->draws[beforeCapture];
            trace_projection(pass_trace,dev,g_frame_draws,draw);
            Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vertex;
            if (SUCCEEDED(dev->GetVertexShader(&vertex)) && vertex)
                fprintf(pass_trace,"pair draw=%u name=%s pixel=%016llx vertex=%016llx flags=%x mode=%g layer=%g alpha=%x tracked=%d\n",
                    g_frame_draws,shader.name,shader.pixelId,scene::vertex_program(dev,vertex.Get()),
                    draw.surface.shader_flags,draw.surface.harmonics[7][2],draw.surface.harmonics[7][1],
                    draw.surface.alpha_flags,trackedScenery(draw.mesh_hash));
            if (shader.prop>=0)
                fprintf(pass_trace,"prop draw=%u variant=%d mode=%u lights=%u camera=%u opacity=%.4f\n",
                    g_frame_draws,shader.prop,draw.surface.vertex_mode,draw.surface.light_count,draw.camera.flags,
                    scene::prop_kind(shader.prop)==8?draw.surface.lights[1].color[3]:1.f);
            fprintf(pass_trace,"route draw=%u scene mesh=%llu flags=%x tex=%llx extra=%u layered=%d\n",
                g_frame_draws,(unsigned long long)draw.mesh_hash,draw.surface.shader_flags,
                (unsigned long long)draw.material_hash,draw.surface.emission_texture,
                (draw.surface.shader_flags&12)==12 && (!(draw.surface.shader_flags&4096) || render_ipc::projected_layer_normal(draw)) && draw.surface.harmonics[7][0]==1);
        } else fprintf(pass_trace,"route draw=%u missed %s reason=%s\n",g_frame_draws,shader.name,
            !(shader.supported || actor || vca || kon1)?"program":!(write&7)?"state":"asset");
    }
    // Gamebryo's Z pass has already populated the shared depth buffer.
    // The matched color passes have no other outputs on X8R8G8B8. Preserve
    // every depth, alpha, stencil, masked, blend and offscreen draw.
    // Only hand over this pass if every vertex stream is tracked. A managed
    // stream can carry morph output even with no D3DUSAGE_DYNAMIC flag.
    const bool canSkipDraw=writing && g_recorded_draws>beforeCapture &&
        ((staticColor.eligible(writing->draws[beforeCapture],shader.pixelId) &&
          trackedScenery(writing->draws[beforeCapture].mesh_hash) &&
          paired_scene_vertex(dev,scene::staticVertexFor(shader.pixelId))) ||
         (!coverage.active && !shader.auxiliary && !shader.inlineShells && !shader.transition &&
          staticColor.eligibleOpaque(writing->draws[beforeCapture])));
    if (canSkipDraw) {
        DWORD stencil=1;
        Microsoft::WRL::ComPtr<IDirect3DSurface9> extra;
        if (SUCCEEDED(dev->GetRenderState(D3DRS_STENCILENABLE,&stencil)) && !stencil &&
            !firstAlpha.again(dev,!readControl && !coverage.active,audit,true) &&
            dev->GetRenderTarget(1,&extra)==D3DERR_NOTFOUND) {
            ++staticColor.owned;
            staticColor.lastOwnedProgram=shader.pixelId;
            if (pass_trace) fprintf(pass_trace,"staticColor draw=%u owner=world\n",g_frame_draws);
            return D3D_OK;
        }
    }
    Sample draw_time{timings.original};
    auto orig = g_hook_dip.original<DrawIndexedPrimitive_t>();
    return orig ? orig(dev, prim_type, base_vtx, min_vtx_idx, num_verts, start_idx, prim_count) : D3D_OK;
}

// Record complete Present-to-Present intervals. CPU spans overlap (mesh,
// reply and upload are inside bridge), so never total all the columns.
// Keep disk writes outside the measured window and keep misses in the data.
static void frame_trace(IDirect3DDevice9* dev) {
    struct Row {
        uint64_t frame;
        float dt,bridge,mesh,skin,helper,upload,present,fx;
        unsigned draws,lit,miss,checks,mismatches;
        float firstDip,tailOriginal,transfer;
        unsigned cachedDraws;
        unsigned long long threadCycles;
        float unwrap,execute,giveBack;
        float gapsBefore,gapsAfter,afterLastDip,maxGap;
        unsigned nextDip,dips,owned,control;
        float snapshot,engineMesh,meshIndexed,depthEngine,depthIndexed;
        unsigned submissions,depthSubmissions,zDraws;
        float zGap,zBridge;
        unsigned zReuse,zControl,readControl;
        float presentSetup;
        SimulationLandmarks sim;
        scene::VisibilityQueries query;
        float queryMs,retryMs;
        unsigned retryBudget;
        float prepareFence,unwrapColor;
        unsigned twoSlots,slot;
    };
    static Row rows[1200];
    static bool trial=false;
    static unsigned limit=0;
    static unsigned count=0;
    static bool active=false;
    static RenderTimes previous{};
    static ULONG64 lastCycles=0;
    static DWORD lastThread=0;
    ULONG64 cycles=0;
    if (!active) {
        bool measurable=drew_opaque;
#if defined(EM2DX_ALLY_TEST) && defined(EM2DX_TRAVEL_TEST) && defined(EM2DX_NET_TEST)
        // Capture the same counters in the isolated native-render control.
        measurable|=em2dx::twinTest() && !g_arena.is_open();
#endif
        if (!measurable || g_stats.frame_index%30 || !captureRequests.available || !DeleteFileW(L"em2dx_pacing.flag")) return;
        active=true;
        pacing_sample=1;
        enable_simulation_landmarks(true);
        trial=DeleteFileW(L"em2dx_retry_ab.flag")!=FALSE;
        if (DeleteFileW(L"em2dx_visibility.flag") || trial)
            log_line("NI_VISIBILITY: observing=%d",scene::VisibilityProbe::install(dev));
        compareStatic=GetFileAttributesW(L"em2dx_compare_static.flag")!=INVALID_FILE_ATTRIBUTES;
        compareDepth=GetFileAttributesW(L"em2dx_depth_ab.flag")!=INVALID_FILE_ATTRIBUTES;
        disableDepthReuse=GetFileAttributesW(L"em2dx_depth_control.flag")!=INVALID_FILE_ATTRIBUTES;
        compareHandoff=GetFileAttributesW(L"em2dx_handoff_ab.flag")!=INVALID_FILE_ATTRIBUTES;
        compareReads=GetFileAttributesW(L"em2dx_reads_ab.flag")!=INVALID_FILE_ATTRIBUTES;
        disableReads=GetFileAttributesW(L"em2dx_reads_control.flag")!=INVALID_FILE_ATTRIBUTES;
        count=0;
    } else {
        QueryThreadCycleTime(GetCurrentThread(),&cycles);
        const auto& p=previous;
        const double ms=1000.0/g_qpc_freq.QuadPart;
        const bool miss=capture_frame && !drew_opaque && scene_target && g_recorded_draws &&
                        final_pair!=PairStage::Retail && g_shm.live();
        if (g_frame_draws) drawGaps.finish();
        const auto& methods=scene::submission_times();
        const auto query=scene::VisibilityProbe::take();
        rows[count++]={g_stats.frame_index+1,g_stats.last_dt_ms,
            float((timings.bridge-p.bridge)*ms),float((timings.mesh-p.mesh)*ms),
            float((timings.actorLocks-p.actorLocks)*ms),float((timings.response-p.response)*ms),
            float((timings.upload-p.upload)*ms),float((timings.present-p.present)*ms),
            float((timings.effects-p.effects)*ms),g_recorded_draws,unsigned(drew_opaque),unsigned(miss),
            timings.poseChecks-p.poseChecks,timings.poseErrors-p.poseErrors,
            float((g_frame_draws?firstDrawDelay:0)*ms),float((timings.original-p.original)*ms),
            float((timings.transfer-p.transfer)*ms),checkStatic?0u:fastHits,
            lastThread==GetCurrentThreadId() && lastCycles && cycles>lastCycles?cycles-lastCycles:0,
            float((timings.unwrap-p.unwrap)*ms),float((timings.execute-p.execute)*ms),
            float((timings.giveBack-p.giveBack)*ms),
            float((g_frame_draws?drawGaps.beforePublish:0)*ms),
            float((g_frame_draws?drawGaps.afterPublish:0)*ms),
            float((g_frame_draws?g_last_present.QuadPart-timings.bridge-drawGaps.mark:0)*ms),
            float((g_frame_draws?drawGaps.longest:0)*ms),
            g_frame_draws?drawGaps.nextDraw:0,g_frame_draws,staticColor.owned,unsigned(staticColor.control),
            float(methods.snapshot*ms),float(methods.native*ms),float(methods.indexed*ms),
            float(methods.depthNative*ms),float(methods.depthIndexed*ms),methods.meshes,methods.depthMeshes,
            g_frame_draws?drawGaps.zDraws:0,
            float((g_frame_draws?drawGaps.zGap:0)*ms),float((g_frame_draws?drawGaps.zBridge:0)*ms),
            g_frame_draws?drawGaps.zReuse:0,unsigned(depthControl),unsigned(readControl),
            float(beforePresent*ms),g_frame_draws?simulation:SimulationLandmarks{},query,float(query.ticks*ms),float(query.retryTicks*ms),limit,float((timings.prepareFence-p.prepareFence)*ms),
            float((timings.unwrapColor-p.unwrapColor)*ms),unsigned(dualHandoff),handoffSlot};
        pacing_sample=count==1200?0:count+1;
        if (count==1200) {
#ifdef EM2DX_ALLY_TEST
            EffectTrace::flush(ms);
            log_line("SPLAT_STREAM draws=%u copies=%u layouts=%u attempts=%u",decals.hits,decals.reads,decals.layouts,decals.attempts);
#endif
            active=false;
            enable_simulation_landmarks(false);
            scene::VisibilityProbe::uninstall();
            if (auto file=fopen("em2dx-pacing.tmp","w")) {
                fprintf(file,"frame,dt,bridge,mesh,skin,helper,upload,present,fx,draws,lit,miss,checks,mismatches,firstDip,tailOriginal,transfer,cachedDraws,threadCycles,unwrap,execute,giveBack,gapsBefore,gapsAfter,afterLastDip,maxGap,nextDip,dips,staticOwned,staticControl,sceneSnapshot,engineMesh,meshIndexed,depthEngine,depthIndexed,submissions,depthSubmissions,zDraws,zGap,zBridge,zReuse,zControl,readControl,presentSetup,frameAccepted,firstCursor,firstCharacter,lastCharacter,worldStart,worldEnd,characters,steps,queryReady,queryPending,queryFailed,queryFlush,queryHidden,queryOther,queryMs,queryRetries,retryResolved,retryMs,retryBudget,prepareFence,unwrapColor,twoSlots,slot\n");
                for (const auto& s:rows)
                    fprintf(file,"%llu,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%u,%u,%u,%u,%u,%.4f,%.4f,%.4f,%u,%llu,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%u,%u,%u,%u,%.4f,%.4f,%.4f,%.4f,%.4f,%u,%u,%u,%.4f,%.4f,%u,%u,%u,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%u,%u,%u,%u,%u,%u,%u,%u,%.4f,%u,%u,%.4f,%u,%.4f,%.4f,%u,%u\n",
                        s.frame,s.dt,s.bridge,s.mesh,s.skin,s.helper,s.upload,s.present,s.fx,
                        s.draws,s.lit,s.miss,s.checks,s.mismatches,s.firstDip,s.tailOriginal,s.transfer,s.cachedDraws,s.threadCycles,s.unwrap,s.execute,s.giveBack,
                        s.gapsBefore,s.gapsAfter,s.afterLastDip,s.maxGap,s.nextDip,s.dips,s.owned,s.control,
                        s.snapshot,s.engineMesh,s.meshIndexed,s.depthEngine,s.depthIndexed,s.submissions,s.depthSubmissions,s.zDraws,s.zGap,s.zBridge,s.zReuse,s.zControl,s.readControl,
                        s.presentSetup,s.sim.frameAccepted,s.sim.firstCursor,s.sim.firstCharacter,s.sim.lastCharacter,
                        s.sim.worldStart,s.sim.worldEnd,s.sim.characters,s.sim.steps,s.query.ready,s.query.pending,
                        s.query.failed,s.query.flush,s.query.hidden,s.query.other,s.queryMs,s.query.retries,s.query.resolved,s.retryMs,s.retryBudget,s.prepareFence,s.unwrapColor,s.twoSlots,s.slot);
                const bool ok=!ferror(file);
                if (fclose(file)==0 && ok)
                    MoveFileExW(L"em2dx-pacing.tmp",L"em2dx-pacing.csv",MOVEFILE_REPLACE_EXISTING);
            }
        }
    }
    // The 120-frame runtime report resets these counters immediately below.
    if (!cycles) QueryThreadCycleTime(GetCurrentThread(),&cycles);
    lastThread=GetCurrentThreadId();
    lastCycles=cycles;
    previous=timings.frames==119?RenderTimes{}:timings;
    const unsigned phase=pacing_sample?((pacing_sample-1)/30)%4:0;
    limit=active && trial && (phase==0 || phase==3)?900:0;
    scene::VisibilityProbe::setBudget(g_qpc_freq.QuadPart*limit/1000000);
    scene::measure_submissions(active?&timings.bridge:nullptr);
}

// Started by the verified game bootstrap, never by DllMain. Keep a process
// handle so slow shader warmup cannot trigger a second launch.
struct LiveHelper {
    HANDLE process{};
    ULONGLONG check{};
    unsigned failures{};
    bool enabled{}, ready{};
    void poll() {
        if (!enabled || GetTickCount64()<check) return;
        check=GetTickCount64()+1000;
        if (process) {
            if (WaitForSingleObject(process,0)==WAIT_TIMEOUT) {
                if (!ready && g_shm.live()) {
                    log_line("NI_HELPER: ready pid=%lu world=%ld",GetProcessId(process),g_shm.channel()->world_lighting);
                    ready=true;
                }
                return;
            }
            DWORD code{};
            GetExitCodeProcess(process,&code);
            log_line("NI_HELPER: exited code=%lu",code);
            CloseHandle(process);
            process=nullptr;
            ready=false;
            ++failures;
        }
        if (g_shm.live() || failures>=3) return;
        wchar_t path[MAX_PATH]{};
        const auto n=GetModuleFileNameW(nullptr,path,MAX_PATH);
        if (!n || n>=MAX_PATH || !wcsrchr(path,L'\\')) {
            enabled=false;
            log_line("NI_HELPER: cannot resolve game directory");
            return;
        }
        *wcsrchr(path,L'\\')=0;
        const auto exe=std::wstring(path)+L"\\em2dx_render64.exe";
        auto args=L"\""+exe+L"\" --live-window --game-pid "+std::to_wstring(GetCurrentProcessId());
        STARTUPINFOW si{};
        si.cb=sizeof(si);
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(exe.c_str(),args.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                            nullptr,path,&si,&pi)) {
            const auto error=GetLastError();
            log_line("NI_HELPER: launch failed error=%lu",error);
            ++failures;
            return;
        }
        CloseHandle(pi.hThread);
        process=pi.hProcess;
        log_line("NI_HELPER: started pid=%lu game=%lu",pi.dwProcessId,GetCurrentProcessId());
    }
    void close() {
        if (process) CloseHandle(process);
        *this={};
    }
};
LiveHelper liveHelper;

HRESULT STDMETHODCALLTYPE detour_present(IDirect3DDevice9* dev, const RECT* src, const RECT* dst,
                                         HWND hwnd, const RGNDATA* dirty) {
    finishSceneReply();
    static bool translated=false;
    if (!g_stats.frame_index) {
        Microsoft::WRL::ComPtr<IDirect3DDevice9On12> dx;
        log_line("NI_ON12: interop=%08x",dev->QueryInterface(IID_PPV_ARGS(&dx)));
        translated=dx.Get()!=nullptr;
        IDirect3DSwapChain9* swap=nullptr;
        if (SUCCEEDED(dev->GetSwapChain(0,&swap)) && swap) {
            D3DPRESENT_PARAMETERS pp{};
            swap->GetPresentParameters(&pp);
            log_line("NI_SWAP: interval=%08x windowed=%d buffers=%u refresh=%u",pp.PresentationInterval,pp.Windowed,pp.BackBufferCount,pp.FullScreen_RefreshRateInHz);
            swap->Release();
        }
    }
    // Leave the intro's video surfaces and pipelines alone until the
    // title is loaded. A direct level load can skip the title completely.
    static bool prepared=false;
    // During the opening movie the translated device can submit the same
    // six quads at over 1,000 FPS. Leave time for the loader to advance.
    const bool title=ui::titleLoaded.load(std::memory_order_relaxed);
    if(!prepared && !title && translated && !twinTest() &&
       g_frame_draws<=12 && g_frame_tris<=64 && !g_recorded_draws) Sleep(4);
    if(!prepared && (title || g_frame_tris>1000)) {
        prepared=true;
        if(auto mod=GetModuleHandleW(L"d3d9.dll")) {
            auto ready=reinterpret_cast<DWORD(WINAPI*)()>(GetProcAddress(mod,"EM2DXBootReady"));
            if(ready) log_line("NI_BOOT: ready status=%lu translated=%d",ready(),int(translated));
        }
        Microsoft::WRL::ComPtr<IDirect3DDevice9On12> dx;
        dev->QueryInterface(IID_PPV_ARGS(&dx));
        if (dx && g_arena.is_open() && scene::OpaqueHooks::resetReady()) {
            warmup.bind(dev);
            // Learn translated pipelines on first use and prepare exact
            // matches during subsequent startups, before World rendering.
            if (GetFileAttributesW(L"em2dx_disable_pipeline_warmup.flag")==INVALID_FILE_ATTRIBUTES)
                log_line("NI_PIPELINES: active=%u",unsigned(nativePipelines.install(dx.Get())));
            prepare_paint_programs(dev);
            scene::OpaqueHooks::streams(dev,[](IDirect3DDevice9* device,IDirect3DResource9* data,unsigned bytes) {
                if (!capture_frame) return;
                if (warmup.owns(device)) skin::prepareUpload(data,bytes);
                warmup.enqueue(device,data,bytes);
            });
        }
    }
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    if (g_last_present.QuadPart != 0 && g_qpc_freq.QuadPart != 0) {
        g_stats.last_dt_ms = static_cast<float>((now.QuadPart - g_last_present.QuadPart) * 1000.0 / g_qpc_freq.QuadPart);
    }
    g_last_present = now;
    if (!(g_stats.frame_index%4)) captureRequests.refresh();
    const bool probes=captureRequests.available;
    if (!(g_stats.frame_index%120))
        verifyPoses=probes && GetFileAttributesW(L"em2dx_verify_poses.flag")!=INVALID_FILE_ATTRIBUTES;
    frame_trace(dev);
    timings.total+=g_stats.last_dt_ms;
    if (++timings.frames==120 && g_qpc_freq.QuadPart) {
        FrameReport report;
        if ((actorPackets || staticPackets) && !((g_stats.frame_index+1)%600))
            log_line("NI_PACKET: actor=%u static=%u checked=%u errors=%u",actorPackets,staticPackets,packetChecks,packetErrors);
        if (actorBatch.submitted && !((g_stats.frame_index+1)%600))
            log_line("NI_ACTOR_BATCH: submitted=%u inline=%u",actorBatch.submitted,actorBatch.inlineJobs);
        if (g_arena.get() && !((g_stats.frame_index+1)%600))
            log_line("NI_MESH_SPACE: cursor=%u available=%u reused=%u",g_arena.get()->data_write_cursor,
                     residency.available,residency.reused);
        double ms=1000.0/(timings.frames*g_qpc_freq.QuadPart);
        if (!((g_stats.frame_index+1)%600)) log_line("NI_PIPELINES: served=%u warmed=%u new=%u rejected=%u cache=%u slow=%u longest_us=%u",
            nativePipelines.served.load(),nativePipelines.hits.load(),nativePipelines.added.load(),nativePipelines.rejected.load(),
            nativePipelines.cacheSlot,nativePipelines.slowBuilds.load(),nativePipelines.longestUs.load());
        log_line("NI_COST: frames=%u bound=%u avg_ms=%.2f mesh=%.2f shadow=%.2f helper=%.2f upload=%.2f",
            timings.frames,timings.binds,timings.total/timings.frames,timings.mesh*ms,
            timings.shadow*ms,timings.response*ms,timings.upload*ms);
        log_line("NI_PROFILE: effects=%u/%u ms=%.2f present=%.2f original=%.2f hooks=%.2f",
            timings.shaded,timings.attempts,timings.effects*ms,timings.present*ms,timings.original*ms,timings.bridge*ms);
        if (timings.binds) {
            log_line("NI_HANDOFF: prepare=%.4f unwrap=%.4f execute=%.4f return=%.4f overlay=%.4f",
                timings.prepareFence*ms,timings.unwrap*ms,timings.execute*ms,timings.giveBack*ms,
                (timings.upload-timings.transfer)*ms);
            log_line("NI_GEOMETRY: casters=%u projected=%u lock=%.2f pack=%.2f",timings.casterCount,timings.projected,timings.locks*ms,timings.packing*ms);
            if (timings.sceneryHits || timings.sceneryReads || timings.sceneryChecks || timings.sceneryLocks)
                log_line("NI_SCENERY: hits=%u reads=%u verified=%u mismatches=%u rewrite_ms=%.3f",
                    timings.sceneryHits,timings.sceneryReads,timings.sceneryChecks,timings.sceneryErrors,
                    timings.sceneryLocks*ms);
            if (timings.poseHits || timings.poseMisses)
                log_line("NI_POSE: hits=%u misses=%u verified=%u mismatches=%u",timings.poseHits,
                         timings.poseMisses,timings.poseChecks,timings.poseErrors);
            if (timings.actorLocks)
                log_line("NI_SKIN_COST: lock=%.3f read=%.3f other=%.3f",(timings.actorLocks-timings.skinRead)*ms,
                         timings.skinRead*ms,(timings.locks-timings.actorLocks)*ms);
            for (unsigned i=0;i<timings.layerCount;i++) {
                const auto& layer=timings.layers[i];
                if (layer.direct)
                    log_line("NI_DIRECT_LAYER: program=%u draws=%u ms=%.4f",layer.program,layer.direct,layer.directTime*ms);
                if (layer.elapsed*ms>.1)
                    log_line("NI_LAYER: program=%u draws=%u ms=%.3f",layer.program,layer.draws,layer.elapsed*ms);
            }
        }
        if (timings.fragments || timings.fragmentFail)
            log_line("NI_FRAGMENTS: direct=%u accumulate=%u hose=%u particles=%u depth=%u failures=%u",
                timings.fragments,timings.accumulate,timings.fragmentHose,timings.fragmentParticles,timings.fragmentDepth,timings.fragmentFail);
        if (timings.attempts || timings.mask)
            log_line("NI_TOON: mask_submitted=%u edge=%u outline=%u distort=%u paired=%u/%u sketch=%u hits=%u requests=%u hose=%u glow=%u glow_hits=%u glow_requests=%u particles=%u soft=%u alpha_masks=%u paint_screen=%u scroll=%u environment_hits=%u environment_requests=%u",
                     timings.mask,timings.edge,timings.outline,timings.distort,timings.reused,timings.batches,timings.sketch,timings.sketch_hits,timings.sketch_requests,timings.hose,timings.glow,timings.glow_hits,timings.glow_requests,timings.particles,timings.soft_particles,timings.alpha_masks,timings.paint_screens,timings.scroll_layers,timings.environment_hits,timings.environment_requests);
        timings={};
    }
    ++g_stats.frame_index;
    g_stats.draw_calls = g_frame_draws;
    g_stats.triangles = g_frame_tris;

    if (g_stats.frame_index >= 10) {
        static bool s_unlocked_logged = false;
        HMODULE exe_mod = GetModuleHandleW(nullptr);
        if (exe_mod) {
            auto* app_slot = reinterpret_cast<uint8_t**>(
                reinterpret_cast<uint8_t*>(exe_mod) + (addrs::kNiAppInstancePtr - addrs::kImageBase));
            uint8_t* app = *app_slot;
            if (app) {
                float* min_period = reinterpret_cast<float*>(app + 0x84);
                const unsigned cap=frameLimit();
                float target_period = cap ? 1.0f / cap : 0.0f;
                if (native_timing_probe()) target_period=*min_period;
                if (!s_unlocked_logged) {
                    log_line("FPS_UNLOCK: NiApp=%p orig m_fMinFramePeriod=%.6f (%.1f FPS) -> %.6f",
                             app, *min_period, (*min_period > 0.0f) ? (1.0f / *min_period) : 0.0f, target_period);
                    s_unlocked_logged = true;
                }
                if (native_timing_probe()) {
                    // Do not write to NiApp during a native timing control.
                    float observed=*min_period;
                    jumpTrace.update(observed);
                } else {
                    if (*min_period != target_period) {
                        *min_period = target_period;
                    }
                    jumpTrace.update(*min_period);
                }
            }
        }
    }

    // Optional automated intro-movie skip & Continue navigation for headless renderer capture tests.
    // Enabled only when EM2DX_AUTO_CONTINUE=1 is set in the process environment.
    {
        static int s_auto_continue = -1;
        static HWND s_game_hwnd = nullptr;
        static uint64_t s_last_tap_frame = 0;
        if (s_auto_continue < 0) {
            char buf[8]{};
            DWORD n = GetEnvironmentVariableA("EM2DX_AUTO_CONTINUE", buf, sizeof(buf));
            if (n > 0 && buf[0] == '1') {
                s_auto_continue = 1;
            } else {
                // Survives Steam DRM relaunch which strips custom env vars.
                s_auto_continue = (GetFileAttributesW(L"em2dx_autocontinue.flag") != INVALID_FILE_ATTRIBUTES) ? 1 : 0;
            }
        }
        if (!s_game_hwnd && g_stats.frame_index == 15) {
            D3DDEVICE_CREATION_PARAMETERS cp{};
            if (SUCCEEDED(dev->GetCreationParameters(&cp)) && cp.hFocusWindow) {
                s_game_hwnd = cp.hFocusWindow;
                log_line("DX9_BRIDGE: game HWND=%p (auto_continue=%d)", s_game_hwnd, s_auto_continue);
            }
        }
        static WORD s_held_scan = 0;
        static uint64_t s_release_frame = 0;
        if (s_held_scan != 0 && g_stats.frame_index >= s_release_frame) {
            INPUT up{};
            up.type = INPUT_KEYBOARD;
            up.ki.wScan = s_held_scan;
            up.ki.dwFlags = KEYEVENTF_SCANCODE | KEYEVENTF_KEYUP;
            SendInput(1, &up, sizeof(INPUT));
            s_held_scan = 0;
        }
        // End automated navigation when gameplay starts or intro navigation
        // times out. Never steal focus or keep injecting during a long movie.
        if (g_frame_draws>100 || g_stats.frame_index>1800) s_auto_continue=0;
        if (s_auto_continue == 1 && s_game_hwnd && GetForegroundWindow()==s_game_hwnd && s_held_scan == 0 && g_stats.frame_index >= 120 &&
            g_frame_draws <= 25 && (g_stats.frame_index - s_last_tap_frame) >= 60) {
            s_last_tap_frame = g_stats.frame_index;
            // Hold Return/Space across ~6 frames so DirectInput8 polling reliably sees the press.
            WORD scan = ((g_stats.frame_index / 60) % 3 == 0) ? 0x39 : 0x1C; // DIK_SPACE / DIK_RETURN
            INPUT dn{};
            dn.type = INPUT_KEYBOARD;
            dn.ki.wScan = scan;
            dn.ki.dwFlags = KEYEVENTF_SCANCODE;
            SendInput(1, &dn, sizeof(INPUT));
            s_held_scan = scan;
            s_release_frame = g_stats.frame_index + 6;
            if (g_stats.frame_index <= 1200 || (g_stats.frame_index % 300) == 0) {
                log_line("AUTO_CONTINUE: frame=%llu draws=%u hold scan=0x%X hwnd=%p",
                         static_cast<unsigned long long>(g_stats.frame_index), g_frame_draws,
                         static_cast<unsigned>(scan), s_game_hwnd);
            }
        }
    }

    if (capture_frame && !drew_opaque && scene_target && g_recorded_draws &&
        final_pair!=PairStage::Retail && g_shm.live()) {
        static unsigned misses=0;
        if (++misses<12 || !(misses%60)) {
            const auto* room=art::location(art::currentTag.load(std::memory_order_relaxed));
            log_line("NI_MISS: frame=%llu draws=%u published=%u returned=%u requested=%u completed=%u room=%s pane=%u after_copy=%u",
                g_stats.frame_index,g_recorded_draws,published,returned,request_seq,UINT(g_shm.channel()->completed),
                room?room->name.data():"unknown",unsigned(coop::fluidPane),
                g_recorded_draws>=opaqueBoundary.first?g_recorded_draws-opaqueBoundary.first:0u);
        }
    }
    if (final_pair==PairStage::Scene && !drew_opaque) final_pair=PairStage::Idle;
    arcadeCard.present(dev,arcade::loadingUntil.load(std::memory_order_relaxed));
    guestCard.present(dev,guest_loading::until.load(std::memory_order_relaxed),true);
    // A single presented capture never suppresses the World pass.
    if (probes && final_pair==PairStage::Idle && !(g_stats.frame_index%8) &&
        GetFileAttributesW(L"em2dx_present.flag")!=INVALID_FILE_ATTRIBUTES) {
        Microsoft::WRL::ComPtr<IDirect3DSurface9> back;
        D3DSURFACE_DESC d{};
        if (SUCCEEDED(dev->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back)) && back &&
            SUCCEEDED(back->GetDesc(&d))) {
            compare_frame(dev,back.Get(),d,false,g_stats.frame_index,true,"em2dx-present.bmp");
            DeleteFileW(L"em2dx_present.flag");
        }
    }
    // Opt-in sequence of consecutive presented frames, including retail FX.
    // Downsample after rendering to bound disk traffic during a camera sweep.
    // Record transforms in memory; logging or reading back every presented
    // frame would change the physics cadence under test.
    struct SampledPose { float dt,x,y,z; unsigned draws; bool lit; };
    static SampledPose poses[150]{};
    static unsigned remaining=0;
    if (probes && !remaining && drew_opaque && !(g_stats.frame_index%8) && DeleteFileW(L"em2dx_motion.flag"))
        remaining=150;
    if (remaining) {
        const auto& p=actors.bounds[0];
        poses[150-remaining]={g_stats.last_dt_ms,p[0],p[1],p[2],g_recorded_draws,drew_opaque};
        if (!--remaining) {
            if (FILE* out=fopen("em2dx-motion.csv","w")) {
                fprintf(out,"dt,x,y,z,draws,lit\n");
                for (auto& s:poses) fprintf(out,"%.4f,%.5f,%.5f,%.5f,%u,%d\n",s.dt,s.x,s.y,s.z,s.draws,s.lit);
                fclose(out);
            }
        }
    }
    coop::solo::draw(dev);
    static unsigned burst=0;
    if (probes && drew_opaque && !burst && !(g_stats.frame_index%4) && DeleteFileW(L"em2dx_burst.flag")) burst=64;
    // Once triggered, capture consecutive presents. Filtering out failed
    // composites here hid precisely the frames needed to diagnose flicker.
    if (burst) {
        const auto& center=actors.bounds[0];
        log_line("NI_MOTION: frame=%llu dt=%.2f actors=%u xyz=%.3f %.3f %.3f draws=%u capture=%u world=%u target=%08x published=%u returned=%u bound=%u owned=%u",
            g_stats.frame_index,g_stats.last_dt_ms,actors.count,center[0],center[1],center[2],g_recorded_draws,
            unsigned(capture_frame),unsigned(worldGrounding),scene_target,unsigned(published),
            unsigned(returned),unsigned(drew_opaque),staticColor.owned);
        Microsoft::WRL::ComPtr<IDirect3DSurface9> back,previewRT;
        D3DSURFACE_DESC d{};
        if (SUCCEEDED(dev->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back)) &&
            SUCCEEDED(back->GetDesc(&d)) &&
            SUCCEEDED(dev->CreateRenderTarget(640,360,d.Format,D3DMULTISAMPLE_NONE,0,FALSE,&previewRT,nullptr)) &&
            SUCCEEDED(dev->StretchRect(back.Get(),nullptr,previewRT.Get(),nullptr,D3DTEXF_LINEAR)) &&
            SUCCEEDED(previewRT->GetDesc(&d))) {
            char name[64];
            sprintf_s(name,"em2dx-burst-%02u.bmp",64-burst);
            compare_frame(dev,previewRT.Get(),d,false,g_stats.frame_index,true,name);
        }
        if (!--burst) log_line("NI_BURST: end frame=%llu",g_stats.frame_index);
    }
    if (final_pair!=PairStage::Idle) {
        IDirect3DSurface9* back=nullptr;
        D3DSURFACE_DESC d{};
        if (SUCCEEDED(dev->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back)) && back) {
            if (SUCCEEDED(back->GetDesc(&d)))
                compare_frame(dev,back,d,final_pair==PairStage::Retail,g_stats.frame_index,true);
            back->Release();
        }
        if (drew_opaque) final_pair=PairStage::Idle;
    }
    if (probes && drew_opaque && !(g_stats.frame_index%30) &&
        GetFileAttributesW(L"em2dx_final.flag")!=INVALID_FILE_ATTRIBUTES)
        final_pair=PairStage::Retail;
    const bool incomplete=staticColor.finish(drew_opaque && !failedSceneReply) || failedSceneReply;
    failedSceneReply=false;
    if (drew_opaque && !nativePipelines.playing.load(std::memory_order_relaxed))
        nativePipelines.playing=true;
    warmup.present(dev,!drew_opaque && !incomplete);
    if (incomplete) log_line("NI_MISS: withheld incomplete World color frame=%llu",g_stats.frame_index);
    drew_opaque=false;
    if (!published && (capture_frame || writing)) publish(dev,g_stats.frame_index,0,0,false);
    if (returned) recycle_arenas();
    returned=false;
    scene_target=0;
    opaqueBoundary={};
    published = false;
    liveHelper.poll();
    // A connected helper can idle while the player has all effects off.
    // Keep the original draw path and HUD, skipping capture and GPU handoff.
    capture_frame = g_shm.wants_scene() && (ui::renderEffects.load(std::memory_order_relaxed) ||
        (g_shm.channel()->observer_tick && GetTickCount()-DWORD(g_shm.channel()->observer_tick)<=500));
    scene::capture_meshes(capture_frame);
    // Keep all stages of a grounding pass on the same path across hot switches.
    worldGrounding=capture_frame && final_pair!=PairStage::Retail &&
        g_shm.live() && g_shm.channel()->world_lighting;
#ifdef EM2DX_ALLY_TEST
    static bool controlWorld=false;
    if (!(g_stats.frame_index%60)) controlWorld=GetFileAttributesW(L"query-control.flag")!=INVALID_FILE_ATTRIBUTES;
    const bool preserveWorld=worldGrounding && !controlWorld;
#else
    const bool preserveWorld=worldGrounding;
#endif
    if (!scene::VisibilityProbe::worldView(preserveWorld ? dev:nullptr)) {
        static bool warned=false;
        if (!warned) log_line("NI_VISIBILITY: unable to preserve World shadow casters");
        warned=true;
    }
    const unsigned block=pacing_sample?((pacing_sample-1)/30)%4:0;
    staticColor.control=compareStatic && pacing_sample && (block==1 || block==2);
    if (!pacing_sample && !(g_stats.frame_index%120)) {
        disableDepthReuse=probes && GetFileAttributesW(L"em2dx_depth_control.flag")!=INVALID_FILE_ATTRIBUTES;
        disableReads=probes && GetFileAttributesW(L"em2dx_reads_control.flag")!=INVALID_FILE_ATTRIBUTES;
    }
    depthControl=scene::depthControlBlock(pacing_sample,compareDepth,disableDepthReuse);
    dualHandoff=compareHandoff?(pacing_sample && (block==1 || block==2)):true;
    readControl=disableReads || (compareReads && pacing_sample && (block==1 || block==2));
    // A same-frame reference needs the full original color target.
    if (probes && worldGrounding && !((g_stats.frame_index+1)%30) &&
        GetFileAttributesW(L"em2dx_compare.flag")!=INVALID_FILE_ATTRIBUTES) staticColor.previous=0;
    if (coverage.active || !(g_stats.frame_index%30))
        coverage.reset(probes && worldGrounding && DeleteFileW(L"em2dx_footprint.flag")!=FALSE);
    probeStaticOwner=coverage.active && DeleteFileW(L"em2dx_static_owner.flag")!=FALSE;
    if (pass_trace) {
        traceCarpetTexture.Reset();
        traceCarpetDepth.Reset();
        fprintf(pass_trace,"staticLookup hits=%u checked=%u errors=%u\n",fastHits,fastChecked,fastErrors);
        fprintf(pass_trace,"drawReads spans=%u scalarRows=%u blend=%u alpha=%u failed=%u mismatches=%u\n",
                readAudit.spans,readAudit.scalars,readAudit.blend,readAudit.alpha,readAudit.failed,readAudit.mismatches);
        readAudit={};
        fclose(pass_trace);
        pass_trace=nullptr;
        checkStatic=false;
        glassCapture=false;
        if (g_recorded_draws) DeleteFileW(L"em2dx_trace.flag");
    }
    if (probes && capture_frame && !(g_stats.frame_index%30) &&
        GetFileAttributesW(L"em2dx_trace.flag")!=INVALID_FILE_ATTRIBUTES)
        fopen_s(&pass_trace,"em2dx_trace.txt","w");
    fastHits=fastChecked=fastErrors=0;
    checkStatic=pass_trace!=nullptr;
    if (clothProbe.active() || (probes && worldGrounding && sawEarActor && !(g_stats.frame_index%8)))
        clothProbe.advance(!clothProbe.active() && DeleteFileW(L"em2dx_flex.flag")!=FALSE);
    if (curveProbe.active() || (probes && worldGrounding && sawEarActor && !(g_stats.frame_index%30)))
        curveProbe.advance(!curveProbe.active() && DeleteFileW(L"em2dx_curve_trace.flag")!=FALSE);
    sawEarActor=false;
    skin::traceWrites.store(checkStatic || curveProbe.active(),std::memory_order_relaxed);
    if (pass_trace) fprintf(pass_trace,"poseTrace start=%lld\n",ticks());
    actors.count=0;
    shadow_attempted=false; shadow_width=shadow_height=0;

    if ((g_stats.frame_index % 60) == 1) {
        log_line("DX9_BRIDGE: frame=%llu dt=%.2fms draws=%u rec=%u tris=%u shm=%d",
                 static_cast<unsigned long long>(g_stats.frame_index),
                 g_stats.last_dt_ms, g_stats.draw_calls, g_recorded_draws, g_stats.triangles,
                 g_stats.shm_connected ? 1 : 0);
    }

    auto& batch=collectingFluids;
    batch.finish(mesh_generation,texture_generation);
    if ((batch.count || batch.remote.gain) && (g_stats.frame_index%120==1 || ((batch.score[0] || batch.score[1]) && g_stats.frame_index%15==1)))
        log_line("NI_FLUID: count=%u paint=%g thinner=%g remote=%g",batch.count,batch.score[0],batch.score[1],batch.remote.gain);
    if (!coop::fluidPane) {
        fluidHistory[1].clear();
        fluidHistory[2].clear();
    } else fluidHistory[0].clear();
    fluidHistory[coop::fluidPane]=batch;
    fluidFrame[coop::fluidPane]=g_stats.frame_index;
    coop::fluidPane=0;
    batch.clear();
    g_frame_tex_cache.clear();
    g_frame_ib_cache.clear();
    g_frame_draws = 0;
    g_recorded_draws = 0;
    g_frame_tris = 0;

    Sample present_time{timings.present};
    if (pacing_sample) beforePresent=present_time.start-g_last_present.QuadPart;
    if (incomplete) return dev->TestCooperativeLevel();
    auto orig = g_hook_present.original<Present_t>();
    const HRESULT hr=orig ? orig(dev, src, dst, hwnd, dirty) : D3D_OK;
    const unsigned nextSlot=dualHandoff?(handoffSlot^1u):0u;
    if(hr==S_OK && worldGrounding && !coop::splitPass && handoffs[nextSlot].owner==dev)
        handoffs[nextSlot].gpu->acquireNext();
    return hr;
}

// Last opportunity to light an opaque-only camera. Only run on the
// rendering thread, before the game unbinds the actual scene surface.
// Coverage probes temporarily bind their own RT and must bypass this.
void close_opaque(IDirect3DDevice9* dev,IDirect3DSurface9* next,bool depthChange) {
    if (dev!=opaqueBoundary.device || !worldGrounding || published || drew_opaque ||
        !writing || coverage.active || final_pair!=PairStage::Idle) return;
    if (opaqueBoundary.close(dev,scene_target,staticColor.previous,next,depthChange,
            writing->draws,g_recorded_draws,[&](auto* surface){ composite(dev,surface); })) {
        static unsigned logged[3]{};
        const unsigned event=depthChange?(next?2u:1u):0u;
        if (++logged[event]<=8 || !(logged[event]%600) || !drew_opaque) {
            const auto* room=art::location(art::currentTag.load(std::memory_order_relaxed));
            log_line("NI_OPAQUE: end=%s frame=%llu bound=%d room=%s pane=%u",
                     event==2?"depth-swap":event?"depth":"color",g_stats.frame_index,
                     int(drew_opaque),room?room->name.data():"unknown",unsigned(coop::fluidPane));
        }
    }
}

void hook_device_vtable(IDirect3DDevice9* dev) {
    if (g_device_hooked || !dev) return;
    void** vtbl = *reinterpret_cast<void***>(dev);
    g_device_hooked=g_hook_present.install(vtbl+17,reinterpret_cast<void*>(&detour_present));
    bool draws=g_device_hooked && g_hook_dip.install(vtbl+82,reinterpret_cast<void*>(&detour_dip));
    if(draws) scene::OpaqueHooks::install(dev,close_opaque,beforeDeviceReset);
    log_line("DX9_BRIDGE: present=%d draw=%d color=%d depth=%d reset=%d wine=%d",
        int(g_device_hooked),int(draws),int(scene::OpaqueHooks::colorReady()),
        int(scene::OpaqueHooks::depthReady()),int(scene::OpaqueHooks::resetReady()),
        int(GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"wine_get_version")!=nullptr));
}

// The early dummy device shares the runtime's IDirect3D9 vtable. Observe
// the actual game creation, since the engine ignores WaitForVSync in windowed mode.
bool hook_via_dummy_device(HMODULE d3d9) {
    auto create_fn = reinterpret_cast<Direct3DCreate9_t>(GetProcAddress(d3d9, "Direct3DCreate9"));
    if (!create_fn) return false;
    IDirect3D9* d3d = create_fn(D3D_SDK_VERSION);
    if (!d3d) return false;

    WNDCLASSEXA wc{sizeof(WNDCLASSEXA)};
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "EM2DX_DummyD3D9";
    RegisterClassExA(&wc);
    HWND hwnd = CreateWindowExA(0, wc.lpszClassName, "", WS_OVERLAPPEDWINDOW,
                                0, 0, 64, 64, nullptr, nullptr, wc.hInstance, nullptr);

    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.hDeviceWindow = hwnd;
    pp.BackBufferFormat = D3DFMT_UNKNOWN;

    IDirect3DDevice9* dummy = nullptr;
    HRESULT hr = d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd,
                                   D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dummy);
    if (FAILED(hr)) {
        hr = d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_NULLREF, hwnd,
                               D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dummy);
    }

    bool ok = false;
    if (SUCCEEDED(hr) && dummy) {
        hook_device_vtable(dummy);
        ok = g_device_hooked;
        dummy->Release();
    }
    d3d->Release();
    if (hwnd) DestroyWindow(hwnd);
    UnregisterClassA(wc.lpszClassName, wc.hInstance);
    return ok;
}

} // namespace

bool install_dx9_bridge() {
    QueryPerformanceFrequency(&g_qpc_freq);
    depthControl=disableDepthReuse=GetFileAttributesW(L"em2dx_depth_control.flag")!=INVALID_FILE_ATTRIBUTES;
    readControl=disableReads=GetFileAttributesW(L"em2dx_reads_control.flag")!=INVALID_FILE_ATTRIBUTES;
    // The two-game fixture exercises simulation with native graphics.
    // Neither process may attach to the user's live helper.
    bool nativeFixture=em2dx::twinTest();
#if defined(EM2DX_ALLY_TEST) && defined(EM2DX_TRAVEL_TEST) && defined(EM2DX_NET_TEST)
    // A single isolated test instance can benchmark the full rendering path
    // with the fixture's save guard and windowed presentation still active.
    if (nativeFixture && GetEnvironmentVariableW(L"EM2DX_QA_SOLO_RENDER",nullptr,0)) nativeFixture=false;
#endif
    if (nativeFixture) {
        auto name=L"Local\\EM2DX_Twin_"+std::to_wstring(GetCurrentProcessId());
        g_stats.shm_connected=g_shm.create_or_open(name.c_str());
    } else g_stats.shm_connected = g_shm.create_or_open(
        render_ipc::sessionName(render_ipc::kShmName,GetCurrentProcessId()).c_str());
    bool arena_ok = !nativeFixture && g_arena.open_or_create(
        render_ipc::sessionName(render_ipc::kAssetArenaName,GetCurrentProcessId()).c_str(),true);
    bool tex_ok = !nativeFixture && g_tex_arena.open_or_create(
        render_ipc::sessionName(render_ipc::kTexArenaName,GetCurrentProcessId()).c_str(),true);
    log_line("ASSET_ARENA: open=%d (%u MB) TEX_ARENA: open=%d (%u MB)",
             arena_ok ? 1 : 0, render_ipc::kAssetDataBytes / (1024 * 1024),
             tex_ok ? 1 : 0, render_ipc::kTexDataBytes / (1024 * 1024));

    HMODULE d3d9 = GetModuleHandleW(L"d3d9.dll");
    if (!d3d9) d3d9 = LoadLibraryW(L"d3d9.dll");
    if (!d3d9) {
        log_line("DX9_BRIDGE: d3d9.dll not found.");
        return false;
    }

    bool ok = hook_via_dummy_device(d3d9);
    const bool hooks=ok && scene::install();
    log_line("NI_SCENE: camera/screen/mesh hooks=%d", hooks);
    liveHelper.enabled=hooks && g_stats.shm_connected && arena_ok && tex_ok;
    liveHelper.poll();
    log_line("DX9_BRIDGE: dummy-device vtable hook=%d shm=%d", ok ? 1 : 0, g_stats.shm_connected ? 1 : 0);
    return ok;
}

void uninstall_dx9_bridge() {
    finishSceneReply();
    for(auto& slot:handoffs) slot.gpu->releasePlanes();
    liveHelper.close();
    skin::traceWrites.store(false,std::memory_order_relaxed);
    actorBatch.close();
    curveProbe.close();
    clothProbe.close();
    scene::VisibilityProbe::worldView(nullptr);
    scene::VisibilityProbe::splitViews(nullptr);
    scene::VisibilityProbe::uninstall();
    enable_simulation_landmarks(false);
    skin::uninstall();
    scene::uninstall();
    scene::OpaqueHooks::uninstall();
    nativePipelines.uninstall();
    warmup.bind(nullptr);
    g_hook_dip.uninstall();
    g_hook_present.uninstall();
    depthBinding={};
    g_shm.close();
    g_arena.close();
    g_tex_arena.close();
    g_mesh_cache.clear();
    clearStaticLookups();
    g_tex_cache.clear();
    g_captured_meshes = 0;
    residency.reset();
    g_captured_texs = 0;
    g_device_hooked = false;
}

const Dx9FrameStats& dx9_frame_stats() {
    return g_stats;
}

} // namespace em2dx
