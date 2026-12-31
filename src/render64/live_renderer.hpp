#pragma once
#include <memory>
#include <span>
#include "../core/texture_options.hpp"
#include <deque>
#include "asset_arena.hpp"
#include "surface_bindings.hpp"
#include "light_selection.hpp"
#include "light_history.hpp"
#include "ink_ribbons.hpp"
#include "render_ipc.hpp"
#include "shm_transport.hpp"
#include "swapchain.hpp"
#include "tex_arena.hpp"
#include "field_casters.hpp"
#include "field_ranges.hpp"
#include "crystal_geometry.hpp"
#include "material_light.hpp"
#include "fixture_history.hpp"
#include "crystal_lights.hpp"
#include <d3d12.h>
#include <DirectXMath.h>
#include <wrl/client.h>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace em2dx::render64 {

inline constexpr UINT kVisualCount=16;
inline constexpr UINT kAllVisuals=(1u<<kVisualCount)-1;
inline constexpr UINT kWorldLighting=1u<<16;
inline constexpr UINT kSurfaceVisuals=15u|4096u|8192u|kWorldLighting;

struct LiveVertex {
    DirectX::XMFLOAT3 pos;
    DirectX::XMFLOAT3 nrm;
    DirectX::XMFLOAT2 uv;
    DirectX::XMFLOAT4 color{1,1,1,1};
    DirectX::XMFLOAT2 uv2{};
};

struct NormalPatch {
    uint32_t vertex;
    DirectX::XMFLOAT3 normal;
};

struct UploadedMesh {
    uint32_t mesh_id = 0;
    uint32_t update_seq = 0;
    UINT vertex_count = 0; // full source binding, including any unused pool
    UINT first_vertex = 0;
    bool compact() const { return vbv.SizeInBytes < UINT64(vertex_count)*vbv.StrideInBytes; }
    UINT index_count = 0;
    UINT64 geometryCapacity = 0; // allocation shared by the two active views
    DXGI_FORMAT index_format = DXGI_FORMAT_R16_UINT;
    // Mappings live until the entire mesh generation retires.
    uint8_t* vertices = nullptr;
    uint8_t* indices = nullptr;
    // Managed streams can turn into morph targets. Keep the original upload
    // addresses even if only the VB is later promoted to a wider range.
    D3D12_GPU_VIRTUAL_ADDRESS uploadVB{}, uploadIB{};
    D3D12_VERTEX_BUFFER_VIEW vbv{};
    D3D12_INDEX_BUFFER_VIEW ibv{};
    struct LayerStream {
        UINT first{}, length{};
        int base{};
        Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
        D3D12_VERTEX_BUFFER_VIEW view{}, splitVertices{};
        D3D12_INDEX_BUFFER_VIEW splitIndices{};
        bool matches(const render_ipc::SceneDrawCmd& d) const {
            return first==d.start_index && length==d.index_count && base==d.base_vertex;
        }
    };
    std::vector<LayerStream> layers;
    std::vector<EmittingRange> emitters;
    std::vector<NormalPatch> repairedNormals;
    std::vector<DirectX::XMFLOAT3> inkRoots;
    std::vector<ink::Surface> inkSurface;
    FieldRanges fieldRanges;
    std::vector<CrystalCenter> crystalCenters;
    DirectX::XMFLOAT3 bounds_min{0.0f, 0.0f, 0.0f};
    DirectX::XMFLOAT3 bounds_max{0.0f, 0.0f, 0.0f};
    float max_wave_weight = 0, max_liquid_weight = 0;
    bool has_bounds = false;
};

