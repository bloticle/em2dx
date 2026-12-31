#include "world_shader.hpp"
#include "vertex_packet.hpp"
#include "caster_index.hpp"
#include "../ui/visual_options.hpp"
#include "surface_bindings.hpp"
#include "live_renderer.hpp"
#include "texture_residency.hpp"
#include "completion_wait.hpp"
#include "startup.hpp"
#include "mesh_normals.hpp"
#include "layer_frame.hpp"
#include <d3dcompiler.h>
#include <cmath>
#include <bitset>
#include <chrono>
#include <array>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <condition_variable>
#include <mutex>
#include <cstdarg>

namespace {
// A redirected console or a slow log consumer must never hold up a
// scene response. Drain diagnostics on shutdown and bound pending output.
class LiveLog {
    using Entry=std::array<char,512>;
    std::array<Entry,128> pending{};
    std::mutex lock;
    std::condition_variable changed;
    size_t read=0, count=0;
    bool stop=false;
    unsigned dropped=0;
    std::thread worker;
    void drain() {
        for (;;) {
            Entry text;
            unsigned skipped;
            {
                std::unique_lock guard(lock);
                changed.wait(guard,[this]{return count || stop;});
                if (!count) return;
                text=pending[read];
                read=(read+1)%pending.size();
                --count;
                skipped=dropped;
                dropped=0;
            }
            if (skipped) fprintf(stdout,"NI_LOG dropped=%u\n",skipped);
            fputs(text.data(),stdout);
            fflush(stdout);
        }
    }
public:
    LiveLog():worker([this]{drain();}) {}
    ~LiveLog() {
        { std::lock_guard guard(lock); stop=true; }
        changed.notify_one();
        worker.join();
    }
    void append(const char* fmt,va_list args) {
        Entry text{};
        vsnprintf(text.data(),text.size(),fmt,args);
        {
            std::lock_guard guard(lock);
            if (count==pending.size()) { ++dropped; return; }
            pending[(read+count)%pending.size()]=text;
            ++count;
        }
        changed.notify_one();
    }
};
thread_local LiveLog* liveLog=nullptr;
static void diagnostic(const char* fmt,...) {
    va_list args;
    va_start(args,fmt);
    if (liveLog) liveLog->append(fmt,args);
    else { vprintf(fmt,args); fflush(stdout); }
    va_end(args);
}
struct HelperSample {
    uint64_t frame;
    unsigned request, draws, shared;
    double dispatch, previous, assets, record, submit, fence, gpu[6];
    double cpu[7], pipelineMs, parts[6];
    unsigned solid, clipped, writes, pipelines, depthDraws, depthControl;
    double beforeSync, meshSync, texSync;
    unsigned newMeshes, newTextures, newGeometryPages, newTexturePages, parallel;
    unsigned lightProgram, tubes, freshTargets, spareTargets;
    double filterMs;
};
struct HelperWindow {
    HelperSample rows[1200]{};
    bool compareDepth{};
    int64_t wake{}, previousDone{}, mark{};
    HelperSample* active{};
    double scale{};
    void split(unsigned part) {
        if (!active) return;
        auto now=qpc();
        active->cpu[part]+=(now-mark)*scale;
        mark=now;
    }
    static int64_t qpc() {
        LARGE_INTEGER value;
        QueryPerformanceCounter(&value);
        return value.QuadPart;
    }
    void write() {
        auto* out=fopen("em2dx-helper.tmp","w");
        if (!out) return;
        fprintf(out,"frame,request,draws,shared,dispatch,previous,assets,record,submit,fence,prepare,shadow,surface,bloom,composite,copy,setup,scenePrep,casters,shadowCPU,colorCPU,postCPU,closeCPU,pipelineMs,solid,clipped,writes,pipelines,depthDraws,depthControl,fieldMovers,fieldRigid,fieldFilter,atlas,cameraDepth,colorSurface,beforeSync,meshSync,texSync,newMeshes,newTextures,newGeometryPages,newTexturePages,parallel,lightProgram,tubes,freshTargets,spareTargets,filterMs\n");
        for (auto& s:rows) if (s.request) {
            fprintf(out,"%llu,%u,%u,%u,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f",
                    s.frame,s.request,s.draws,s.shared,s.dispatch,s.previous,s.assets,s.record,s.submit,s.fence);
            for (auto ms:s.gpu) fprintf(out,",%.4f",ms);
            for (auto ms:s.cpu) fprintf(out,",%.4f",ms);
            fprintf(out,",%.4f,%u,%u,%u,%u",s.pipelineMs,s.solid,s.clipped,s.writes,s.pipelines);
            fprintf(out,",%u,%u",s.depthDraws,s.depthControl);
            for (double part:s.parts) fprintf(out,",%.4f",part);
            fprintf(out,",%.4f,%.4f,%.4f,%u,%u,%u,%u,%u",s.beforeSync,s.meshSync,s.texSync,
                    s.newMeshes,s.newTextures,s.newGeometryPages,s.newTexturePages,s.parallel);
            fprintf(out,",%u,%u,%u,%u,%.4f\n",s.lightProgram,s.tubes,s.freshTargets,s.spareTargets,s.filterMs);
        }
        const bool good=!ferror(out);
        if (fclose(out)==0 && good)
            MoveFileExW(L"em2dx-helper.tmp",L"em2dx-helper.csv",MOVEFILE_REPLACE_EXISTING);
    }
};
thread_local HelperWindow profile;
}

static std::wstring resolve_shader_path() {
    wchar_t exe_path[MAX_PATH]{};
    DWORD n = GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        std::wstring dir(exe_path, n);
        size_t slash = dir.find_last_of(L"\\/");
        if (slash != std::wstring::npos) {
            dir.resize(slash + 1);
            std::wstring local = dir + L"shaders\\em2dx_pbr_toon.hlsl";
            if (GetFileAttributesW(local.c_str()) != INVALID_FILE_ATTRIBUTES) {
                return local;
            }
        }
    }
    return L"d:\\Repos\\em2++\\shaders\\em2dx_pbr_toon.hlsl";
}

using Microsoft::WRL::ComPtr;
using namespace DirectX;

namespace em2dx::render64 {

using bindings::SceneryLights;

namespace {

constexpr UINT sunSize=2048;
constexpr UINT sunIndex=3*(3+render_ipc::kMaxTexAssets);
using namespace bindings;

static double lighting_ms() {
    return std::chrono::duration<double,std::milli>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// A short-lived spin light must not replace the room's key in one frame.
// Filter the directional light before constructing its shadow projection.
// Keep positions of genuine point lights and skinned shadow casters current.
static void stabilize_key(WorldLighting& scene,BounceHistory& history) {
    auto& sun=scene.sources[0];
    auto now=lighting_ms();
    auto dt=now-history.sceneTick;
    bool cut=!history.sceneTick || dt>350 ||
        XMVectorGetX(XMVector3LengthSq(XMLoadFloat4(&scene.eye)-XMLoadFloat4(&history.eye)))>400;
    float a=cut?1.f:1.f-expf(-float(dt)/155.f);
    auto filter=[&](XMFLOAT4& dst,XMFLOAT4& current) {
        auto previous=XMLoadFloat4(&dst);
        XMStoreFloat4(&dst,XMVectorLerp(previous,XMLoadFloat4(&current),a));
        current=dst;
    };
    if (cut || XMVectorGetX(XMVector3Dot(XMLoadFloat4(&history.key),XMLoadFloat4(&sun.vector)))>-.9f)
        filter(history.key,sun.vector);
    else history.key=sun.vector;
    filter(history.keyEnergy,sun.energy);
    filter(history.fill,scene.ambient);
    history.sceneTick=now;
}

static bool is_enclosed_level(const art::Location* loc) {
    if (!loc) return false;
    const auto n=loc->name;
    return n=="yensidslab" || n=="meanstreetsutilidors" || n=="rbc_falls" ||
           n=="trt_traintunnels" || n=="lmr_maddoctorattic" || n=="ftl_blotworxdragon" ||
           n.rfind("transition_",0)==0;
}

static WorldLighting gather_lights(std::span<const render_ipc::SceneDrawCmd> draws,
                                    const std::unordered_map<uint32_t,UploadedMesh>& meshes,const std::unordered_map<uint32_t,UploadedTex>& textures,BounceHistory* history,LightSelection& selection,bool reverseOrder,
                                    RoomHistory* memory,double now,bool suppressLamp,
                                    std::vector<bindings::WorldCrystals::Gem>* overflow=nullptr,
                                    const art::Location* location=nullptr) {
    WorldLighting result{};
    if (draws.empty()) return result;
    const auto& view=draws.front().camera;
    XMFLOAT4X4 vp;
    memcpy(&vp,view.view_proj,sizeof(vp));
    auto matrix=XMLoadFloat4x4(&vp);
    XMStoreFloat4x4(&result.clip,XMMatrixTranspose(matrix));
    XMVECTOR determinant;
    auto inverse=XMMatrixInverse(&determinant,matrix);
    if (XMVectorGetX(determinant)!=0 && !XMMatrixIsNaN(inverse) && !XMMatrixIsInfinite(inverse)) {
        XMStoreFloat4x4(&result.inverse,XMMatrixTranspose(inverse));
        result.eye={view.camera_pos[0],view.camera_pos[1],view.camera_pos[2],1};
    }
    auto& sun=result.sources[0];
    selection.clear();
    bool hasRealSun=false;
    std::vector<WorldEmitter> allLocals;
    if (overflow) allLocals.reserve(32);
    unsigned panes=0;
    RoomHistory observed{};
    auto add=[&](WorldEmitter e) {
        auto& v=e.vector;
        float power=.21f*e.energy.x+.72f*e.energy.y+.07f*e.energy.z;
        if (!(power>0 && power<10000 && std::isfinite(v.x+v.y+v.z))) return;
        if (v.w==1) {
            selection.offer(e,power);
            return;
        }
        if (v.w==3) {
            if (v.x*v.x+v.y*v.y+v.z*v.z>.00001f) {
                hasRealSun=true;
                selection.offer(e,power);
            }
            return;
        }
        if (v.w!=2 && v.w!=4 && v.w!=5 && v.w!=6) return;
        float dx=v.x-view.camera_pos[0],dy=v.y-view.camera_pos[1],dz=v.z-view.camera_pos[2];
        float score=power/(1+.0025f*(dx*dx+dy*dy+dz*dz));
        selection.offer(e,score);
        if (overflow) allLocals.push_back(e);
    };
    // Replay mode 8 reverses collection only. Camera selection, uploads,
    // shadow casters and the color pass keep the original submission order.
    for (size_t index=0;index<draws.size();++index) {
        const auto& dc=draws[reverseOrder?draws.size()-1-index:index];
        const auto& s=dc.surface;
        if (memcmp(dc.camera.view_proj,view.view_proj,sizeof(view.view_proj))) {
            result.eye.w=0; // Cannot unproject a mixed-camera buffer.
            continue;
        }
        if (render_ipc::prop_surface(s.shader_flags)) {
            for (unsigned i=0;i<4 && i<s.light_count;++i)
                add(WorldEmitter::from_prop(dc,i));
        } else if (!(s.shader_flags&1)) {
            // Only a recognized luminous material can spawn a lamp.
            // Vertex colors are local irradiance, never free-standing lights.
            if (s.shader_flags&4) {
                auto it=meshes.find(static_cast<uint32_t>(dc.mesh_hash));
                auto tex=textures.find(UINT(dc.material_hash&65535));
                // A painted exterior behind real window trim is a solid mesh.
                // Recover the emitting rectangle from its oriented glass plane.
                if (tex!=textures.end() && tex->second.finish==UploadedTex::Daylight &&
                    it!=meshes.end() && it->second.has_bounds && observed.count<std::size(observed.active) &&
                    !dc.start_index && !dc.base_vertex && dc.index_count==it->second.index_count) {
                    const auto& m=it->second;
                    XMFLOAT4X4 matrix; memcpy(&matrix,dc.world,sizeof(matrix));
                    auto model=XMLoadFloat4x4(&matrix);
                    auto lo=XMLoadFloat3(&m.bounds_min), hi=XMLoadFloat3(&m.bounds_max);
                    auto center=XMVector3TransformCoord((lo+hi)*.5f,model);
                    auto ext=(hi-lo)*.5f;
                    auto x=model.r[0]*XMVectorGetX(ext), z=model.r[2]*XMVectorGetZ(ext);
                    auto width=XMVectorGetX(XMVector3Length(x)), thickness=XMVectorGetX(XMVector3Length(z));
                    if (width<thickness) { std::swap(width,thickness); x=z; }
                    const float height=fabsf(XMVectorGetY(model.r[1])*XMVectorGetY(ext));
                    if (width>.25f && width<6 && height>.25f && height<6 && thickness<.25f*width) {
                        auto axis=XMVector3Normalize(XMVector3Cross(x,XMVectorSet(0,1,0,0)));
                        auto& frame=observed.active[observed.count++];
                        frame.object=dc.object_id; frame.first=dc.start_index;
                        auto& opening=frame.plane;
                        XMStoreFloat4(&opening.center,XMVectorSetW(center,width));
                        XMStoreFloat4(&opening.normal,XMVectorSetW(axis,height));
                    }
                }
                if (tex!=textures.end() && tex->second.finish==UploadedTex::Lamp && observed.count<std::size(observed.active) &&
                    it!=meshes.end() && it->second.has_bounds) {
                    auto& m=it->second;
                    XMFLOAT4X4 mat; memcpy(&mat,dc.world,sizeof(mat));
                    auto center=(XMLoadFloat3(&m.bounds_min)+XMLoadFloat3(&m.bounds_max))*.5f;
                    XMFLOAT3 p;
                    XMStoreFloat3(&p,XMVector3TransformCoord(center,XMLoadFloat4x4(&mat)));
                    auto& lamp=observed.active[observed.count++];
                    lamp.object=dc.object_id; lamp.first=dc.start_index;
                    lamp.plane.center={p.x,p.y+.18f,p.z,0};
                }
            }
            for (unsigned j=0;j<4 && j<s.light_count;++j) {
                const auto& l=s.lights[j];
                add(WorldEmitter::from_native(l,l.vector[3]==4?dc.native_cone(j):render_ipc::NativeCone{}));
            }
        }
    }
    auto& room=observed;
    // Lamps use a zero half width. Window normals and extents are stored
    // in the same world units as the material from which they came.
    if (memory && result.eye.w) {
        auto delta=XMLoadFloat3(&memory->eye)-XMLoadFloat4(&result.eye);
        if (now>=memory->seen && now-memory->seen<500 &&
            XMVectorGetX(XMVector3LengthSq(delta))<400) {
            for (unsigned k=0;k<memory->count && room.count<std::size(room.active);k++) {
                auto& item=memory->active[k];
                if (!item.object) continue;
                bool replaced=false;
                for (unsigned j=0;j<room.count;j++) {
                    auto& candidate=room.active[j];
                    if ((candidate.object==item.object && candidate.first==item.first) ||
                        XMVectorGetX(XMVector3LengthSq(XMLoadFloat4(&item.plane.center)-
                            XMLoadFloat4(&candidate.plane.center)))<.001f) { replaced=true; break; }
                }
                if (replaced) continue;
                for (const auto& d:draws)
                    if (item.same(d) && !d.blend && (d.color_mask&7)) { replaced=true; break; }
                if (!replaced) room.active[room.count++]=item;
            }
        }
        room.seen=now;
        XMStoreFloat3(&room.eye,XMLoadFloat4(&result.eye));
        *memory=room;
    } else if (memory) *memory={};
    for (unsigned k=0;k<room.count;++k) {
        const auto& plane=room.active[k].plane;
        auto p=plane.center;
        if (p.w>0) {
            if (panes<std::size(result.windows)) result.windows[panes++]=plane;
        } else if (!suppressLamp) add({{p.x,p.y,p.z,5},{4.3f,1.63f,.38f,0},{0,0,0,.1f}});
    }
    std::sort(result.windows,result.windows+panes,[](auto& a,auto& b) {
        return std::tie(a.center.x,a.center.y,a.center.z)<std::tie(b.center.x,b.center.y,b.center.z);
    });
    selection.resolve(result);
    // Enclosed/underground rooms with no NiDirectionalLight get ZERO fake sun.
    // Outdoor levels without a runtime NiDirectionalLight on static scenery keep
    // an angled directional sun strictly gated by skyAccess (energy.w = 1) so
    // walking under roofs or into shops still shuts off sunlight cleanly.
    if (!hasRealSun) {
        if (is_enclosed_level(location)) {
            result.sources[0].energy={0.f,0.f,0.f,0.f};
        } else {
            XMFLOAT3 tint{1.f,.92f,.80f};
            if (location) {
                auto ch=[](uint32_t v){ float f=(v&255u)/255.f; return f*f; };
                tint={ch(location->key>>16),ch(location->key>>8),ch(location->key)};
                const float peak=(std::max)({tint.x,tint.y,tint.z,0.001f});
                tint={tint.x/peak,tint.y/peak,tint.z/peak};
            }
            result.sources[0].energy={tint.x*.82f,tint.y*.82f,tint.z*.82f,1.f};
        }
    }
    if (overflow && !allLocals.empty()) {
        for (const auto& e:allLocals) {
            bool chosen=false;
            for (unsigned i=1;i<8;++i) {
                const auto& s=result.sources[i];
                if (!s.vector.w) break;
                const float dx=e.vector.x-s.vector.x, dy=e.vector.y-s.vector.y, dz=e.vector.z-s.vector.z;
                if (dx*dx+dy*dy+dz*dz<.25f) { chosen=true; break; }
            }
            if (chosen) continue;
            const float peak=(std::max)({e.energy.x,e.energy.y,e.energy.z,0.001f});
            const float scale=peak>1.6f?(1.6f/peak):1.f;
            const float range=std::clamp(10.f+3.0f*sqrtf(peak),9.f,22.f);
            const float core=std::clamp(.50f+.20f*sqrtf(peak),.45f,1.35f);
            overflow->push_back({{e.vector.x,e.vector.y,e.vector.z,range},
                                 {e.energy.x*scale,e.energy.y*scale,e.energy.z*scale,core}});
        }
    }
    if (history) stabilize_key(result,*history);
    // Quantize the light-space origin so a camera pan cannot slide the
    // shadow texels across static geometry. Keep the basis independent of yaw.
    auto dir=XMVector3Normalize(XMLoadFloat4(&sun.vector));
    auto up=fabsf(XMVectorGetY(dir))>.96f?XMVectorSet(0,0,1,0):XMVectorSet(0,1,0,0);
    auto basis=XMMatrixLookToLH(XMVectorZero(),XMVectorNegate(dir),up);
    auto center=XMVector3TransformCoord(XMLoadFloat4(&result.eye),basis);
    constexpr float span=80, pitch=span/sunSize;
    auto snapped=XMVectorScale(XMVectorRound(XMVectorScale(center,1/pitch)),pitch);
    auto translation=XMMatrixTranslation(-XMVectorGetX(snapped),-XMVectorGetY(snapped),160-XMVectorGetZ(center));
    XMStoreFloat4x4(&result.lightClip,XMMatrixTranspose(basis*translation*XMMatrixOrthographicLH(span,span,0,320)));
    return result;
}

bool is_finite_f3(const float v[3]) {
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]) &&
           fabsf(v[0]) < 1e6f && fabsf(v[1]) < 1e6f && fabsf(v[2]) < 1e6f;
}

HRESULT create_upload_buffer(ID3D12Device* dev, UINT64 size, ComPtr<ID3D12Resource>& out) {
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = size;
    rd.Height = 1;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&rd,
        D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&out));
}

bool save_bmp_rgba(const char* path, UINT w, UINT h, const uint8_t* rgba, UINT row_pitch) {
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    // Offline .alpha.bmp captures expose the exact coverage byte sent to
    // the opaque compositor. Leave ordinary screenshots unchanged.
    const size_t n=strlen(path);
    const bool alpha=n>=10 && strcmp(path+n-10,".alpha.bmp")==0;
    UINT bmp_row = ((w * 3 + 3) & ~3u);
    UINT img_sz = bmp_row * h;
    BITMAPFILEHEADER bfh{};
    bfh.bfType = 0x4D42;
    bfh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    bfh.bfSize = bfh.bfOffBits + img_sz;
    BITMAPINFOHEADER bih{};
    bih.biSize = sizeof(BITMAPINFOHEADER);
    bih.biWidth = static_cast<LONG>(w);
    bih.biHeight = -static_cast<LONG>(h); // top-down
    bih.biPlanes = 1;
    bih.biBitCount = 24;
    bih.biSizeImage = img_sz;
    fwrite(&bfh, sizeof(bfh), 1, f);
    fwrite(&bih, sizeof(bih), 1, f);
    std::vector<uint8_t> row(bmp_row, 0);
    for (UINT y = 0; y < h; ++y) {
        const uint8_t* src = rgba + y * row_pitch;
        for (UINT x = 0; x < w; ++x) {
            row[x * 3 + 0] = src[x * 4 + (alpha ? 3 : 2)];
            row[x * 3 + 1] = src[x * 4 + (alpha ? 3 : 1)];
            row[x * 3 + 2] = src[x * 4 + (alpha ? 3 : 0)];
        }
        fwrite(row.data(), 1, bmp_row, f);
    }
    fclose(f);
    return true;
}

} // namespace

LiveRenderer::~LiveRenderer() {
    shutdown();
}

static std::wstring visualConfigPath() {
    wchar_t module[MAX_PATH]{};
    GetModuleFileNameW(nullptr,module,MAX_PATH);
    std::wstring config(module);
    config.resize(config.find_last_of(L"\\/")+1);
    return config+L"em2dx_visuals.ini";
}

void LiveRenderer::load_texture_filter() {
    const auto path=visualConfigPath();
    anisotropy_=em2dx::ui::VisualOptions::readFilter(path.c_str());
    textureOptions_=TextureOptions::read(path.c_str());
    printf("World texture upscale mode %u, cache %u MiB, stream %u Ki texels\n",
        textureOptions_.mode,textureOptions_.cacheMiB,textureOptions_.workKi);
    printf("EM2DX world texture filtering %ux\n",anisotropy_);
}

bool LiveRenderer::init(ID3D12Device* device, ID3D12CommandQueue* queue,
                        ID3DBlob* vs_blob, ID3DBlob* ps_blob, DXGI_FORMAT rtv_format) {
    shutdown();
    if (!device || !queue || !vs_blob || !ps_blob) return false;

    return start_renderer([&]() -> HRESULT {
        device_=device;
        queue_=queue;
        D3D12_FEATURE_DATA_ARCHITECTURE arch{};
        discrete_=SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_ARCHITECTURE,&arch,sizeof(arch))) && !arch.UMA;
        {
            ComPtr<IDXGIFactory4> factory;
            ComPtr<IDXGIAdapter3> adapter;
            if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) &&
                SUCCEEDED(factory->EnumAdapterByLuid(device->GetAdapterLuid(),IID_PPV_ARGS(&adapter)))) {
                DXGI_ADAPTER_DESC1 desc{};
                if (SUCCEEDED(adapter->GetDesc1(&desc)) && desc.VendorId==0x8086 && anisotropy_==1) {
                    anisotropy_=2;
                    printf("EM2DX Intel D3D12 workaround: upgrading Trilinear filtering to 2x Anisotropic\n");
                }
                if (discrete_) memoryAdapter_=std::move(adapter);
            }
        }
        queue_failed_=false;
        startup_error_=E_FAIL;
        return initialize_resources(vs_blob,ps_blob,rtv_format) ? S_OK : startup_error_;
    },[&] { shutdown(); },[&] { return device->GetDeviceRemovedReason(); },[] {
        fprintf(stderr,"EM2DX startup: released partial resources, retrying once in 200 ms\n");
        Sleep(200);
    });
}

bool LiveRenderer::startup_ok(HRESULT hr,const char* stage,UINT64 bytes) {
    if (SUCCEEDED(hr)) return true;
    startup_error_=hr;
    MEMORYSTATUSEX memory{sizeof(MEMORYSTATUSEX)};
    GlobalMemoryStatusEx(&memory);
    fprintf(stderr,"EM2DX startup: %s hr=%08x removed=%08x bytes=%llu available_commit_mb=%llu\n",
            stage,unsigned(hr),unsigned(device_->GetDeviceRemovedReason()),bytes,memory.ullAvailPageFile>>20);
    return false;
}

bool LiveRenderer::initialize_resources(ID3DBlob* vs_blob,ID3DBlob* ps_blob,DXGI_FORMAT rtv_format) {
    if (!create_pipelines(vs_blob, ps_blob, rtv_format) ||
        !create_textures_and_heaps() || !create_cb_buffer()) return false;
    for (auto& allocator:cmd_allocs_) {
        if (!startup_ok(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                IID_PPV_ARGS(&allocator)),"command allocator")) return false;
    }
    if (!startup_ok(device_->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,
            cmd_allocs_[0].Get(),pso_solid_.Get(),IID_PPV_ARGS(&cmd_list_)),"command list") ||
        !startup_ok(cmd_list_->Close(),"command list close") ||
        !startup_ok(device_->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence_)),"fence")) return false;
    fence_event_=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if (!fence_event_) {
        const auto error=GetLastError();
        return startup_ok(error ? HRESULT_FROM_WIN32(error) : E_FAIL,"fence event");
    }
    return true;
}

void LiveRenderer::shutdown() {
    if (queue_ && fence_ && fence_event_) {
        wait_idle();
    }
    if (cb_upload_ && cb_mapped_) {
        cb_upload_->Unmap(0, nullptr);
        cb_mapped_ = nullptr;
    }
    if (textureJob_.work) {
        WaitForThreadpoolWorkCallbacks(textureJob_.work,TRUE);
        CloseThreadpoolWork(textureJob_.work);
        textureJob_={};
    }
    if (preparation_.work) {
        WaitForThreadpoolWorkCallbacks(preparation_.work,TRUE);
        CloseThreadpoolWork(preparation_.work);
        preparation_={};
    }
    depthSignature_.Reset();
    cb_upload_.Reset();
    meshes_.clear(); decoded_.reset();
    memoryAdapter_.Reset();
    nextReserve_=0;
    geometryPages_.clear();
    localGeometryBytes_=0;
    staticPages_.clear();
    mesh_order_.clear();
    output_.Reset(); output_rtv_.Reset(); readback_.Reset();
    states_.clear();
    pso_repair_.Reset(); pso_filter_color_.Reset(); filteredMipBytes_=0;
    pso_height_.Reset(); height_rtvs_.Reset(); for (auto& slot:exchanges_) slot=Exchange{};
    vs_.Reset(); inkVS_.Reset(); ps_.Reset(); actorPS_.Reset(); interiorPS_.Reset(); scrollPS_.Reset(); particlePS_.Reset();
    for (auto& pair:scenery_) pair={};
    uploaded_tex_.clear();
    texturePages_.clear();
    heightPages_.clear();
    colors_={};
    stagedIds_.clear();
    reset_staging_page();
    pending_tex_copies_.clear();
    latest_frame_ = {};

    if (fence_event_) {
        CloseHandle(fence_event_);
        fence_event_ = nullptr;
    }
    timingHeap_.Reset();
    timingReadback_.Reset();
    surfaceHeap_.Reset();
    surfaceReadback_.Reset();
    timingActive_=false;
    timingMask_=0;
    fence_.Reset();
    fence_value_=0;
    std::fill_n(frame_fence_values_,kMaxFrameBuffers,0);
    cmd_list_.Reset();
    for (auto& a : cmd_allocs_) a.Reset();
    depth_target_.Reset();
    scene_rt_.Reset(); composite_rt_.Reset(); refract_rt_.Reset(); reflection_rt_.Reset();
    bloom_a_.Reset(); bloomMask_.Reset();
    bloom_b_.Reset();
    pp_rtv_heap_.Reset();
    pp_srv_heap_.Reset();
    for (auto& t : textures_) t.Reset();
    for (auto& u : tex_uploads_) u.Reset();
    for (auto& grid:rigidFields_) grid={};
    secondFieldFailed_=false;
    fieldBits_.Reset(); field_.Reset(); fieldClear_.Reset();
    skyCover_.Reset(); skySeed_.Reset(); traceSky_.Reset(); gatherSky_.Reset();
    fieldSolid_.Reset(); fieldOuter_.Reset(); fieldCutout_.Reset(); filterField_.Reset();
    for (auto& p:cameraDepth_) p.Reset();
    sunDepth_.Reset(); sunPipeline_.Reset(); solidShadow_.Reset(); contactShadow_.Reset();
    dsv_heap_.Reset();
    srv_heap_.Reset();
    cutout_heap_.Reset();
    cutout_states_.clear();
    pso_wire_.Reset();
    pso_bloom_composite_.Reset();
    pso_world_composite_.Reset();
    pso_resolve_.Reset();
    pso_bloom_blur_.Reset(); tileBloom_.Reset();
    pso_bloom_extract_.Reset();
    pso_drops_.Reset();
    pso_sky_.Reset();
    pso_additive_.Reset();
    pso_blend_.Reset();
    pso_solid_.Reset();
    root_sig_.Reset();
    device_ = nullptr;
    queue_ = nullptr;
    textures_uploaded_ = false;
    depth_w_ = 0;
    depth_h_ = 0;
    bloom_w_ = 0;
    bloom_h_ = 0;
}

