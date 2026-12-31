// Use the production bridge directly without exporting a test API from the DLL.
#include "../src/fixes/dx9_bridge.cpp"
#include <d3d9on12.h>
#include <io.h>
#include <fcntl.h>

namespace {
using Microsoft::WRL::ComPtr;
using namespace em2dx;
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr,"scenery test line %d: %s\n",__LINE__,#x); return 1; } } while (0)

struct Vertex { float p[3],normal[3],uv[2],color[4],uv2[2],tangent[4]; };
struct Basis { float normal[3],tangent[4],uv[2]; };
static_assert(sizeof(Vertex)==72 && sizeof(Basis)==36);

int exercise(IDirect3DDevice9* dev,bool feed) {
    UINT nv=3,ni=3;
    if (feed) {
        _setmode(_fileno(stdin),_O_BINARY);
        _setmode(_fileno(stdout),_O_BINARY);
        REQUIRE(fread(&nv,4,1,stdin) && fread(&ni,4,1,stdin));
        REQUIRE(nv>=3 && nv<=65535 && ni>=3 && ni<1000000 && ni%3==0);
    }
    std::vector<Vertex> vertices(nv);
    std::vector<WORD> indices(ni);
    if (feed) {
        REQUIRE(fread(vertices.data(),sizeof(Vertex),nv,stdin)==nv);
        REQUIRE(fread(indices.data(),2,ni,stdin)==ni);
    } else {
        for (int i=0;i<3;++i) {
            auto& v=vertices[i];
            v.p[0]=float(i==1); v.p[1]=float(i==2);
            v.normal[2]=v.tangent[0]=v.tangent[3]=v.color[3]=1;
            indices[i]=WORD(i);
        }
    }
    const D3DVERTEXELEMENT9 elements[]={
        {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},
        {1,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_NORMAL,0},
        {1,12,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_TANGENT,0},
        {1,28,D3DDECLTYPE_FLOAT2,0,D3DDECLUSAGE_TEXCOORD,0},
        {2,0,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_COLOR,0},D3DDECL_END()};
    ComPtr<IDirect3DVertexDeclaration9> decl;
    REQUIRE(SUCCEEDED(dev->CreateVertexDeclaration(elements,&decl)));
    REQUIRE(SUCCEEDED(dev->SetVertexDeclaration(decl.Get())));
    ComPtr<IDirect3DVertexBuffer9> vb[3];
    const UINT step[]={12,36,16};
    void* data=nullptr;
    for (UINT s=0;s<3;++s) {
        REQUIRE(SUCCEEDED(dev->CreateVertexBuffer(step[s]*nv,0,0,D3DPOOL_MANAGED,&vb[s],nullptr)));
        REQUIRE(SUCCEEDED(vb[s]->Lock(0,0,&data,0)));
        for (UINT i=0;i<nv;++i) {
            const auto& v=vertices[i];
            auto* dst=static_cast<unsigned char*>(data)+i*step[s];
            if (s==1) {
                auto* b=reinterpret_cast<Basis*>(dst);
                memcpy(b->normal,v.normal,12); memcpy(b->tangent,v.tangent,16); memcpy(b->uv,v.uv,8);
            } else memcpy(dst,s?v.color:v.p,step[s]);
        }
        REQUIRE(SUCCEEDED(vb[s]->Unlock()));
        REQUIRE(SUCCEEDED(dev->SetStreamSource(s,vb[s].Get(),0,step[s])));
    }
    ComPtr<IDirect3DIndexBuffer9> ib;
    REQUIRE(SUCCEEDED(dev->CreateIndexBuffer(ni*2,0,D3DFMT_INDEX16,D3DPOOL_MANAGED,&ib,nullptr)));
    REQUIRE(SUCCEEDED(ib->Lock(0,0,&data,0)));
    memcpy(data,indices.data(),ni*2);
    REQUIRE(SUCCEEDED(ib->Unlock()));
    REQUIRE(SUCCEEDED(dev->SetIndices(ib.Get())));

    QueryPerformanceFrequency(&g_qpc_freq);
    REQUIRE(g_arena.open_or_create(nullptr)); // anonymous, even with DEM2 running
    auto* arena=g_arena.get();
    UINT used=0,seq=0;
    std::vector<float> pose(nv*3);
    auto capture=[&]() { return capture_mesh_if_new(dev,0,-1,false,false,{0,ni,0}); };
    const char cases[]="IRAARRBCARWW";
    for (unsigned i=0;;++i) {
        int mode=feed?getchar():cases[i];
        if (mode==EOF || !mode) break;
        ++g_stats.frame_index;
        checkStatic=!feed && (i==3 || i==7);
        if (mode=='R') {
            REQUIRE(SUCCEEDED(vb[0]->Lock(0,0,&data,D3DLOCK_READONLY)));
            REQUIRE(SUCCEEDED(vb[0]->Unlock()));
        } else if (!feed && mode=='W') {
            vertices[1].p[0]=.125f*i;
            REQUIRE(SUCCEEDED(vb[0]->Lock(0,0,&data,0)));
            for (UINT j=0;j<nv;++j) memcpy(static_cast<float*>(data)+3*j,vertices[j].p,12);
            REQUIRE(SUCCEEDED(vb[0]->Unlock()));
        } else if (mode=='F') {
            REQUIRE(fread(pose.data(),12,nv,stdin)==nv);
            REQUIRE(SUCCEEDED(vb[0]->Lock(0,0,&data,0)));
            memcpy(data,pose.data(),nv*12);
            REQUIRE(SUCCEEDED(vb[0]->Unlock()));
            for (UINT v=0;v<nv;++v) memcpy(vertices[v].p,&pose[v*3],12);
        } else if (mode>='A' && mode<='C') {
            unsigned s=mode-'A';
            auto& v=vertices[1];
            auto* field=s==0?v.p:s==1?v.normal:v.color;
            field[0]=0.25f*i;
            REQUIRE(SUCCEEDED(vb[s]->Lock(step[s],4,&data,0)));
            memcpy(data,field,4);
            REQUIRE(SUCCEEDED(vb[s]->Unlock()));
        } else REQUIRE(mode=='I');
        if (mode!='R') ++seq;
        auto reads=timings.sceneryReads,hitsBefore=timings.sceneryHits;
        REQUIRE(capture()==1);
        if (!feed && mode=='W') {
            REQUIRE(timings.sceneryHits==hitsBefore+3 && timings.sceneryReads==reads);
        }
        if (!feed && mode=='B') {
            REQUIRE(timings.sceneryHits==hitsBefore+2 && timings.sceneryReads==reads+1);
        }
        auto& e=arena->meshes[0];
        if (!used) used=arena->data_write_cursor;
        REQUIRE(!e.flags && e.vb_stride==72 && e.vb_bytes==nv*72 && e.update_seq==seq);
        REQUIRE(!trackedScenery(0) && trackedScenery(1) && !trackedScenery(2));
        auto revision=meshRevisions[0];
        meshRevisions[0]=0;
        REQUIRE(!trackedScenery(1));
        meshRevisions[0]=revision;
        REQUIRE(!memcmp(arena->data+e.ib_data_offset,indices.data(),ni*2));
        auto* packed=reinterpret_cast<const Vertex*>(arena->data+e.vb_data_offset);
        for (UINT j=0;j<nv;++j) {
            REQUIRE(!memcmp(packed[j].p,vertices[j].p,12));
            REQUIRE(!memcmp(packed[j].normal,vertices[j].normal,12));
            REQUIRE(!memcmp(packed[j].color,vertices[j].color,16));
        }
        // Both the shortcut and the full binding walk must see the same pose.
        unsigned hits=fastHits;
        checkStatic=false;
        REQUIRE(capture()==1 && fastHits==hits+1);
        checkStatic=true;
        REQUIRE(capture()==1 && fastHits==hits+2 && !fastErrors);
        REQUIRE(e.update_seq==seq && arena->data_write_cursor==used);
        if (feed) {
            const UINT hdr[]={e.mesh_id,e.update_seq,used,e.vb_bytes};
            REQUIRE(fwrite(hdr,4,4,stdout)==4 && fwrite(packed,72,nv,stdout)==nv);
            fflush(stdout);
        }
    }
    REQUIRE(seq>1 && fastChecked);
    if (!feed) REQUIRE(timings.sceneryChecks && !timings.sceneryErrors);
    if (!feed) {
        // Train two instances on the same geometry. One disappears on its
        // audit frame. Its neighbour must keep bypassing native submission.
        static render_ipc::SharedSlot slot{};
        writing=&slot;
        checkStatic=false;
        worldGrounding=true;
        staticColor.target=1;
        render_ipc::SceneDrawCmd draw{};
        draw.mesh_hash=1;
        draw.target=1;
        draw.camera.flags=1;
        draw.index_count=ni;
        auto submit=[&](unsigned id,bool visible) {
            draw.object_id=id;
            scene::ReplayProbe probe{};
            if (probe.begin(draw)) return true;
            if (visible) {
                slot.draws[g_recorded_draws++]=draw;
                ++staticColor.owned;
                ++g_frame_draws;
            }
            probe.finish(draw);
            return false;
        };
        constexpr unsigned actorA=0x10030,actorB=0x10040;
        for (unsigned f=1;f<=4;++f) {
            g_stats.frame_index=f;
            REQUIRE(!submit(actorA,true) && !submit(actorB,true));
        }
        g_stats.frame_index=5;
        REQUIRE(!submit(actorA,false));
        REQUIRE(scene::guard.blocked(actorA,mesh_generation));
        REQUIRE(submit(actorB,true));
        ++g_stats.frame_index;
        skin::ResourceTag::writes.write(9000);
        REQUIRE(submit(actorB,true));
        ++g_stats.frame_index;
        REQUIRE(SUCCEEDED(vb[1]->Lock(0,4,&data,0)));
        REQUIRE(SUCCEEDED(vb[1]->Unlock()));
        REQUIRE(!submit(actorB,false));
        writing=nullptr;
    }
    return 0;
}
}

int main(int argc,char** argv) {
    auto lib=LoadLibraryExW(L"d3d9.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto create=lib?reinterpret_cast<PFN_Direct3DCreate9On12>(GetProcAddress(lib,"Direct3DCreate9On12")):nullptr;
    if (!create) return 77;
    D3D9ON12_ARGS opts{}; opts.Enable9On12=TRUE;
    ComPtr<IDirect3D9> api;
    api.Attach(create(D3D_SDK_VERSION,&opts,1));
    if (!api) return 77;
    HWND win=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,64,64,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if (!win) return 77;
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed=TRUE; pp.SwapEffect=D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow=win;
    pp.BackBufferWidth=pp.BackBufferHeight=64;
    ComPtr<IDirect3DDevice9> dev;
    if (FAILED(api->CreateDevice(0,D3DDEVTYPE_HAL,win,D3DCREATE_HARDWARE_VERTEXPROCESSING,&pp,&dev))) return 77;
    int result=exercise(dev.Get(),argc==2 && !strcmp(argv[1],"--stream"));
    em2dx::skin::uninstall();
    em2dx::clearStaticLookups();
    em2dx::g_arena.close();
    dev.Reset();
    DestroyWindow(win);
    return result;
}