struct UploadedTex {
    enum Finish { Standard, Fabric, Lamp, Amethyst, Citrine, FallsStone, Carving, BlotInk, Enamel, Costume, RideMetal, Doctor, Daylight } finish=Standard;
    uint32_t tex_id = 0;
    UINT width = 0;
    UINT height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    Microsoft::WRL::ComPtr<ID3D12Resource> resource;
    Microsoft::WRL::ComPtr<ID3D12Resource> upload;
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints;
    Microsoft::WRL::ComPtr<ID3D12Resource> heightField, filteredMip;
    ULONGLONG heightReadyMs=0;
    UINT64 filteredMipSize{}, filteredMipUse{};
    UINT filteredMipLevel{}, filteredMipRow{};
    bool filteredMipReady{};
    bool needs_gpu_copy = true;
    bool sampled = false;
};

// Keep stationary glass and lamps when their model exits the frustum.
// The history belongs to a single camera and location. A submitted
// object with changed material or transform immediately retires its old light.
struct RoomFixture {
    uint32_t object{},first{};
    bindings::WorldLighting::Aperture plane{};
    bool same(const render_ipc::SceneDrawCmd& d) const {
        return object && d.object_id==object && d.start_index==first;
    }
};
struct RoomHistory {
    RoomFixture active[8]{};
    unsigned count{};
    DirectX::XMFLOAT3 eye{};
    double seen{};
};
class LiveRenderer {
public:
    LiveRenderer() = default;
    ~LiveRenderer();

    LiveRenderer(const LiveRenderer&) = delete;
    LiveRenderer& operator=(const LiveRenderer&) = delete;

    bool init(ID3D12Device* device, ID3D12CommandQueue* queue,
              ID3DBlob* vs_blob, ID3DBlob* ps_blob,
              DXGI_FORMAT rtv_format = DXGI_FORMAT_R8G8B8A8_UNORM);
    void shutdown();
    enum class Probe { None, Sky, Extract, BlurX, BlurY, Composite, Reflection };
    void set_offscreen_probe(Probe probe) { probe_=probe; }
    void set_capture_relief_age(unsigned ms,bool stream) { captureRelief_=true; captureAge_=ms; bakeAll_=!stream; }
    void set_replay_mode(unsigned mode) {
        replayFields_=true;
        dropProbe_=(mode>=16 && mode<=19)?mode:0;
        inkDrips_=mode!=18;
        omitReflection_=mode==12;
        omitActorShadow_=mode==6;
        omitContact_=mode==7;
        omitField_=mode==15;
        reverseLightOrder_=mode==8;
        upperLightSlots_=mode==9;
        fixtureProbe_=(mode==20 || mode==21)?mode:0;
        replayFade_=(mode==10 || mode==11)?mode:0;
        replayMode_=(fixtureProbe_ || dropProbe_ || omitField_ || omitReflection_ || omitActorShadow_ || omitContact_ || reverseLightOrder_ || upperLightSlots_ || replayFade_)?0:mode;
        set_visuals(kWorldLighting|kAllVisuals);
    }
    void load_texture_filter(); // before creating the root signature
    void set_visuals(UINT mask) { visuals_=mask&(kAllVisuals|kWorldLighting); }

    // Sync any newly captured ready==2 meshes from AssetArena onto the GPU.
    UINT sync_arena(em2dx::render_ipc::AssetArenaHandle& arena, UINT max_new_per_call = 64);

    // Sync any newly captured ready==2 albedo textures from TexArena onto the GPU.
    UINT sync_tex_arena(em2dx::render_ipc::TexArenaHandle& tex_arena, UINT max_new_per_call = 32);

    void poll_shm_frame(em2dx::render_ipc::ShmTransport& shm);

    // Return the rendered scene to the game before its postprocessing pass.
    int run_window(em2dx::render_ipc::ShmTransport& shm,
                   em2dx::render_ipc::AssetArenaHandle& arena,
                   em2dx::render_ipc::TexArenaHandle& tex_arena,
                   UINT width = 1280, UINT height = 720,
                   bool start_wireframe = false, DWORD gamePid = 0);