bool LiveRenderer::create_pipelines(ID3DBlob* vs_blob, ID3DBlob* ps_blob, DXGI_FORMAT rtv_format) {
    D3D12_DESCRIPTOR_RANGE tex_range{};
    tex_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    tex_range.NumDescriptors = 3;
    tex_range.BaseShaderRegister = 0;

    D3D12_ROOT_PARAMETER params[24]{};
    D3D12_DESCRIPTOR_RANGE masks[3]{};
    for (UINT i=0;i<3;++i) {
        masks[i]={D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER,1,8+i,0,0};
        params[10+i].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[10+i].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        params[10+i].DescriptorTable={1,&masks[i]};
    }
    params[8].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[8].Descriptor.ShaderRegister=2;
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[0].Descriptor.ShaderRegister = 0;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[1].Descriptor.ShaderRegister = 1;
    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[2].DescriptorTable.NumDescriptorRanges = 1;
    params[2].DescriptorTable.pDescriptorRanges = &tex_range;

    D3D12_ROOT_SIGNATURE_DESC rs_desc{};
    D3D12_DESCRIPTOR_RANGE ranges[textureCount]{};
    for (UINT i=0; i<6; ++i) {
        ranges[i] = tex_range;
        ranges[i].NumDescriptors = 1;
        ranges[i].BaseShaderRegister = i;
        params[2+i] = params[2];
        params[2+i].DescriptorTable.pDescriptorRanges = &ranges[i];
    }
    // Keep root 8 for the World constants. The material height field or
    // secondary tangent normal now has its own SRV alongside the projector.
    ranges[6]=ranges[0];
    ranges[6].BaseShaderRegister=6;
    params[9]=params[2];
    params[9].DescriptorTable.pDescriptorRanges=&ranges[6];
    D3D12_DESCRIPTOR_RANGE fieldRanges[]={
        {D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,0,0,0},
        {D3D12_DESCRIPTOR_RANGE_TYPE_UAV,4,1,0,0},
        {D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,7,0,0}
    };
    for (UINT i=0;i<3;++i) {
        params[13+i]=params[2];
        params[13+i].DescriptorTable.pDescriptorRanges=&fieldRanges[i];
    }
    D3D12_DESCRIPTOR_RANGE veinTextures[3]{};
    for (UINT i=0;i<3;++i) {
        veinTextures[i]={D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,8+i,0,0};
        params[16+i]=params[2];
        params[16+i].DescriptorTable.pDescriptorRanges=&veinTextures[i];
    }
    // The native color map remains readable even if t0 is the streamed mip chain.
    D3D12_DESCRIPTOR_RANGE originalColor{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,11,0,0};
    params[19]=params[2];
    params[19].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    params[19].DescriptorTable.pDescriptorRanges=&originalColor;
    D3D12_DESCRIPTOR_RANGE skyOutput{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,5,0,0};
    D3D12_DESCRIPTOR_RANGE skyInput{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,12,0,0};
    params[20]=params[2];
    params[20].DescriptorTable.pDescriptorRanges=&skyOutput;
    params[21]=params[2];
    params[21].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    params[21].DescriptorTable.pDescriptorRanges=&skyInput;
    D3D12_DESCRIPTOR_RANGE seedOutput{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,6,0,0};
    D3D12_DESCRIPTOR_RANGE seedInput{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,13,0,0};
    params[22]=params[23]=params[2];
    params[22].DescriptorTable.pDescriptorRanges=&seedOutput;
    params[23].DescriptorTable.pDescriptorRanges=&seedInput;
    rs_desc.NumParameters = _countof(params);
    rs_desc.pParameters = params;
    D3D12_STATIC_SAMPLER_DESC baseSamplers[8]{},samplers[9]{};
    init_samplers(baseSamplers,anisotropy_);
    memcpy(samplers,baseSamplers,sizeof(baseSamplers));
    samplers[8]=field_sampler(samplers[1]);
    rs_desc.NumStaticSamplers = _countof(samplers);
    rs_desc.pStaticSamplers = samplers;
    rs_desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3DBlob> sig_blob, err_blob;
    if (!startup_ok(D3D12SerializeRootSignature(&rs_desc, D3D_ROOT_SIGNATURE_VERSION_1, &sig_blob, &err_blob),"serialize root signature")) {
        return false;
    }
    if (!startup_ok(device_->CreateRootSignature(0, sig_blob->GetBufferPointer(), sig_blob->GetBufferSize(),
                                            IID_PPV_ARGS(&root_sig_)),"root_sig")) {
        return false;
    }

    static D3D12_INPUT_ELEMENT_DESC layout[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, 48, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        // Unused on standard meshes. Alias the color attribute to keep the 56-byte stride.
        {"TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    };

    D3D12_BLEND_DESC blend{};
    blend.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

    D3D12_DEPTH_STENCIL_DESC depth{};
    depth.DepthEnable = TRUE;
    depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    depth.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pso_desc{};
    pso_desc.pRootSignature = root_sig_.Get();
    pso_desc.VS = {vs_blob->GetBufferPointer(), vs_blob->GetBufferSize()};
    pso_desc.PS = {ps_blob->GetBufferPointer(), ps_blob->GetBufferSize()};
    pso_desc.BlendState = blend;
    pso_desc.SampleMask = UINT_MAX;
    pso_desc.DepthStencilState = depth;
    pso_desc.InputLayout = {layout, 7};
    pso_desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pso_desc.NumRenderTargets = 1;
    pso_desc.RTVFormats[0] = rtv_format;
    pso_desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    pso_desc.SampleDesc.Count = 1;

    // Use CULL_NONE so captured Gamebryo meshes with mixed winding remain visible.
    pso_desc.RasterizerState = {};
    pso_desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pso_desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pso_desc.RasterizerState.DepthClipEnable = TRUE;
    if (!startup_ok(device_->CreateGraphicsPipelineState(&pso_desc, IID_PPV_ARGS(&pso_solid_)),"pso_solid")) {
        return false;
    }

    vs_ = vs_blob;
    ps_ = ps_blob;
    retail_desc_ = pso_desc;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC blend_desc = pso_desc;
    blend_desc.BlendState.RenderTarget[0].BlendEnable = TRUE;
    blend_desc.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
    blend_desc.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    blend_desc.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
    blend_desc.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    blend_desc.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    blend_desc.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
    blend_desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    if (!startup_ok(device_->CreateGraphicsPipelineState(&blend_desc, IID_PPV_ARGS(&pso_blend_)),"pso_blend")) {
        return false;
    }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC add_desc = blend_desc;
    add_desc.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
    add_desc.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_ONE;
    add_desc.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    add_desc.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ONE;
    if (!startup_ok(device_->CreateGraphicsPipelineState(&add_desc, IID_PPV_ARGS(&pso_additive_)),"pso_additive")) {
        return false;
    }

    pso_desc.RasterizerState.FillMode = D3D12_FILL_MODE_WIREFRAME;
    if (!startup_ok(device_->CreateGraphicsPipelineState(&pso_desc, IID_PPV_ARGS(&pso_wire_)),"pso_wire")) {
        return false;
    }

    // Optional procedural Wasteland twilight sky pass (fullscreen triangle, depth disabled).
    const std::wstring hlsl_path = resolve_shader_path();
    ComPtr<ID3DBlob> sunVS,sunPS;
    auto compileStage=[&](const char* entry,const char* profile,ID3DBlob** blob) {
        ComPtr<ID3DBlob> errors;
        HRESULT hr=world_shader(hlsl_path.c_str(),entry,profile,blob,&errors);
        if (FAILED(hr) && errors) fprintf(stderr,"%s",static_cast<char*>(errors->GetBufferPointer()));
        return startup_ok(hr,entry);
    };
    if (!compileStage("ShadowVS","vs_5_0",&sunVS) || !compileStage("ShadowPS","ps_5_0",&sunPS)) return false;
    auto& general=scenery_[unsigned(SceneryLights::General)];
    if (!compileStage("WorldStaticPS","ps_5_0",&general.plain)) return false;
    if (!compileStage("WorldInkVS","vs_5_0",&inkVS_)) return false;
    if (!compileStage("WorldActorPS","ps_5_0",&actorPS_)) return false;
    if (!compileStage("WorldOpaquePS","ps_5_0",&general.opaque)) return false;
    // A locally edited shader may lack these entry points. The ordinary
    // opaque program can also render every layered surface.
    auto loadLayered=[&](SceneryShaders& shaders,const char* entry) {
        shaders.layered.Reset();
        if (FAILED(world_shader(hlsl_path.c_str(),entry,"ps_5_0",&shaders.layered,nullptr)))
            shaders.layered.Reset();
    };
    loadLayered(general,"WorldLayeredPS");
    // An older custom HLSL file may only provide the general programs.
    auto optionalScenery=[&](SceneryLights mode,const char* opaque,const char* plain,const char* layered) {
        auto& pair=scenery_[unsigned(mode)];
        if (FAILED(world_shader(hlsl_path.c_str(),opaque,"ps_5_0",&pair.opaque,nullptr)) ||
            FAILED(world_shader(hlsl_path.c_str(),plain,"ps_5_0",&pair.plain,nullptr))) {
            pair={};
            fprintf(stderr,"World: %s unavailable, using general scenery shaders.\n",opaque);
        } else loadLayered(pair,layered);
    };
    optionalScenery(SceneryLights::Key,"WorldKeyPS","WorldStaticKeyPS","WorldLayeredKeyPS");
    optionalScenery(SceneryLights::KeyCrystals,"WorldKeyCrystalsPS","WorldStaticKeyCrystalsPS","WorldLayeredKeyCrystalsPS");
    optionalScenery(SceneryLights::Day,"WorldDayPS","WorldStaticDayPS","WorldLayeredDayPS");
    optionalScenery(SceneryLights::PointOnly,"WorldPointOnlyPS","WorldStaticPointOnlyPS","WorldLayeredPointOnlyPS");
    optionalScenery(SceneryLights::Mixed,"WorldMixedPS","WorldStaticMixedPS","WorldLayeredMixedPS");
    optionalScenery(SceneryLights::Window,"WorldWindowPS","WorldStaticWindowPS","WorldLayeredWindowPS");
    optionalScenery(SceneryLights::Tubes,"WorldTubesPS","WorldStaticTubesPS","WorldLayeredTubesPS");
    optionalScenery(SceneryLights::Point,"WorldPointPS","WorldStaticPointPS","WorldLayeredPointPS");
    if (!compileStage("ParticlePS","ps_5_0",&particlePS_)) return false;
    if (!compileStage("ScrollPS","ps_5_0",&scrollPS_)) return false;
    if (!compileStage("WorldInteriorPS","ps_5_0",&interiorPS_)) return false;
    ComPtr<ID3DBlob> dropsVS,dropsPS;
    if (!compileStage("WorldDropVS","vs_5_0",&dropsVS) || !compileStage("WorldDropPS","ps_5_0",&dropsPS)) return false;
    auto drops=blend_desc;
    drops.VS={dropsVS->GetBufferPointer(),dropsVS->GetBufferSize()};
    drops.PS={dropsPS->GetBufferPointer(),dropsPS->GetBufferSize()};
    drops.InputLayout={nullptr,0};
    drops.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
    drops.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
    // Preserve the bridge coverage mask. Test the scene depth without
    // contributing false occluders to the subsequent composite pass.
    drops.DepthStencilState.DepthEnable=TRUE;
    drops.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
    drops.BlendState.RenderTarget[0].RenderTargetWriteMask=7;
    drops.RTVFormats[0]=DXGI_FORMAT_R16G16B16A16_FLOAT;
    if (!startup_ok(device_->CreateGraphicsPipelineState(&drops,IID_PPV_ARGS(&pso_drops_)),"pso_drops")) return false;
    auto sun=retail_desc_;
    sun.VS={sunVS->GetBufferPointer(),sunVS->GetBufferSize()};
    sun.PS={sunPS->GetBufferPointer(),sunPS->GetBufferSize()};
    sun.NumRenderTargets=0;
    sun.RTVFormats[0]=DXGI_FORMAT_UNKNOWN;
    sun.RasterizerState.SlopeScaledDepthBias=1.25f;
    sun.RasterizerState.DepthBiasClamp=.0006f;
    if (!startup_ok(device_->CreateGraphicsPipelineState(&sun,IID_PPV_ARGS(&sunPipeline_)),"sunPipeline")) return false;
    // Unmasked depth writes need no pixel shader or material descriptors.
    ComPtr<ID3DBlob> solidVS,depthVS,fieldSolidVS;
    if (!compileStage("SolidShadowVS","vs_5_0",&solidVS) ||
        !compileStage("CameraDepthVS","vs_5_0",&depthVS) ||
        !compileStage("FieldSolidVS","vs_5_0",&fieldSolidVS)) return false;
    sun.PS={};
    sun.VS={solidVS->GetBufferPointer(),solidVS->GetBufferSize()};
    if (!startup_ok(device_->CreateGraphicsPipelineState(&sun,IID_PPV_ARGS(&solidShadow_)),"solidShadow")) return false;
    ComPtr<ID3DBlob> contactVS;
    if (!compileStage("ContactVS","vs_5_0",&contactVS)) return false;
    sun.VS={contactVS->GetBufferPointer(),contactVS->GetBufferSize()};
    sun.RasterizerState.SlopeScaledDepthBias=0;
    sun.RasterizerState.DepthBiasClamp=0;
    if (!startup_ok(device_->CreateGraphicsPipelineState(&sun,IID_PPV_ARGS(&contactShadow_)),"contactShadow")) return false;
    // Unmasked props have extra tangent attributes but use the same
    // slot-zero position as static meshes. Actors also need ear weights.
    auto depthView=sun;
    depthView.VS={depthVS->GetBufferPointer(),depthVS->GetBufferSize()};
    for (UINT mode=1;mode<=3;++mode) {
        depthView.RasterizerState.CullMode=D3D12_CULL_MODE(mode);
        if (!startup_ok(device_->CreateGraphicsPipelineState(&depthView,IID_PPV_ARGS(&cameraDepth_[mode-1])),"cameraDepth_[mode-1]"))
            return false;
    }
    ComPtr<ID3DBlob> fieldVS,solidPS,cutoutPS,filterCS;
    if (!compileStage("FieldVS","vs_5_0",&fieldVS) ||
        !compileStage("FieldSolidPS","ps_5_0",&solidPS) ||
        !compileStage("FieldCutoutPS","ps_5_0",&cutoutPS) ||
        !compileStage("FilterFieldCS","cs_5_0",&filterCS)) return false;
    auto field=sun;
    field.DepthStencilState.DepthEnable=FALSE;
    field.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
    field.DSVFormat=DXGI_FORMAT_UNKNOWN;
    field.VS={fieldSolidVS->GetBufferPointer(),fieldSolidVS->GetBufferSize()};
    field.PS={solidPS->GetBufferPointer(),solidPS->GetBufferSize()};
    if (!startup_ok(device_->CreateGraphicsPipelineState(&field,IID_PPV_ARGS(&fieldSolid_)),"fieldSolid")) return false;
    ComPtr<ID3DBlob> outerVS;
    if (!compileStage("FieldOuterVS","vs_5_0",&outerVS)) return false;
    field.VS={outerVS->GetBufferPointer(),outerVS->GetBufferSize()};
    if (!startup_ok(device_->CreateGraphicsPipelineState(&field,IID_PPV_ARGS(&fieldOuter_)),"fieldOuter")) return false;
    field.VS={fieldVS->GetBufferPointer(),fieldVS->GetBufferSize()};
    field.PS={cutoutPS->GetBufferPointer(),cutoutPS->GetBufferSize()};
    if (!startup_ok(device_->CreateGraphicsPipelineState(&field,IID_PPV_ARGS(&fieldCutout_)),"fieldCutout")) return false;
    D3D12_COMPUTE_PIPELINE_STATE_DESC filter{};
    filter.pRootSignature=root_sig_.Get();
    filter.CS={filterCS->GetBufferPointer(),filterCS->GetBufferSize()};
    if (!startup_ok(device_->CreateComputePipelineState(&filter,IID_PPV_ARGS(&filterField_)),"filterField")) return false;
    // Older external shader files predate the enclosure pass.
    ComPtr<ID3DBlob> skyCS;
    if (SUCCEEDED(world_shader(hlsl_path.c_str(),"TraceSkyCS","cs_5_0",&skyCS,nullptr))) {
        filter.CS={skyCS->GetBufferPointer(),skyCS->GetBufferSize()};
        if (!startup_ok(device_->CreateComputePipelineState(&filter,IID_PPV_ARGS(&traceSky_)),"traceSky")) return false;
        ComPtr<ID3DBlob> gather;
        if (SUCCEEDED(world_shader(hlsl_path.c_str(),"GatherSkyCS","cs_5_0",&gather,nullptr))) {
            filter.CS={gather->GetBufferPointer(),gather->GetBufferSize()};
            if (!startup_ok(device_->CreateComputePipelineState(&filter,IID_PPV_ARGS(&gatherSky_)),"gatherSky")) return false;
        }
    } else diagnostic("World: external shader has no sky visibility pass.\n");
    ComPtr<ID3DBlob> tile;
    if (SUCCEEDED(world_shader(hlsl_path.c_str(),"BloomTilesCS","cs_5_0",&tile,nullptr))) {
        filter.CS={tile->GetBufferPointer(),tile->GetBufferSize()};
        if (!startup_ok(device_->CreateComputePipelineState(&filter,IID_PPV_ARGS(&tileBloom_)),"tileBloom")) return false;
    }
    ComPtr<ID3DBlob> sky_vs, sky_ps;
    if (compileStage("SkyVSMain","vs_5_0",&sky_vs) &&
        compileStage("SkyPSMain","ps_5_0",&sky_ps)) {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC sky_desc = pso_desc;
        sky_desc.VS = {sky_vs->GetBufferPointer(), sky_vs->GetBufferSize()};
        sky_desc.PS = {sky_ps->GetBufferPointer(), sky_ps->GetBufferSize()};
        sky_desc.InputLayout = {nullptr, 0};
        sky_desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        sky_desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        sky_desc.DepthStencilState.DepthEnable = FALSE;
        sky_desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        if (!startup_ok(device_->CreateGraphicsPipelineState(&sky_desc, IID_PPV_ARGS(&pso_sky_)),"pso_sky")) return false;

        ComPtr<ID3DBlob> heightPS;
        if (!compileStage("IntegrateHeightPS","ps_5_0",&heightPS)) {
            return false;
        }
        auto bake=sky_desc;
        bake.RTVFormats[0]=DXGI_FORMAT_R8_UNORM;
        bake.PS={heightPS->GetBufferPointer(),heightPS->GetBufferSize()};
        D3D12_DESCRIPTOR_HEAP_DESC targets{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,render_ipc::kMaxTexAssets+1};
        if (!startup_ok(device_->CreateGraphicsPipelineState(&bake,IID_PPV_ARGS(&pso_height_)),"pso_height") ||
            !startup_ok(device_->CreateDescriptorHeap(&targets,IID_PPV_ARGS(&height_rtvs_)),"height_rtvs")) return false;

        ComPtr<ID3DBlob> filterPS;
        if (!compileStage("FilterAlbedoPS","ps_5_0",&filterPS)) return false;
        bake.RTVFormats[0]=DXGI_FORMAT_R8G8B8A8_UNORM;
        bake.PS={filterPS->GetBufferPointer(),filterPS->GetBufferSize()};
        if (!startup_ok(device_->CreateGraphicsPipelineState(&bake,IID_PPV_ARGS(&pso_filter_color_)),"pso_filter_color")) return false;
        ComPtr<ID3DBlob> repairPS;
        if (!compileStage("RepairAlbedoPS","ps_5_0",&repairPS)) return false;
        bake.PS={repairPS->GetBufferPointer(),repairPS->GetBufferSize()};
        if (!startup_ok(device_->CreateGraphicsPipelineState(&bake,IID_PPV_ARGS(&pso_repair_)),"pso_repair")) return false;
        // Optional post-process Bloom PSOs (reuse SkyVSMain fullscreen triangle).
        ComPtr<ID3DBlob> ex_ps, bl_ps, cp_ps;
        if (compileStage("BloomExtractPS","ps_5_0",&ex_ps) &&
            compileStage("BloomBlurPS","ps_5_0",&bl_ps) &&
            compileStage("BloomCompositePS","ps_5_0",&cp_ps)) {
            D3D12_GRAPHICS_PIPELINE_STATE_DESC pp_desc = sky_desc;
            pp_desc.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
            pp_desc.PS = {ex_ps->GetBufferPointer(), ex_ps->GetBufferSize()};
            if (!startup_ok(device_->CreateGraphicsPipelineState(&pp_desc, IID_PPV_ARGS(&pso_bloom_extract_)),"pso_bloom_extract")) return false;
            pp_desc.PS = {bl_ps->GetBufferPointer(), bl_ps->GetBufferSize()};
            if (!startup_ok(device_->CreateGraphicsPipelineState(&pp_desc, IID_PPV_ARGS(&pso_bloom_blur_)),"pso_bloom_blur")) return false;
            pp_desc.RTVFormats[0] = rtv_format;
            pp_desc.PS = {cp_ps->GetBufferPointer(), cp_ps->GetBufferSize()};
            if (!startup_ok(device_->CreateGraphicsPipelineState(&pp_desc, IID_PPV_ARGS(&pso_bloom_composite_)),"pso_bloom_composite")) return false;
            ComPtr<ID3DBlob> resolvePS;
            if (!compileStage("WorldResolvePS","ps_5_0",&resolvePS)) return false;
            pp_desc.PS={resolvePS->GetBufferPointer(),resolvePS->GetBufferSize()};
            if (!startup_ok(device_->CreateGraphicsPipelineState(&pp_desc,IID_PPV_ARGS(&pso_resolve_)),"pso_resolve")) return false;
            ComPtr<ID3DBlob> worldPS,worldError;
            if (SUCCEEDED(world_shader(hlsl_path.c_str(),"WorldCompositePS","ps_5_0",&worldPS,&worldError))) {
                pp_desc.PS={worldPS->GetBufferPointer(),worldPS->GetBufferSize()};
                device_->CreateGraphicsPipelineState(&pp_desc,IID_PPV_ARGS(&pso_world_composite_));
            }
        }
    }
    if (!pso_sky_ || !pso_bloom_extract_ || !pso_bloom_blur_ || !pso_bloom_composite_) {
        fprintf(stderr,"Postprocess shader setup failed: %s\n","pipeline rejected");
        return false;
    }
    return true;
}

bool LiveRenderer::create_textures_and_heaps() {
    // 3 descriptors per texture slot: group 0 = default white/normal/orm, groups 1..kMaxTexAssets = real EM2 albedo textures.
    const UINT total_srvs = sunIndex+1+6+1+4+4; // Field, pre-ink scene, second filter table, two room volumes.
    D3D12_DESCRIPTOR_HEAP_DESC shd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, total_srvs, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    if (!startup_ok(device_->CreateDescriptorHeap(&shd, IID_PPV_ARGS(&srv_heap_)),"srv_heap")) return false;

    shd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
    shd.NumDescriptors=D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE;
    if (!startup_ok(device_->CreateDescriptorHeap(&shd,IID_PPV_ARGS(&cutout_heap_)),"cutout_heap")) return false;
    cutout_stride_=device_->GetDescriptorHandleIncrementSize(shd.Type);
    cutout_states_.assign(1,cutout_sampler(nullptr));
    device_->CreateSampler(&cutout_states_[0],cutout_heap_->GetCPUDescriptorHandleForHeapStart());

    D3D12_DESCRIPTOR_HEAP_DESC dhd{D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 2, D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
    if (!startup_ok(device_->CreateDescriptorHeap(&dhd, IID_PPV_ARGS(&dsv_heap_)),"dsv_heap")) return false;

    const UINT ts = 64;
    // Default white albedo so untextured EM2 meshes shade cleanly without checkerboard artifacts.
    std::vector<uint32_t> albedo_px(ts * ts, 0xFFFFFFFFu), nrm_px(ts * ts, 0xFFFF8080u), orm_px(ts * ts, 0x001055FFu);
    const uint32_t* src[3] = {albedo_px.data(), nrm_px.data(), orm_px.data()};
    srv_inc_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE srv_h = srv_heap_->GetCPUDescriptorHandleForHeapStart();
    D3D12_HEAP_PROPERTIES def_hp{D3D12_HEAP_TYPE_DEFAULT};

    for (int i = 0; i < 3; ++i) {
        D3D12_RESOURCE_DESC td{};
        td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        td.Width = ts;
        td.Height = ts;
        td.DepthOrArraySize = 1;
        td.MipLevels = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        if (!startup_ok(device_->CreateCommittedResource(&def_hp, D3D12_HEAP_FLAG_NONE, &td,
                                                    D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                    IID_PPV_ARGS(&textures_[i])),"textures_[i]")) {
            return false;
        }
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
        UINT64 total_bytes = 0;
        device_->GetCopyableFootprints(&td, 0, 1, 0, &fp, nullptr, nullptr, &total_bytes);
        if (!startup_ok(create_upload_buffer(device_,total_bytes,tex_uploads_[i]),"texture upload",total_bytes)) return false;

        uint8_t* dst = nullptr;
        if (!startup_ok(tex_uploads_[i]->Map(0,nullptr,reinterpret_cast<void**>(&dst)),"map texture",total_bytes) || !dst) return false;
        for (UINT y = 0; y < ts; ++y) {
            memcpy(dst + y * fp.Footprint.RowPitch, src[i] + y * ts, ts * 4);
        }
        tex_uploads_[i]->Unmap(0, nullptr);

        D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
        sv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        sv.Texture2D.MipLevels = 1;
        device_->CreateShaderResourceView(textures_[i].Get(), &sv, srv_h);
        srv_h.ptr += srv_inc_;
    }
    return create_field();
}

// Keep the grid independent of output resolution. The raw mask remains a
// UAV for both raster and compute. Only the filtered grid changes state.
bool LiveRenderer::create_field() {
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE3D;
    // Side-by-side 128-cubed volumes. Each compute brick stays inside one cascade.
    desc.Width=256;
    desc.Height=desc.DepthOrArraySize=128;
    desc.MipLevels=1;
    desc.Format=DXGI_FORMAT_R32_UINT;
    desc.SampleDesc.Count=1;
    desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    if (!startup_ok(device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS,nullptr,IID_PPV_ARGS(&fieldBits_)),"fieldBits")) return false;
    desc.MipLevels=3;
    desc.Format=DXGI_FORMAT_R8_UNORM;
    if (!startup_ok(device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(&field_)),"field")) return false;
    D3D12_DESCRIPTOR_HEAP_DESC clear{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,3,D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
    if (!startup_ok(device_->CreateDescriptorHeap(&clear,IID_PPV_ARGS(&fieldClear_)),"fieldClear")) return false;
    auto cpu=srv_heap_->GetCPUDescriptorHandleForHeapStart();
    cpu.ptr+=(sunIndex+1)*srv_inc_;
    fieldUav_=srv_heap_->GetGPUDescriptorHandleForHeapStart();
    fieldUav_.ptr+=(sunIndex+1)*srv_inc_;
    device_->CreateUnorderedAccessView(fieldBits_.Get(),nullptr,nullptr,cpu);
    device_->CreateUnorderedAccessView(fieldBits_.Get(),nullptr,nullptr,fieldClear_->GetCPUDescriptorHandleForHeapStart());
    cpu.ptr+=5*srv_inc_;
    fieldSrv_.ptr=fieldUav_.ptr+5*srv_inc_;
    device_->CreateShaderResourceView(field_.Get(),nullptr,cpu);
    // One RGBA tuple per cell per pass. Old external shaders use R8 visibility.
    if (gatherSky_) desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.Width=desc.Height=desc.DepthOrArraySize=32;
    desc.MipLevels=1;
    if (!startup_ok(device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(&skyCover_)),"skyCover")) return false;
    cpu.ptr+=6*srv_inc_;
    skyUav_.ptr=fieldSrv_.ptr+6*srv_inc_;
    skySrv_.ptr=skyUav_.ptr+srv_inc_;
    device_->CreateUnorderedAccessView(skyCover_.Get(),nullptr,nullptr,cpu);
    cpu.ptr+=srv_inc_;
    device_->CreateShaderResourceView(skyCover_.Get(),nullptr,cpu);
    if (gatherSky_) {
        if (!startup_ok(device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(&skySeed_)),"skySeed")) return false;
        cpu.ptr+=srv_inc_;
        seedUav_.ptr=skySrv_.ptr+srv_inc_;
        seedSrv_.ptr=seedUav_.ptr+srv_inc_;
        device_->CreateUnorderedAccessView(skySeed_.Get(),nullptr,nullptr,cpu);
        cpu.ptr+=srv_inc_;
        device_->CreateShaderResourceView(skySeed_.Get(),nullptr,cpu);
    }
    return create_rigid_field(0);
}

bool LiveRenderer::create_rigid_field(unsigned index) {
    auto& grid=rigidFields_[index];
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    const auto desc=fieldBits_->GetDesc();
    const auto hr=device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS,nullptr,IID_PPV_ARGS(&grid.bits));
    if (FAILED(hr)) {
        diagnostic("NI_FIELD: rigid grid %u unavailable hr=%08x\n",index,unsigned(hr));
        return false;
    }
    grid.casters.reset();
    // u1..u4 must be contiguous. Duplicate the three filter output views,
    // then point u4 at this pane's static mask. Never edit a bound table.
    const UINT base=sunIndex+(index?8:2);
    auto cpu=srv_heap_->GetCPUDescriptorHandleForHeapStart();
    cpu.ptr+=base*srv_inc_;
    grid.filter=srv_heap_->GetGPUDescriptorHandleForHeapStart();
    grid.filter.ptr+=base*srv_inc_;
    for (UINT i=0;i<3;++i) {
        D3D12_UNORDERED_ACCESS_VIEW_DESC view{};
        view.Format=field_->GetDesc().Format;
        view.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE3D;
        view.Texture3D.MipSlice=i;
        view.Texture3D.WSize=128u>>i;
        device_->CreateUnorderedAccessView(field_.Get(),nullptr,&view,cpu);
        cpu.ptr+=srv_inc_;
    }
    grid.raster.ptr=grid.filter.ptr+3*srv_inc_;
    grid.clear=fieldClear_->GetCPUDescriptorHandleForHeapStart();
    grid.clear.ptr+=(index+1)*srv_inc_;
    device_->CreateUnorderedAccessView(grid.bits.Get(),nullptr,nullptr,cpu);
    device_->CreateUnorderedAccessView(grid.bits.Get(),nullptr,nullptr,grid.clear);
    return true;
}

bool LiveRenderer::create_cb_buffer() {
    static_assert(sizeof(FrameCBData)<=sizeof(DrawCBData));
    cb_slot_stride_ = sizeof(DrawCBData);
    // Slot 0 = shared FrameCB; next kMaxLiveDraws = per-draw DrawCB; next kMaxLiveDraws = per-draw FrameCB (camera per submission); final 2 = bloom blur CBs.
    cb_per_frame_bytes_ = static_cast<UINT64>(1 + 2 * kMaxLiveDraws + 3) * cb_slot_stride_ + worldLightBytes; // Shared scene lights at b2.
    // Only opaque depth writes can be reordered. Each command carries the
    // actual mesh buffers and per-source camera and object constants.
    static_assert(offsetof(DepthCommand,draw)==48 && depthBytes%256==0);
    D3D12_INDIRECT_ARGUMENT_DESC args[5]{};
    args[0].Type=args[1].Type=D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT_BUFFER_VIEW;
    args[1].ConstantBufferView.RootParameterIndex=1;
    args[2].Type=D3D12_INDIRECT_ARGUMENT_TYPE_VERTEX_BUFFER_VIEW;
    args[3].Type=D3D12_INDIRECT_ARGUMENT_TYPE_INDEX_BUFFER_VIEW;
    args[4].Type=D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
    D3D12_COMMAND_SIGNATURE_DESC desc{sizeof(DepthCommand),5,args,0};
    if (SUCCEEDED(device_->CreateCommandSignature(&desc,root_sig_.Get(),IID_PPV_ARGS(&depthSignature_))))
        cb_per_frame_bytes_+=depthBytes;
    UINT64 total = cb_per_frame_bytes_ * kMaxFrameBuffers;
    if (!startup_ok(create_upload_buffer(device_,total,cb_upload_),"constant buffer",total)) return false;
    return startup_ok(cb_upload_->Map(0,nullptr,reinterpret_cast<void**>(&cb_mapped_)),"map constants",total) && cb_mapped_;
}

bool LiveRenderer::create_depth_target(UINT width, UINT height) {
    if (depth_target_ && depth_w_ == width && depth_h_ == height)
        return create_bloom_targets(width,height);
    depth_target_.Reset();
    scene_rt_.Reset(); composite_rt_.Reset(); refract_rt_.Reset(); reflection_rt_.Reset();
    bloom_a_.Reset(); bloomMask_.Reset();
    bloom_b_.Reset();
    pp_rtv_heap_.Reset();
    pp_srv_heap_.Reset();

    D3D12_HEAP_PROPERTIES def_hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC ds_desc{};
    ds_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    ds_desc.Width = width;
    ds_desc.Height = height;
    ds_desc.DepthOrArraySize = 1;
    ds_desc.MipLevels = 1;
    ds_desc.Format = DXGI_FORMAT_R32_TYPELESS;
    ds_desc.SampleDesc.Count = 1;
    ds_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

    D3D12_CLEAR_VALUE dcv{};
    dcv.Format = DXGI_FORMAT_D32_FLOAT;
    dcv.DepthStencil.Depth = 1.0f;

    if (FAILED(device_->CreateCommittedResource(&def_hp, D3D12_HEAP_FLAG_NONE, &ds_desc,
                                                D3D12_RESOURCE_STATE_DEPTH_WRITE, &dcv,
                                                IID_PPV_ARGS(&depth_target_)))) {
        return false;
    }
    D3D12_DEPTH_STENCIL_VIEW_DESC dsv{};
    dsv.Format=DXGI_FORMAT_D32_FLOAT;
    dsv.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2D;
    device_->CreateDepthStencilView(depth_target_.Get(), &dsv, dsv_heap_->GetCPUDescriptorHandleForHeapStart());
    if (!sunDepth_) {
        ds_desc.Width=sunSize+768; ds_desc.Height=sunSize;
        if (FAILED(device_->CreateCommittedResource(&def_hp,D3D12_HEAP_FLAG_NONE,&ds_desc,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,&dcv,IID_PPV_ARGS(&sunDepth_)))) return false;
        sunDsv_=dsv_heap_->GetCPUDescriptorHandleForHeapStart();
        sunDsv_.ptr+=device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
        device_->CreateDepthStencilView(sunDepth_.Get(),&dsv,sunDsv_);
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format=DXGI_FORMAT_R32_FLOAT;
        srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels=1;
        auto cpu=srv_heap_->GetCPUDescriptorHandleForHeapStart();
        sunSrv_=srv_heap_->GetGPUDescriptorHandleForHeapStart();
        cpu.ptr+=sunIndex*srv_inc_; sunSrv_.ptr+=sunIndex*srv_inc_;
        device_->CreateShaderResourceView(sunDepth_.Get(),&srv,cpu);
    }
    depth_w_ = width;
    depth_h_ = height;
    return create_bloom_targets(width, height);
}

bool LiveRenderer::create_bloom_targets(UINT width, UINT height) {
    if (width == 0 || height == 0) return false;
    if (scene_rt_ && refract_rt_ && composite_rt_ && reflection_rt_ && bloom_a_ && bloom_b_ && bloom_w_ == width && bloom_h_ == height) return true;
    scene_rt_.Reset(); composite_rt_.Reset(); refract_rt_.Reset(); reflection_rt_.Reset();
    bloom_a_.Reset(); bloomMask_.Reset();
    bloom_b_.Reset();

    if (!pp_srv_heap_) {
        D3D12_DESCRIPTOR_HEAP_DESC shd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 8, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        if (FAILED(device_->CreateDescriptorHeap(&shd, IID_PPV_ARGS(&pp_srv_heap_)))) return false;
    }
    if (!pp_rtv_heap_) {
        D3D12_DESCRIPTOR_HEAP_DESC rhd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 5, D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
        if (FAILED(device_->CreateDescriptorHeap(&rhd, IID_PPV_ARGS(&pp_rtv_heap_)))) return false;
        rtv_inc_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    }

    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    auto make_rt = [&](UINT w, UINT h, ComPtr<ID3D12Resource>& out, DXGI_FORMAT format=DXGI_FORMAT_R8G8B8A8_UNORM) -> bool {
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        rd.Width = w;
        rd.Height = h;
        rd.DepthOrArraySize = 1;
        rd.MipLevels = 1;
        rd.Format = format;
        rd.SampleDesc.Count = 1;
        rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_CLEAR_VALUE cv{};
        cv.Format = format;
        cv.Color[0] = 0.0f; cv.Color[1] = 0.0f; cv.Color[2] = 0.0f; cv.Color[3] = 1.0f;
        return SUCCEEDED(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                                          D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &cv,
                                                          IID_PPV_ARGS(&out)));
    };
    const UINT bw = (width / 4 > 0) ? (width / 4) : 1;
    const UINT bh = (height / 4 > 0) ? (height / 4) : 1;
    constexpr DXGI_FORMAT kHdrFmt = DXGI_FORMAT_R16G16B16A16_FLOAT;
    if (!make_rt(width, height, scene_rt_, kHdrFmt) || !make_rt(width,height,refract_rt_,kHdrFmt) || !make_rt(width,height,composite_rt_) || !make_rt(width,height,reflection_rt_,DXGI_FORMAT_R10G10B10A2_UNORM) || !make_rt(bw, bh, bloom_a_, kHdrFmt) || !make_rt(bw, bh, bloom_b_, kHdrFmt)) {
        scene_rt_.Reset(); composite_rt_.Reset(); refract_rt_.Reset(); reflection_rt_.Reset(); bloom_a_.Reset(); bloomMask_.Reset(); bloom_b_.Reset();
        return false;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE rh = pp_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
    device_->CreateRenderTargetView(scene_rt_.Get(), nullptr, rh); rh.ptr += rtv_inc_;
    device_->CreateRenderTargetView(bloom_a_.Get(), nullptr, rh);  rh.ptr += rtv_inc_;
    device_->CreateRenderTargetView(bloom_b_.Get(), nullptr, rh); rh.ptr += rtv_inc_;
    device_->CreateRenderTargetView(reflection_rt_.Get(), nullptr, rh); rh.ptr += rtv_inc_;
    device_->CreateRenderTargetView(composite_rt_.Get(), nullptr, rh);

    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Format = kHdrFmt;
    sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.Texture2D.MipLevels = 1;
    D3D12_CPU_DESCRIPTOR_HANDLE sh = pp_srv_heap_->GetCPUDescriptorHandleForHeapStart();
    device_->CreateShaderResourceView(scene_rt_.Get(), &sv, sh); sh.ptr += srv_inc_;
    device_->CreateShaderResourceView(bloom_a_.Get(), &sv, sh);  sh.ptr += srv_inc_;
    device_->CreateShaderResourceView(bloom_b_.Get(), &sv, sh); sh.ptr += srv_inc_;
    sv.Format=DXGI_FORMAT_R32_FLOAT;
    device_->CreateShaderResourceView(depth_target_.Get(), &sv, sh); sh.ptr += srv_inc_;
    sv.Format=DXGI_FORMAT_R10G10B10A2_UNORM;
    device_->CreateShaderResourceView(reflection_rt_.Get(), &sv, sh); sh.ptr += srv_inc_;
    sv.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    device_->CreateShaderResourceView(composite_rt_.Get(), &sv, sh);
    if (tileBloom_) {
        auto desc=bloom_a_->GetDesc();
        desc.Width=(bw+47)/48;
        desc.Height=(bh+47)/48;
        desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        desc.Format=DXGI_FORMAT_R32_UINT;
        if (!startup_ok(device_->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&desc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(&bloomMask_)),"bloomMask")) return false;
        sh.ptr+=srv_inc_;
        device_->CreateUnorderedAccessView(bloomMask_.Get(),nullptr,nullptr,sh);
        sh.ptr+=srv_inc_;
        device_->CreateShaderResourceView(bloomMask_.Get(),nullptr,sh);
    }
    sv.Format = kHdrFmt;
    auto refract=srv_heap_->GetCPUDescriptorHandleForHeapStart();
    refract.ptr+=(sunIndex+7)*srv_inc_;
    device_->CreateShaderResourceView(refract_rt_.Get(), &sv, refract);

    bloom_w_ = width;
    bloom_h_ = height;
    return true;
}