    struct ReplayProfile {
        double gpu[6]{}, parts[6]{};
        bool rebuildField=false,wholeField=false,countSurfaces=false;
        unsigned fieldCalls=0;
        unsigned long long fieldTriangles=0;
        bool save=false;
    };
    // Render a single frame (latest valid scene) to a BMP and exit.
    bool capture_bmp(em2dx::render_ipc::ShmTransport& shm,
                     em2dx::render_ipc::AssetArenaHandle& arena,
                     em2dx::render_ipc::TexArenaHandle& tex_arena,
                     const char* out_bmp,
                     UINT width = 1280, UINT height = 720,
                     bool wireframe = false, ReplayProfile* replay=nullptr);

    UINT uploaded_mesh_count() const { return static_cast<UINT>(meshes_.size()); }
    UINT uploaded_tex_count() const { return static_cast<UINT>(uploaded_tex_.size()); }

private:
    Probe probe_=Probe::None;
    struct ViewLighting {
        uint32_t location{};
        FixtureHistory fixtures;
        RoomHistory room;
        BounceHistory bounce;
        bindings::CrystalHistory crystals;
        struct RoomEmitter {
            DirectX::XMFLOAT4 center; // xyz, range
            DirectX::XMFLOAT4 energy; // rgb, core
            uint32_t object{};
            uint32_t first{};
        };
        std::vector<RoomEmitter> roomEmitters;
        DirectX::XMFLOAT3 roomEye{};
        bool roomEyeValid{};
    };
    std::array<ViewLighting,3> lightingViews_{};
    bool fallsRoom_=false;
    LightSelection lightSelection_;
    struct StaticCaster {
        em2dx::render_ipc::SceneDrawCmd draw;
        ULONGLONG seen;
    };
    std::vector<StaticCaster> staticCasters_;
    std::vector<em2dx::render_ipc::SceneDrawCmd> shadowDraws_;
    // Stable between arena synchronization and the last pass of this view.
    struct PreparedDraw {
        const UploadedMesh* mesh{};
        const UploadedMesh::LayerStream* layer{};
        unsigned resident{};
    };
    std::vector<PreparedDraw> prepared_;
    // One outstanding view per renderer. The worker never records commands.
    struct TexturePreparation {
        PTP_WORK work{};
        LiveRenderer* renderer{};
        render_ipc::TexArenaHandle* arena{};
        double ms{};
        UINT added{};
        bool done{};
        void run();
        static void CALLBACK callback(PTP_CALLBACK_INSTANCE,void*,PTP_WORK);
    } textureJob_;
    struct Preparation {
        LiveRenderer* renderer{};
        std::span<const render_ipc::SceneDrawCmd> draws;
        UINT target{};
        bool world{},basis{},complete{};
        PTP_WORK work{};
        void run();
        static void CALLBACK callback(PTP_CALLBACK_INSTANCE,void*,PTP_WORK);
    } preparation_;
    bool reportedDepthBatch_{};

    PreparedDraw prepare_draw(const render_ipc::SceneDrawCmd&, UINT target, bool world, bool basis) const;
    UINT visuals_=0,anisotropy_=16;
    bool waterDrops_=true, inkDrips_=true, drewInk_=false;
    ink::History inkHistory_[3]{};
    float strengths_[4]{};
    float atmosphere_time_=0;
    struct FrameState {
        em2dx::render_ipc::SceneSnapshotHeader header{};
        std::vector<em2dx::render_ipc::SceneDrawCmd> draws;
        bool valid = false;
    };