// Page lifetime follows the arena generation. Reserve aligned ranges for
// vertex, index and immutable secondary streams without per-draw resources.
static constexpr UINT64 geometryPageSize=4ull<<20, texturePageSize=16ull<<20;

// A zero-use tail is a spare. Pack the previous page exactly as before
// until the next allocation actually needs the new page.
template<class Pages> static auto& allocation_page(Pages& pages,UINT64 bytes) {
    if (pages.size()>1 && !pages.back().used) {
        auto& active=pages[pages.size()-2];
        if (active.capacity-active.used>=bytes) return active;
    }
    return pages.back();
}

bool LiveRenderer::add_geometry_page(UINT64 capacity,bool cache) {
    auto& pages=cache?staticPages_:geometryPages_;
    auto& page=pages.emplace_back();
    D3D12_RANGE noRead{};
    void* ptr=nullptr;
    if (FAILED(create_upload_buffer(device_,capacity,page.buffer)) ||
        FAILED(page.buffer->Map(0,&noRead,&ptr)) || !ptr) {
        pages.pop_back();
        return false;
    }
    page.mapped=static_cast<uint8_t*>(ptr);
    page.capacity=capacity;
    // A failed local allocation leaves this entire page on the working
    // upload path. Never drop a mesh to satisfy a cache allocation.
    if (cache && capacity<=render_ipc::kAssetDataBytes-localGeometryBytes_) {
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        auto desc=page.buffer->GetDesc();
        device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
            D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&page.local));
        if (page.local) localGeometryBytes_+=capacity;
    }
    return true;
}

bool LiveRenderer::add_texture_page() {
    D3D12_HEAP_DESC desc{};
    desc.SizeInBytes=texturePageSize;
    desc.Properties.Type=D3D12_HEAP_TYPE_DEFAULT;
    desc.Flags=D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
    auto& page=texturePages_.emplace_back();
    if (FAILED(device_->CreateHeap(&desc,IID_PPV_ARGS(&page.heap)))) {
        texturePages_.pop_back();
        return false;
    }
    page.capacity=texturePageSize;
    return true;
}

// Only after publishing a shared frame, while the GPU is working. Never
// upload speculative assets, consume a texture ID or change draw order.
// Skip on UMA and under memory pressure. All misses still allocate on demand.
void LiveRenderer::reserve_stream_page() {
    if (!memoryAdapter_) return;
    auto needs=[](const auto& pages){return !pages.empty() && pages.back().used;};
    const bool texture=needs(texturePages_);
    const bool rigid=needs(staticPages_) && localGeometryBytes_+geometryPageSize<=render_ipc::kAssetDataBytes;
    const bool dynamic=needs(geometryPages_);
    if (!texture && !rigid && !dynamic) return;
    auto now=GetTickCount64();
    if (now<nextReserve_) return;
    nextReserve_=now+2000;
    for (auto group:{DXGI_MEMORY_SEGMENT_GROUP_LOCAL,DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL}) {
        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        if (FAILED(memoryAdapter_->QueryVideoMemoryInfo(0,group,&info)) ||
            info.Budget<info.CurrentUsage+(128ull<<20)) return;
    }
    // At most one blank page in each pool. Keep allocation out of bursts.
    try {
        if (texture?add_texture_page():add_geometry_page(geometryPageSize,rigid))
            nextReserve_=now+125;
    } catch (const std::bad_alloc&) {
        // A spare is optional. Do not interrupt a frame already in flight.
    }
}

bool LiveRenderer::reserve_geometry(UINT64 bytes,uint8_t*& cpu,D3D12_GPU_VIRTUAL_ADDRESS& gpu,
                                    bool immutable,D3D12_GPU_VIRTUAL_ADDRESS* upload) {
    bytes=(bytes+15)&~UINT64(15);
    const bool cache=immutable && discrete_;
    auto& pages=cache?staticPages_:geometryPages_;
    if (pages.empty() || pages.back().capacity-pages.back().used<bytes) {
        if (!add_geometry_page(std::max(geometryPageSize,bytes),cache)) return false;
    }
    auto& page=allocation_page(pages,bytes);
    gpu=page.buffer->GetGPUVirtualAddress()+page.used;
    if (upload) *upload=gpu;
    if (page.local) gpu=page.local->GetGPUVirtualAddress()+page.used;
    cpu=page.mapped+page.used;
    page.used+=bytes;
    return true;
}

// Static page tails are append-only. Copy once before any of the field,
// shadow, depth and color passes, on their existing command list. Buffers
// decay to COMMON between submissions and promote to COPY_DEST on copy.
void LiveRenderer::stage_geometry(ID3D12GraphicsCommandList* cmd) {
    for (auto& page:staticPages_) {
        if (!page.local || page.used==page.copied) continue;
        cmd->CopyBufferRegion(page.local.Get(),page.copied,page.buffer.Get(),page.copied,page.used-page.copied);
        D3D12_RESOURCE_BARRIER ready{};
        ready.Transition={page.local.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                          D3D12_RESOURCE_STATE_COPY_DEST,
                          D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER|D3D12_RESOURCE_STATE_INDEX_BUFFER};
        cmd->ResourceBarrier(1,&ready);
        page.copied=page.used;
    }
}

bool LiveRenderer::upload_mesh_entry(const em2dx::render_ipc::MeshAssetEntry& e, const uint8_t* arena_data, const render_ipc::SceneDrawCmd& draw, UploadedMesh* reuse) {
    using namespace em2dx::render_ipc;
    if (e.mesh_id == 0 || e.vb_stride < 12 || e.vb_bytes == 0 || e.ib_bytes == 0) return false;
    if (e.pos_offset < 0 || static_cast<uint32_t>(e.pos_offset) + 12u > e.vb_stride) return false;
    if (static_cast<uint64_t>(e.vb_data_offset) + e.vb_bytes > kAssetDataBytes) return false;
    if (static_cast<uint64_t>(e.ib_data_offset) + e.ib_bytes > kAssetDataBytes) return false;
    // Support FLOAT3 (2) and FLOAT4 (3) position declarations.
    if (e.pos_type != 2 && e.pos_type != 3) return false;

    const bool basis=e.vb_stride==kStaticBasisStride && !(e.flags&2);
    const UINT vtx_count = e.vb_bytes / e.vb_stride;
    const UINT idx_stride = e.ib_is_32bit ? 4u : 2u;
    const UINT idx_count = e.ib_bytes / idx_stride;
    if (vtx_count == 0 || idx_count < 3) return false;

    const uint8_t* vb_src = vertex_source(e,arena_data);
    if(!vb_src) return false;
    const uint8_t* ib_src = arena_data + e.ib_data_offset;

    UploadedMesh m{};
    std::vector<LiveVertex> verts;
    XMVECTOR minPos=XMVectorReplicate(1e30f);
    XMVECTOR maxPos=XMVectorReplicate(-1e30f);
    float maxWeight=0, liquidWeight=0;
    bool any_valid = false;
    bool missingNormal=false;
    const bool has_nrm = (e.nrm_offset >= 0 && static_cast<uint32_t>(e.nrm_offset) + 12u <= e.vb_stride);
    const bool has_uv = (e.uv_offset >= 0 && static_cast<uint32_t>(e.uv_offset) + 8u <= e.vb_stride);

    // The 72-byte static stream is uploaded verbatim. Scan its prefix
    // for bounds without materializing another stream.
    // If repair is needed, decode the entire mesh together for adjacency.
    bool packed=basis && e.pos_offset==0 && e.nrm_offset==12 && !(e.flags&7);
    if (packed) {
        static_assert(sizeof(LiveVertex)==56 && offsetof(LiveVertex,color)==32);
        for (UINT i=0;i<vtx_count;++i) {
            LiveVertex v;
            memcpy(&v,vb_src+size_t(i)*kStaticBasisStride,sizeof(v));
            const auto& n=v.nrm;
            const float len2=n.x*n.x+n.y*n.y+n.z*n.z;
            const float p[3]={v.pos.x,v.pos.y,v.pos.z}, normal[3]={n.x,n.y,n.z};
            if (!is_finite_f3(p) || !is_finite_f3(normal) || !(len2>1e-6f)) {
                packed=false;
                m=UploadedMesh{};
                minPos=XMVectorReplicate(1e30f);
                maxPos=XMVectorReplicate(-1e30f);
                break;
            }
            auto point=XMLoadFloat3(&v.pos);
            minPos=XMVectorMin(minPos,point);
            maxPos=XMVectorMax(maxPos,point);
        }
        any_valid=packed;
    }
    if (!packed) verts.resize(vtx_count);
    for (UINT i = 0; i < verts.size(); ++i) {
        const uint8_t* row = vb_src + static_cast<size_t>(i) * e.vb_stride;
        if (basis || e.vb_stride == sizeof(LiveVertex)) memcpy(&verts[i].color,row+32,24);
        float pos[3]{};
        memcpy(pos, row + e.pos_offset, sizeof(pos));
        if (!is_finite_f3(pos)) {
            pos[0] = pos[1] = pos[2] = 0.0f;
        } else {
            // All three coordinates are finite. Reduce XYZ together instead
            // of invoking six independent floating-point library functions.
            const XMVECTOR p=XMVectorSet(pos[0],pos[1],pos[2],0);
            minPos=XMVectorMin(minPos,p);
            maxPos=XMVectorMax(maxPos,p);
            any_valid = true;
        }
        verts[i].pos = {pos[0], pos[1], pos[2]};

        if (has_nrm) {
            float nrm[3]{};
            memcpy(nrm, row + e.nrm_offset, sizeof(nrm));
            if ((e.flags&2) && e.vb_stride==sizeof(LiveVertex)) {
                const float n=fmaxf(fabsf(nrm[0]),fmaxf(fabsf(nrm[1]),fabsf(nrm[2])));
                const auto& c=verts[i].color;
                maxWeight=fmaxf(maxWeight,fabsf(c.w)*n);
                // Both oscillators vary independently from zero to one.
                liquidWeight=fmaxf(liquidWeight,n*fmaxf(fabsf(c.x-c.y),fmaxf(fabsf(c.x),fabsf(c.y))));
            }
            float len_sq = nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2];
            if (is_finite_f3(nrm) && len_sq > 1e-6f) {
                float inv = 1.0f / sqrtf(len_sq);
                verts[i].nrm = {nrm[0] * inv, nrm[1] * inv, nrm[2] * inv};
            } else {
                verts[i].nrm = {};
                missingNormal=true;
            }
        } else {
            verts[i].nrm = {};
            missingNormal=true;
        }

        if (has_uv) {
            float uv[2]{};
            memcpy(uv, row + e.uv_offset, sizeof(uv));
            if (std::isfinite(uv[0]) && std::isfinite(uv[1])) {
                verts[i].uv = {uv[0], uv[1]};
            } else {
                verts[i].uv = {0.0f, 0.0f};
            }
        } else {
            verts[i].uv = {0.0f, 0.0f};
        }
    }

    const bool smooth=latest_frame_.header.game_hwnd && (visuals_&kWorldLighting) &&
        !(e.flags&7) && (draw.surface.shader_flags&4) && !draw.blend &&
        !draw.start_index && draw.index_count==idx_count;
    if (missingNormal && !(e.flags&2)) {
        unsigned changed=repair_normals(verts,ib_src,idx_count,e.ib_is_32bit!=0,smooth,draw.base_vertex);
        static unsigned reports=0;
        if (changed && reports++<12)
            diagnostic("NI_NORMALS: mesh=%u adjusted=%u/%u missing=%d\n",e.mesh_id,changed,vtx_count,missingNormal);
    }

    m.mesh_id = e.mesh_id;
    m.update_seq = static_cast<uint32_t>(
        InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(const_cast<uint32_t*>(&e.update_seq)), 0, 0));
    m.vertex_count = vtx_count;
    m.index_count = idx_count;
    ink::capture(m.inkRoots,vb_src,e.vb_stride,vtx_count,idx_count,m.inkSurface);
    m.index_format = e.ib_is_32bit ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT;
    m.max_wave_weight=maxWeight;
    m.max_liquid_weight=(e.flags&2)?liquidWeight:1.f;
    XMStoreFloat3(&m.bounds_min,minPos);
    XMStoreFloat3(&m.bounds_max,maxPos);
    m.has_bounds = any_valid;

    const bool hose=(e.flags&2)!=0;
    if (hose && e.vb_stride!=kHoseStride && e.vb_stride!=sizeof(LiveVertex)) return false;
    const UINT stride=(basis || hose)?e.vb_stride:UINT(sizeof(LiveVertex));
    // Keep the original bounds and bounce selection. Only trim immutable,
    // complete static bindings. Secondary charts still use source indices.
    const bool trim=packed && smooth && !draw.base_vertex;
    auto span=trim?static_span(ib_src,idx_count,e.ib_is_32bit!=0,vtx_count):StaticSpan{0,vtx_count};
    // Use untrimmed, immutable CPU positions and source indices. A managed
    // stream revision rebuilds the complete UploadedMesh including bounds.
    if (packed && (draw.surface.shader_flags&4) && !draw.base_vertex)
        m.fieldRanges.build(vb_src,vtx_count,stride,ib_src,idx_count,e.ib_is_32bit!=0);
    // Batched veins can span an entire room. Separate their spike groups
    // once, before trimming the static stream or uploading to GPU memory.
    if (draw.surface.shader_flags==0x20104 && !draw.base_vertex &&
        !draw.start_index && draw.index_count==idx_count && e.pos_offset==0)
        m.crystalCenters=crystal_centers(vb_src,vtx_count,e.vb_stride,ib_src,idx_count,e.ib_is_32bit!=0);
    m.first_vertex=span.first;
    const auto* start=vb_src+size_t(span.first)*stride;
    const UINT64 vb_upload_bytes=UINT64(span.count)*stride;
    const void* vertex_data=(basis || hose)?static_cast<const void*>(start):verts.data();
    if (stride==kHoseStride) m.has_bounds=false; // Positions expand in VSMain.
    // Batch small meshes into persistently mapped upload pages. Both views
    // keep fixed offsets, including when a ribbon rewrites its index data.
    const UINT64 ibBytes=UINT64(idx_count)*idx_stride;
    const UINT64 ibOffset=(vb_upload_bytes+15)&~UINT64(15);
    const UINT64 bytes=ibOffset+ibBytes;
    D3D12_GPU_VIRTUAL_ADDRESS base{};
    // A subdivided actor may change both counts every frame. Keep its page
    // until growth requires another allocation, and rebuild both active views.
    // Command submission has retired before this mapped memory is reused.
    if (reuse && reuse->geometryCapacity>=bytes) {
        m.geometryCapacity=reuse->geometryCapacity;
        m.vertices=reuse->vertices;
        base=m.uploadVB=reuse->uploadVB;
    } else {
        m.geometryCapacity=bytes;
        if (e.flags==5 && draw.material_kind==MaterialKind::ActorCaster) {
            // Buckets bound cumulative page use even for gradual growth.
            m.geometryCapacity=4096;
            while (m.geometryCapacity<bytes) m.geometryCapacity*=2;
        }
        if (!reserve_geometry(m.geometryCapacity,m.vertices,base,!reuse && !(e.flags&7),&m.uploadVB)) return false;
    }
    m.indices=m.vertices+ibOffset;
    m.uploadIB=m.uploadVB+ibOffset;
    if (trim)
        soften_static_seams(start,span.count,ib_src,idx_count,e.ib_is_32bit!=0,m.repairedNormals,span.first);
    if (basis && missingNormal) {
        for (UINT i=0;i<vtx_count;++i)
            if (memcmp(vb_src+size_t(i)*stride+12,&verts[i].nrm,12))
                m.repairedNormals.push_back({i,verts[i].nrm});
    }
    if (!m.repairedNormals.empty()) copy_static_stream(m.vertices,start,vb_upload_bytes,m.repairedNormals,{},span.first);
    else memcpy(m.vertices,vertex_data,vb_upload_bytes);
    memcpy(m.indices,ib_src,ibBytes);
    m.vbv={base,static_cast<UINT>(vb_upload_bytes),stride};
    m.ibv={base+ibOffset,static_cast<UINT>(ibBytes),m.index_format};

    if (reuse) {
        *reuse=std::move(m);
        return true;
    }
    meshes_.emplace(e.mesh_id, std::move(m));
    mesh_order_.push_back(e.mesh_id);
    return true;
}

static bool needs_secondary_frame(const render_ipc::SceneSurface& s) {
    const unsigned flags=s.shader_flags;
    if ((flags&12)==4 && s.harmonics[7][2]==1) return true; // DetailAlpha
    return (flags&12)==12 && !(flags&32) &&
        s.harmonics[7][0]==1 && s.harmonics[7][1];
}

void LiveRenderer::Decoded::run() {
    if (!vertex::expand(src,bytes,stride,vertices.data())) revision=0;
    done=true;
}
void CALLBACK LiveRenderer::Decoded::callback(PTP_CALLBACK_INSTANCE,void* ctx,PTP_WORK) {
    static_cast<Decoded*>(ctx)->run();
}
const uint8_t* LiveRenderer::vertex_source(const render_ipc::MeshAssetEntry& e,const uint8_t* data) const {
    if(uint64_t(e.vb_data_offset)+e.vb_bytes>render_ipc::kAssetDataBytes) return nullptr;
    if(e._pad1!=vertex::streamTag) return data+e.vb_data_offset;
    if(!decoded_ || !e.mesh_id || e.mesh_id>render_ipc::kMaxMeshAssets) return nullptr;
    const auto& job=decoded_[e.mesh_id-1];
    if(!job.revision || job.revision!=e.update_seq ||
       job.bytes!=e.vb_bytes || job.stride!=e.vb_stride) return nullptr;
    return reinterpret_cast<const uint8_t*>(job.vertices.data());
}
void LiveRenderer::prepare_vertices(const render_ipc::AssetArena& arena,UINT count) {
    // Decode each changed stream once for all depth, color and lighting passes.
    // Finish all allocations before submitting jobs. The producer may reuse
    // the shared source immediately after the frame response.
    Decoded* jobs[render_ipc::kMaxMeshAssets];
    unsigned n=0;
    std::bitset<render_ipc::kMaxMeshAssets> seen;
    for(const auto& draw:latest_frame_.draws) {
        if(!draw.mesh_hash || draw.mesh_hash>count) continue;
        const auto i=UINT(draw.mesh_hash)-1;
        const auto& e=arena.meshes[i];
        if(e._pad1!=vertex::streamTag || seen[i] || e.ready!=2 || e.mesh_id!=i+1 ||
           !e.update_seq || !e.vb_bytes || e.vb_bytes%4 ||
           uint64_t(e.vb_data_offset)+e.vb_bytes>render_ipc::kAssetDataBytes) continue;
        seen.set(i);
        if(!decoded_) decoded_=std::make_unique<Decoded[]>(render_ipc::kMaxMeshAssets);
        auto& job=decoded_[i];
        if(job.revision==e.update_seq) continue;
        job.vertices.resize(e.vb_bytes/4);
        job.src=arena.data+e.vb_data_offset;
        job.bytes=e.vb_bytes;
        job.stride=e.vb_stride;
        job.revision=e.update_seq;
        job.done=false;
        jobs[n++]=&job;
    }
    static const bool parallel=GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)>=4;
    for(unsigned i=0;i<n;++i) {
        auto& job=*jobs[i];
        if(parallel && i+1<n && job.bytes>=32768) {
            if(!job.work) job.work=CreateThreadpoolWork(Decoded::callback,&job,nullptr);
            if(job.work) { SubmitThreadpoolWork(job.work); continue; }
        }
        job.run();
    }
    for(unsigned i=0;i<n;++i) {
        auto& job=*jobs[i];
        if(job.work) WaitForThreadpoolWorkCallbacks(job.work,TRUE);
        if(!job.done) job.run();
        job.src=nullptr;
    }
}
UINT LiveRenderer::sync_arena(em2dx::render_ipc::AssetArenaHandle& arena, UINT max_new_per_call) {
    if (!arena.is_open()) return 0;
    auto* a = arena.get();
    uint32_t count = static_cast<uint32_t>(
        InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(&a->mesh_count), 0, 0));
    if (count > em2dx::render_ipc::kMaxMeshAssets) count = em2dx::render_ipc::kMaxMeshAssets;

    UINT uploaded = 0;
    prepare_vertices(*a,count);
    // Only touch referenced entries. Walking the full arena costs more on
    // every level transition and stalls startup when a helper reattaches.
    bool seen[em2dx::render_ipc::kMaxMeshAssets]{};
    for (const auto& draw:latest_frame_.draws) {
        if (!draw.mesh_hash || draw.mesh_hash>count) continue;
        auto i=static_cast<uint32_t>(draw.mesh_hash)-1;
        if (seen[i] && !draw.base_vertex) continue;
        seen[i]=true;
        if (max_new_per_call > 0 && uploaded >= max_new_per_call) break;
        const auto& e = a->meshes[i];
        LONG ready = InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(const_cast<uint32_t*>(&e.ready)), 0, 0);
        if (ready != 2 || e.mesh_id != i+1 || !vertex_source(e,a->data)) continue;
        auto it = meshes_.find(e.mesh_id);
        if (it != meshes_.end()) {
            // Another draw (even within this frame) may reuse the same IB
            // with a signed base. Promote once, retaining absolute patches.
            auto& cached=it->second;
            if (draw.base_vertex && cached.compact() && e.vb_stride==render_ipc::kStaticBasisStride &&
                UINT64(cached.vertex_count)*e.vb_stride==e.vb_bytes &&
                UINT64(e.vb_data_offset)+e.vb_bytes<=render_ipc::kAssetDataBytes) {
                uint8_t* cpu=nullptr;
                D3D12_GPU_VIRTUAL_ADDRESS gpu{};
                if (!reserve_geometry(e.vb_bytes,cpu,gpu,!(e.flags&7),&cached.uploadVB)) continue;
                copy_static_stream(cpu,vertex_source(e,a->data),e.vb_bytes,cached.repairedNormals);
                cached.vertices=cpu;
                // Only the vertex range moved. The old index range is not
                // contiguous with it, so a later morph must reserve both.
                cached.geometryCapacity=e.vb_bytes;
                cached.vbv={gpu,e.vb_bytes,e.vb_stride};
                cached.first_vertex=0;
            }
            uint32_t seq = static_cast<uint32_t>(
                InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(const_cast<uint32_t*>(&e.update_seq)), 0, 0));
            if (seq!=cached.update_seq && !(e.flags&7)) {
                // A managed NiDataStream can carry morph output. Rebuild
                // packed ranges, bounds, repaired normals, bounce selection
                // and secondary charts even if neither buffer is DYNAMIC.
                if (e.mesh_id!=draw.mesh_hash || !upload_mesh_entry(e,a->data,draw,&cached)) {
                    cached.index_count=0;
                    cached.has_bounds=false;
                }
                continue;
            }
            if (seq!=cached.update_seq && e.flags==5 &&
                draw.material_kind==em2dx::render_ipc::MaterialKind::ActorCaster) {
                // Fixed-size updates below assume that the previous VB and IB
                // still fit. A stale actor would also disagree with game depth.
                if (e.mesh_id!=draw.mesh_hash || e.vb_stride!=sizeof(LiveVertex) ||
                    e.vb_bytes%sizeof(LiveVertex) || e.ib_bytes%(e.ib_is_32bit?4u:2u) ||
                    !upload_mesh_entry(e,a->data,draw,&cached)) {
                    cached.index_count=0;
                    cached.has_bounds=false;
                }
                continue;
            }
            if (seq != it->second.update_seq && e.vb_stride && e.vb_stride == it->second.vbv.StrideInBytes &&
                static_cast<uint64_t>(e.vb_data_offset) + e.vb_bytes <= em2dx::render_ipc::kAssetDataBytes) {
                const uint32_t count_v = e.vb_bytes / e.vb_stride;
                auto& mesh=it->second;
                if (count_v==mesh.vertex_count && e.vb_bytes==mesh.vbv.SizeInBytes) {
                    if (e.flags&4) {
                        if (uint64_t(e.ib_data_offset)+e.ib_bytes>em2dx::render_ipc::kAssetDataBytes ||
                            e.ib_bytes!=mesh.ibv.SizeInBytes) continue;
                        memcpy(mesh.indices,a->data+e.ib_data_offset,e.ib_bytes);
                        mesh.ibv.BufferLocation=mesh.uploadIB;
                    }
                    memcpy(mesh.vertices,vertex_source(e,a->data),e.vb_bytes);
                    mesh.vbv.BufferLocation=mesh.uploadVB;
                    ink::capture(mesh.inkRoots,vertex_source(e,a->data),e.vb_stride,count_v,mesh.index_count,mesh.inkSurface);
                    mesh.layers.clear();
                    mesh.repairedNormals.clear();
                    mesh.fieldRanges={};
                    mesh.update_seq=seq;
                    mesh.has_bounds=false;
                }
            }
            continue;
        }
        if (upload_mesh_entry(e, a->data,draw)) {
            ++uploaded;
        }
    }
    // A mesh can be shared across draws with distinct base vertices or
    // partial index ranges. Read the CPU arena, never the upload pages.
    if (visuals_&kWorldLighting) for (const auto& dc:latest_frame_.draws) {
        if (!dc.mesh_hash || dc.mesh_hash>count) continue;
        const bool secondary=needs_secondary_frame(dc.surface);
        const bool emitting=MaterialLight::read(dc).gain>0;
        if (!secondary && !emitting) continue;
        auto it=meshes_.find(UINT(dc.mesh_hash));
        if (it==meshes_.end()) continue;
        auto& mesh=it->second;
        const auto& e=a->meshes[dc.mesh_hash-1];
        if (e.ready!=2 || e.mesh_id!=dc.mesh_hash || !vertex_source(e,a->data) ||
            uint64_t(e.vb_data_offset)+e.vb_bytes>render_ipc::kAssetDataBytes ||
            uint64_t(e.ib_data_offset)+e.ib_bytes>render_ipc::kAssetDataBytes) continue;
        if (emitting && mesh.has_bounds && e.update_seq==mesh.update_seq && !(e.flags&7) &&
            (dc.start_index || dc.base_vertex || mesh.index_count!=dc.index_count) &&
            std::none_of(mesh.emitters.begin(),mesh.emitters.end(),[&](const auto& l){return l.matches(dc);})) {
            EmittingRange range;
            if (range.measure(dc,vertex_source(e,a->data),e.vb_bytes,e.vb_stride,e.pos_offset,
                              a->data+e.ib_data_offset,e.ib_bytes,e.ib_is_32bit!=0))
                mesh.emitters.push_back(range);
        }
        if (!secondary) continue;
        if (mesh.vbv.StrideInBytes!=render_ipc::kStaticBasisStride ||
            !dc.index_count || dc.index_count%3 || dc.start_index>=mesh.index_count ||
            dc.index_count>mesh.index_count-dc.start_index ||
            std::any_of(mesh.layers.begin(),mesh.layers.end(),[&](auto& l){return l.matches(dc);})) continue;
        if (e.vb_stride!=72 || e.vb_bytes!=UINT64(mesh.vertex_count)*e.vb_stride ||
            e.ib_bytes!=mesh.ibv.SizeInBytes) continue;
        auto data=layer_frames(vertex_source(e,a->data),mesh.vertex_count,
            a->data+e.ib_data_offset,mesh.index_count,mesh.index_format==DXGI_FORMAT_R32_UINT,
            dc.start_index,dc.index_count,dc.base_vertex);
        UploadedMesh::LayerStream l{dc.start_index,dc.index_count,dc.base_vertex};
        if (data.frames.empty()) continue;
        const UINT bytes=UINT(data.frames.size()*sizeof(LayerFrame));
        constexpr UINT stride=render_ipc::kStaticBasisStride;
        const UINT vbBytes=data.indices.empty()?0:UINT(data.frames.size()*stride);
        const UINT ibBytes=UINT(data.indices.size()*sizeof(uint32_t));
        const UINT64 total=UINT64(bytes)+vbBytes+ibBytes;
        D3D12_GPU_VIRTUAL_ADDRESS start{};
        uint8_t* mapped=nullptr;
        // Dynamic meshes discard their layer stream on each update. Keep
        // those allocations individually releasable instead of growing pages.
        if (!(e.flags&7) && mesh.has_bounds && mesh.update_seq<=1) {
            if (!reserve_geometry(total,mapped,start,true)) continue;
        } else {
            if (FAILED(create_upload_buffer(device_,total,l.buffer))) continue;
            D3D12_RANGE noRead{};
            void* ptr=nullptr;
            if (FAILED(l.buffer->Map(0,&noRead,&ptr))) continue;
            mapped=static_cast<uint8_t*>(ptr);
            start=l.buffer->GetGPUVirtualAddress();
        }
        memcpy(mapped,data.frames.data(),bytes);
        if (!data.indices.empty()) {
            // Repeat only seam vertices and rebase the affected range.
            auto* dst=mapped+bytes;
            // Do not read back from write-combined upload pages.
            const auto* src=vertex_source(e,a->data);
            copy_static_stream(dst,src,e.vb_bytes,mesh.repairedNormals,data.duplicates);
            memcpy(dst+vbBytes,data.indices.data(),ibBytes);
            l.splitVertices={start+bytes,vbBytes,stride};
            l.splitIndices={start+bytes+vbBytes,ibBytes,DXGI_FORMAT_R32_UINT};
        }
        if (l.buffer) l.buffer->Unmap(0,nullptr);
        l.view={start,bytes,sizeof(LayerFrame)};
        mesh.layers.push_back(std::move(l));
    }
    return uploaded;
}

// The prefix only rejects unrelated materials. Always validate the
// entire top mip before changing the surface response.
static UploadedTex::Finish material_finish(const render_ipc::TexAssetEntry& e,const uint8_t* src) {
    struct Override { UINT width,height,prefix,full; UploadedTex::Finish finish; };
    static constexpr Override overrides[]={
        // Exact installed top levels. The costumes share shaders with
        // scenery and the Doctor shares a material path with the boss.
        {512,512,0xb6ee281du,0x06b595c5u,UploadedTex::Daylight}, // Tree canopy behind the house windows
        {512,512,0x8e4b70eeu,0xbf4a1cbau,UploadedTex::Costume},
        {512,512,0xb73d2b20u,0x7c7842a9u,UploadedTex::Costume},
        {512,512,0x4636b10bu,0x017d6023u,UploadedTex::Costume},
        {512,512,0xaf951886u,0xd6e20db1u,UploadedTex::RideMetal},
        {512,512,0xb684171bu,0x16e6721bu,UploadedTex::RideMetal},
        {1024,1024,0x9c55ad04u,0xa23f65e4u,UploadedTex::RideMetal},
        {256,256,0x9772bfe5u,0xc9c06404u,UploadedTex::Doctor},
        {256,256,0x4e15809au,0x777052ffu,UploadedTex::BlotInk}, // SpatterFlowerNG_D_tex.nif
        {512,512,0x4751018eu,0x7e450477u,UploadedTex::Enamel}, // basherbeetleworxng_d_tex.nif
        {512,512,0xe2f7b1eau,0x5fe8b004u,UploadedTex::Enamel}, // beetleworxBasherFloatGraveyardNG_D_tex.nif
        {256,256,0x2fcb3269u,0x9ce3b827u,UploadedTex::BlotInk}, // slobber1NG_D_tex.nif
        {256,256,0x2e14544du,0xf4f467c8u,UploadedTex::BlotInk}, // spatter1ng_d_tex.nif
        {256,256,0x2bdc6f06u,0x76a5a655u,UploadedTex::BlotInk}, // spatterAfricaNG_D_tex.nif
        {256,256,0x3a47ed34u,0x10c5c541u,UploadedTex::BlotInk}, // spatterAsiaNG_D_tex.nif
        {256,256,0x2e14544du,0xd970fdb9u,UploadedTex::BlotInk}, // spatterHauntedMansionNG_D_tex.nif
        {256,256,0x670fb002u,0x2e005e30u,UploadedTex::BlotInk}, // spatterPirateNG_D_tex.nif
        {256,256,0x649e518au,0x1d2caac6u,UploadedTex::BlotInk}, // spatterdarkbeautyng_d_tex.nif
        {512,512,0x84776535u,0xf7a1eb03u,UploadedTex::BlotInk}, // spladoosh1ng_d_tex.nif
        {512,512,0x38a481b1u,0xd1480fb7u,UploadedTex::BlotInk}, // sweeperng_d_tex.nif
        {512,512,0xae6bec3du,0x8f6351cbu,UploadedTex::Fabric},
        {512,256,0x6fc399dau,0x399d071cu,UploadedTex::Fabric},
        {256,256,0xfcc3e60cu,0xa4cf077au,UploadedTex::Lamp},
        {256,512,0x9e9fcba2u,0xd718049fu,UploadedTex::Amethyst},
        {256,512,0xc38e6956u,0x1c034c0fu,UploadedTex::Citrine},
        {1024,1024,0x28edbe1eu,0x798f3bd0u,UploadedTex::Carving},
        // Waterfall carvings and the two reliefs flanking the machine.
        {512,512,0x4897eeeau,0xad620d06u,UploadedTex::FallsStone},
        {512,512,0xabf6b8b0u,0x8509a736u,UploadedTex::FallsStone},
        {512,512,0xeff116cau,0xe7063b0du,UploadedTex::FallsStone},
        {512,512,0x78443c4cu,0x0fa015adu,UploadedTex::FallsStone},
        {512,512,0xdc0a25a1u,0x903e4b53u,UploadedTex::FallsStone}
    };
    using Format=render_ipc::TexFormat;
    if (e.width<16 || e.height<16 || e.data_bytes<64) return UploadedTex::Standard;
    uint32_t prefix=2166136261u;
    for (UINT i=0;i<64;++i) prefix=(prefix^src[i])*16777619u;
    for (const auto& rule:overrides) {
        if (prefix!=rule.prefix || e.width!=rule.width || e.height!=rule.height) continue;
        const bool raw=rule.finish==UploadedTex::BlotInk || rule.finish==UploadedTex::Enamel;
        const bool bc1=rule.finish==UploadedTex::Doctor || (rule.finish==UploadedTex::RideMetal && rule.width==1024);
        if (e.format!=(raw?Format::BGRA8:bc1?Format::BC1:Format::BC3) ||
            e.row_pitch!=(bc1?2:4)*e.width) continue;
        const UINT bytes=e.width*e.height*(raw?4:1)/(bc1?2:1);
        if (e.data_bytes<bytes) continue;
        uint32_t id=prefix;
        for (UINT i=64;i<bytes;++i) id=(id^src[i])*16777619u;
        if (id==rule.full) return rule.finish;
    }
    return UploadedTex::Standard;
}

// Height maps live with their original texture generation. Unlike the
// evictable filtered-color cache, they can share an append-only RT heap.
// Learn the mip sizes this level actually uses. Never precompute any
// texels. The first view still builds the complete authored mip chain.
ID3D12Resource* LiveRenderer::ColorReserve::take(
        const D3D12_RESOURCE_DESC& desc,UINT64 size,UINT64 space) {
    unsigned index=0;
    for (;index<shapesUsed;++index) {
        const auto& d=shapes[index].desc;
        if (d.Width==desc.Width && d.Height==desc.Height && d.MipLevels==desc.MipLevels) break;
    }
    // A full 1024-square RGBA8 mip chain needs over 5 MiB. Excluding it
    // forces an allocation in the middle of a turn, even in an empty cache.
    if (index==shapesUsed && index<std::size(shapes) && size<=(6ull<<20)) {
        shapes[index]={desc,size};
        ++shapesUsed;
    }
    if (index<shapesUsed) {
        auto& shape=shapes[index];
        shape.demand=(std::min)(shape.demand+1,64u);
        if (shape.available) for (unsigned i=0;i<count;++i) if (slots[i].shape==index) {
            --shape.available;
            bytes-=size;
            auto* target=slots[i].target.Detach();
            --count;
            if (i!=count) slots[i]=std::move(slots[count]);
            return target;
        }
    }
    // Give unused targets back before they could displace a visible map.
    while (count && bytes>space-size) {
        auto& slot=slots[--count];
        auto& shape=shapes[slot.shape];
        --shape.available;
        bytes-=shape.bytes;
        slot.target.Reset();
    }
    return nullptr;
}

void LiveRenderer::ColorReserve::replenish(ID3D12Device* device,IDXGIAdapter3* adapter,UINT64 space,UINT64 budget) {
    if (!adapter || !shapesUsed) return;
    // Phase spares out while there is still room for visible textures.
    // Keep the reserve under one eighth of the user's cache allocation.
    const UINT64 limit=(std::min)(budget/8,UINT64(48)<<20);
    if (space<limit+(32ull<<20)) {
        for (unsigned i=0;i<2 && count;++i) {
            auto& slot=slots[--count];
            auto& shape=shapes[slot.shape];
            --shape.available;
            bytes-=shape.bytes;
            slot.target.Reset();
        }
        return;
    }
    if (count==std::size(slots) || bytes>=limit || GetTickCount64()<retryAfter) return;
    unsigned pick=shapesUsed, score=0;
    for (unsigned i=0;i<shapesUsed;++i) {
        const auto& shape=shapes[i];
        // A room can introduce a batch of maps after just one sample of
        // the same dimensions. Keep one for uncommon sizes too. Bound the
        // larger blanks so they can't crowd out the small, frequent maps.
        const bool large=shape.bytes>(2ull<<20);
        if (shape.available>=(large?2u:20u) || shape.bytes>limit-bytes) continue;
        const unsigned need=(shape.demand+1)/(shape.available+1);
        if (need>score && need>=2) {pick=i;score=need;}
    }
    if (!score) return;
    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    auto& shape=shapes[pick];
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    if (FAILED(adapter->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info)) ||
        info.Budget<info.CurrentUsage+(128ull<<20) ||
        FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&shape.desc,
            D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&slots[count].target)))) {
        retryAfter=GetTickCount64()+2000;
        return;
    }
    slots[count++].shape=pick;
    ++shape.available;
    bytes+=shape.bytes;
}

bool LiveRenderer::allocate_height(ID3D12GraphicsCommandList* cmd,const D3D12_RESOURCE_DESC& desc,UploadedTex& map) {
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    constexpr UINT64 pageSize=4ull<<20;
    const auto info=device_->GetResourceAllocationInfo(0,1,&desc);
    if (info.Alignment==D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT && info.SizeInBytes<=pageSize) {
        if (heightPages_.empty() || heightPages_.back().capacity-heightPages_.back().used<info.SizeInBytes) {
            D3D12_HEAP_DESC hd{};
            hd.Properties=heap;
            hd.SizeInBytes=pageSize;
            hd.Flags=D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES;
            auto& page=heightPages_.emplace_back();
            if (SUCCEEDED(device_->CreateHeap(&hd,IID_PPV_ARGS(&page.heap)))) page.capacity=pageSize;
            else heightPages_.pop_back();
        }
        if (!heightPages_.empty()) {
            auto& page=heightPages_.back();
            if (page.capacity-page.used>=info.SizeInBytes &&
                SUCCEEDED(device_->CreatePlacedResource(page.heap.Get(),page.used,&desc,
                    D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&map.heightField)))) {
                page.used+=info.SizeInBytes;
                // The first operation on a placed RT must initialize its
                // compression metadata. Its full extent is drawn below.
                cmd->DiscardResource(map.heightField.Get(),nullptr);
                return true;
            }
        }
    }
    return SUCCEEDED(device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
        D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&map.heightField)));
}

bool LiveRenderer::upload_tex_entry(const em2dx::render_ipc::TexAssetEntry& e, const uint8_t* arena_data) {
    using namespace em2dx::render_ipc;
    if (e.tex_id == 0 || e.tex_id > kMaxTexAssets+2) return false;
    if (e.width == 0 || e.height == 0 || e.row_pitch == 0 || e.data_bytes == 0) return false;
    if (e.format == TexFormat::Unknown) return false;
    if (static_cast<uint64_t>(e.data_offset) + e.data_bytes > kTexDataBytes) return false;

    const DXGI_FORMAT fmt = static_cast<DXGI_FORMAT>(e.format);
    if (!e.mip_count || e.mip_count>12) return false;
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = e.width;
    td.Height = e.height;
    td.DepthOrArraySize = 1;
    td.MipLevels = UINT16(e.mip_count);
    td.Format = fmt;
    td.SampleDesc.Count = 1;
    UploadedTex tex{};
    if (fmt==DXGI_FORMAT_BC1_UNORM || fmt==DXGI_FORMAT_BC3_UNORM || fmt==DXGI_FORMAT_B8G8R8A8_UNORM)
        tex.finish=material_finish(e,arena_data+e.data_offset);
    if (tex.finish==UploadedTex::FallsStone) fallsRoom_=true;
    tex.tex_id=e.tex_id;
    tex.width=e.width;
    tex.height=e.height;
    tex.format=fmt;
    tex.footprints.resize(e.mip_count);
    UINT rows[12]{};
    UINT64 sizes[12]{},total_bytes=0;
    device_->GetCopyableFootprints(&td,0,e.mip_count,0,tex.footprints.data(),rows,sizes,&total_bytes);
    if (!total_bytes || total_bytes>UINT64(256)*1024*1024) return false;

    // Check the tightly packed source before reserving either heap.
    UINT64 required=0;
    for (UINT level=0;level<e.mip_count;++level) {
        if (!rows[level] || !sizes[level] || sizes[level]>(e.data_bytes-required)/rows[level])
            return false;
        required+=sizes[level]*rows[level];
    }

    // Immutable arena textures share default heaps and temporary uploads.
    // The mutable shadow map keeps its own zero-offset staging resource.
    const bool immutable=e.tex_id<kMaxTexAssets;
    constexpr UINT64 pageSize=texturePageSize;
    D3D12_HEAP_PROPERTIES def_hp{D3D12_HEAP_TYPE_DEFAULT};
    if (immutable) {
        const auto alloc=device_->GetResourceAllocationInfo(0,1,&td);
        if (alloc.SizeInBytes<=pageSize && alloc.Alignment==D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT) {
            if (texturePages_.empty() || texturePages_.back().capacity-texturePages_.back().used<alloc.SizeInBytes) {
                add_texture_page();
            }
            if (!texturePages_.empty()) {
                auto& page=allocation_page(texturePages_,alloc.SizeInBytes);
                if (page.capacity-page.used>=alloc.SizeInBytes &&
                    SUCCEEDED(device_->CreatePlacedResource(page.heap.Get(),page.used,&td,
                        D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&tex.resource))))
                    page.used+=alloc.SizeInBytes;
            }
        }
    }
    if (!tex.resource && FAILED(device_->CreateCommittedResource(&def_hp,D3D12_HEAP_FLAG_NONE,&td,
            D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&tex.resource)))) return false;
    // Keep the active shared page mapped. Pending copies retain older
    // resources when we roll over. Reuse offsets only after the queue fence.
    const bool shared=immutable && total_bytes<=pageSize;
    D3D12_RANGE noRead{};
    uint8_t* dst=nullptr;
    if (shared) {
        if (!stagingPage_ || pageSize-stagingUsed_<total_bytes) {
            reset_staging_page();
            if (FAILED(create_upload_buffer(device_,pageSize,stagingPage_))) return false;
            if (FAILED(stagingPage_->Map(0,&noRead,reinterpret_cast<void**>(&stagingData_)))) {
                reset_staging_page();
                return false;
            }
        }
        dst=stagingData_;
        tex.upload=stagingPage_;
        for (auto& fp:tex.footprints) fp.Offset+=stagingUsed_;
        constexpr UINT64 mask=D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT-1;
        stagingUsed_=(stagingUsed_+total_bytes+mask)&~mask;
    } else {
        if (FAILED(create_upload_buffer(device_,total_bytes,tex.upload)) ||
            FAILED(tex.upload->Map(0,&noRead,reinterpret_cast<void**>(&dst)))) return false;
    }
    const uint8_t* src=arena_data+e.data_offset;
    for (UINT level=0;level<e.mip_count;++level) {
        const auto& fp=tex.footprints[level];
        const auto pitch=fp.Footprint.RowPitch;
        const auto bytes=sizes[level]*rows[level];
        if (sizes[level]==pitch)
            memcpy(dst+fp.Offset,src,bytes);
        else for (UINT row=0;row<rows[level];++row)
            memcpy(dst+fp.Offset+UINT64(row)*pitch,src+row*sizes[level],sizes[level]);
        src+=bytes;
    }
    if (!shared) tex.upload->Unmap(0,nullptr);

    // Populate SRV descriptor triple at slot 3 * tex_id: [albedo, default_normal, default_orm].
    D3D12_CPU_DESCRIPTOR_HANDLE h = srv_heap_->GetCPUDescriptorHandleForHeapStart();
    h.ptr += static_cast<SIZE_T>(3u * e.tex_id) * srv_inc_;

    D3D12_SHADER_RESOURCE_VIEW_DESC albedo_sv{};
    albedo_sv.Format = fmt;
    albedo_sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    albedo_sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    albedo_sv.Texture2D.MipLevels = e.mip_count;
    device_->CreateShaderResourceView(tex.resource.Get(), &albedo_sv, h);
    h.ptr += srv_inc_;

    D3D12_SHADER_RESOURCE_VIEW_DESC def_sv{};
    def_sv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    def_sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    def_sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    def_sv.Texture2D.MipLevels = 1;
    device_->CreateShaderResourceView(textures_[1].Get(), &def_sv, h);
    h.ptr += srv_inc_;
    device_->CreateShaderResourceView(textures_[2].Get(), &def_sv, h);

    uploaded_tex_.emplace(e.tex_id, std::move(tex));
    pending_tex_copies_.push_back(e.tex_id);
    return true;
}

UINT LiveRenderer::sync_tex_arena(em2dx::render_ipc::TexArenaHandle& tex_arena, UINT max_new_per_call) {
    if (!tex_arena.is_open()) return 0;
    auto* a = tex_arena.get();
    uint32_t count = static_cast<uint32_t>(
        InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(&a->tex_count), 0, 0));
    if (count > em2dx::render_ipc::kMaxTexAssets) count = em2dx::render_ipc::kMaxTexAssets;

    UINT uploaded = 0;
    bool seen[em2dx::render_ipc::kMaxTexAssets]{};
    for (const auto& draw:latest_frame_.draws) {
        const auto extraNormal=render_ipc::projected_layer_normal(draw);
        const bool vein=draw.surface.shader_flags==0x11c && draw.surface.harmonics[7][2]==11;
        for (unsigned stage=0;stage<(vein?8u:extraNormal?6u:5u);++stage) {
            const uint32_t id=vein && stage>=5 ? UINT(draw.surface.harmonics[4][stage-5]) :
                stage==5 ? extraNormal : stage==4 ? draw.surface.emission_texture :
                (draw.material_hash>>(stage*16))&65535u;
            if (!id || id>count || seen[id-1]) continue;
            seen[id-1]=true;
            if (uploaded_tex_.count(id)) continue;
            auto& e=a->textures[id-1];
            if (InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(&e.ready),0,0)!=2 ||
                e.tex_id!=id) continue;
            if (upload_tex_entry(e,a->data)) ++uploaded;
            if (max_new_per_call && uploaded>=max_new_per_call) return uploaded;
        }
    }
    return uploaded;
}

D3D12_GPU_DESCRIPTOR_HANDLE LiveRenderer::srv_table_for_tex(uint32_t tex_id) const {
    D3D12_GPU_DESCRIPTOR_HANDLE h = srv_heap_->GetGPUDescriptorHandleForHeapStart();
    if (tex_id >= 1 && tex_id <= em2dx::render_ipc::kMaxTexAssets+2 &&
        uploaded_tex_.find(tex_id) != uploaded_tex_.end()) {
        h.ptr += static_cast<UINT64>(3u * tex_id) * srv_inc_;
    }
    return h;
}

void LiveRenderer::poll_shm_frame(em2dx::render_ipc::ShmTransport& shm) {
    using namespace em2dx::render_ipc;
    uint32_t slot_idx = 0;
    SharedSlot* slot = shm.begin_read(slot_idx);
    if (!slot) return;

    const SceneSnapshotHeader hdr = slot->header;
    if (hdr.magic == kMagic && hdr.version == kVersion) {
        if (mesh_generation_!=hdr.mesh_generation) {
            staticCasters_.clear();
            for (auto& grid:rigidFields_) grid.casters.reset();
            meshes_.clear(); decoded_.reset();
            geometryPages_.clear();
            localGeometryBytes_=0;
            staticPages_.clear();
            mesh_order_.clear();
            mesh_generation_=hdr.mesh_generation;
        }
        if (texture_generation_!=hdr.texture_generation) {
            fallsRoom_=false;
            staticCasters_.clear();
            uploaded_tex_.clear();
            filteredMipBytes_=filteredMipRequest_=0;
            texturePages_.clear();
            heightPages_.clear();
            colors_={};
            stagedIds_.clear();
            reset_staging_page();
            pending_tex_copies_.clear();
            texture_generation_=hdr.texture_generation;
            particle_depth_source_=0;
        }
        uint32_t n = hdr.draw_count;
        if (n > kMaxDrawCommands) n = kMaxDrawCommands;
        latest_frame_.header = hdr;
        fluidCount_=0;
        if (slot->fluidTag==kFluidTag && slot->fluidBase==kFluidBase &&
            n<=kFluidBase && slot->fluidCount<=kMaxFluids) {
            fluidCount_=slot->fluidCount;
            memcpy(fluids_,slot->draws+kFluidBase,fluidCount_*sizeof(FluidSource));
        }
        auto& draws=latest_frame_.draws;
        draws.clear();
        if (n) {
            // Filter before choosing the camera, lights, material class and
            // descriptors. A color-only pass can still belong to another RT.
            draws.reserve(n);
            for (uint32_t i=0;i<n;++i) {
                const auto& dc=slot->draws[i];
                if (!hdr.scene_target || dc.target==hdr.scene_target)
                    draws.push_back(dc);
            }
        }
        if (hdr.scene_target && !draws.empty()) {
            CasterIndex<kMaxDrawCommands,false> index;
            unsigned indexed=0;
            // The character depth pass may target another surface. Require
            // the same NiCamera, then import only its shadow geometry.
            for (uint32_t i=0;i<n;i++) {
                auto& dc=slot->draws[i];
                if (dc.material_kind!=MaterialKind::ActorCaster || dc.target==hdr.scene_target ||
                    memcmp(dc.camera.view_proj,draws.front().camera.view_proj,64)) continue;
                while (indexed<draws.size()) {
                    index.add(draws[indexed],indexed);
                    ++indexed;
                }
                if (index.find(dc,[&](unsigned j)->const auto& {return draws[j];})==kMaxDrawCommands) {
                    draws.push_back(dc);
                    draws.back().target=hdr.scene_target;
                    draws.back().material_hash=0; // other targets only contribute depth
                }
            }
        }
        n=static_cast<uint32_t>(draws.size());
        latest_frame_.header.draw_count=n;
        // Slot ownership keeps the same-frame shadow atlas stable through upload.
        const bool soft=n==1 && (latest_frame_.draws[0].surface.shader_flags&kSoft);
        const bool paint=n==1 && latest_frame_.draws[0].surface.shader_flags==kPaintScreen;
        bool have_shadow=false;
        if (screen_fits(hdr.shadow_width,hdr.shadow_height)) {
            TexAssetEntry e{};
            e.tex_id=kMaxTexAssets+(paint?2u:unsigned(soft));
            e.format=soft?TexFormat::R32F:TexFormat::BGRA8;
            e.width=hdr.shadow_width; e.height=hdr.shadow_height;
            e.row_pitch=e.width*4; e.data_bytes=e.row_pitch*e.height;
            auto it=uploaded_tex_.find(e.tex_id);
            if (it!=uploaded_tex_.end() && (it->second.width!=e.width || it->second.height!=e.height)) {
                uploaded_tex_.erase(it);
                it=uploaded_tex_.end();
            }
            if (it==uploaded_tex_.end()) {
                have_shadow=upload_tex_entry(e,reinterpret_cast<const uint8_t*>(slot->shadow));
            } else {
                auto& t=it->second;
                uint8_t* dst=nullptr;
                if (SUCCEEDED(t.upload->Map(0,nullptr,reinterpret_cast<void**>(&dst)))) {
                    for (UINT y=0;y<e.height;++y)
                        memcpy(dst+y*t.footprints[0].Footprint.RowPitch,slot->shadow+y*e.width,e.row_pitch);
                    t.upload->Unmap(0,nullptr);
                    if (!t.needs_gpu_copy) pending_tex_copies_.push_back(e.tex_id);
                    t.needs_gpu_copy=have_shadow=true;
                }
            }
        }
        if (soft) {
            auto& dc=latest_frame_.draws[0];
            if (have_shadow) {
                particle_depth_frame_=hdr.frame_index;
                particle_depth_source_=dc.surface.depth_source;
            }
            if (!dc.surface.depth_source || particle_depth_frame_!=hdr.frame_index ||
                particle_depth_source_!=dc.surface.depth_source || !uploaded_tex_.count(kMaxTexAssets+1) ||
                (!have_shadow && (hdr.shadow_width || hdr.shadow_height))) dc.camera.flags=0;
        }
        // Every screen pass must carry its own paint image, even within one frame.
        if (paint && !have_shadow) latest_frame_.draws[0].camera.flags=0;
        if (!have_shadow) for (auto& dc:latest_frame_.draws) dc.surface.shader_flags &= ~128u;
        latest_frame_.valid = true;
    }
    shm.end_read(slot_idx);
}

void LiveRenderer::compute_scene_bounds(XMFLOAT3& out_center, float& out_radius) const {
    XMFLOAT3 bmin{1e30f, 1e30f, 1e30f};
    XMFLOAT3 bmax{-1e30f, -1e30f, -1e30f};
    bool any = false;
    for (uint32_t id : mesh_order_) {
        auto it = meshes_.find(id);
        if (it == meshes_.end() || !it->second.has_bounds) continue;
        const auto& m = it->second;
        bmin.x = fminf(bmin.x, m.bounds_min.x); bmin.y = fminf(bmin.y, m.bounds_min.y); bmin.z = fminf(bmin.z, m.bounds_min.z);
        bmax.x = fmaxf(bmax.x, m.bounds_max.x); bmax.y = fmaxf(bmax.y, m.bounds_max.y); bmax.z = fmaxf(bmax.z, m.bounds_max.z);
        any = true;
    }
    if (!any) {
        out_center = {0.0f, 0.0f, 0.0f};
        out_radius = 10.0f;
        return;
    }
    out_center = {(bmin.x + bmax.x) * 0.5f, (bmin.y + bmax.y) * 0.5f, (bmin.z + bmax.z) * 0.5f};
    float dx = bmax.x - bmin.x;
    float dy = bmax.y - bmin.y;
    float dz = bmax.z - bmin.z;
    out_radius = fmaxf(1.0f, 0.5f * sqrtf(dx * dx + dy * dy + dz * dz));
}

ID3D12PipelineState* LiveRenderer::pipeline_for(const render_ipc::SceneDrawCmd& dc,bool reflection,bool basis,bool layer,bool opaque,bool interior,bool threads,SceneryLights lighting,bool fullMaterial,bool hdr) {
    const bool billboard=(dc.surface.shader_flags&render_ipc::kHoseBillboard)!=0;
    // Key the actual pipeline. Retail prepass states can collapse onto
    // the same depth-write, LEQUAL and coverage state in our opaque pass.
    UINT depthKey=dc.depth, maskKey=dc.color_mask;
    if (!dc.blend) {
        if (!(dc.depth&2) && (dc.depth>>2)==D3D12_COMPARISON_FUNC_EQUAL)
            depthKey=(dc.depth&1)|(D3D12_COMPARISON_FUNC_LESS_EQUAL<<2);
        depthKey|=2;
        if ((maskKey&7)==7) maskKey=15;
    }
    const uint32_t key = (layer?0x10000000u:0u) | (basis?0x20000000u:0u) | (reflection?0x40000000u:0u) | (billboard?0x80000000u:0u) | dc.cull | (depthKey<<2) | (dc.blend<<8) | (maskKey<<24);
    const bool scroll=render_ipc::scroll_surface(dc.surface.shader_flags);
    const bool actor=opaque && dc.material_kind==render_ipc::MaterialKind::ActorCaster;
    const bool particle=(dc.surface.shader_flags&render_ipc::kParticle)!=0;
    if (!opaque || actor || interior || scroll || particle || threads || !scenery_[unsigned(lighting)].opaque)
        lighting=SceneryLights::General;
    const auto& programs=scenery_[unsigned(lighting)];
    bool plainStatic=false, layered=false;
    if (opaque && !actor && !fullMaterial && !interior && !scroll && !particle && !threads) {
        // Match the finish actually written to fcb.sun_dir.w. Never use
        // a cached ordinary material for a special finish on a later draw.
        const auto tex=uploaded_tex_.find(UINT(dc.material_hash&65535));
        if (tex==uploaded_tex_.end() || tex->second.finish==UploadedTex::Standard) {
            const auto flags=dc.surface.shader_flags;
            const auto variant=dc.surface.harmonics[7][2];
            plainStatic=flags==0x104 && variant==0;
            layered=programs.layered && (((flags==0x10c || flags==0x11c || flags==0x13c) && variant==0) ||
                                         (flags==0x11c && variant==11));
        }
    }
    auto& result = states_[uint64_t(key)|(uint64_t(hdr)<<44)|(uint64_t(layered)<<43)|(uint64_t(lighting)<<39)|(uint64_t(threads)<<38)|(uint64_t(particle)<<37)|(uint64_t(plainStatic)<<36)|(uint64_t(actor)<<35)|(uint64_t(opaque)<<32)|(uint64_t(interior)<<33)|(uint64_t(scroll)<<34)];
    if (result) return result.Get();
    auto d = retail_desc_;
    if (hdr) d.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
    if (particle) d.PS={particlePS_->GetBufferPointer(),particlePS_->GetBufferSize()};
    else if (scroll) d.PS={scrollPS_->GetBufferPointer(),scrollPS_->GetBufferSize()};
    else if (interior) d.PS={interiorPS_->GetBufferPointer(),interiorPS_->GetBufferSize()};
    else if (layered) d.PS={programs.layered->GetBufferPointer(),programs.layered->GetBufferSize()};
    else if (plainStatic) d.PS={programs.plain->GetBufferPointer(),programs.plain->GetBufferSize()};
    else if (actor) d.PS={actorPS_->GetBufferPointer(),actorPS_->GetBufferSize()};
    else if (opaque) d.PS={programs.opaque->GetBufferPointer(),programs.opaque->GetBufferSize()};
    if (reflection) {
        d.NumRenderTargets=2;
        d.RTVFormats[1]=DXGI_FORMAT_R10G10B10A2_UNORM;
        d.BlendState.IndependentBlendEnable=TRUE;
        auto& response=d.BlendState.RenderTarget[1];
        response=d.BlendState.RenderTarget[0];
        response.RenderTargetWriteMask=(!dc.blend && (dc.color_mask&7)==7)?D3D12_COLOR_WRITE_ENABLE_ALL:0;
    }
    D3D12_INPUT_ELEMENT_DESC expanded[7];
    if (billboard) {
        memcpy(expanded,d.InputLayout.pInputElementDescs,sizeof(expanded));
        for (unsigned i=0;i<3;++i) {
            expanded[2+i].Format=DXGI_FORMAT_R32G32B32A32_FLOAT;
            expanded[2+i].AlignedByteOffset=48+16*i;
        }
        d.InputLayout.pInputElementDescs=expanded;
    }
    if (basis) {
        memcpy(expanded,d.InputLayout.pInputElementDescs,sizeof(expanded));
        if (layer) {
            expanded[4].InputSlot=1;
            expanded[4].AlignedByteOffset=0;
        }
        expanded[3].AlignedByteOffset=sizeof(LiveVertex); // TEXCOORD2 = signed tangent
        d.InputLayout.pInputElementDescs=expanded;
    }
    // D3D9 culls the specified winding. With clockwise fronts, CCW means back.
    d.RasterizerState.CullMode = dc.cull==3 ? D3D12_CULL_MODE_BACK :
        dc.cull==2 ? D3D12_CULL_MODE_FRONT : D3D12_CULL_MODE_NONE;
    d.DepthStencilState.DepthEnable = dc.depth&1;
    d.DepthStencilState.DepthWriteMask = (dc.depth&2) ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
    UINT func = dc.depth>>2;
    if (func>=1 && func<=8) d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC(func);
    // The independent opaque target has no retail Z prepass. Populate
    // nearest depth here, then test it against the game depth at handoff.
    if (!dc.blend) {
        d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        if (!(dc.depth&2) && func==D3D12_COMPARISON_FUNC_EQUAL)
            d.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS_EQUAL;
    }
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = dc.color_mask;
    // Alpha carries internal coverage even when retail preserves its
    // destination alpha. The handoff writes RGB only.
    if (!dc.blend && (dc.color_mask&7)==7)
        d.BlendState.RenderTarget[0].RenderTargetWriteMask |= D3D12_COLOR_WRITE_ENABLE_ALPHA;
    if (dc.blend) {
        auto& rt = d.BlendState.RenderTarget[0];
        rt.BlendEnable = TRUE;
        UINT src=dc.blend&255, dst=dc.blend>>8;
        rt.SrcBlend = src>=1 && src<=11 ? D3D12_BLEND(src) : D3D12_BLEND_SRC_ALPHA;
        rt.DestBlend = dst>=1 && dst<=11 ? D3D12_BLEND(dst) : D3D12_BLEND_INV_SRC_ALPHA;
        rt.BlendOp = rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        rt.SrcBlendAlpha = D3D12_BLEND_ONE;
        rt.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    }
    if (threads) {
        auto& rt=d.BlendState.RenderTarget[0];
        rt.BlendEnable=TRUE;
        rt.SrcBlend=D3D12_BLEND_SRC_ALPHA;
        rt.DestBlend=D3D12_BLEND_INV_SRC_ALPHA;
        rt.SrcBlendAlpha=D3D12_BLEND_ONE;
        rt.DestBlendAlpha=D3D12_BLEND_INV_SRC_ALPHA;
        rt.BlendOp=rt.BlendOpAlpha=D3D12_BLEND_OP_ADD;
        d.VS={inkVS_->GetBufferPointer(),inkVS_->GetBufferSize()};
        d.InputLayout={};
        d.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        d.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS_EQUAL;
    }
    const auto start=profile.active?HelperWindow::qpc():0;
    const auto hr=device_->CreateGraphicsPipelineState(&d,IID_PPV_ARGS(&result));
    if (profile.active) {
        profile.active->pipelineMs+=(HelperWindow::qpc()-start)*profile.scale;
        ++profile.active->pipelines;
    }
    if (FAILED(hr) && (layered || plainStatic || lighting!=SceneryLights::General)) {
        // Cache the fallback too. A driver rejecting one specialization
        // must never cause missing geometry or repeated creation stalls.
        auto* fallback=pipeline_for(dc,reflection,basis,layer,opaque,interior,threads,SceneryLights::General,true,hdr);
        result=fallback;
    }
    return result.Get();
}

static D3D12_BOX transition_box(const UploadedMesh&,const render_ipc::SceneDrawCmd&,UINT,UINT);

// Sketches use four independent channels. Each material uses one full RGBA page.
// Never scale an outline or shift the sample centers by a fractional pixel.
struct SketchPage {
    UINT x{},y{},row{};
    bool place(D3D12_BOX box,UINT w,UINT h,render_ipc::SketchTile& tile,
               D3D12_RECT& scissor) {
        const UINT bw=box.right-box.left,bh=box.bottom-box.top;
        const bool wrap=x+bw>w;
        const UINT left=wrap?0:x,top=wrap?y+row:y;
        if (!bw || !bh || top+bh>h) return false;
        tile.dx=LONG(left)-LONG(box.left);
        tile.dy=LONG(top)-LONG(box.top);
        scissor={LONG(left),LONG(top),LONG(left+bw),LONG(top+bh)};
        x=left+bw; y=top;
        if (wrap || bh>row) row=bh;
        return true;
    }
};

void LiveRenderer::timestamp(ID3D12GraphicsCommandList* cmd, UINT i) {
    if (!timingActive_) return;
    cmd->EndQuery(timingHeap_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,i);
    timingMask_|=1u<<i;
}

// Transform the whole mesh bound before issuing the three axis views.
// A half coarse cell covers every possible rounding of the grid origin.
// Skinned and vertex-displaced meshes have no such rigid bound.
static float field_distance(const UploadedMesh& mesh,const render_ipc::SceneDrawCmd& dc,
                            const XMVECTOR& eye,float* extent=nullptr) {
    if (!mesh.has_bounds || dc.material_kind==render_ipc::MaterialKind::ActorCaster ||
        !(dc.surface.shader_flags&4 || render_ipc::prop_surface(dc.surface.shader_flags))) return 0;
    XMFLOAT4X4 transform;
    memcpy(&transform,dc.world,sizeof(transform));
    auto matrix=XMLoadFloat4x4(&transform);
    const auto lo=XMLoadFloat3(&mesh.bounds_min),hi=XMLoadFloat3(&mesh.bounds_max);
    const auto delta=XMVector3Transform((lo+hi)*.5f,matrix)-eye;
    for (int i=0;i<3;++i) matrix.r[i]=XMVectorAbs(matrix.r[i]);
    const auto radius=XMVector3TransformNormal((hi-lo)*.5f,matrix);
    if (extent) *extent=(std::max)({XMVectorGetX(radius),XMVectorGetY(radius),XMVectorGetZ(radius)});
    const auto gap=XMVectorAbs(delta)-radius;
    return (std::max)({XMVectorGetX(gap),XMVectorGetY(gap),XMVectorGetZ(gap)});
}