    HRESULT startup_error_=S_OK;
    bool startup_ok(HRESULT hr,const char* stage,UINT64 bytes=0);
    bool initialize_resources(ID3DBlob* vs,ID3DBlob* ps,DXGI_FORMAT format);
    bool create_pipelines(ID3DBlob* vs_blob, ID3DBlob* ps_blob, DXGI_FORMAT rtv_format);
    bool create_textures_and_heaps();
    bool create_cb_buffer();
    ID3D12PipelineState* pipeline_for(const render_ipc::SceneDrawCmd& dc, bool reflection=false, bool basis=false,
        bool layer=false, bool opaque=false, bool interior=false, bool threads=false,
        bindings::SceneryLights lighting=bindings::SceneryLights::General, bool fullMaterial=false, bool hdr=false);
    Microsoft::WRL::ComPtr<ID3D12PipelineState> cameraDepth_[3];
    Microsoft::WRL::ComPtr<ID3D12Resource> sunDepth_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> sunPipeline_, solidShadow_, contactShadow_;
    // The three projected draws write a bit mask. A compute reduction
    // publishes three filtered scales before the World surface pass.
    // Dynamic bits and the three filtered mips are overwritten each frame.
    // Only the rigid coverage and its exact keys survive a camera switch.
    Microsoft::WRL::ComPtr<ID3D12Resource> fieldBits_, field_, skyCover_, skySeed_;
    struct RigidField {
        Microsoft::WRL::ComPtr<ID3D12Resource> bits;
        FieldCasters casters;
        D3D12_GPU_DESCRIPTOR_HANDLE filter{},raster{};
        D3D12_CPU_DESCRIPTOR_HANDLE clear{};
    } rigidFields_[2];
    bool replayFields_=false, secondFieldFailed_=false;
    bool create_rigid_field(unsigned index);
    Microsoft::WRL::ComPtr<ID3D12PipelineState> fieldSolid_, fieldOuter_, fieldCutout_, filterField_, traceSky_, gatherSky_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> fieldClear_;
    D3D12_GPU_DESCRIPTOR_HANDLE fieldUav_{}, fieldSrv_{}, skyUav_{}, skySrv_{}, seedUav_{}, seedSrv_{};
    bool create_field();
    D3D12_CPU_DESCRIPTOR_HANDLE sunDsv_{};
    D3D12_GPU_DESCRIPTOR_HANDLE sunSrv_{};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC retail_desc_{};
    Microsoft::WRL::ComPtr<ID3DBlob> vs_, inkVS_, ps_, actorPS_, interiorPS_, scrollPS_, particlePS_;
    struct SceneryShaders { Microsoft::WRL::ComPtr<ID3DBlob> opaque, plain, layered; };
    SceneryShaders scenery_[unsigned(bindings::SceneryLights::Count)];
    std::unordered_map<uint64_t, Microsoft::WRL::ComPtr<ID3D12PipelineState>> states_;
    bool create_depth_target(UINT width, UINT height);
    bool create_bloom_targets(UINT width, UINT height);
    bool reserve_geometry(UINT64 bytes,uint8_t*& cpu,D3D12_GPU_VIRTUAL_ADDRESS& gpu,
                          bool immutable=false,D3D12_GPU_VIRTUAL_ADDRESS* upload=nullptr);
    void stage_geometry(ID3D12GraphicsCommandList* cmd);
    bool upload_mesh_entry(const em2dx::render_ipc::MeshAssetEntry& entry, const uint8_t* arena_data, const render_ipc::SceneDrawCmd& draw, UploadedMesh* reuse=nullptr);
    bool upload_tex_entry(const em2dx::render_ipc::TexAssetEntry& entry, const uint8_t* arena_data);
    D3D12_GPU_DESCRIPTOR_HANDLE srv_table_for_tex(uint32_t tex_id) const;

    void compute_scene_bounds(DirectX::XMFLOAT3& out_center, float& out_radius) const;
    void record_scene(ID3D12GraphicsCommandList* cmd,
                      D3D12_CPU_DESCRIPTOR_HANDLE rtv,
                      D3D12_CPU_DESCRIPTOR_HANDLE dsv,
                      UINT width, UINT height,
                      bool wireframe,
                      float time_sec,
                      UINT& out_draws_issued,
                      std::span<const render_ipc::SceneDrawCmd> draws,
                      render_ipc::SketchTile* tiles=nullptr, RECT* occupied=nullptr,
                      const D3D12_TEXTURE_COPY_LOCATION* glowReadback=nullptr);
    bool wait_idle();
    bool queue_failed_ = false;