LiveRenderer::PreparedDraw LiveRenderer::prepare_draw(const render_ipc::SceneDrawCmd& dc,
        UINT target,bool world,bool allowBasis) const {
    if (!(dc.depth&1) || dc.target!=target || !dc.camera.flags) return {};
    const bool actor=dc.material_kind==render_ipc::MaterialKind::ActorCaster;
    // Missing assets leave the game's original draw visible. The fallback
    // white texture is never a valid replacement for a missing albedo.
    unsigned resident=0;
    for (unsigned i=0;i<4;++i)
        resident|=unsigned(uploaded_tex_.contains(UINT(dc.material_hash>>(16*i))&65535u))<<i;
    auto loaded=[&](unsigned stage) { return (resident>>stage)&1u; };
    const float extra=(dc.surface.shader_flags&4)?dc.surface.harmonics[7][2]:0;
    if (((dc.surface.shader_flags&render_ipc::kEmission) || (extra>=1 && extra<=3) || (extra>=7 && extra<=9)) &&
        (!loaded(1) || !loaded(2) || !uploaded_tex_.count(dc.surface.emission_texture))) return {};
    if (extra==13 && (!loaded(0) || !loaded(1) || !loaded(2) || !loaded(3) ||
        !uploaded_tex_.count(dc.surface.emission_texture))) return {};
    if (extra==10 && !loaded(1)) return {};
    if (extra==4 && (!loaded(1) || !loaded(2))) return {};
    if ((extra==5 || extra==6) && (!loaded(0) || (extra==5 && !loaded(1)))) return {};
    const auto program=dc.surface.shader_flags;
    if (render_ipc::prop_surface(program) && ((!world && !(program&128)) || !loaded(1) ||
        (dc.surface.vertex_mode>=2 && !loaded(2)) ||
        (((dc.surface.vertex_mode>=5 && dc.surface.vertex_mode<=6) || dc.surface.vertex_mode==8 || dc.surface.vertex_mode==9) && !uploaded_tex_.count(dc.surface.emission_texture)))) return {};
    if (program==render_ipc::kProjectorScreen &&
        (!loaded(3) || !uploaded_tex_.count(dc.surface.emission_texture))) return {};
    const unsigned slots=program==render_ipc::kProjectorScreen?4u:program==render_ipc::kVertexColor?0u:render_ipc::scroll_surface(program)?render_ipc::scroll_textures(program>>27):
        program==render_ipc::kPaintScreen?2u:render_ipc::alpha_surface(program) && (program>>29)!=2 && (program>>29)!=5 ? 2u :
        (program&render_ipc::kGlow)?render_ipc::glow_textures(program):render_ipc::particle_textures(program);
    if ((slots>=2 && !loaded(1)) || (slots>=3 && !loaded(2))) return {};
    if ((!actor && program!=render_ipc::kSketch && slots && !loaded(0)) || ((dc.surface.shader_flags&(8|8192|render_ipc::kHose)) && !loaded(1)) ||
        ((dc.surface.shader_flags&16) && !loaded(2)) ||
        ((dc.surface.shader_flags&4096) && !loaded(3))) return {};
    auto it = meshes_.find(static_cast<UINT>(dc.mesh_hash));
    if (it==meshes_.end()) return {};
    auto& m = it->second;
    if (dc.base_vertex && m.compact()) return {};
    const UploadedMesh::LayerStream* layer=nullptr;
    if (allowBasis && m.vbv.StrideInBytes==render_ipc::kStaticBasisStride && world && needs_secondary_frame(dc.surface))
        for (const auto& l:m.layers) if (l.matches(dc)) { layer=&l; break; }
    if (bool(dc.surface.shader_flags&render_ipc::kHoseBillboard)!=(m.vbv.StrideInBytes==render_ipc::kHoseStride)) return {};
    if (!dc.index_count || dc.start_index>=m.index_count ||
        dc.index_count>m.index_count-dc.start_index) return {};
    const auto& port = dc.camera.viewport;
    if (!(port[2]>0 && port[3]>0 && port[2]<=1.01f && port[3]<=1.01f)) return {};
    return {&m,layer,resident};
}

void LiveRenderer::Preparation::run() {
    for (size_t i=0;i<draws.size();++i)
        renderer->prepared_[i]=renderer->prepare_draw(draws[i],target,world,basis);
    complete=true;
}

void LiveRenderer::TexturePreparation::run() {
    using Timer=std::chrono::steady_clock;
    const auto start=Timer::now();
    added=renderer->sync_tex_arena(*arena,0);
    ms=std::chrono::duration<double,std::milli>(Timer::now()-start).count();
    done=true;
}
void CALLBACK LiveRenderer::TexturePreparation::callback(PTP_CALLBACK_INSTANCE,void* ctx,PTP_WORK) {
    static_cast<TexturePreparation*>(ctx)->run();
}

void CALLBACK LiveRenderer::Preparation::callback(PTP_CALLBACK_INSTANCE,void* ctx,PTP_WORK) {
    static_cast<Preparation*>(ctx)->run();
}