    ID3D12Device* device_ = nullptr;
    ID3D12CommandQueue* queue_ = nullptr;

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_sig_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_solid_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_blend_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_additive_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_drops_, pso_sky_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_height_, pso_filter_color_, pso_repair_;
    UINT64 filteredMipBytes_{}, filteredMipView_{};
    TextureOptions textureOptions_{};
    UINT64 filteredMipRequest_{},lastReclaimView_{};
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> height_rtvs_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_bloom_extract_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_bloom_blur_, tileBloom_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_bloom_composite_,pso_world_composite_,pso_resolve_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_wire_;

    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srv_heap_,cutout_heap_;
    std::vector<D3D12_SAMPLER_DESC> cutout_states_;
    UINT cutout_stride_=0;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsv_heap_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> pp_srv_heap_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> pp_rtv_heap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> scene_rt_, reflection_rt_, composite_rt_, refract_rt_;
    Microsoft::WRL::ComPtr<ID3D12Resource> bloom_a_, bloomMask_;
    Microsoft::WRL::ComPtr<ID3D12Resource> bloom_b_;
    UINT bloom_w_ = 0;
    UINT bloom_h_ = 0;
    UINT rtv_inc_ = 0;
    Microsoft::WRL::ComPtr<ID3D12Resource> textures_[3];
    Microsoft::WRL::ComPtr<ID3D12Resource> tex_uploads_[3];
    Microsoft::WRL::ComPtr<ID3D12Resource> depth_target_;
    UINT depth_w_ = 0;
    UINT depth_h_ = 0;

    static constexpr UINT kMaxFrameBuffers = 3;
    static constexpr UINT kMaxLiveDraws = 4096;
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> cmd_allocs_[kMaxFrameBuffers];
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> cmd_list_;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
    HANDLE fence_event_ = nullptr;
    UINT64 fence_value_ = 0;
    UINT64 frame_fence_values_[kMaxFrameBuffers]{};

    // Indirect camera depth uses the same fenced frame ring as the constants.
    struct DepthCommand {
        D3D12_GPU_VIRTUAL_ADDRESS camera,object;
        D3D12_VERTEX_BUFFER_VIEW vertices;
        D3D12_INDEX_BUFFER_VIEW indices;
        D3D12_DRAW_INDEXED_ARGUMENTS draw;
    };
    Microsoft::WRL::ComPtr<ID3D12CommandSignature> depthSignature_;
    std::array<std::vector<DepthCommand>,6> depthBatches_;
    static constexpr UINT64 depthBytes=sizeof(DepthCommand)*kMaxLiveDraws;
    Microsoft::WRL::ComPtr<ID3D12Resource> cb_upload_;
    uint8_t* cb_mapped_ = nullptr;
    UINT cb_slot_stride_ = 256;
    UINT64 cb_per_frame_bytes_ = 0;
    UINT frame_cb_idx_ = 0;

    bool omitField_=false, omitActorShadow_=false, omitContact_=false;
    bool omitReflection_=false;
    unsigned replayMode_=0,replayFade_=0,dropProbe_=0,fixtureProbe_=0;
    bool reverseLightOrder_=false,upperLightSlots_=false;
    bool captureRelief_=false, bakeAll_=false;
    unsigned captureAge_=0;
    struct GeometryPage {
        Microsoft::WRL::ComPtr<ID3D12Resource> buffer, local;
        uint8_t* mapped{};
        UINT64 used{}, capacity{}, copied{};
        ~GeometryPage() { if (mapped) buffer->Unmap(0,nullptr); }
    };
    bool discrete_{};
    Microsoft::WRL::ComPtr<IDXGIAdapter3> memoryAdapter_;
    UINT64 nextReserve_{};
    bool add_geometry_page(UINT64 capacity,bool cache);
    bool add_texture_page();
    void reserve_stream_page();
    // Empty resources only. A spare never carries an SRV or a texture ID.
    // All reconstructed maps share the same 2D RGBA8 render-target layout.
    struct ColorShape {
        D3D12_RESOURCE_DESC desc{};
        UINT64 bytes{};
        unsigned demand{}, available{};
    };
    struct ColorSpare {
        Microsoft::WRL::ComPtr<ID3D12Resource> target;
        unsigned shape{};
    };
    struct ColorReserve {
        ColorShape shapes[24]{};
        ColorSpare slots[48]{};
        UINT64 bytes{}, retryAfter{};
        unsigned shapesUsed{}, count{};
        ID3D12Resource* take(const D3D12_RESOURCE_DESC& desc,UINT64 size,UINT64 space);
        void replenish(ID3D12Device* device,IDXGIAdapter3* adapter,UINT64 space,UINT64 budget);
    } colors_;
    UINT64 localGeometryBytes_{};
    std::deque<GeometryPage> geometryPages_, staticPages_;
    struct Decoded {
        std::vector<float> vertices;
        uint32_t revision{};
        const uint8_t* src{};
        uint32_t bytes{},stride{};
        PTP_WORK work{};
        bool done{};
        void run();
        static void CALLBACK callback(PTP_CALLBACK_INSTANCE,void*,PTP_WORK);
        ~Decoded() { if(work) CloseThreadpoolWork(work); }
    };
    std::unique_ptr<Decoded[]> decoded_;
    const uint8_t* vertex_source(const render_ipc::MeshAssetEntry&,const uint8_t*) const;
    void prepare_vertices(const render_ipc::AssetArena&,UINT);
    std::unordered_map<uint32_t, UploadedMesh> meshes_;
    uint32_t mesh_generation_=0, texture_generation_=0;
    uint64_t particle_depth_frame_{};
    uint32_t particle_depth_source_{};
    std::vector<uint32_t> mesh_order_;
    struct TexturePage {
        Microsoft::WRL::ComPtr<ID3D12Heap> heap;
        UINT64 used{},capacity{};
    };
    std::deque<TexturePage> texturePages_, heightPages_;
    bool allocate_height(ID3D12GraphicsCommandList* cmd,const D3D12_RESOURCE_DESC& desc,UploadedTex& map);
    Microsoft::WRL::ComPtr<ID3D12Resource> stagingPage_;
    UINT64 stagingUsed_{};
    uint8_t* stagingData_{};
    void reset_staging_page() {
        if (stagingData_) stagingPage_->Unmap(0,nullptr);
        stagingData_=nullptr;
        stagingUsed_=0;
        stagingPage_.Reset();
    }
    std::vector<uint32_t> stagedIds_;
    std::unordered_map<uint32_t, UploadedTex> uploaded_tex_;
    std::vector<uint32_t> pending_tex_copies_;
    UINT srv_inc_ = 0;
    FrameState latest_frame_{};
    render_ipc::FluidSource fluids_[render_ipc::kMaxFluids]{};
    unsigned fluidCount_{};
    bool textures_uploaded_ = false;
    Microsoft::WRL::ComPtr<ID3D12Resource> output_, readback_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> output_rtv_;
    // One import per consumer slot. A serial identifies both the plane buffer
    // and its producer fence, so never mix handles from different requests.
    struct Exchange {
        Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
        Microsoft::WRL::ComPtr<ID3D12Fence> ready;
        UINT pid{}, serial{};
    } exchanges_[2];
    Microsoft::WRL::ComPtr<ID3D12QueryHeap> timingHeap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> timingReadback_;
    UINT64 ticksPerSecond_=0;
    bool timingActive_=false, timeParts_=false;
    ReplayProfile* fieldTrial_=nullptr;
    // Diagnostic query storage is allocated only on a private replay.
    Microsoft::WRL::ComPtr<ID3D12QueryHeap> surfaceHeap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> surfaceReadback_;
    std::vector<unsigned> surfaceDraws_;
    bool countSurfaces_=false;
    UINT timingMask_=0;
    void timestamp(ID3D12GraphicsCommandList* cmd, UINT i);
    UINT output_width_ = 0, output_height_ = 0;
};

} // namespace em2dx::render64