void LiveRenderer::record_scene(ID3D12GraphicsCommandList* cmd,
                                D3D12_CPU_DESCRIPTOR_HANDLE rtv,
                                D3D12_CPU_DESCRIPTOR_HANDLE dsv,
                                UINT width, UINT height,
                                bool wireframe,
                                float time_sec,
                                UINT& out_draws_issued,
                                std::span<const render_ipc::SceneDrawCmd> draws,
                                render_ipc::SketchTile* tiles, RECT* occupied,
                                const D3D12_TEXTURE_COPY_LOCATION* rgbaReadback) {
    out_draws_issued = 0;

    if (!textures_uploaded_) {
        UINT ts = 64;
        for (int i = 0; i < 3; ++i) {
            D3D12_RESOURCE_DESC td = textures_[i]->GetDesc();
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
            UINT64 total_bytes = 0;
            device_->GetCopyableFootprints(&td, 0, 1, 0, &fp, nullptr, nullptr, &total_bytes);
            D3D12_TEXTURE_COPY_LOCATION cl_dst{textures_[i].Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {0}};
            D3D12_TEXTURE_COPY_LOCATION cl_src{tex_uploads_[i].Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
            cl_src.PlacedFootprint = fp;
            cmd->CopyTextureRegion(&cl_dst, 0, 0, 0, &cl_src, nullptr);
            D3D12_RESOURCE_BARRIER b{};
            b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition = {textures_[i].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                            D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
            cmd->ResourceBarrier(1, &b);
        }
        (void)ts;
        textures_uploaded_ = true;
    }

    if (!pending_tex_copies_.empty()) {
        for (uint32_t tex_id : pending_tex_copies_) {
            auto it = uploaded_tex_.find(tex_id);
            if (it == uploaded_tex_.end() || !it->second.needs_gpu_copy) continue;
            auto& t = it->second;
            D3D12_TEXTURE_COPY_LOCATION cl_dst{t.resource.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {0}};
            D3D12_TEXTURE_COPY_LOCATION cl_src{t.upload.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
            if (t.sampled) {
                D3D12_RESOURCE_BARRIER copy{};
                copy.Transition={t.resource.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                 D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST};
                cmd->ResourceBarrier(1,&copy);
            }
            t.sampled=true;
            for (UINT level=0;level<t.footprints.size();++level) {
                cl_dst.SubresourceIndex=level;
                cl_src.PlacedFootprint=t.footprints[level];
                cmd->CopyTextureRegion(&cl_dst,0,0,0,&cl_src,nullptr);
            }
            D3D12_RESOURCE_BARRIER b{};
            b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition = {t.resource.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                            D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
            cmd->ResourceBarrier(1, &b);
            if (tex_id<render_ipc::kMaxTexAssets) stagedIds_.push_back(tex_id);
            t.needs_gpu_copy = false;
        }
        pending_tex_copies_.clear();
    }

    // Packed opacity and distortion layers must bypass color processing.
    UINT features=visuals_;
    bool fullScreen=true;
    for (const auto& draw:draws) {
        if (render_ipc::scroll_surface(draw.surface.shader_flags) || draw.surface.shader_flags==render_ipc::kPaintScreen || render_ipc::alpha_surface(draw.surface.shader_flags) || draw.surface.shader_flags&(512|1024|2048|8192|render_ipc::kSketch|render_ipc::kHose|render_ipc::kGlow|render_ipc::kParticle)) {
            features=0;
            break;
        }
        const auto& v=draw.camera.viewport;
        if (v[0]!=0 || v[1]!=0 || v[2]!=1 || v[3]!=1) {
            features&=kSurfaceVisuals;
            fullScreen=false;
        }
    }
    const bool postprocess=!replayMode_ && ((features&~kSurfaceVisuals)!=0 || ((features&kWorldLighting) && fullScreen) || probe_!=Probe::None);
    const bool highlights=!replayMode_ && (features&(16|1024|2048|16384))!=0 && probe_==Probe::None;
    auto barrier = [&](ID3D12Resource* res, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {res, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
        cmd->ResourceBarrier(1, &b);
    };
    D3D12_CPU_DESCRIPTOR_HANDLE scene_rtv = rtv;
    if (postprocess) {
        barrier(scene_rt_.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        scene_rtv = pp_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
    }

    const float clear_col[4] = {0, 0, 0, 0};
    cmd->ClearRenderTargetView(scene_rtv, clear_col, 0, nullptr);
    cmd->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    // A separate material channel preserves the full opacity range. Only
    // World needs this attachment. Effect tiles and Classic stay single-target.
    const bool worldComposite=postprocess && (features&kWorldLighting);
    const bool reflection=worldComposite && !wireframe && !tiles;
    D3D12_CPU_DESCRIPTOR_HANDLE targets[]={scene_rtv,scene_rtv};
    if (worldComposite) {
        targets[1].ptr+=3*rtv_inc_;
        barrier(reflection_rt_.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        cmd->ClearRenderTargetView(targets[1],clear_col,0,nullptr);
    }
    cmd->OMSetRenderTargets(reflection?2:1,targets,FALSE,&dsv);

    D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f};
    D3D12_RECT sc{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
    cmd->RSSetViewports(1, &vp);
    cmd->RSSetScissorRects(1, &sc);

    cmd->SetGraphicsRootSignature(root_sig_.Get());
    ID3D12DescriptorHeap* heaps[] = {srv_heap_.Get(),cutout_heap_.Get()};
    cmd->SetDescriptorHeaps(2, heaps);
    const auto cutoutBase=cutout_heap_->GetGPUDescriptorHandleForHeapStart();
    for (UINT i=10;i<=12;++i) cmd->SetGraphicsRootDescriptorTable(i,cutoutBase);
    const auto bindSampler=[&](UINT slot,const D3D12_SAMPLER_DESC& state) {
        size_t i=0;
        while (i<cutout_states_.size() && memcmp(&state,&cutout_states_[i],sizeof(state))) ++i;
        if (i==cutout_states_.size()) {
            if (i<D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE) {
                auto cpu=cutout_heap_->GetCPUDescriptorHandleForHeapStart();
                cpu.ptr+=i*cutout_stride_;
                device_->CreateSampler(&state,cpu);
                cutout_states_.push_back(state);
            } else i=0;
        }
        cmd->SetGraphicsRootDescriptorTable(slot,{cutoutBase.ptr+i*cutout_stride_});
    };
    const bool soft=draws.size()==1 && (draws.front().surface.shader_flags&render_ipc::kSoft);
    const bool paint=draws.size()==1 && draws.front().surface.shader_flags==render_ipc::kPaintScreen;
    cmd->SetGraphicsRootDescriptorTable(5,srv_table_for_tex(render_ipc::kMaxTexAssets+(paint?2u:unsigned(soft))));
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    const UINT64 frame_base = static_cast<UINT64>(frame_cb_idx_) * cb_per_frame_bytes_;
    const auto gpu_base = cb_upload_->GetGPUVirtualAddress() + frame_base;
    auto cpu_base = cb_mapped_ + frame_base;
    frame_cb_idx_ = (frame_cb_idx_ + 1) % kMaxFrameBuffers;
    const UINT64 depthOffset=cb_per_frame_bytes_-(depthSignature_?depthBytes:0);
    const UINT64 lightOffset=depthOffset-worldLightBytes;
    XMVECTOR fieldEye=XMVectorZero();
    UINT dropCount=0;
    bool ribbons=false;
    float inkClock=0;
    bool logDrops=false;
    bool traceField=false;
    auto sceneryLights=SceneryLights::General;
    if (features&kWorldLighting) {
        const unsigned mask=draws.empty()?0:draws.front().view_mask;
        auto& viewLights=lightingViews_[mask==1 || mask==2?mask:0];
        // Arena generations roll over during play. Lighting stores values,
        // not upload handles. Only a level change or camera cut invalidates it.
        const auto locationId=latest_frame_.header.views[0].flags&0xffff0000u;
        if (viewLights.location!=locationId) {
            viewLights={};
            viewLights.location=locationId;
            staticCasters_.clear();
        }
        auto& crystalHistory=viewLights.crystals;
        std::vector<bindings::WorldCrystals::Gem> overflowLights;
        auto location=art::location(latest_frame_.header.views[0].flags);
        auto lighting=gather_lights(draws,meshes_,uploaded_tex_,
            latest_frame_.header.game_hwnd?&viewLights.bounce:nullptr,lightSelection_,reverseLightOrder_,
            latest_frame_.header.game_hwnd && tuning::enabled(tuning::persistence) && fullScreen?&viewLights.room:nullptr,
            lighting_ms(),fixtureProbe_==20,&overflowLights,location);
        if (latest_frame_.header.game_hwnd) stabilize_bounce(lighting,viewLights.bounce,lighting_ms());
        if (!fullScreen) lighting.eye.w=0;
        static unsigned sceneFrames=0;
        if ((sceneFrames++%600)==0) {
            diagnostic("World camera xyz=%.2f %.2f %.2f\n",lighting.eye.x,lighting.eye.y,lighting.eye.z);
            diagnostic("World receivers=%zu inverse=%.0f ambient=%.2f %.2f %.2f\n",
                draws.size(),lighting.eye.w,lighting.ambient.x,lighting.ambient.y,lighting.ambient.z);
            for (const auto& e:lighting.sources) {
                if (!e.vector.w) break;
                diagnostic("World light type=%.0f xyz=%.2f %.2f %.2f power=%.2f %.2f %.2f\n",
                    e.vector.w,e.vector.x,e.vector.y,e.vector.z,e.energy.x,e.energy.y,e.energy.z);
            }
        }
        // Replay validation of every outgoing slot and the GPU intensity table.
        if (upperLightSlots_) for (unsigned i=1;i<=7;++i) {
            lighting.sources[i+7]=lighting.sources[i];
            if (!lighting.sources[i].vector.w) lighting.sources[i]=lighting.sources[0];
            lighting.intensity[i].value=0;
        }
        if (replayFade_) {
            // Hold a full handoff at its midpoint. Use the production history
            // with displaced sources, then optionally co-locate for a brightness check.
            BounceHistory probe{};
            auto prior=lighting;
            for (unsigned i=1;i<=7;++i) {
                auto& source=prior.sources[i];
                source.vector.x+=4;
                // The diagnostic needs distinct lights, not the same node in motion.
                source.clear_node();
            }
            stabilize_bounce(prior,probe,1000.);
            auto first=lighting;
            stabilize_bounce(first,probe,1032.);
            const double midpoint=probe.transition_ms()*.5;
            // Preserve the original 32 ms replay cadence for the 205 ms
            // room transition, stopping earlier for a retiring effect.
            for (double offset=64.;offset<midpoint;offset+=32.) {
                auto next=lighting;
                stabilize_bounce(next,probe,1000.+offset);
            }
            stabilize_bounce(lighting,probe,1000.+midpoint);
            unsigned active=0;
            for (unsigned i=1;i<15;++i) {
                if (!lighting.sources[i].vector.w) break;
                if (replayFade_==11 && !(i&1)) lighting.sources[i]=lighting.sources[i-1];
                if (fabsf(lighting.intensity[i].value-.5f)<.00001f) ++active;
            }
            if (sceneFrames==1) diagnostic("World handoff half-weight locals=%u\n",active);
        }
        // Native and packed local lights scatter in a separate loop.
        uint32_t airMask=0;
        for (unsigned i=1;i<15 && lighting.sources[i].vector.w;++i)
            if (lighting.sources[i].cone.w>=0) airMask|=1u<<i;
        lighting.sources[0].reserved[0]=airMask;
        // Use a separate bank so a vein cannot evict scene lamps. Native
        // highlights on the same stone retain their own visibility tests.
        bindings::WorldCrystals gems{};
        const bool coherent=lighting.eye.w!=0 && std::all_of(draws.begin(),draws.end(),[&](const auto& dc) {
            return !memcmp(dc.camera.camera_pos,&lighting.eye,3*sizeof(float));
        });
        auto crystalEye=lighting.eye;
        if (!coherent) crystalEye.w=0;
        crystalHistory.begin(crystalEye,lighting_ms(),latest_frame_.header.game_hwnd!=0);
        unsigned veins=0;
        std::bitset<kMaxLiveDraws> mineralDraws;
        for (const auto& dc:draws) {
            const auto flags=dc.surface.shader_flags;
            if (flags!=0x20104 && !(flags==0x104 && dc.surface.harmonics[7][2]==7)) continue;
            auto tex=uploaded_tex_.find(UINT(dc.material_hash&65535));
            if (tex==uploaded_tex_.end() || (tex->second.finish!=UploadedTex::Amethyst && tex->second.finish!=UploadedTex::Citrine)) continue;
            auto it=meshes_.find(UINT(dc.mesh_hash));
            if (it==meshes_.end() || !it->second.has_bounds) continue;
            const auto& m=it->second;
            if (dc.start_index || dc.index_count!=m.index_count || dc.base_vertex) continue;
            XMFLOAT4X4 mat;
            memcpy(&mat,dc.world,sizeof(mat));
            const auto model=XMLoadFloat4x4(&mat);
            const float scale=XMVectorGetX(XMVector3Length(model.r[0]));
            auto place=[&](XMVECTOR local,float radius) {
                XMFLOAT4 p;
                XMStoreFloat4(&p,XMVector3TransformCoord(local,model));
                const float size=scale*radius;
                if (!(size>.06f && size<7.f)) return;
                const float core=std::clamp(size*.90f,.55f,2.45f);
                p.w=9.5f+2.8f*core;
                // Keep the mineral's color zones locked to the world, including
                // adjacent pieces of the same vein drawn in separate batches.
                float t=.5f+.5f*sinf(.47f*p.x+.29f*p.z+.13f*p.y);
                t=t*t*(3-2*t);
                XMFLOAT4 energy=tex->second.finish==UploadedTex::Citrine ?
                    XMFLOAT4{2.8f,1.02f,.075f,core} :
                    XMFLOAT4{(.055f+.945f*t)*2.8f,(.48f-.445f*t)*2.8f,(1.f-.48f*t)*2.8f,core};
                crystalHistory.add(p,energy);
                // MaterialLight also recognizes the standalone glow variant.
                // Only suppress it if this draw supplied a mineral light.
                const auto index=size_t(&dc-draws.data());
                if (index<mineralDraws.size()) mineralDraws.set(index);
                ++veins;
            };
            if (flags==0x20104) {
                for (const auto& c:m.crystalCenters) place(XMVectorSet(c.x,c.y,c.z,1),c.radius);
            } else {
                auto lo=XMLoadFloat3(&m.bounds_min), hi=XMLoadFloat3(&m.bounds_max);
                XMFLOAT3 extent; XMStoreFloat3(&extent,hi-lo);
                place(XMVectorLerpV(lo,hi,XMVectorSet(.5f,.65f,.5f,0)),
                    .5f*(std::max)({extent.x,extent.y,extent.z}));
            }
        }
        // Persist stationary room lights across camera turns so nothing pops or fades.
        if (coherent && lighting.eye.w) {
            if (viewLights.roomEyeValid) {
                const float dx=lighting.eye.x-viewLights.roomEye.x,
                            dy=lighting.eye.y-viewLights.roomEye.y,
                            dz=lighting.eye.z-viewLights.roomEye.z;
                if (dx*dx+dy*dy+dz*dz>400.f) viewLights.roomEmitters.clear();
            }
            viewLights.roomEye={lighting.eye.x,lighting.eye.y,lighting.eye.z};
            viewLights.roomEyeValid=true;
        }
        auto persistRoom=[&](XMFLOAT4 center,XMFLOAT4 energy,uint32_t obj,uint32_t first) {
            if (!std::isfinite(center.x+center.y+center.z+center.w+energy.x+energy.y+energy.z+energy.w) ||
                !(center.w>0) || !(energy.x+energy.y+energy.z>0.02f)) return;
            for (auto& existing:viewLights.roomEmitters) {
                if ((obj && existing.object==obj && existing.first==first) ||
                    ((existing.center.x-center.x)*(existing.center.x-center.x)+
                     (existing.center.y-center.y)*(existing.center.y-center.y)+
                     (existing.center.z-center.z)*(existing.center.z-center.z)<.56f)) {
                    existing.center=center;
                    existing.energy=energy;
                    return;
                }
            }
            if (viewLights.roomEmitters.size()<256)
                viewLights.roomEmitters.push_back({center,energy,obj,first});
        };
        // 1) All overflow NiPointLight/NiSpotLight sources beyond the top 7.
        for (const auto& g:overflowLights) {
            crystalHistory.add(g.center,g.energy);
            persistRoom(g.center,g.energy,0,0);
        }
        // 2) Verified luminous fixtures only (MaterialLight, Lamp, Carving).
        // Blindly scraping arbitrary kGlow/emissive meshes creates uncalibrated blobs;
        // those surfaces already self-glow cleanly in linear HDR + HDR bloom.
        for (size_t idx=0;idx<draws.size();++idx) {
            if (idx<mineralDraws.size() && mineralDraws.test(idx)) continue;
            const auto& dc=draws[idx];
            const auto& s=dc.surface;
            const auto matLight=MaterialLight::read(dc);
            auto tex=uploaded_tex_.find(UINT(dc.material_hash&65535));
            const bool hasLuminousTex=tex!=uploaded_tex_.end() &&
                (tex->second.finish==UploadedTex::Lamp || tex->second.finish==UploadedTex::Carving);
            if (!(matLight.gain>0 || hasLuminousTex)) continue;
            auto it=meshes_.find(UINT(dc.mesh_hash));
            if (it==meshes_.end() || !it->second.has_bounds) continue;
            const auto& m=it->second;
            XMFLOAT4X4 mat; memcpy(&mat,dc.world,sizeof(mat));
            const auto model=XMLoadFloat4x4(&mat);
            const float scale=XMVectorGetX(XMVector3Length(model.r[0]));
            if (!(scale>0.01f && scale<50.f)) continue;
            auto lo=XMLoadFloat3(&m.bounds_min), hi=XMLoadFloat3(&m.bounds_max);
            XMFLOAT3 ext; XMStoreFloat3(&ext,hi-lo);
            const float radius=.5f*scale*(std::max)({ext.x,ext.y,ext.z});
            if (!(radius>.08f && radius<3.8f)) continue;
            XMFLOAT4 p{};
            XMStoreFloat4(&p,XMVector3TransformCoord((lo+hi)*.5f,model));
            const float core=std::clamp(radius*.55f,.30f,1.15f);
            p.w=std::clamp(6.0f+2.4f*core,6.0f,13.5f);
            float r=0,g=0,b=0;
            if (matLight.gain>0) {
                r=matLight.rgb[0]*matLight.gain; g=matLight.rgb[1]*matLight.gain; b=matLight.rgb[2]*matLight.gain;
            } else if (tex->second.finish==UploadedTex::Lamp) {
                r=1.10f; g=.58f; b=.16f;
            } else {
                r=1.05f; g=.44f; b=.08f;
            }
            const float peak=(std::max)({r,g,b,0.001f});
            const float norm=peak>1.15f?(1.15f/peak):(peak<.35f?(.50f/peak):1.f);
            const XMFLOAT4 energy{r*norm,g*norm,b*norm,core};
            crystalHistory.add(p,energy);
            if (!dc.blend && dc.material_kind==render_ipc::MaterialKind::Opaque)
                persistRoom(p,energy,dc.object_id,dc.start_index);
        }
        // 3) Re-inject all persistent stationary room emitters so behind-camera lights never fade.
        for (const auto& re:viewLights.roomEmitters) crystalHistory.add(re.center,re.energy);
        const unsigned filteredGems=crystalHistory.finish(gems);
        const unsigned activeGems=tuning::enabled(tuning::crystals)?filteredGems:0;
        if (activeGems && !latest_frame_.header.game_hwnd && sceneFrames==1)
            for (unsigned i=0;i<activeGems;++i) {
                const auto& c=gems.gems[i];
                diagnostic("World mineral x=%.2f y=%.2f z=%.2f core=%.2f\n",
                    c.center.x,c.center.y,c.center.z,c.energy.w);
            }
        lighting.sources[0].reserved[1]=activeGems;
        lighting.sources[0].reserved[2]=fallsRoom_;
        if (features==(kAllVisuals|kWorldLighting) && !replayMode_ && probe_==Probe::None)
            sceneryLights=lighting.sceneryLights();
        if (sceneFrames%600==1) {
            const auto mode=scenery_[unsigned(sceneryLights)].opaque?sceneryLights:SceneryLights::General;
            diagnostic("World scenery program=%s\n",mode==SceneryLights::Key?"key":
                mode==SceneryLights::Point?"point":"general");
        }
        if (fallsRoom_ && coherent && reflection && fullScreen && !rgbaReadback && probe_==Probe::None &&
            (features&2) && !draws.empty()) {
            // Instance IDs 0..191 are spray and vent beads. The rest
            // follow the actual, temporally filtered crystal positions.
            dropCount=192+8*activeGems;
            logDrops=(sceneFrames%600==1 || (!latest_frame_.header.game_hwnd && sceneFrames==1));
        }
        if (activeGems && sceneFrames%600==1)
            diagnostic("World crystal clusters=%u emitters=%u\n",veins,activeGems);
        fieldEye=XMLoadFloat4(&lighting.eye);
        traceField=lighting.eye.w!=0 && !omitField_ && !tiles && !rgbaReadback;
        // The selection score in ambient.w is CPU-only after stabilization.
        lighting.ambient.w=traceField?1.f+.38f*strengths_[1]:-1.f;
        if (location && location->name=="ftl_blotworxdragon" && !tiles && !rgbaReadback && tuning::enabled(tuning::props)) {
            // Inner rim, liquid height, outer bank and unwrapped pulse phase.
            const double clock=latest_frame_.header.game_hwnd?lighting_ms():0.;
            lighting.furnace={9.8f,-.5f,22.f,float(fmod(clock,60000.)*.001)};
        }
        if (sceneFrames==1 && (lighting.windows[0].center.w || lighting.furnace.x))
            diagnostic("World apertures=%u furnace=%.1f\n",unsigned(std::count_if(std::begin(lighting.windows),std::end(lighting.windows),
                [](auto& w){return w.center.w>0;})),lighting.furnace.x);
        memcpy(cpu_base+lightOffset,&lighting,sizeof(lighting));
        const bindings::WorldClusters clusters(lighting,coherent);
        memcpy(cpu_base+lightOffset+sizeof(lighting),&clusters,sizeof(clusters));
        if (activeGems) memcpy(cpu_base+lightOffset+sizeof(lighting)+sizeof(clusters),&gems,sizeof(gems));
        // Bind lights to currently submitted geometry. Keep the shared
        // stream immutable so neither camera inherits the other's set.
        using Source=render_ipc::FluidSource;
        constexpr unsigned sourceCapacity=bindings::WorldFluids::capacity;
        Source sources[sourceCapacity];
        unsigned sourceCount=fluidCount_,eyes=0,bulbs=0,firstSocket=sourceCapacity;
        bool exitLit=false;
        std::copy_n(fluids_,sourceCount,sources);
        // World-space area sources, shared by the story and arcade variants.
        // The same clustered falloff, material response and blockers used by
        // brush lights apply to actors, machinery and scenery in either view.
        const unsigned stageBegin=sourceCount;
        if (location && !tiles && !rgbaReadback && tuning::enabled(tuning::props)) {
            const float t=latest_frame_.header.game_hwnd?
                float(fmod(lighting_ms(),60000.)*.001):0.f;
            const float pulse=sinf(t*3.14159265f);
            auto add=[&](Source light) {
                if(sourceCount<sourceCapacity) sources[sourceCount++]=light;
            };
            if(location->name=="ftl_blotworxdragon") {
                // The moat is continuous. Give the individual wall fixtures
                // separate sources at their lenses and under the pipe outlets.
                add({{7.8f,13.9f,-20.8f},1.4f,{8.6f,14.2f,-20.4f},1.85f,{1,.21f,.018f},0});
                add({{-17,11.4f,-1.1f},2.3f,{-16,10.8f,-5.6f},1.55f,{.085f,.49f,1},0});
                add({{-11,17,6.7f},1.2f,{-12,16.8f,6.2f},1.45f,{1,.06f,.01f},0});
            } else if(location->name=="ftl_prescottsarena") {
                // Arc lamps across the moving loader, counterlit by the
                // pulsing red wall generator and reflected floor vents.
                add({{-8,8,-2},3.1f,{1,8,8},.86f,{.09f,.49f,1},0});
                add({{13,8,-14},3.4f,{17,8,-10},1.13f+.19f*pulse,{1,.044f,.009f},0});
                add({{-10,1,4},2.2f,{-3,1,10},.68f,{1,.27f,.039f},0});
            } else if(location->name=="mst_newride") {
                // Thinner, paint and the two banks of carnival lamps.
                add({{1,1,-16},3.3f,{1,6,-16},1.12f,{.22f,1,.036f},0});
                add({{-3,1,10},3.3f,{-3,6,10},1.16f,{.035f,.37f,1},0});
                add({{-10,.4f,-8},2.5f,{-10,.4f,5},.63f,{.22f,1,.084f},0});
                add({{5,9,-9},3.6f,{6,9,6},.99f+.08f*pulse,{1,.41f,.061f},0});
            }
        }
        const unsigned stageCount=sourceCount-stageBegin;
        const bool trackFixtures=tuning::enabled(tuning::persistence) && coherent && !tiles && !rgbaReadback && latest_frame_.header.game_hwnd;
        auto& fixtures=viewLights.fixtures;
        // Private replay only. Test LOD dropout with actual resolved
        // emitters, leaving the receiving surfaces and camera unchanged.
        std::vector<std::pair<const render_ipc::SceneDrawCmd*,unsigned>> probeLights;
        if (trackFixtures) fixtures.begin(lighting_ms(),draws.front().camera.camera_pos);
        if (coherent && !tiles && !rgbaReadback) for (const auto& dc:draws) {
            const auto& s=dc.surface;
            if (dc.blend || !(dc.depth&1) || sourceCount>=sourceCapacity) continue;
            if (tuning::enabled(tuning::carving) && location && location->name=="rbc_falls" && !eyes && s.shader_flags==0x20104 &&
                dc.index_count==4377 && sourceCount+6<=sourceCapacity) {
                auto it=uploaded_tex_.find(UINT(dc.material_hash&65535));
                if (it==uploaded_tex_.end() || it->second.finish!=UploadedTex::Carving) continue;
                // Ray hits on the three pairs of sockets, bridge capture.
                // Short segments sit just above the emissive insets.
                constexpr Source sockets[]={
                    {{-73.1f,-14.5f,-247.0f},.59f,{-72.5f,-15.36f,-247.f},.93f,{1,.36f,.019f},0},
                    {{-70.5f,-15.3f,-249.1f},.60f,{-69.9f,-14.45f,-249.2f},.93f,{1,.17f,.008f},0},
                    {{-61.3f,-21.94f,-245.4f},1.f,{-59.45f,-23.18f,-245.35f},1,{1,.31f,.009f},0},
                    {{-54.3f,-23.08f,-246.f},1.f,{-52.54f,-21.94f,-246.27f},1,{1,.21f,.009f},0},
                    {{-46.95f,-13.02f,-255.1f},.6f,{-46.26f,-13.99f,-254.85f},.9f,{1,.31f,.015f},0},
                    {{-44.98f,-14.05f,-253.91f},.6f,{-44.42f,-13.15f,-253.9f},.9f,{1,.24f,.011f},0}};
                firstSocket=sourceCount;
                for (auto& socket:sockets) sources[sourceCount++]=socket;
                eyes=6;
            }
            // The DEC exit marquee is one mesh with hundreds of tiny bulbs.
            // Bounce the average warm ramp from two cheek strips and the
            // brow. Keep their positions local to the submitted door.
            if (tuning::enabled(tuning::marquee) && !exitLit && s.shader_flags==0x104 && s.harmonics[7][2]==13 &&
                dc.index_count==3360 && sourceCount+3<=sourceCapacity) {
                XMFLOAT4X4 matrix;
                memcpy(&matrix,dc.world,sizeof(matrix));
                const auto model=XMLoadFloat4x4(&matrix);
                const float radius=5.1f*XMVectorGetX(XMVector3Length(model.r[0]));
                if (radius>.04f && radius<2.f) {
                    constexpr float strips[][4]={{-27,37,-32,-14},{-27,37,14,32},{-18,56,-11,11}};
                    for (const auto& strip:strips) {
                        auto point=[&](float z) {
                            XMFLOAT3 p;
                            XMStoreFloat3(&p,XMVector3TransformCoord(XMVectorSet(strip[0],strip[1],z,1),model));
                            return p;
                        };
                        const auto a=point(strip[2]), b=point(strip[3]);
                        sources[sourceCount++]={{a.x,a.y,a.z},radius,{b.x,b.y,b.z},.42f,{1,.58f,.27f},0};
                    }
                    bulbs+=3;
                    exitLit=true;
                }
            }
            // Material lights follow the submitted transform, including
            // moving props in sectors without a hand-authored palette.
            const auto index=size_t(&dc-draws.data());
            if (!tuning::enabled(tuning::props) || (index<mineralDraws.size() && mineralDraws[index])) continue;
            const auto light=MaterialLight::read(dc);
            if (!light.gain) continue;
            auto it=meshes_.find(UINT(dc.mesh_hash));
            if (it==meshes_.end() || !it->second.has_bounds) continue;
            const auto& m=it->second;
            XMFLOAT4X4 matrix;
            memcpy(&matrix,dc.world,sizeof(matrix));
            auto model=XMLoadFloat4x4(&matrix);
            auto lo=XMLoadFloat3(&m.bounds_min), hi=XMLoadFloat3(&m.bounds_max);
            if (dc.start_index || dc.base_vertex || dc.index_count!=m.index_count) {
                auto range=std::find_if(m.emitters.begin(),m.emitters.end(),[&](const auto& l){return l.matches(dc);});
                if (range==m.emitters.end()) continue;
                lo=XMVectorSet(range->lo[0],range->lo[1],range->lo[2],0);
                hi=XMVectorSet(range->hi[0],range->hi[1],range->hi[2],0);
            }
            float radius=.5f*XMVectorGetX(XMVector3Length(XMVector3TransformNormal(hi-lo,model)));
            if (!(radius>.04f && radius<2.5f)) continue;
            XMFLOAT3 p;
            XMStoreFloat3(&p,XMVector3TransformCoord(.5f*(lo+hi),model));
            float core=std::clamp(.43f*radius,.14f,.68f);
            bool same=false;
            for (unsigned i=fluidCount_;i<sourceCount;++i) {
                auto a=sources[i].a;
                if (fabsf(a[0]-p.x)+fabsf(a[1]-p.y+core)+fabsf(a[2]-p.z)<.025f) same=true;
            }
            if (same) continue;
            sources[sourceCount++]={{p.x,p.y-core,p.z},core,{p.x,p.y+core,p.z},
                light.gain,{light.rgb[0],light.rgb[1],light.rgb[2]},0};
            if (fixtureProbe_) probeLights.emplace_back(&dc,sourceCount-1);
            else if (trackFixtures) fixtures.record(dc,sources[sourceCount-1]);
            ++bulbs;
        }
        if (fixtureProbe_ && !probeLights.empty()) {
            const auto* camera=draws.front().camera.camera_pos;
            fixtures={};
            for (double t:{1000.,1050.}) {
                fixtures.begin(t,camera);
                for (auto [draw,slot]:probeLights) fixtures.record(*draw,sources[slot]);
            }
            // Preserve the brush stream and separately authored eye sockets.
            unsigned keep=fluidCount_+stageCount;
            for (unsigned i=fluidCount_;i<sourceCount;++i)
                if (i>=firstSocket && i-firstSocket<eyes) sources[keep++]=sources[i];
            firstSocket=eyes?fluidCount_+stageCount:sourceCapacity;
            sourceCount=keep;
            fixtures.begin(1100.,camera);
            if (fixtureProbe_==21) fixtures.append({},sources,sourceCount,fluidCount_);
            diagnostic("Fixture dropout: observed=%u retained=%u\n",unsigned(probeLights.size()),sourceCount-keep);
        } else if (trackFixtures && tuning::enabled(tuning::props)) fixtures.append(draws,sources,sourceCount,fluidCount_);
        if (sceneFrames==1)
            diagnostic("World emitters: sockets=%u glow props=%u\n",eyes,bulbs);
        const bindings::WorldFluids liquids(sources,sourceCount,crystalEye,firstSocket,stageBegin,stageCount);
        if (features==(kAllVisuals|kWorldLighting) && !replayMode_ && probe_==Probe::None) {
            const auto reduced=lighting.specialize(sceneryLights,liquids.count,!liquids.electric && !liquids.sockets);
            sceneryLights=scenery_[unsigned(reduced)].opaque ? reduced : SceneryLights::General;
        }
        if (profile.active) {
            profile.active->lightProgram=unsigned(sceneryLights);
            profile.active->tubes=liquids.count;
        }
        if (sceneFrames==1) diagnostic("World scenery variant=%u\n",unsigned(sceneryLights));
        memcpy(cpu_base+lightOffset+sizeof(lighting)+sizeof(clusters)+sizeof(gems),&liquids,sizeof(liquids));
        const bindings::WorldPalette palette(latest_frame_.header.views[0].flags);
        memcpy(cpu_base+lightOffset+sizeof(lighting)+sizeof(clusters)+sizeof(gems)+sizeof(liquids),&palette,sizeof(palette));
        if(liquids.count || activeGems) {
            const bindings::LightPages pages(liquids,gems,activeGems);
            memcpy(cpu_base+lightOffset+bindings::pageOffset,&pages,sizeof(pages));
        }
        static unsigned arcFrames=0;
        if (liquids.count && ((liquids.electric && arcFrames++%120==0) ||
            sceneFrames%600==1 || (!latest_frame_.header.game_hwnd && sceneFrames==1)))
            diagnostic("World fluids=%u uploaded=%u brush=%u electric=%u\n",
                fluidCount_,liquids.count,liquids.brush,liquids.electric);
    }
    cmd->SetGraphicsRootConstantBufferView(8,gpu_base+lightOffset);
    cmd->SetGraphicsRootDescriptorTable(15,fieldSrv_);
    cmd->SetGraphicsRootDescriptorTable(21,skySrv_);
    for (unsigned i=0;i<3;++i) cmd->SetGraphicsRootDescriptorTable(16+i,srv_table_for_tex(0));
    UINT draw_slot = 0;
    // Observer frames without a named surface use the most common color target.
    UINT target=latest_frame_.header.scene_target;
    if (!target) {
        std::unordered_map<UINT,UINT> counts;
        UINT best=0;
        for (const auto& dc : draws) {
            if ((dc.color_mask & 7) && ++counts[dc.target]>best) {
                best=counts[dc.target];
                target=dc.target;
            }
        }
    }
    SketchPage pages[4]{};
    const bool world=(features&kWorldLighting) && !tiles && !rgbaReadback;
    // Resolve draw dependencies once. The render thread may build derived
    // texture views below, but arena membership and geometry stay fixed.
    const auto liveCount=std::min<size_t>(draws.size(),kMaxLiveDraws);
    prepared_.resize(liveCount);
    auto& job=preparation_;
    job.renderer=this;
    job.draws=draws.first(liveCount);
    job.target=target;
    job.world=world;
    job.basis=!wireframe && !tiles;
    job.complete=false;
    const bool parallel=world && liveCount>=128;
    if (parallel && !job.work)
        job.work=CreateThreadpoolWork(Preparation::callback,&job,nullptr);
    if (parallel && job.work) SubmitThreadpoolWork(job.work);
    else job.run();
    // On exceptions, drain the worker before the scene can be replaced.
    struct Join {
        Preparation& job;
        bool pending;
        void drain() {
            if (pending) WaitForThreadpoolWorkCallbacks(job.work,TRUE);
            pending=false;
        }
        ~Join() { drain(); }
    } preparation{job,parallel && job.work};
    // The third descriptor of each resident triple is reserved for a
    // reconstructed albedo. Other roles of the very same ID keep the
    // original SRV, including cutout masks, normal maps and shadow draws.
    auto colorMaterial=[this](const render_ipc::SceneDrawCmd& dc) {
        if (!textureOptions_.includes(dc.material_kind==render_ipc::MaterialKind::ActorCaster)) return false;
        const UINT f=dc.surface.shader_flags;
        if (dc.material_kind==render_ipc::MaterialKind::ActorCaster) return f==1 || f==65;
        if (render_ipc::prop_surface(f)) return true;
        const auto variant=dc.surface.harmonics[7][2];
        return (f&4) && !(f&~(0x2013cu|4096u)) && variant!=4 && variant!=5 && variant!=6;
    };
    auto pigmentDraw=[&](const render_ipc::SceneDrawCmd& dc) {
        return !dc.blend && (dc.depth&1) && !(dc.surface.alpha_flags&512) && colorMaterial(dc);
    };
    // The scene palette is optional. Streamed interiors and levels
    // without a palette still have ordinary authored color textures.
    const bool cacheColors=textureOptions_.mode && world && pso_filter_color_ &&
        (latest_frame_.header.game_hwnd || art::location(latest_frame_.header.views[0].flags) || captureRelief_);
    // Bytes and texels alone miss driver allocation stalls when a pan
    // exposes many small maps. Give each queue at least one visible item,
    // then yield the remaining work if preparation has taken half a ms.
    // No partially filtered texture is exposed to either player.
    const auto prepStart=std::chrono::steady_clock::now();
    const auto spent=[&] {
        return !captureRelief_ && std::chrono::steady_clock::now()-prepStart>=std::chrono::microseconds(500);
    };
    if (cacheColors) {
        ++filteredMipView_;
        const UINT64 filteredMipBudget=textureOptions_.budget();
        const UINT limit=textureOptions_.texels();
        auto fits=[&](UINT64 size) {
            if (size<=filteredMipBudget-filteredMipBytes_) return true;
            if (size<=filteredMipBudget) filteredMipRequest_=(std::max)(filteredMipRequest_,size);
            return false;
        };
        UINT made=0, pixels=0;
        bool yieldColor=false;
        // Prioritise characters when a new set streams into view.
        for (int priority=1;priority>=0;--priority) for (const auto& dc:draws) {
            if (!bakeAll_ && (yieldColor || made>=4 || pixels>=limit)) break;
            if ((dc.material_kind==render_ipc::MaterialKind::ActorCaster)!=bool(priority) ||
                dc.target!=target || !pigmentDraw(dc)) continue;
            UINT id=UINT(dc.material_hash&65535);
            auto it=uploaded_tex_.find(id);
            if (!id || it==uploaded_tex_.end()) continue;
            auto& map=it->second;
            if (map.filteredMipReady || map.width<16 || map.height<16 || map.width>2048 || map.height>2048) continue;
            if (!map.filteredMip && !fits(map.filteredMipSize)) continue;
            auto desc=map.resource->GetDesc();
            // Preserve the authored mip dimensions. Magnification is handled
            // per pixel; the optional cache holds only filtered distance levels.
            desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            // The texture descriptor is immutable until generation reset.
            // Avoid a driver query per visible instance while over budget.
            if (!map.filteredMipSize)
                map.filteredMipSize=device_->GetResourceAllocationInfo(0,1,&desc).SizeInBytes;
            const auto bytes=map.filteredMipSize;
            if (!map.filteredMip) {
                if (!fits(bytes)) continue;
                map.filteredMip.Attach(colors_.take(desc,bytes,filteredMipBudget-filteredMipBytes_));
                if (!map.filteredMip) {
                    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
                    if (FAILED(device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
                            D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&map.filteredMip)))) continue;
                    if (profile.active) ++profile.active->freshTargets;
                } else if (profile.active) ++profile.active->spareTargets;
                filteredMipBytes_+=bytes;
            }
            map.filteredMipUse=filteredMipView_;
            auto rtv=height_rtvs_->GetCPUDescriptorHandleForHeapStart();
            rtv.ptr+=id*rtv_inc_;
            auto srv=srv_heap_->GetCPUDescriptorHandleForHeapStart();
            srv.ptr+=(3*id+2)*srv_inc_;
            device_->CreateShaderResourceView(map.filteredMip.Get(),nullptr,srv);
            bool bc=map.format==DXGI_FORMAT_BC1_UNORM || map.format==DXGI_FORMAT_BC2_UNORM ||
                    map.format==DXGI_FORMAT_BC3_UNORM;
            cmd->SetPipelineState(bc?pso_repair_.Get():pso_filter_color_.Get());
            cmd->SetGraphicsRootDescriptorTable(3,srv_table_for_tex(id));
            // Keep the full viewport for stable UVs and
            // scissor rows across frames. Only publish complete chains.
            while (map.filteredMipLevel<desc.MipLevels) {
                const UINT mip=map.filteredMipLevel;
                D3D12_RENDER_TARGET_VIEW_DESC view{};
                view.Format=desc.Format;view.ViewDimension=D3D12_RTV_DIMENSION_TEXTURE2D;
                view.Texture2D.MipSlice=mip;
                device_->CreateRenderTargetView(map.filteredMip.Get(),&view,rtv);
                const UINT w=(std::max)(1u,UINT(desc.Width)>>mip);
                const UINT h=(std::max)(1u,desc.Height>>mip);
                D3D12_VIEWPORT v{0,0,float(w),float(h),0,1};
                const UINT rows=bakeAll_?h-map.filteredMipRow:
                    (std::min)(h-map.filteredMipRow,(limit-pixels)/w);
                if (!rows) break;
                D3D12_RECT rect{0,LONG(map.filteredMipRow),LONG(w),LONG(map.filteredMipRow+rows)};
                cmd->RSSetViewports(1,&v);
                cmd->RSSetScissorRects(1,&rect);
                cmd->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
                cmd->DrawInstanced(3,1,0,0);
                pixels+=rows*w;
                map.filteredMipRow+=rows;
                if (map.filteredMipRow<h) break;
                map.filteredMipRow=0;
                ++map.filteredMipLevel;
            }
            if (map.filteredMipLevel==desc.MipLevels) {
                barrier(map.filteredMip.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                map.filteredMipReady=true;
            }
            ++made;
            yieldColor=spent();
        }
        if (filteredMipRequest_ && (bakeAll_ || filteredMipView_%60==0))
            diagnostic("Color cache pressure: %llu resident, %llu requested, %llu budget\n",filteredMipBytes_,filteredMipRequest_,filteredMipBudget);
        if (made) diagnostic("World filtered mips: %u maps, %u mip texels, %llu bytes resident\n",made,pixels,filteredMipBytes_);
    }
    // Integrate the normal field once per material. The second descriptor
    // in a resident texture triple is unused (fallback maps use group 0).
    const bool relief=world && (features&128) && latest_frame_.header.game_hwnd && pso_height_;
    auto reliefMap=[&](const render_ipc::SceneDrawCmd& draw)->UploadedTex* {
        const auto flags=draw.surface.shader_flags;
        if (!relief || (flags&(8|render_ipc::kEmission)) || draw.blend ||
            (draw.surface.alpha_flags&512) || draw.material_kind==render_ipc::MaterialKind::ActorCaster ||
            (!(flags&4) && !(render_ipc::prop_surface(flags) && draw.surface.vertex_mode==0))) return nullptr;
        UINT id=UINT((draw.material_hash>>16)&65535);
        auto it=uploaded_tex_.find(id);
        if (!id || it==uploaded_tex_.end() || it->second.width<32 || it->second.height<32) return nullptr;
        return &it->second;
    };
    const auto reliefClock=relief?GetTickCount64():0;
    if (relief) {
        UINT made=0;
        for (auto& draw:draws) {
            auto* map=reliefMap(draw);
            if (!map || map->heightField) continue;
            const UINT w=(std::min)(512u,map->width), h=(std::min)(512u,map->height);
            D3D12_RESOURCE_DESC field{};
            field.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            field.Width=w; field.Height=h; field.DepthOrArraySize=field.MipLevels=field.SampleDesc.Count=1;
            field.Format=DXGI_FORMAT_R8_UNORM;
            field.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            if (!allocate_height(cmd,field,*map)) continue;
            auto rtv=height_rtvs_->GetCPUDescriptorHandleForHeapStart();
            rtv.ptr+=map->tex_id*rtv_inc_;
            device_->CreateRenderTargetView(map->heightField.Get(),nullptr,rtv);
            auto srv=srv_heap_->GetCPUDescriptorHandleForHeapStart();
            srv.ptr+=(3*map->tex_id+1)*srv_inc_;
            device_->CreateShaderResourceView(map->heightField.Get(),nullptr,srv);
            D3D12_VIEWPORT view{0,0,float(w),float(h),0,1};
            D3D12_RECT rect{0,0,LONG(w),LONG(h)};
            cmd->RSSetViewports(1,&view);
            cmd->RSSetScissorRects(1,&rect);
            cmd->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
            cmd->SetPipelineState(pso_height_.Get());
            cmd->SetGraphicsRootDescriptorTable(3,srv_table_for_tex(map->tex_id));
            cmd->DrawInstanced(3,1,0,0);
            barrier(map->heightField.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            map->heightReadyMs=reliefClock;
            // A single-frame replay has no future frames to drain the queue.
            ++made;
            if (!captureRelief_ && (made>=4 || spent())) break;
        }
        if (made) diagnostic("NI_RELIEF: baked %u height fields\n",made);
    }
    // Gamebryo drops casters outside the camera frustum even when their
    // shadows still cross visible receivers. Append only static scenery
    // to the shadow pass, after all live draws so CB indices stay aligned.
    if (profile.active) profile.active->filterMs=std::chrono::duration<double,std::milli>(
        std::chrono::steady_clock::now()-prepStart).count();
    profile.split(1);
    shadowDraws_.clear();
    if (world && !draws.empty() && latest_frame_.header.game_hwnd) {
        auto& cache=staticCasters_;
        const auto frame=latest_frame_.header.frame_index;
        CasterIndex<2048,true> index;
        auto rebuild=[&](){
            index.head.fill(0);
            for (unsigned i=0;i<cache.size();++i) index.add(cache[i].draw,i);
        };
        rebuild();
        for (auto& dc:draws) {
            if (!dc.object_id || dc.blend || !(dc.surface.shader_flags&4) || dc.material_kind==render_ipc::MaterialKind::ActorCaster) continue;
            const float extra=dc.surface.harmonics[7][2];
            if (extra==5 || extra==6) continue;
            const unsigned slot=index.find(dc,[&](unsigned i)->const auto& {return cache[i].draw;});
            auto m=meshes_.find(UINT(dc.mesh_hash));
            if ((dc.surface.shader_flags&4096) || (dc.surface.alpha_flags&512) ||
                m==meshes_.end() || !m->second.has_bounds) {
                if (slot<cache.size()) {cache.erase(cache.begin()+slot);rebuild();}
                continue;
            }
            if (slot<cache.size()) cache[slot]={dc,frame};
            else if (cache.size()<2048) {
                index.add(dc,unsigned(cache.size()));
                cache.push_back({dc,frame});
            }
        }
        // Keep static shadow casters resident for the entire level (never pop out
        // when the camera turns away). Distance-cull off-screen casters beyond the
        // shadow box so low-end GPUs never rasterize distant invisible geometry.
        std::erase_if(cache,[&](const StaticCaster& c){return meshes_.find(UINT(c.draw.mesh_hash))==meshes_.end();});
        const float cx=draws.front().camera.camera_pos[0],
                    cy=draws.front().camera.camera_pos[1],
                    cz=draws.front().camera.camera_pos[2];
        for (auto& old:cache) if (old.seen!=frame) {
            if (draws.size()+shadowDraws_.size()>=kMaxLiveDraws) break;
            const float dx=old.draw.world[12]-cx, dy=old.draw.world[13]-cy, dz=old.draw.world[14]-cz;
            if (dx*dx+dy*dy+dz*dz>58.f*58.f) continue;
            auto& caster=shadowDraws_.emplace_back(old.draw);
            caster.target=target;
            caster.camera=draws.front().camera;
        }
    }
    // If the pool was saturated, cancel the queued callback and finish
    // the work here instead of waiting for an unrelated system task.
    preparation.drain();
    if (!job.complete) job.run();
    job.draws={};
    for (const auto& caster:shadowDraws_)
        prepared_.push_back(prepare_draw(caster,target,world,false));
    profile.split(2);
    timestamp(cmd,1);
    D3D12_RESOURCE_BARRIER orderBits{};
    orderBits.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
    orderBits.UAV.pResource=fieldBits_.Get();
    // Only prime a coherent opaque submission. A later blend, depth reset
    // or partial color mask may depend on the original destination.
    const bool prime=world && fullScreen && !wireframe &&
        !(profile.active && profile.active->depthControl) &&
        std::all_of(draws.begin(),draws.end(),[](const auto& dc) {
            if (!(dc.depth&1)) return true;
            const UINT func=dc.depth>>2;
            return !dc.blend && (dc.color_mask&7)==7 &&
                   (func==D3D12_COMPARISON_FUNC_LESS_EQUAL ||
                   (!(dc.depth&2) && func==D3D12_COMPARISON_FUNC_EQUAL));
        });
    // Additional timestamps are only issued for pacing captures and timed
    // replays. Preserve the original six aggregate intervals for comparison.
    if (timeParts_ && !traceField) {
        timestamp(cmd,7); timestamp(cmd,8); timestamp(cmd,9);
    }
    auto refracting=[](const auto& dc) {
        return dc.material_kind==render_ipc::MaterialKind::ActorCaster &&
            dc.surface.harmonics[0][3]==2.f && dc.surface.harmonics[0][0]>0.f;
    };
    // Reuse the full-resolution composite scratch before postprocessing.
    // Finish the opaque background once, then refract the same image in
    // every body part. Never feed a partially drawn actor back into itself.
    const bool inkPass=world && postprocess && !wireframe &&
        std::any_of(draws.begin(),draws.end(),refracting);
    auto inkSrv=srv_heap_->GetGPUDescriptorHandleForHeapStart();
    inkSrv.ptr+=(sunIndex+7)*srv_inc_;
    // Keep the second field restricted to offline replays. Reserve the
    // additional 16 MiB only if P2 actually renders the World field. On
    // allocation failure, the original grid still validates every caster.
    const bool second=replayFields_ && traceField && !draws.empty() && draws.front().view_mask==2;
    if (second && !rigidFields_[1].bits && !secondFieldFailed_)
        secondFieldFailed_=!create_rigid_field(1);
    auto& grid=rigidFields_[second && !secondFieldFailed_?1:0];
    for (int pass=traceField?-1:world?0:1;pass<=(inkPass?3:2);++pass) {
    if (timeParts_ && pass==2) timestamp(cmd,10);
    if (pass==1) { profile.split(3); timestamp(cmd,2); }
    const bool voxelizing=pass<0, casting=pass<=0, priming=pass==1;
    if (priming && !prime) continue;
    const bool indirect=priming && depthSignature_ && draws.size()>=64;
    if (indirect) for (auto& batch:depthBatches_) batch.clear();
    if (pass!=3) draw_slot=0;
    if (pass==3) {
        cmd->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
        barrier(scene_rt_.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
        barrier(refract_rt_.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST);
        cmd->CopyResource(refract_rt_.Get(),scene_rt_.Get());
        barrier(refract_rt_.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        barrier(scene_rt_.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        cmd->OMSetRenderTargets(reflection?2:1,targets,FALSE,&dsv);
    } else if (voxelizing) {
        cmd->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
        const D3D12_RECT area{0,0,256,256};
        cmd->RSSetScissorRects(1,&area);
        constexpr UINT empty[4]{};
        cmd->ResourceBarrier(1,&orderBits);
        cmd->ClearUnorderedAccessViewUint(fieldUav_,fieldClear_->GetCPUDescriptorHandleForHeapStart(),
                                          fieldBits_.Get(),empty,0,nullptr);
        cmd->ResourceBarrier(1,&orderBits);
        cmd->SetGraphicsRootDescriptorTable(13,fieldUav_);
    } else if (casting) {
        barrier(sunDepth_.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_DEPTH_WRITE);
        cmd->OMSetRenderTargets(0,nullptr,FALSE,&sunDsv_);
        cmd->ClearDepthStencilView(sunDsv_,D3D12_CLEAR_FLAG_DEPTH,1,0,0,nullptr);
        D3D12_RECT area{0,0,sunSize+768,sunSize};
        cmd->RSSetScissorRects(1,&area);
    } else if (priming) {
        cmd->OMSetRenderTargets(0,nullptr,FALSE,&dsv);
        cmd->RSSetScissorRects(1,&sc);
    } else if (world) {
        barrier(sunDepth_.Get(),D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        cmd->OMSetRenderTargets(reflection?2:1,targets,FALSE,&dsv);
        cmd->RSSetScissorRects(1,&sc);
        cmd->SetGraphicsRootDescriptorTable(5,sunSrv_);
    }
    // Preserve Gamebryo submission order, including transparent passes.
    const size_t total=draws.size()+(casting?shadowDraws_.size():0);
    ID3D12PipelineState* bound=nullptr;
    UINT64 boundTable[24]{};
    auto bindTable=[&](UINT slot,D3D12_GPU_DESCRIPTOR_HANDLE h) {
        if (boundTable[slot]!=h.ptr) {
            boundTable[slot]=h.ptr;
            cmd->SetGraphicsRootDescriptorTable(slot,h);
        }
    };
    D3D12_VIEWPORT boundVp{};
    bool haveVp=false;
    for (size_t source=0;source<total && source<kMaxLiveDraws;++source) {
        const bool historical=source>=draws.size();
        const auto& dc=historical?shadowDraws_[source-draws.size()]:draws[source];
        if (!(dc.depth&1)) continue;
        const bool actor=dc.material_kind==render_ipc::MaterialKind::ActorCaster;
        if (inkPass && !casting && refracting(dc)!=(pass==3)) continue;
        if (draw_slot>=kMaxLiveDraws) break;
        const auto& item=prepared_[source];
        if (!item.mesh) continue;
        const auto& m=*item.mesh;
        auto loaded=[&](unsigned stage) { return (item.resident>>stage)&1u; };
        const auto program=dc.surface.shader_flags;
        const float extra=(program&4)?dc.surface.harmonics[7][2]:0;
        float extent=0;
        const float fieldGap=voxelizing || (priming && traceField)?field_distance(m,dc,fieldEye,priming?&extent:nullptr):0;
        if (voxelizing && (dc.blend || fieldGap>24.76f)) continue;
        const bool basis=m.vbv.StrideInBytes==render_ipc::kStaticBasisStride && !wireframe && !tiles;
        // Only known unmasked programs may bypass projectedCutout and testOpacity.
        const bool solid=world && !dc.blend && (dc.depth&1) && !(dc.surface.alpha_flags&512);
        const bool solidStatic=solid && dc.material_kind==render_ipc::MaterialKind::Opaque;
        const bool interior=solidStatic && program==4 && (extra==5 || extra==6);
        const bool actorProgram=actor && (program==1 || program==65);
        const bool vein=program==0x11c && extra==11;
        const bool staticProgram=solidStatic && (program==0x104 || program==0x11c || program==0x10c ||
            program==0x13c || program==0x20104) && extra!=5 && extra!=6;
        const bool solidWorld=(solid && actorProgram && loaded(0)) || staticProgram;
        // A distant wall can still hide most of the screen. Keep small
        // distant meshes in the color pass alone. Props can use position
        // only when neither the projected stencil nor alpha clips them.
        const bool solidProp=solidStatic && render_ipc::prop_surface(program) && !(program&4096);
        if (priming && (!(solidWorld || interior || solidProp) ||
            (fieldGap>12.38f && extent<.25f*fieldGap))) continue;
        const auto* layer=casting?nullptr:item.layer;
        const auto& port=dc.camera.viewport;
        const bool combined=!tiles && !rgbaReadback && !dc.blend &&
            (dc.object_clip[3] || dc.object_clip[7] || dc.object_clip[11] || dc.object_clip[15]) &&
            (actor || (program&4) || program==render_ipc::kVertexColor || program==render_ipc::kProjectorScreen || render_ipc::prop_surface(program));
        // Match the prepass rounding before perspective division. Keep the
        // viewport correction for shadow maps and sub-viewports.
        const bool staticCutout=world && program==0x104 && extra==4 &&
            dc.material_kind==render_ipc::MaterialKind::Opaque && (dc.surface.alpha_flags&512);
        // Projected paint masks need the same pixel centers as the stencil
        // writer, but must still use the PS that evaluates projectedCutout.
        const bool paintMask=solidStatic && ((program==0x1104 && (extra==0 || extra==7)) ||
            (program==0x1004 && extra==5));
        const bool clipOffset=combined && !casting && (actorProgram || staticProgram || staticCutout || paintMask) &&
            port[2]==1 && port[3]==1;
        const float pixelOrigin=clipOffset?0.f:.5f;
        D3D12_VIEWPORT viewport{port[0]*width+pixelOrigin,port[1]*height+pixelOrigin,port[2]*width,port[3]*height,0,1};
        ID3D12PipelineState* pso=nullptr;
        D3D12_BOX sourceBox{};
        D3D12_RECT destination{};
        if (tiles) {
            auto box=transition_box(m,dc,width,height);
            const bool rgba=render_ipc::rgba_layer(program);
            if (rgba) {
                // Round the copy footprint outward to include complete pixel quads.
                box.left&=~1u; box.top&=~1u;
                box.right=(std::min)(width,(box.right+1)&~1u);
                box.bottom=(std::min)(height,(box.bottom+1)&~1u);
            }
            auto& tile=tiles[&dc-draws.data()];
            D3D12_RECT region{};
            for (UINT i=0;i<(rgba?1u:4u);++i) {
                if (!pages[i].place(box,width,height,tile,region)) continue;
                auto one=dc;
                one.color_mask=rgba?15:uint8_t(1u<<i);
                pso=pipeline_for(one);
                if (pso) tile.channel=i+1;
                break;
            }
            if (!pso) continue;
            destination=region;
            if (rgbaReadback) {
                // Moving the viewport can change interpolation at texel boundaries.
                // Keep screen coordinates intact and pack during the GPU copy.
                sourceBox=box;
                region={LONG(box.left),LONG(box.top),LONG(box.right),LONG(box.bottom)};
                if (draw_slot) cmd->ClearRenderTargetView(scene_rtv,clear_col,1,&region);
            } else {
                viewport.TopLeftX+=tile.dx;
                viewport.TopLeftY+=tile.dy;
            }
            cmd->RSSetScissorRects(1,&region);
            cmd->ClearDepthStencilView(dsv,D3D12_CLEAR_FLAG_DEPTH,1,0,1,&region);
            if (destination.right>occupied->right) occupied->right=destination.right;
            if (destination.bottom>occupied->bottom) occupied->bottom=destination.bottom;
        } else if (casting) {
            if (extra==5 || extra==6 || program==render_ipc::kVertexColor || program==render_ipc::kProjectorScreen ||
                (actor && omitActorShadow_)) continue;
            if (!historical && !wireframe && !pipeline_for(dc,reflection,basis,false,solidWorld,false,false,sceneryLights,false,postprocess)) continue;
            viewport=actor?D3D12_VIEWPORT{sunSize,0,768,768,0,1}:D3D12_VIEWPORT{0,0,sunSize,sunSize,0,1};
            pso=((program&4096) || (dc.surface.alpha_flags&512))?sunPipeline_.Get():solidShadow_.Get();
            if (voxelizing) {
                if (staticProgram && basis && pso==solidShadow_.Get()) {
                    grid.casters.add(UINT(source),m.mesh_id,m.update_seq,dc.start_index,
                                      dc.index_count,dc.base_vertex,dc.world,
                                      loaded(0)?UINT(dc.material_hash&65535):0);
                    continue;
                }
                viewport={0,0,256,256,0,1};
                pso=pso==solidShadow_.Get()?fieldSolid_.Get():fieldCutout_.Get();
            } else if (profile.active) {
                if (pso==solidShadow_.Get()) ++profile.active->solid;
                else ++profile.active->clipped;
            }
        } else pso=wireframe ? pso_wire_.Get() : pipeline_for(dc,reflection,basis,layer!=nullptr,solidWorld,interior,false,sceneryLights,false,postprocess);
        if (!pso) continue;
        const bool shadowOnly=historical || (actor && (!world || !loaded(0)));
        if (!casting && shadowOnly) { if (world) ++draw_slot; continue; }
        if (priming) {
            pso=cameraDepth_[dc.cull==3?2:dc.cull==2?1:0].Get();
            if (profile.active) ++profile.active->depthDraws;
        }
        if (indirect) {
            // The depth VS consumes only stream zero. The two pixel origins
            // and three cull modes give at most six ExecuteIndirect calls.
            const UINT group=(clipOffset?0:3)+(dc.cull==3?2:dc.cull==2?1:0);
            const bool split=layer && layer->splitIndices.SizeInBytes;
            const auto object=gpu_base+(1+source)*cb_slot_stride_;
            depthBatches_[group].push_back({
                object+kMaxLiveDraws*cb_slot_stride_,object,
                split?layer->splitVertices:m.vbv,split?layer->splitIndices:m.ibv,
                {dc.index_count,1,split?0u:dc.start_index,split?0:dc.base_vertex-INT(m.first_vertex),0}});
            ++draw_slot;
            continue;
        }
        if (bound!=pso) { cmd->SetPipelineState(pso); bound=pso; }
        if (!haveVp || memcmp(&boundVp,&viewport,sizeof(viewport))!=0) {
            cmd->RSSetViewports(1,&viewport);
            boundVp=viewport;
            haveVp=true;
        }
        // Both passes are recorded into one list and submitted together.
        // Address by source index so a skipped draw cannot shift later slots.
        // Color fills shared constants before submission. Casters without a
        // color draw must provide their own constants here.
        const UINT64 offset=(1+source)*cb_slot_stride_;
        const UINT64 frame=offset+kMaxLiveDraws*cb_slot_stride_;
        const auto layerNormal=(program&4096)?render_ipc::projected_layer_normal(dc):UINT(dc.material_hash>>48);
        D3D12_GPU_DESCRIPTOR_HANDLE materialSrv{};
        const bool depthOnly=priming || pso==solidShadow_.Get() || pso==fieldSolid_.Get();
        if ((!casting && !priming) || (shadowOnly && !voxelizing)) {
            if (profile.active) ++profile.active->writes;
            FrameCBData fcb{};
            DrawCBData dcb{};
            XMFLOAT4X4 matrix;
            fcb._pad[0]=clipOffset?2.f:combined?1.f:0.f;
            fcb._pad[1]=layer?2.f:basis?1.f:0.f;
            memcpy(&matrix,combined?dc.object_clip:dc.camera.view_proj,sizeof(matrix));
            XMStoreFloat4x4(&fcb.view_proj,XMMatrixTranspose(XMLoadFloat4x4(&matrix)));
            memcpy(&fcb.camera_pos,dc.camera.camera_pos,12);
            fcb.camera_pos.w=0; // Material relief strength, independent of frame rate.
            fcb.time = time_sec;
            fcb.sun_color={};
            fcb.features=features;
            // Magnification is evaluated from source texels, including while
            // the cache is filling or full. Only RGB changes on cutout draws.
            if (world && !casting && colorMaterial(dc) && loaded(0)) {
                fcb.features|=1u<<17;
                if ((program&12)==12 && loaded(1)) fcb.features|=1u<<18;
            }
            fcb.sun_dir = {1.f/width,1.f/height,float(replayMode_),0};
            if (!casting && (features&kWorldLighting) && ((program&4) || actorProgram)) {
                auto tex=uploaded_tex_.find(UINT(dc.material_hash&65535));
                if (tex!=uploaded_tex_.end()) fcb.sun_dir.w=float(tex->second.finish);
            }
            memcpy(fcb.ear_rows,dc.ear_rows,sizeof(fcb.ear_rows));
            memcpy(&matrix,dc.world,sizeof(matrix));
            XMStoreFloat4x4(&dcb.world,XMMatrixTranspose(XMLoadFloat4x4(&matrix)));
            materialSrv=srv_table_for_tex(layerNormal);
            if (!casting) {
                auto* map=reliefMap(dc);
                if (map && map->heightField) {
                    const auto age=captureRelief_?captureAge_:reliefClock-map->heightReadyMs;
                    float t=(std::min)(1.f,float(age)/180.f);
                    fcb.camera_pos.w=t*t*(3.f-2.f*t);
                    materialSrv=srv_table_for_tex(map->tex_id);
                    materialSrv.ptr+=srv_inc_;
                    dcb._pad[0]=1.f/(std::min)(512u,map->width);
                    dcb._pad[1]=1.f/(std::min)(512u,map->height);
                }
            }
            dcb.surface = dc.surface;
            if (actor && ((!inkPass && dcb.surface.harmonics[0][3]==2) ||
                (dcb.surface.harmonics[0][3]==1 && (!loaded(3) ||
                    !uploaded_tex_.count(dc.surface.emission_texture)))))
                dcb.surface.harmonics[0][3]=0;
            if (vein) for (unsigned i=0;i<3;++i)
                if (!uploaded_tex_.count(UINT(dc.surface.harmonics[4][i])))
                    dcb.surface.harmonics[7][2]=0;
            if ((program&12)==12 && (!uploaded_tex_.count(layerNormal) ||
                !uploaded_tex_.count(dc.surface.emission_texture))) dcb.surface.harmonics[7][0]=0;
            dcb.material_kind = static_cast<UINT>(dc.material_kind);
            dcb.toon_state = dc.toon_state;
            const bool floorLights=(program&4) && (extra==8 || extra==9) && dc.surface.harmonics[7][3]==1;
            const unsigned spots=(render_ipc::prop_surface(program) || floorLights)
                ? (dc.surface.light_count==4?3:dc.surface.light_count==2?1:0) : 0;
            const size_t spotBytes=spots*sizeof(dc.spot[0]);
            if (spots) memcpy(fcb.spot,dc.spot,spotBytes);
            memcpy(cpu_base+frame,&fcb,offsetof(FrameCBData,spot)+spotBytes);
            memcpy(cpu_base+offset,&dcb,sizeof(dcb));
        } else if (!depthOnly) {
            materialSrv=srv_table_for_tex(layerNormal);
        }
        cmd->SetGraphicsRootConstantBufferView(0,gpu_base+frame);
        cmd->SetGraphicsRootConstantBufferView(1,gpu_base+offset);
        if (voxelizing && depthOnly)
            bindTable(2,srv_table_for_tex(UINT(dc.material_hash&65535)));
        if (!depthOnly) {
            for (UINT i=0;i<3;++i) {
                UINT id = (dc.material_hash>>(16*i))&65535;
                auto handle = srv_table_for_tex(id);
                if (!i) bindTable(19,handle);
                auto map=id?uploaded_tex_.find(id):uploaded_tex_.end();
                if (map==uploaded_tex_.end()) handle.ptr += i*srv_inc_;
                else if (i==0 && cacheColors && !casting && map->second.filteredMipReady && pigmentDraw(dc)) {
                    map->second.filteredMipUse=filteredMipView_;
                    handle.ptr+=2*srv_inc_;
                }
                bindTable(2+i,handle);
            }
            if ((program&4) && extra==4) {
                // Immutable descriptors survive in-flight command lists and
                // are shared between the shadow and visibility passes.
                const auto state=cutout_sampler(dc.surface.harmonics[6]);
                bindSampler(10,state);
            }
            if ((program&(512|1024|2048|4096|8192)) || render_ipc::alpha_surface(program)) {
                bindSampler(11,projection_sampler(dc.surface.depth_source,0,render_ipc::MaskSampling::read(dc)));
                if (program==8192 || render_ipc::alpha_surface(program))
                    bindSampler(12,projection_sampler(dc.surface.depth_source,1,render_ipc::MaskSampling::read(dc,1)));
            }
            // t3 is the frame shadow map. t4 varies per paintable object.
            bindTable(6,pass==3?inkSrv:srv_table_for_tex(UINT(dc.material_hash>>48)));
            if (vein) for (unsigned i=0;i<3;++i)
                bindTable(16+i,srv_table_for_tex(UINT(dc.surface.harmonics[4][i])));
            bindTable(9,materialSrv);
            bindTable(7,srv_table_for_tex(dc.surface.emission_texture));
        }
        const bool split=layer && layer->splitIndices.SizeInBytes;
        if (layer) {
            D3D12_VERTEX_BUFFER_VIEW views[]={split?layer->splitVertices:m.vbv,layer->view};
            if (!split && m.first_vertex) {
                UINT skip=m.first_vertex*views[1].StrideInBytes;
                views[1].BufferLocation+=skip;
                views[1].SizeInBytes-=skip;
            }
            cmd->IASetVertexBuffers(0,2,views);
        } else cmd->IASetVertexBuffers(0,1,&m.vbv);
        cmd->IASetIndexBuffer(split?&layer->splitIndices:&m.ibv);
        const INT drawBase=split?0:dc.base_vertex-INT(m.first_vertex);
        // Instances 0..2 cover the near volume, 3..5 the room. The clipper rejects out-of-range triangles.
        const bool measure=countSurfaces_ && pass>=2;
        if (measure) cmd->BeginQuery(surfaceHeap_.Get(),D3D12_QUERY_TYPE_PIPELINE_STATISTICS,UINT(surfaceDraws_.size()));
        cmd->DrawIndexedInstanced(dc.index_count,voxelizing?6:1,split?0:dc.start_index,drawBase,0);
        if (measure) {
            cmd->EndQuery(surfaceHeap_.Get(),D3D12_QUERY_TYPE_PIPELINE_STATISTICS,UINT(surfaceDraws_.size()));
            surfaceDraws_.push_back(unsigned(source));
        }
        if (!ribbons && !priming && !casting && inkDrips_ && (visuals_&kAllVisuals) && pass>=2 && worldComposite && !wireframe &&
            actor && program==65 && !m.inkRoots.empty() && !dc.base_vertex &&
            !dc.start_index && dc.index_count==25344 && !dc.blend && loaded(0)) {
            auto& history=inkHistory_[dc.view_mask<3?dc.view_mask:0];
            ink::Strip strip;
            ribbons=history.build(m.inkRoots,dc,latest_frame_.header.frame_dt,strip,
                                  tuning::enabled(tuning::guardianInk)?latest_frame_.header.views[0].guardian_ink:0,
                                  latest_frame_.header.views[0].jump_serial);
            if (ribbons) {
                inkClock=history.elapsed+(dropProbe_==19?.45f:0.f);
                const UINT64 tail=lightOffset+sizeof(WorldLighting)+sizeof(WorldClusters)+
                                  sizeof(WorldCrystals)+sizeof(WorldFluids)+sizeof(WorldPalette);
                for (unsigned j=0;j<ink::strands;++j) {
                    auto& s=m.inkSurface[j];
                    auto& row=strip.point[j];
                    row[0].w=s.uv.x;row[1].w=s.uv.y;
                    row[3].w=s.normal.x;row[4].w=s.normal.y;row[5].w=s.normal.z;
                    row[6].w=s.tangent.x;row[7].w=s.tangent.y;
                    row[8].w=s.tangent.z;row[9].w=s.tangent.w;
                }
                strip.point[0][2].w=inkClock;
                memcpy(cpu_base+tail,&strip,sizeof(strip));
                if (auto inkState=pipeline_for(dc,reflection,false,false,true,false,true,SceneryLights::General,false,postprocess)) {
                    cmd->SetPipelineState(inkState);
                    cmd->DrawInstanced(6*12*ink::steps,ink::strands+(tuning::enabled(tuning::jumpInk)?history.dropCount:0),0,0);
                    drewInk_=true;
                    cmd->SetPipelineState(bound);
                }
                if (!latest_frame_.header.game_hwnd && !timeParts_)
                    diagnostic("Ink ribbons roots=%u time=%.3f\n",ink::strands,inkClock);
            }
        }
        // The unused lower half of the actor tile stores the closest surface
        // seen from below. Only solid actor meshes can use this depth-only PSO.
        if (casting && actor && pso==solidShadow_.Get() && !omitContact_) {
            viewport.TopLeftY=768;
            cmd->RSSetViewports(1,&viewport);
            bound=contactShadow_.Get();
            cmd->SetPipelineState(bound);
            cmd->DrawIndexedInstanced(dc.index_count,1,dc.start_index,drawBase,0);
            if (profile.active) ++profile.active->solid;
        }
        if (rgbaReadback) {
            D3D12_TEXTURE_COPY_LOCATION src{output_.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{0}};
            barrier(output_.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
            cmd->CopyTextureRegion(rgbaReadback,UINT(destination.left),UINT(destination.top),0,&src,&sourceBox);
            barrier(output_.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        }
        ++draw_slot;
    }
    if (indirect) {
        UINT64 cursor=depthOffset;
        UINT batches=0;
        for (UINT group=0;group<depthBatches_.size();++group) {
            const auto& batch=depthBatches_[group];
            if (batch.empty()) continue;
            const auto bytes=batch.size()*sizeof(DepthCommand);
            memcpy(cpu_base+cursor,batch.data(),bytes);
            const float origin=group<3?0.f:.5f;
            const D3D12_VIEWPORT viewport{origin,origin,float(width),float(height),0,1};
            cmd->RSSetViewports(1,&viewport);
            cmd->SetPipelineState(cameraDepth_[group%3].Get());
            cmd->ExecuteIndirect(depthSignature_.Get(),UINT(batch.size()),cb_upload_.Get(),
                                 frame_base+cursor,nullptr,0);
            cursor+=bytes;
            ++batches;
        }
        if (batches && !reportedDepthBatch_) {
            diagnostic("NI_DEPTH: indirect=%u draws=%u\n",batches,UINT((cursor-depthOffset)/sizeof(DepthCommand)));
            reportedDepthBatch_=true;
        }
    }
    if (voxelizing) {
        if (timeParts_) timestamp(cmd,7);
        // Live and historical casters share the same transform slots. The
        // color and sun passes fill those slots before this list is submitted.
        D3D12_RESOURCE_BARRIER orderStatic=orderBits;
        orderStatic.UAV.pResource=grid.bits.Get();
        // Match fieldUV in both grids. Camera rotation and subcell movement
        // don't move either lattice. Test all three world axes independently.
        std::array<float,8> centers{};
        auto eye=XMVectorSetW(fieldEye,0);
        XMStoreFloat4(reinterpret_cast<XMFLOAT4*>(centers.data()),
            XMVectorRound(XMVectorScale(eye,32.f/24.f)));
        XMStoreFloat4(reinterpret_cast<XMFLOAT4*>(centers.data()+4),
            XMVectorRound(XMVectorScale(eye,32.f/48.f)));
        D3D12_VIEWPORT fieldViewport{0,0,256,256,0,1};
        cmd->RSSetViewports(1,&fieldViewport);
        XMFLOAT3 eyePosition;
        XMStoreFloat3(&eyePosition,fieldEye);
        const float eyeCoords[]={eyePosition.x,eyePosition.y,eyePosition.z};
        bool drawingOuter=false;
        cmd->SetPipelineState(fieldSolid_.Get());
        if (fieldTrial_ && fieldTrial_->rebuildField) grid.casters.invalidate();
        grid.casters.rasterize(centers,[&] {
            constexpr UINT empty[4]{};
            cmd->ResourceBarrier(1,&orderStatic);
            cmd->ClearUnorderedAccessViewUint(grid.raster,grid.clear,grid.bits.Get(),empty,0,nullptr);
            cmd->ResourceBarrier(1,&orderStatic);
        },[&](bool fixed) {
            cmd->SetGraphicsRootDescriptorTable(13,fixed?grid.raster:fieldUav_);
        },[&](unsigned source) {
            const auto& dc=source<draws.size()?draws[source]:shadowDraws_[source-draws.size()];
            const auto& m=meshes_.find(UINT(dc.mesh_hash))->second;
            const UINT64 offset=gpu_base+(1+source)*cb_slot_stride_;
            cmd->SetGraphicsRootConstantBufferView(0,offset+kMaxLiveDraws*cb_slot_stride_);
            cmd->SetGraphicsRootConstantBufferView(1,offset);
            cmd->SetGraphicsRootDescriptorTable(2,srv_table_for_tex(UINT(dc.material_hash&65535)));
            cmd->IASetVertexBuffers(0,1,&m.vbv);
            cmd->IASetIndexBuffer(&m.ibv);
            // Do not alter color, camera depth, atlas or cutout submissions.
            // The cache key includes both snapped grid origins. Re-evaluate
            // ranges whenever a caster is actually written to either UAV.
            auto issue=[&](unsigned first,unsigned count,bool outerOnly) {
                    if (fieldTrial_) {
                        ++fieldTrial_->fieldCalls;
                        fieldTrial_->fieldTriangles+=uint64_t(count)*(outerOnly?1:2);
                    }
                    if (drawingOuter!=outerOnly) {
                        cmd->SetPipelineState(outerOnly?fieldOuter_.Get():fieldSolid_.Get());
                        drawingOuter=outerOnly;
                    }
                    cmd->DrawIndexedInstanced(count,outerOnly?3:6,first,dc.base_vertex-INT(m.first_vertex),0);
                };
            if (fieldTrial_ && fieldTrial_->wholeField) issue(dc.start_index,dc.index_count,false);
            else m.fieldRanges.emit(dc.world,eyeCoords,dc.start_index,dc.index_count,dc.base_vertex,issue);
        });
        if (timeParts_) timestamp(cmd,8);
        cmd->ResourceBarrier(1,&orderStatic);
        cmd->ResourceBarrier(1,&orderBits);
        barrier(field_.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        cmd->SetComputeRootSignature(root_sig_.Get());
        cmd->SetComputeRootDescriptorTable(13,fieldUav_);
        cmd->SetComputeRootDescriptorTable(14,grid.filter);
        cmd->SetPipelineState(filterField_.Get());
        cmd->Dispatch(64,32,32);
        if (traceSky_) {
            barrier(field_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            barrier(skyCover_.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            cmd->SetComputeRootDescriptorTable(15,fieldSrv_);
            cmd->SetComputeRootConstantBufferView(8,gpu_base+lightOffset);
            cmd->SetComputeRootDescriptorTable(20,skyUav_);
            if (gatherSky_) {
                barrier(skySeed_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                cmd->SetComputeRootDescriptorTable(22,seedUav_);
            }
            cmd->SetPipelineState(traceSky_.Get());
            cmd->Dispatch(8,8,8);
            if (gatherSky_) {
                barrier(skySeed_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                cmd->SetComputeRootDescriptorTable(23,seedSrv_);
                cmd->SetPipelineState(gatherSky_.Get());
                cmd->Dispatch(8,8,8);
            }
            barrier(skyCover_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            barrier(field_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        } else barrier(field_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        if (timeParts_) timestamp(cmd,9);
    }
    }

    // Only reset the current view on an opaque scene without Mickey.
    // Layer requests, shadow maps and the other camera cannot retire it.
    if (worldComposite && !ribbons && world && !tiles && !rgbaReadback) {
        unsigned pane=0;
        for (const auto& d:draws)
            if (d.material_kind==render_ipc::MaterialKind::ActorCaster && d.view_mask<3) {pane=d.view_mask;break;}
        inkHistory_[pane].valid=false;
    }
    if (!waterDrops_ || dropProbe_==16) dropCount=0;
    if (dropCount && draw_slot) {
        FrameCBData particles{};
        particles.time=time_sec+(dropProbe_==17?.25f:0.f);
        const UINT64 particleOffset=lightOffset-cb_slot_stride_;
        memcpy(cpu_base+particleOffset,&particles,sizeof(particles));
        cmd->SetGraphicsRootConstantBufferView(0,gpu_base+particleOffset);
        cmd->SetGraphicsRootConstantBufferView(8,gpu_base+lightOffset);
        cmd->OMSetRenderTargets(1,targets,FALSE,&dsv);
        cmd->RSSetViewports(1,&vp);
        cmd->RSSetScissorRects(1,&sc);
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cmd->SetPipelineState(pso_drops_.Get());
        cmd->DrawInstanced(96,dropCount,0,0);
        if (logDrops)
            diagnostic("World drops instances=%u time=%.3f\n",dropCount,particles.time);
    }
    profile.split(4);
    if (postprocess) {
        const UINT bw = (width / 4 > 0) ? (width / 4) : 1;
        const UINT bh = (height / 4 > 0) ? (height / 4) : 1;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv_a = pp_rtv_heap_->GetCPUDescriptorHandleForHeapStart();
        rtv_a.ptr += rtv_inc_;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv_b = rtv_a;
        rtv_b.ptr += rtv_inc_;

        D3D12_GPU_DESCRIPTOR_HANDLE srv_scene = pp_srv_heap_->GetGPUDescriptorHandleForHeapStart();
        D3D12_GPU_DESCRIPTOR_HANDLE srv_a = srv_scene; srv_a.ptr += srv_inc_;
        D3D12_GPU_DESCRIPTOR_HANDLE srv_b = srv_a;     srv_b.ptr += srv_inc_;

        ID3D12DescriptorHeap* pp_heaps[] = {pp_srv_heap_.Get()};
        cmd->SetDescriptorHeaps(1, pp_heaps);
        D3D12_GPU_DESCRIPTOR_HANDLE srv_depth=srv_b; srv_depth.ptr+=srv_inc_;
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        D3D12_VIEWPORT bvp{0.0f, 0.0f, static_cast<float>(bw), static_cast<float>(bh), 0.0f, 1.0f};
        D3D12_RECT bsc{0, 0, static_cast<LONG>(bw), static_cast<LONG>(bh)};

        // 1. Extract bright pixels (scene_rt_ -> bloom_a_)
        barrier(scene_rt_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        // Replay 12 isolates the screen-space ray contribution without
        // switching composite programs or disabling the surface BRDF.
        if (worldComposite && omitReflection_)
            cmd->ClearRenderTargetView(targets[1],clear_col,0,nullptr);
        if (worldComposite)
            barrier(reflection_rt_.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        timestamp(cmd,3);
        if (highlights) {
            barrier(bloom_a_.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
            cmd->RSSetViewports(1, &bvp);
            cmd->RSSetScissorRects(1, &bsc);
            cmd->OMSetRenderTargets(1, &rtv_a, FALSE, nullptr);
            cmd->SetPipelineState(pso_bloom_extract_.Get());
            cmd->SetGraphicsRootDescriptorTable(2, srv_scene);
            cmd->DrawInstanced(3, 1, 0, 0);

            const UINT64 blur_h_off = static_cast<UINT64>(1 + 2 * kMaxLiveDraws) * cb_slot_stride_;
            const UINT64 blur_v_off = static_cast<UINT64>(1 + 2 * kMaxLiveDraws + 1) * cb_slot_stride_;

            // 2. Horizontal Gaussian blur (bloom_a_ -> bloom_b_)
            FrameCBData blur_h{};
            blur_h.sun_dir = {1.0f / static_cast<float>(bw), 0.0f, 0.0f, 0.0f};
            memcpy(cpu_base + blur_h_off, &blur_h, sizeof(blur_h));
            barrier(bloom_a_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            barrier(bloom_b_.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
            cmd->OMSetRenderTargets(1, &rtv_b, FALSE, nullptr);
            cmd->SetPipelineState(pso_bloom_blur_.Get());
            cmd->SetGraphicsRootConstantBufferView(0, gpu_base + blur_h_off);
            cmd->SetGraphicsRootDescriptorTable(2, srv_a);
            cmd->DrawInstanced(3, 1, 0, 0);

            // 3. Vertical Gaussian blur (bloom_b_ -> bloom_a_)
            FrameCBData blur_v{};
            blur_v.sun_dir = {0.0f, 1.0f / static_cast<float>(bh), 0.0f, 0.0f};
            memcpy(cpu_base + blur_v_off, &blur_v, sizeof(blur_v));
            barrier(bloom_b_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            barrier(bloom_a_.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
            cmd->OMSetRenderTargets(1, &rtv_a, FALSE, nullptr);
            cmd->SetGraphicsRootConstantBufferView(0, gpu_base + blur_v_off);
            cmd->SetGraphicsRootDescriptorTable(2, srv_b);
            cmd->DrawInstanced(3, 1, 0, 0);

            barrier(bloom_a_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        }
        barrier(depth_target_.Get(),D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        const bool tile=tileBloom_ && highlights && height<3240 && (features&(1024|16384));
        auto mask=srv_scene;
        mask.ptr+=6*srv_inc_;
        if (tile) {
            barrier(bloom_a_.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            barrier(bloomMask_.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            cmd->SetComputeRootSignature(root_sig_.Get());
            cmd->SetComputeRootDescriptorTable(3,srv_a);
            cmd->SetComputeRootDescriptorTable(22,mask);
            cmd->SetPipelineState(tileBloom_.Get());
            cmd->Dispatch((bw+47)/48,(bh+47)/48,1);
            barrier(bloomMask_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            barrier(bloom_a_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        }
        timestamp(cmd,4);
        FrameCBData composite{};
        composite.features=features;
        // Fullscreen passes have no skeletal transforms. Send offsets from
        // unity, so a zero-initialized frame remains the reference image.
        memcpy(composite.ear_rows[0],strengths_,sizeof(strengths_));
        const auto& camera=draws.front().camera;
        const float ratio=camera.far_z>camera.near_z && camera.near_z>0?camera.near_z/camera.far_z:.0001f;
        composite.sun_dir={1.f/width,1.f/height,ratio,0};
        composite.sun_color={float(width),float(height),float(1+height/1080),tile?1.f:0.f};
        composite.camera_pos={.68f,.18f,0,0};
        // World shafts must not jump between unrelated meshes as draw order changes.
        if ((features&2048) && !(features&kWorldLighting)) {
            bool found=false;
            for (const auto& dc:draws) {
                const auto& surface=dc.surface;
                const bool prop=render_ipc::prop_surface(surface.shader_flags);
                for (UINT i=0;i<surface.light_count && i<4;++i) {
                    // Props repurpose the light rows for material parameters.
                    // Only the SH w lanes and spot records hold world positions.
                    const float point[]={surface.harmonics[0][3],surface.harmonics[1][3],surface.harmonics[2][3]};
                    const float* l=prop?(i?dc.spot[i-1].position:point):surface.lights[i].vector;
                    if (!prop && l[3]<=1) continue;
                    XMFLOAT4X4 view;
                    memcpy(&view,dc.camera.view_proj,sizeof(view));
                    auto clip=XMVector4Transform(XMVectorSet(l[0],l[1],l[2],!prop && l[3]==3?0.f:1.f),XMLoadFloat4x4(&view));
                    float w=XMVectorGetW(clip);
                    if (!(w>.001f)) continue;
                    float x=.5f+.5f*XMVectorGetX(clip)/w,y=.5f-.5f*XMVectorGetY(clip)/w;
                    if (!(x>=0 && y>=0 && x<=1 && y<=1)) continue;
                    composite.camera_pos={x,y,0,0}; found=true; break;
                }
                if(found) break;
            }
        }
        if (probe_==Probe::BlurX) composite.sun_dir.y=0;
        if (probe_==Probe::BlurY) composite.sun_dir.x=0;
        // Zero-radius blur is an identity sample of the reflection attachment.
        if (probe_==Probe::Reflection) composite.sun_dir.x=composite.sun_dir.y=0;
        memcpy(cpu_base,&composite,sizeof(composite));
        cmd->SetGraphicsRootConstantBufferView(0,gpu_base);
        cmd->RSSetViewports(1, &vp);
        cmd->RSSetScissorRects(1, &sc);
        const bool resolve=worldComposite && (features&32768) && probe_==Probe::None;
        auto destination=rtv;
        if (resolve) {
            destination=rtv_b;
            destination.ptr+=2*rtv_inc_;
            barrier(composite_rt_.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        }
        cmd->OMSetRenderTargets(1, &destination, FALSE, nullptr);
        static_assert((kAllVisuals|kWorldLighting)==131071u);
        auto* finalPass=(features==(kAllVisuals|kWorldLighting) && pso_world_composite_)
            ? pso_world_composite_.Get() : pso_bloom_composite_.Get();
        if (probe_==Probe::Sky) finalPass=pso_sky_.Get();
        if (probe_==Probe::Extract) finalPass=pso_bloom_extract_.Get();
        if (probe_==Probe::BlurX || probe_==Probe::BlurY) finalPass=pso_bloom_blur_.Get();
        auto srv_response=srv_depth; srv_response.ptr+=srv_inc_;
        if (probe_==Probe::Reflection) {
            finalPass=pso_bloom_blur_.Get();
            srv_scene=srv_response;
        }
        cmd->SetPipelineState(finalPass);
        cmd->SetGraphicsRootDescriptorTable(2,srv_scene);
        cmd->SetGraphicsRootDescriptorTable(3,srv_a);
        cmd->SetGraphicsRootDescriptorTable(4,srv_depth);
        cmd->SetGraphicsRootDescriptorTable(5,srv_response);
        if (tileBloom_) {
            mask.ptr+=srv_inc_;
            cmd->SetGraphicsRootDescriptorTable(6,mask);
        }
        cmd->DrawInstanced(3, 1, 0, 0);
        if (resolve) {
            auto composed=srv_response;
            composed.ptr+=srv_inc_;
            cmd->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
            barrier(composite_rt_.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            cmd->SetPipelineState(pso_resolve_.Get());
            cmd->SetGraphicsRootDescriptorTable(2,composed);
            cmd->DrawInstanced(3,1,0,0);
        }
        barrier(depth_target_.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_DEPTH_WRITE);
    }

    profile.split(5);
    timestamp(cmd,5);
    out_draws_issued = draw_slot;
}

bool LiveRenderer::wait_idle() {
    using namespace em2dx::render_ipc;
    if (!queue_ || !fence_ || queue_failed_) return false;
    const UINT64 value=++fence_value_;
    if (FAILED(queue_->Signal(fence_.Get(),value))) {
        diagnostic("GPU queue signal failed at %llu\n",value);
        queue_failed_=true;
        return false;
    }
    // A missing event cannot authorize allocator reuse. Poll the value if
    // notification registration fails, including during partial shutdown.
    const auto check=[&]{return fence_state(fence_->GetCompletedValue(),value);};
    auto state=check();
    if (state==Completion::Pending && fence_event_ &&
        SUCCEEDED(fence_->SetEventOnCompletion(value,fence_event_))) {
        state=wait_completion(fence_event_,500,check);
        if (state!=Completion::Ready) state=check();
    }
    if (state==Completion::Pending) {
        diagnostic("GPU fence %llu pending, keeping staging alive\n",value);
        do { Sleep(1); state=check(); } while (state==Completion::Pending);
    }
    queue_failed_=state!=Completion::Ready;
    return !queue_failed_;
}

int LiveRenderer::run_window(em2dx::render_ipc::ShmTransport& shm,
                             em2dx::render_ipc::AssetArenaHandle& arena,
                             em2dx::render_ipc::TexArenaHandle& tex_arena,
                             UINT width, UINT height,
                             bool start_wireframe, DWORD gamePid) {
    struct Game {
        HANDLE handle;
        ~Game(){ if (handle) CloseHandle(handle); }
        bool stopped() const { return handle && WaitForSingleObject(handle,0)!=WAIT_TIMEOUT; }
    } game{gamePid ? OpenProcess(SYNCHRONIZE,FALSE,gamePid) : nullptr};
    if (gamePid && !game.handle) return 6;
    if (game.stopped()) return 0;
    const auto config=visualConfigPath();

    static_assert(kVisualCount==16 && kWorldLighting==65536);
    em2dx::ui::VisualPreview preview;
    preview.open(gamePid);
    uint64_t activePreview=preview.read();
    unsigned activeSplash=preview.readSplash();
    WIN32_FILE_ATTRIBUTE_DATA lastConfig{};
    bool haveConfig=false;
    auto refreshLighting=[&](bool force) {
        using em2dx::ui::VisualOptions;
        if (!activePreview) {
            // Reading all 22 profile keys on every one-second poll stalls
            // the scene request. Still reload immediately on preview exit.
            WIN32_FILE_ATTRIBUTE_DATA file{};
            const bool exists=GetFileAttributesExW(config.c_str(),GetFileExInfoStandard,&file)!=FALSE;
            if (!exists && GetLastError()!=ERROR_FILE_NOT_FOUND && !force) return;
            if (!force && exists==haveConfig && (!exists ||
                (!CompareFileTime(&file.ftLastWriteTime,&lastConfig.ftLastWriteTime) &&
                 !CompareFileTime(&file.ftCreationTime,&lastConfig.ftCreationTime) &&
                 file.nFileSizeHigh==lastConfig.nFileSizeHigh && file.nFileSizeLow==lastConfig.nFileSizeLow))) return;
            lastConfig=file;
            haveConfig=exists;
        }
        const auto current=activePreview?VisualOptions::unpack(activePreview,activeSplash):VisualOptions::read(config.c_str());
        for (UINT i=0;i<4;++i) strengths_[i]=(float(current.level[i])-50.f)*.02f;
        tuning::publish(current.tuningValues,current.tuningValues);
        inkDrips_=current.game.ink;
        omitReflection_=!(current.worldMask&1);
        omitActorShadow_=!(current.worldMask&2);
        omitContact_=!(current.worldMask&4);
        omitField_=!(current.worldMask&8);
        waterDrops_=(current.worldMask&16)!=0;
        set_visuals(current.mask);
    };
    refreshLighting(true);
    ULONGLONG nextCheck=GetTickCount64()+1000;
    printf("EM2DX visual feature mask %u\n",visuals_);
    // Two helpers would race on the single return surface.
    HANDLE singleton=CreateMutexW(nullptr,FALSE,L"Local\\EM2DX_LiveWindow_v4");
    if (!singleton || GetLastError()==ERROR_ALREADY_EXISTS) {
        if (singleton) CloseHandle(singleton);
        fprintf(stderr,"Another EM2DX live renderer is already attached.\n");
        return 6;
    }
    struct Guard { HANDLE h; ~Guard(){CloseHandle(h);} } guard{singleton};
    auto* channel = shm.channel();
    const auto deadline = GetTickCount64()+180000;
    HWND parent = nullptr;
    DWORD owner = 0;
    // Finish cold driver PSO creation before advertising the helper.
    // A compile during an ordinary camera turn can exceed the IPC deadline.
    for (unsigned cull=1;cull<=3;cull++) {
        render_ipc::SceneDrawCmd dc{};
        dc.depth=3|(D3D12_COMPARISON_FUNC_LESS_EQUAL<<2);
        dc.color_mask=15;
        dc.cull=cull;
        if (!pipeline_for(dc) || !pipeline_for(dc,true) || !pipeline_for(dc,true,true) ||
            !pipeline_for(dc,true,true,false,false,true)) return 6;
        for (unsigned m=0;m<unsigned(SceneryLights::Count);++m) {
            auto mode=SceneryLights(m);
            if (!scenery_[m].opaque) continue;
            auto warm=[&](bool basis,bool layer=false) {
                return pipeline_for(dc,true,basis,layer,true,false,false,mode)!=nullptr;
            };
            dc.surface.shader_flags=0;
            if (!warm(true) || !warm(true,true) || !warm(false)) return 6;
            dc.surface.shader_flags=0x104;
            if (!warm(true) || !warm(false)) return 6;
            dc.surface.shader_flags=0x11c;
            if (!warm(true,true) || !warm(true) || !warm(false)) return 6;
        }
        dc.surface.shader_flags=1;
        dc.material_kind=render_ipc::MaterialKind::ActorCaster;
        if (!pipeline_for(dc,true,false,false,true)) return 6;
    }
    LiveLog log;
    liveLog=&log;
    struct ClearLog { ~ClearLog(){liveLog=nullptr;} } clearLog;
    unsigned delivered = 0;
    while (!game.stopped()) {
        InterlockedExchange(&channel->world_lighting,(visuals_&kWorldLighting)!=0);
        InterlockedExchange(&channel->helper_tick,LONG(GetTickCount()));
        DWORD wait = WaitForSingleObject(shm.requested(),100);
        profile.wake=HelperWindow::qpc();
        if (wait==WAIT_FAILED) return 6;
        if (parent) {
            DWORD pid=0;
            if (!GetWindowThreadProcessId(parent,&pid) || pid!=owner) break;
        } else if (!gamePid && GetTickCount64()>deadline) {
            fprintf(stderr,"No DEM2 scene request within 180 seconds.\n");
            return 6;
        }
        const uint64_t requested=preview.read();
        const unsigned splash=requested?preview.readSplash():0;
        const bool changed=requested!=activePreview || (requested && splash!=activeSplash);
        if (changed || (!requested && GetTickCount64()>=nextCheck)) {
            activeSplash=splash;
            activePreview=requested;
            refreshLighting(changed);
            if (changed) printf("NI_PREVIEW: active=%d mask=%u levels=%.2f %.2f %.2f %.2f\n",
                activePreview!=0,visuals_,strengths_[0],strengths_[1],strengths_[2],strengths_[3]);
            nextCheck=GetTickCount64()+1000;
        }
        if (wait!=WAIT_OBJECT_0) continue;
        latest_frame_.valid=false;
        poll_shm_frame(shm);
        const auto& h=latest_frame_.header;
        if (!latest_frame_.valid || !h.request || !h.width || !h.height ||
            UINT64(h.width)*h.height>channel->max_pixels) continue;
        if (gamePid && h.game_pid!=gamePid) continue;
        parent=reinterpret_cast<HWND>(ULONG_PTR(h.game_hwnd));
        if (!GetWindowThreadProcessId(parent,&owner) || owner!=h.game_pid) break;
        InterlockedExchange(&channel->gpu_reply,0);
        const bool ok=capture_bmp(shm,arena,tex_arena,nullptr,h.width,h.height,start_wireframe);
        // A shared GPU reply may already have been published before the
        // local fence retires. Never publish a second status for that request.
        if (UINT(channel->gpu_reply)!=h.request) shm.respond(h.request,ok);
        if (queue_failed_) {
            InterlockedExchange(&channel->helper_tick,0);
            return 6;
        }
        profile.previousDone=HelperWindow::qpc();
        if (ok && delivered++%120==0) {
            diagnostic("DEM2 hwnd=%p frame=%llu %ux%u draws=%u delivered=%u\n",
                   parent,h.frame_index,h.width,h.height,h.draw_count,delivered);
        }
    }
    InterlockedExchange(&channel->helper_tick,0);
    return 0;
}

// Project a conservative box around a rigid transition mesh. Positive w
// throughout the box makes its projected extrema occur at its corners.
static D3D12_BOX transition_box(const UploadedMesh& mesh,
    const render_ipc::SceneDrawCmd& draw, UINT width, UINT height) {
    const D3D12_BOX full{0,0,0,width,height,1};
    if (!mesh.has_bounds || draw.surface.shader_flags==render_ipc::kPaintScreen) return full;
    const float layout=draw.surface.shader_flags==render_ipc::scroll_program(19)?draw.surface.harmonics[8][0]:0;
    float margin=layout>=2?mesh.max_liquid_weight*fabsf(draw.surface.harmonics[2][0]):0;
    if (render_ipc::alpha_surface(draw.surface.shader_flags) && (draw.surface.shader_flags&render_ipc::kWave)) {
        // Bound both wave banks before projection, including non-unit normals.
        const float t=draw.surface.harmonics[8][0];
        for (int j=0;j<6;++j) margin+=fabsf(draw.ear_rows[j][3]*(j<3?1-t:t));
        margin*=mesh.max_wave_weight;
    }
    XMFLOAT4X4 world,view;
    memcpy(&world,draw.world,sizeof(world));
    memcpy(&view,draw.camera.view_proj,sizeof(view));
    const auto model=XMLoadFloat4x4(&world), vp=XMLoadFloat4x4(&view);
    const auto& lo=mesh.bounds_min;
    const auto& hi=mesh.bounds_max;
    const auto& port=draw.camera.viewport;
    float left=float(width),top=float(height),right=0,bottom=0;
    // Include both transformed boxes for the character depth pass.
    for (int i=0;i<(layout==1?24:8);++i) {
        auto v=XMVectorSet(i&1?hi.x+margin:lo.x-margin,i&2?hi.y+margin:lo.y-margin,
                           i&4?hi.z+margin:lo.z-margin,1);
        if (i>=8) {
            float p[3];
            for (int j=0;j<3;++j) {
                const auto* row=draw.ear_rows[j];
                const auto* delta=draw.ear_rows[j+3];
                auto axis=XMVectorSet(row[0],row[1],row[2],row[3]);
                if (i>=16) axis+=XMVectorSet(delta[0],delta[1],delta[2],delta[3]);
                p[j]=XMVectorGetX(XMVector4Dot(v,axis));
            }
            v=XMVectorSet(p[0],p[1],p[2],1);
        }
        XMFLOAT4 q;
        XMStoreFloat4(&q,XMVector4Transform(XMVector4Transform(v,model),vp));
        if (!(q.w>1e-4f)) return full;
        float x=.5f+width*(port[0]+port[2]*.5f*(1+q.x/q.w));
        float y=.5f+height*(port[1]+port[3]*.5f*(1-q.y/q.w));
        if (!std::isfinite(x) || !std::isfinite(y)) return full;
        left=fminf(left,x); top=fminf(top,y);
        right=fmaxf(right,x); bottom=fmaxf(bottom,y);
    }
    return {UINT(fmaxf(left-2,0)),UINT(fmaxf(top-2,0)),0,
            UINT(fminf(right+3,float(width))),UINT(fminf(bottom+3,float(height))),1};
}

bool LiveRenderer::capture_bmp(em2dx::render_ipc::ShmTransport& shm,
                               em2dx::render_ipc::AssetArenaHandle& arena,
                               em2dx::render_ipc::TexArenaHandle& tex_arena,
                               const char* out_bmp,
                               UINT width, UINT height,
                               bool wireframe, ReplayProfile* replay) {
    if (queue_failed_ || width == 0 || height == 0 || (replay && !out_bmp && (!replay->save || latest_frame_.header.game_hwnd))) return false;

    if (out_bmp) {
        const auto until=GetTickCount64()+3000;
        do {
            shm.observe();
            poll_shm_frame(shm);
            if (latest_frame_.valid && latest_frame_.header.draw_count) break;
            Sleep(5);
        } while (GetTickCount64()<until);
    }
    if (!latest_frame_.valid || latest_frame_.draws.empty()) return false;
    const std::span<const render_ipc::SceneDrawCmd> draws(latest_frame_.draws);
    const auto program=draws.front().surface.shader_flags;
    const bool paired=!out_bmp && draws.size()==2 &&
        ((program==512 && draws[1].surface.shader_flags==1024) ||
         (program==1024 && draws[1].surface.shader_flags==512));
    bool sketches=!out_bmp && program==render_ipc::kSketch && draws.size()<=render_ipc::kSketchLimit;
    if (sketches) for (const auto& dc:draws)
        if (dc.surface.shader_flags!=render_ipc::kSketch) sketches=false;
    const bool rgbaAtlas=!out_bmp && render_ipc::rgba_layer(program) && draws.front().surface.rgba_tile;
    if (rgbaAtlas) {
        if (draws.size()>render_ipc::kSketchLimit) return false;
        for (const auto& dc:draws)
            if (!render_ipc::rgba_layer(dc.surface.shader_flags) || !dc.surface.rgba_tile ||
                render_ipc::depth_layer(dc.surface.shader_flags)!=render_ipc::depth_layer(program)) return false;
    }
    using Clock=std::chrono::steady_clock;
    const auto t0=Clock::now();
    const auto& stamp=latest_frame_.header;
    HelperSample* sample=nullptr;
    if (!out_bmp && stamp.pacing_sample && stamp.pacing_sample<=1200 && stamp.published_qpc>0) {
        if (stamp.pacing_sample==1) {
            memset(profile.rows,0,sizeof(profile.rows));
            profile.compareDepth=GetFileAttributesW(L"em2dx_compare_depth.flag")!=INVALID_FILE_ATTRIBUTES;
        }
        sample=&profile.rows[stamp.pacing_sample-1];
        *sample={stamp.frame_index,stamp.request,stamp.draw_count};
        // Optional paired timing in 30-frame blocks. The profiler compares
        // the same running scene with and without prefilled camera depth.
        const unsigned block=((stamp.pacing_sample-1)/30)%4;
        sample->depthControl=profile.compareDepth && (block==1 || block==2);
        LARGE_INTEGER freq;
        QueryPerformanceFrequency(&freq);
        double scale=1000./freq.QuadPart;
        profile.scale=scale;
        sample->dispatch=(profile.wake-stamp.published_qpc)*scale;
        sample->previous=(std::max)(int64_t(0),profile.previousDone-stamp.published_qpc)*scale;
        sample->assets=(HelperWindow::qpc()-profile.wake)*scale;
        for (double& v:sample->gpu) v=-1;
    }
    // Avoid scanning both caches just to decide whether to scan them again.
    static const bool multicore=GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)>=4;
    auto& job=textureJob_;
    bool overlap=multicore && draws.size()>=128 && arena.is_open() && tex_arena.is_open();
    if (overlap && !job.work)
        job.work=CreateThreadpoolWork(TexturePreparation::callback,&job,nullptr);
    overlap=overlap && job.work;
    // The snapshot is read-only. The texture job owns texture pages and
    // descriptors, while this thread owns geometry pages and layer streams.
    // Join before command recording or another snapshot can replace draws.
    using Ms=std::chrono::duration<double,std::milli>;
    const auto oldGeometryPages=geometryPages_.size()+staticPages_.size();
    const auto oldTexturePages=texturePages_.size();
    double texMs=0;
    job.renderer=this;
    job.arena=&tex_arena;
    job.done=false;
    if (overlap) SubmitThreadpoolWork(job.work);
    const auto meshStart=Clock::now();
    const UINT addedMeshes=sync_arena(arena, 0);
    const auto meshEnd=Clock::now();
    if (overlap) WaitForThreadpoolWorkCallbacks(job.work,TRUE);
    if (!job.done) { overlap=false; job.run(); }
    const UINT addedTextures=job.added;
    texMs=job.ms;
    job.arena=nullptr;
    // Apply before preparing the depth and color passes so they agree.
    // Keep explicit CW/CCW values and mirrored costume transforms.
    if (visuals_&kWorldLighting) for (auto& dc:latest_frame_.draws) {
        if (dc.cull!=1 || !(dc.depth&1)) continue;
        const auto map=uploaded_tex_.find(UINT(dc.material_hash&65535));
        if (map==uploaded_tex_.end() || map->second.finish!=UploadedTex::Costume) continue;
        const auto* m=dc.world;
        const float det=m[0]*(m[5]*m[10]-m[6]*m[9])-m[1]*(m[4]*m[10]-m[6]*m[8])
                       +m[2]*(m[4]*m[9]-m[5]*m[8]);
        if (det!=0) dc.cull=det<0?2:3;
    }
    const auto t1=Clock::now();
    const auto recordStart=sample?HelperWindow::qpc():0;
    if (sample) {
        profile.mark=recordStart;
        sample->beforeSync=sample->assets;
        sample->meshSync=Ms(meshEnd-meshStart).count();
        sample->texSync=texMs;
        sample->newMeshes=addedMeshes;
        sample->newTextures=addedTextures;
        sample->newGeometryPages=UINT(geometryPages_.size()+staticPages_.size()-oldGeometryPages);
        sample->newTexturePages=UINT(texturePages_.size()-oldTexturePages);
        sample->parallel=unsigned(overlap);
    }
    if (addedMeshes+addedTextures>=64) {
        diagnostic("NI_COLD meshes=%u pages=%zu mesh_ms=%.3f textures=%u tex_ms=%.3f total_ms=%.3f parallel=%u\n",
            addedMeshes,geometryPages_.size()+staticPages_.size(),Ms(meshEnd-meshStart).count(),addedTextures,texMs,
            Ms(t1-t0).count(),unsigned(overlap));
    }

    if ((depth_target_ && (depth_w_!=width || depth_h_!=height)) ||
        (output_ && (width!=output_width_ || height!=output_height_))) {
        if (!wait_idle()) return false;
        memset(frame_fence_values_,0,sizeof(frame_fence_values_));
    }
    if (!create_depth_target(width, height)) return false;

    D3D12_HEAP_PROPERTIES def_hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC rt_desc{};
    rt_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rt_desc.Width = width;
    rt_desc.Height = height;
    rt_desc.DepthOrArraySize = 1;
    rt_desc.MipLevels = 1;
    rt_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    rt_desc.SampleDesc.Count = 1;
    rt_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

    D3D12_CLEAR_VALUE cv{};
    cv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    cv.Color[0] = 0.12f; cv.Color[1] = 0.16f; cv.Color[2] = 0.24f; cv.Color[3] = 1.0f;

    auto& rt=output_;
    auto& rtv_heap=output_rtv_;
    auto& readback=readback_;
    const bool resize=!rt || !rtv_heap || width!=output_width_ || height!=output_height_;
    if (resize) {
        rt.Reset(); rtv_heap.Reset(); readback.Reset();
        if (FAILED(device_->CreateCommittedResource(&def_hp, D3D12_HEAP_FLAG_NONE, &rt_desc,
                                                    D3D12_RESOURCE_STATE_RENDER_TARGET, &cv,
                                                    IID_PPV_ARGS(&rt)))) {
            return false;
        }


        D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
        if (FAILED(device_->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtv_heap)))) return false;
        device_->CreateRenderTargetView(rt.Get(), nullptr, rtv_heap->GetCPUDescriptorHandleForHeapStart());

        output_width_=width;
        output_height_=height;
    }
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT rfp{};
    UINT64 read_sz = 0;
    device_->GetCopyableFootprints(&rt_desc, 0, 1, 0, &rfp, nullptr, nullptr, &read_sz);


    D3D12_HEAP_PROPERTIES rb_hp{D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC rbd{};
    rbd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    const UINT64 depth_offset=(read_sz+511)&~UINT64(511);
    auto depth_desc=depth_target_->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT zfp{};
    UINT64 zbytes=0;
    device_->GetCopyableFootprints(&depth_desc,0,1,0,&zfp,nullptr,nullptr,&zbytes);
    zfp.Offset=depth_offset;
    rbd.Width = depth_offset+(zbytes>read_sz?zbytes:read_sz);
    rbd.Height = 1;
    rbd.DepthOrArraySize = 1;
    rbd.MipLevels = 1;
    rbd.SampleDesc.Count = 1;
    rbd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    const bool packRGBA=rgbaAtlas && draws.size()>1;
    const bool atlas=sketches || packRGBA;
    const bool layer=paired || (!out_bmp && draws.size()==1 &&
        (render_ipc::scroll_surface(program) || program==render_ipc::kPaintScreen || render_ipc::alpha_surface(program) || (program & (512|1024|2048|8192|render_ipc::kHose|render_ipc::kGlow|render_ipc::kParticle))));
    const bool need_depth=!out_bmp && !layer && !atlas;
    const auto& header=latest_frame_.header;
    const UINT serial=need_depth && header.game_hwnd?UINT(shm.channel()->gpu_serial):0;
    auto& exchange=exchanges_[(serial>>1)&1u];
    if (serial && (exchange.pid!=header.game_pid || exchange.serial!=serial)) {
        if (exchange.buffer || exchange.ready) {
            if (!wait_idle()) return false;
            memset(frame_fence_values_,0,sizeof(frame_fence_values_));
        }
        exchange=Exchange{};
        exchange.pid=header.game_pid;
        exchange.serial=serial;
        wchar_t name[96];
        swprintf_s(name,L"Local\\em2dx.frame.%u.%u",exchange.pid,serial);
        HANDLE handle=nullptr;
        HRESULT hr=device_->OpenSharedHandleByName(name,GENERIC_ALL,&handle);
        if (SUCCEEDED(hr)) {
            hr=device_->OpenSharedHandle(handle,IID_PPV_ARGS(&exchange.buffer));
            CloseHandle(handle);
        }
        if (SUCCEEDED(hr)) {
            swprintf_s(name,L"Local\\em2dx.ready.%u.%u",exchange.pid,serial);
            hr=device_->OpenSharedHandleByName(name,GENERIC_ALL,&handle);
            if (SUCCEEDED(hr)) {
                hr=device_->OpenSharedHandle(handle,IID_PPV_ARGS(&exchange.ready));
                CloseHandle(handle);
            }
        }
        diagnostic("NI_GPU: shared buffer hr=%08x\n",hr);
    }
    // Coverage is a manual one-shot diagnostic. Avoid a filesystem
    // mutation attempt on every shared frame.
    static ULONGLONG nextCoverageCheck=0;
    bool coverage=false;
    if (serial && GetTickCount64()>=nextCoverageCheck) {
        nextCoverageCheck=GetTickCount64()+150;
        coverage=GetFileAttributesW(L"em2dx_coverage.flag")!=INVALID_FILE_ATTRIBUTES &&
                 DeleteFileW(L"em2dx_coverage.flag");
    }
    const bool resident=!coverage && serial && exchange.ready && exchange.buffer && exchange.buffer->GetDesc().Width>=rbd.Width;
    // A shared frame never maps its color/depth on the CPU. Allocate the
    // fallback only when a capture, layer or unshared frame needs it.
    if (!resident && !readback && FAILED(device_->CreateCommittedResource(&rb_hp,
            D3D12_HEAP_FLAG_NONE,&rbd,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,
            IID_PPV_ARGS(&readback)))) return false;
    D3D12_TEXTURE_COPY_LOCATION rc_dst{resident?exchange.buffer.Get():readback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
    rc_dst.PlacedFootprint = rfp;
    D3D12_TEXTURE_COPY_LOCATION rc_src{rt.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {0}};
    const UINT slot=frame_cb_idx_;
    if (frame_fence_values_[slot] && fence_) {
        const UINT64 target=frame_fence_values_[slot];
        auto check=[&]{ return render_ipc::fence_state(fence_->GetCompletedValue(),target); };
        auto state=check();
        if (state==render_ipc::Completion::Pending && fence_event_ &&
            SUCCEEDED(fence_->SetEventOnCompletion(target,fence_event_))) {
            state=render_ipc::wait_completion(fence_event_,500,check);
            if (state!=render_ipc::Completion::Ready) state=check();
        }
        if (state==render_ipc::Completion::Pending) {
            do { Sleep(1); state=check(); } while (state==render_ipc::Completion::Pending);
        }
        if (state!=render_ipc::Completion::Ready) { queue_failed_=true; return false; }
    }
    cmd_allocs_[slot]->Reset();
    cmd_list_->Reset(cmd_allocs_[slot].Get(), wireframe ? pso_wire_.Get() : pso_solid_.Get());
    timingActive_=false;
    timingMask_=0;
    timeParts_=replay || sample;
    fieldTrial_=replay && (replay->rebuildField || !out_bmp)?replay:nullptr;
    // Private captures retain the original HWND for live lighting and relief.
    // Only --replay-mode with a file output can request pipeline statistics.
    countSurfaces_=replay && replay->countSurfaces && out_bmp;
    if (countSurfaces_) {
        // Each source appears once, either before or after ink refraction.
        surfaceDraws_.clear();
        surfaceDraws_.reserve(draws.size());
        D3D12_QUERY_HEAP_DESC q{D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS,UINT(draws.size()),0};
        auto buffer=rbd;
        buffer.Width=q.Count*sizeof(D3D12_QUERY_DATA_PIPELINE_STATISTICS);
        if (!q.Count || FAILED(device_->CreateQueryHeap(&q,IID_PPV_ARGS(surfaceHeap_.ReleaseAndGetAddressOf()))) ||
            FAILED(device_->CreateCommittedResource(&rb_hp,D3D12_HEAP_FLAG_NONE,&buffer,D3D12_RESOURCE_STATE_COPY_DEST,
                nullptr,IID_PPV_ARGS(surfaceReadback_.ReleaseAndGetAddressOf())))) return false;
    }
    constexpr UINT numTimestamps=11;
    if (replay || sample || (need_depth && header.game_hwnd && (header.frame_index%60==0))) {
        if (!timingHeap_ && SUCCEEDED(queue_->GetTimestampFrequency(&ticksPerSecond_)) && ticksPerSecond_) {
            D3D12_QUERY_HEAP_DESC q{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,numTimestamps,0};
            if (SUCCEEDED(device_->CreateQueryHeap(&q,IID_PPV_ARGS(&timingHeap_)))) {
                auto buffer=rbd;
                buffer.Width=numTimestamps*sizeof(UINT64);
                device_->CreateCommittedResource(&rb_hp,D3D12_HEAP_FLAG_NONE,&buffer,D3D12_RESOURCE_STATE_COPY_DEST,
                    nullptr,IID_PPV_ARGS(&timingReadback_));
            }
        }
        timingActive_=timingReadback_!=nullptr;
        timestamp(cmd_list_.Get(),0);
    }

    if (!resize) {
        D3D12_RESOURCE_BARRIER to_rt{};
        to_rt.Transition={rt.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                          D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET};
        cmd_list_->ResourceBarrier(1,&to_rt);
    }
    // A single cold draw can use its original footprint and skip the extra
    // copy transitions. Return a zero-offset tile for cache validation.
    RECT occupied{};
    render_ipc::SketchTile tiles[render_ipc::kSketchLimit]{};
    const float dt=latest_frame_.header.frame_dt;
    if (dt>0 && dt<.25f) atmosphere_time_+=dt;
    UINT draws_issued = 0;
    profile.active=sample;
    profile.split(0);
    stage_geometry(cmd_list_.Get());
    drewInk_=false;
    record_scene(cmd_list_.Get(),
                 rtv_heap->GetCPUDescriptorHandleForHeapStart(),
                 dsv_heap_->GetCPUDescriptorHandleForHeapStart(),
                 width, height, wireframe, atmosphere_time_, draws_issued, paired?draws.first(1):draws, atlas?tiles:nullptr,&occupied,packRGBA?&rc_dst:nullptr);

    D3D12_RESOURCE_BARRIER rb{};
    rb.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    rb.Transition = {rt.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                     D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
    cmd_list_->ResourceBarrier(1, &rb);

    D3D12_BOX box{0,0,0,width,height,1};
    if (atlas && draws_issued) {
        box.right=UINT(occupied.right); box.bottom=UINT(occupied.bottom);
    } else if (layer) {
        const auto& draw=latest_frame_.draws[0];
        auto mesh=meshes_.find(UINT(draw.mesh_hash));
        if (mesh!=meshes_.end()) box=transition_box(mesh->second,draw,width,height);
    }
    if (!packRGBA) cmd_list_->CopyTextureRegion(&rc_dst,box.left,box.top,0,&rc_src,&box);
    UINT companion_draws=0;
    D3D12_BOX second{0,0,0,width,height,1};
    if (paired) {
        // Resolve each effect independently, using separate constant buffer
        // slots and one queue submission. Preserve both original blend passes.
        std::swap(rb.Transition.StateBefore,rb.Transition.StateAfter);
        cmd_list_->ResourceBarrier(1,&rb);
        record_scene(cmd_list_.Get(),rtv_heap->GetCPUDescriptorHandleForHeapStart(),
                     dsv_heap_->GetCPUDescriptorHandleForHeapStart(),width,height,
                     wireframe,0.4f,companion_draws,draws.subspan(1));
        std::swap(rb.Transition.StateBefore,rb.Transition.StateAfter);
        cmd_list_->ResourceBarrier(1,&rb);
        if (companion_draws) {
            auto mesh=meshes_.find(UINT(draws[1].mesh_hash));
            if (mesh!=meshes_.end()) second=transition_box(mesh->second,draws[1],width,height);
            rc_dst.PlacedFootprint.Offset=depth_offset;
            cmd_list_->CopyTextureRegion(&rc_dst,second.left,second.top,0,&rc_src,&second);
        }
    }
    if (need_depth) {
        D3D12_RESOURCE_BARRIER z{};
        z.Transition={depth_target_.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                      D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_RESOURCE_STATE_COPY_SOURCE};
        cmd_list_->ResourceBarrier(1,&z);
        rc_dst.PlacedFootprint=zfp;
        rc_src.pResource=depth_target_.Get();
        cmd_list_->CopyTextureRegion(&rc_dst,0,0,0,&rc_src,nullptr);
        std::swap(z.Transition.StateBefore,z.Transition.StateAfter);
        cmd_list_->ResourceBarrier(1,&z);
    }

    fieldTrial_=nullptr;
    timestamp(cmd_list_.Get(),6);
    if (countSurfaces_ && !surfaceDraws_.empty())
        cmd_list_->ResolveQueryData(surfaceHeap_.Get(),D3D12_QUERY_TYPE_PIPELINE_STATISTICS,0,UINT(surfaceDraws_.size()),surfaceReadback_.Get(),0);
    const UINT queryCount=timeParts_?numTimestamps:7;
    const bool timed=timingMask_==((1u<<queryCount)-1);
    if (timed) cmd_list_->ResolveQueryData(timingHeap_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,queryCount,timingReadback_.Get(),0);
    cmd_list_->Close();
    ID3D12CommandList* lists[] = {cmd_list_.Get()};
    profile.split(6);
    profile.active=nullptr;
    const auto recorded=Clock::now();
    queue_->ExecuteCommandLists(1, lists);
    // The consumer waits on the GPU queue. Leave the CPU free to submit
    // translucent effects while the helper completes this frame. Keep the
    // helper allocator and upload storage alive until our own fence passes.
    if (need_depth && drewInk_)
        InterlockedExchange(&shm.channel()->ink_depth_request,LONG(header.request));
    if (resident && draws_issued) {
        if (FAILED(queue_->Signal(exchange.ready.Get(),header.request))) { wait_idle(); return false; }
        InterlockedExchange(&shm.channel()->gpu_reply,LONG(header.request));
        shm.respond(header.request,true);
    }
    const auto t2=Clock::now();
    if (resident && !out_bmp && (visuals_&kWorldLighting)) {
        // A pan can stream a group of meshes over several submissions.
        // Avoid competing for the driver lock with the game's managed
        // uploads, even in the short gaps between these submissions.
        if (addedMeshes || addedTextures)
            colors_.retryAfter=(std::max)(colors_.retryAfter,GetTickCount64()+250);
        else if (draws_issued>=48) {
            reserve_stream_page();
            if (textureOptions_.mode && !filteredMipRequest_)
                colors_.replenish(device_,memoryAdapter_.Get(),textureOptions_.budget()-filteredMipBytes_,textureOptions_.budget());
        }
    }
    const bool canPipeline=resident && draws_issued && !out_bmp && !replay && !sample &&
        !countSurfaces_ && !timed && stagedIds_.empty() && stagingUsed_==0 &&
        !addedMeshes && !addedTextures && lastReclaimView_==filteredMipView_;
    if (canPipeline) {
        const UINT64 v=++fence_value_;
        if (FAILED(queue_->Signal(fence_.Get(),v))) { queue_failed_=true; return false; }
        frame_fence_values_[slot]=v;
        frame_cb_idx_=(frame_cb_idx_+1)%kMaxFrameBuffers;
        return true;
    }
    if (!wait_idle()) return false;
    memset(frame_fence_values_,0,sizeof(frame_fence_values_));
    frame_cb_idx_=(frame_cb_idx_+1)%kMaxFrameBuffers;

    const auto t3=Clock::now();
    // A streaming level can retain its texture IDs across rooms. Reclaim
    // only cold top mips, after the GPU has finished reading their SRVs.
    // A moving second camera can refresh the same map on alternate views.
    if (lastReclaimView_!=filteredMipView_) {
        filteredMipBytes_=reclaim_albedo(uploaded_tex_,filteredMipBytes_,textureOptions_.budget(),filteredMipRequest_,filteredMipView_);
        lastReclaimView_=filteredMipView_;
        filteredMipRequest_=0;
    }
    if (countSurfaces_) {
        D3D12_QUERY_DATA_PIPELINE_STATISTICS* stats=nullptr;
        if (surfaceDraws_.empty() || FAILED(surfaceReadback_->Map(0,nullptr,reinterpret_cast<void**>(&stats)))) return false;
        UINT64 total=0;
        for (unsigned i=0;i<surfaceDraws_.size();++i) {
            const auto& dc=draws[surfaceDraws_[i]];
            total+=stats[i].PSInvocations;
            printf("SURFACE_DRAW %u %llu %08x %u %llu %llu\n",surfaceDraws_[i],UINT64(dc.mesh_hash),
                unsigned(dc.surface.shader_flags),unsigned(dc.material_kind),stats[i].IAPrimitives,stats[i].PSInvocations);
        }
        D3D12_RANGE noWrites{};
        surfaceReadback_->Unmap(0,&noWrites);
        printf("SURFACE_TOTAL %zu %llu %.4f\n",surfaceDraws_.size(),total,double(total)/(width*height));
    }
    // Release completed staging references only after this queue's fence.
    for (auto id:stagedIds_) uploaded_tex_.at(id).upload.Reset();
    stagedIds_.clear();
    stagingUsed_=0;
    if (timed) {
        UINT64* times=nullptr;
        if (SUCCEEDED(timingReadback_->Map(0,nullptr,reinterpret_cast<void**>(&times)))) {
            static double ms[6]{};
            static UINT count=0;
            for (int i=0;i<6;i++) {
                double elapsed=(times[i+1]-times[i])*1000.0/ticksPerSecond_;
                ms[i]+=elapsed;
                if (sample) sample->gpu[i]=elapsed;
                if (replay) replay->gpu[i]=elapsed;
            }
            if (timeParts_) {
                // Span shadow (1..2) and surface (2..3) exactly.
                constexpr int order[]={1,7,8,9,2,10,3};
                for (int i=0;i<6;++i) {
                    const double msPart=(times[order[i+1]]-times[order[i]])*1000.0/ticksPerSecond_;
                    if (sample) sample->parts[i]=msPart;
                    if (replay) replay->parts[i]=msPart;
                }
            }
            D3D12_RANGE noWrites{};
            timingReadback_->Unmap(0,&noWrites);
            if (++count==120) {
                diagnostic("NI_GPU_MS prepare=%.3f shadow=%.3f surface=%.3f bloom=%.3f composite=%.3f copy=%.3f\n",
                    ms[0]/count,ms[1]/count,ms[2]/count,ms[3]/count,ms[4]/count,ms[5]/count);
                count=0;
                for (auto& t:ms) t=0;
            }
        }
    }

    if (sample) {
        using Ms=std::chrono::duration<double,std::milli>;
        sample->shared=resident;
        sample->assets+=Ms(t1-t0).count();
        // Match the exact QPC endpoints of the recording subdivisions.
        // Clock reads straddling a preemption can otherwise disagree.
        sample->record=(profile.mark-recordStart)*profile.scale;
        sample->submit=Ms(t2-recorded).count();
        sample->fence=Ms(t3-t2).count();
        if (stamp.pacing_sample==1200) profile.write();
    }
    if (replay) {
        if (!timed || !(replay->gpu[2]>0) || !draws_issued) return false;
        if (!replay->save) return true;
    }
    uint8_t* pixels = nullptr;
    if (!resident && FAILED(readback->Map(0, nullptr, reinterpret_cast<void**>(&pixels)))) return false;
    if (coverage) save_bmp_rgba("em2dx-coverage.bmp",width,height,pixels,rfp.Footprint.RowPitch);
    bool ok = draws_issued>0;
    if (out_bmp) ok = ok && save_bmp_rgba(out_bmp,width,height,pixels,rfp.Footprint.RowPitch);
    else if (ok && !resident) {
        if (rgbaAtlas && !packRGBA) tiles[0]={0,0,1};
        if (atlas || rgbaAtlas) memcpy(shm.channel()->sketches,tiles,sizeof(tiles));
        shm.channel()->color_region={LONG(box.left),LONG(box.top),LONG(box.right),LONG(box.bottom)};
        for (UINT y=box.top; y<box.bottom; ++y)
            memcpy(shm.channel()->rgba+y*width+box.left,
                   pixels+y*rfp.Footprint.RowPitch+box.left*4,(box.right-box.left)*4);
        shm.channel()->companion_region={};
        if (companion_draws) {
            shm.channel()->companion_region={LONG(second.left),LONG(second.top),LONG(second.right),LONG(second.bottom)};
            for (UINT y=second.top;y<second.bottom;++y)
                memcpy(shm.channel()->companion+y*width+second.left,
                       pixels+depth_offset+y*rfp.Footprint.RowPitch+second.left*4,(second.right-second.left)*4);
        }
        if (need_depth) for (UINT y=0; y<height; ++y) {
            auto* dst=shm.channel()->depth+y*width;
            auto* src=reinterpret_cast<const float*>(pixels+depth_offset+y*zfp.Footprint.RowPitch);
            // The DX9 prepass and the NiCamera world projection round differently.
            // Restrict tolerance to the live handoff. Never bias the internal
            // depth used for reflections, shadowing or the packed effect planes.
            if (!latest_frame_.header.game_hwnd) { memcpy(dst,src,width*4); continue; }
            // Limit the extra allowance to 0.1% of remaining perspective depth
            // and at most ~100 D24 steps. Far and clear samples keep their depth.
            const auto cap=XMVectorReplicate(6e-6f), scale=XMVectorReplicate(.001f);
            UINT x=0;
            for (;x+4<=width;x+=4) {
                auto z=XMLoadFloat4(reinterpret_cast<const XMFLOAT4*>(src+x));
                auto bias=XMVectorMin(cap,XMVectorMultiply(scale,XMVectorSubtract(XMVectorSplatOne(),z)));
                XMStoreFloat4(reinterpret_cast<XMFLOAT4*>(dst+x),XMVectorSubtract(z,bias));
            }
            for (;x<width;x++) dst[x]=src[x]-(std::min)(.000006f,.001f*(1-src[x]));
        }
    }
    if (!resident) readback->Unmap(0, nullptr);
    if (need_depth && latest_frame_.header.game_hwnd) {
        static unsigned frames=0;
        static double cost[4]{};
        const auto points=std::array{t0,t1,t2,t3,Clock::now()};
        for(int i=0;i<4;++i) cost[i]+=std::chrono::duration<double,std::milli>(points[i+1]-points[i]).count();
        if (++frames==120) {
            diagnostic("NI_DX12 shared=%d assets=%.3f record=%.3f gpu_wait=%.3f transfer=%.3f\n",resident,cost[0]/120,cost[1]/120,cost[2]/120,cost[3]/120);
            frames=0; for(auto& v:cost) v=0;
        }
    }

    if (ok && out_bmp) {
        printf("em2dx_render64: captured live frame -> %s (draws_issued=%u, meshes=%u)\n",
               out_bmp, draws_issued, uploaded_mesh_count());
        fflush(stdout);
    }
    return ok;
}

} // namespace em2dx::render64

