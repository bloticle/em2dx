#pragma once
#include "../src/fixes/fragment_shaders.hpp"
#include "../src/fixes/retail_shaders.hpp"
#include "fragment_bytecode.inc"
#include <fcntl.h>
#include <io.h>
#include <array>
#include "brush_fixture.hpp"
#include "../src/fixes/vertex_cache.hpp"

// Replay the same sequence against real D3D9On12 vertex shaders. Timing
// covers identification only, excluding binding, draws and GPU execution.
static int benchmark_vertex_cache(IDirect3DDevice9* dev,
        const std::vector<ComPtr<IDirect3DVertexShader9>>& shaders) {
    using namespace em2dx::scene;
    LARGE_INTEGER freq{};
    QueryPerformanceFrequency(&freq);
    std::vector<uint64_t> ids;
    auto original=[](IDirect3DVertexShader9* vs) {
        char code[8192];
        UINT bytes=sizeof(code);
        if (FAILED(vs->GetFunction(code,&bytes)) || bytes>sizeof(code)) return uint64_t(0);
        return instruction_id({code,bytes});
    };
    for (const auto& shader:shaders) {
        auto id=original(shader.Get());
        if (!id || vertex_program(dev,shader.Get())!=id) return 51;
        ids.push_back(id);
    }
    for (int repeat:{1,8}) {
        std::vector<IDirect3DVertexShader9*> order;
        uint64_t expected=0;
        for (size_t i=0;i<shaders.size();++i) for (int j=0;j<repeat;++j) {
            order.push_back(shaders[i].Get());
            expected+=ids[i];
        }
        const int runs=200000/int(order.size());
        for (int pass:{0,1,1,0}) {
            uint64_t sum=0;
            LARGE_INTEGER begin{},end{};
            QueryPerformanceCounter(&begin);
            for (int i=0;i<runs;++i) for (auto vs:order)
                sum+=pass?vertex_program(dev,vs):original(vs);
            QueryPerformanceCounter(&end);
            if (sum!=expected*runs) return 52;
            double nanos=1.e9*(end.QuadPart-begin.QuadPart)/freq.QuadPart/(runs*order.size());
            printf("VS lookup %s repeat=%d count=%u ns=%.2f checksum=%016llx\n",
                   pass?"cached":"direct",repeat,unsigned(runs*order.size()),nanos,sum);
        }
    }
    return 0;
}

// The trusted local archive is streamed by fragment_check.py. Render the
// same triangle pair twice with identical state, changing only the stages.
static int check_environment_masks(IDirect3DDevice9* dev) {
    using namespace em2dx::scene;
    // Master pipe and pipeFall glass use the same tint and shader constants.
    // Receptor bowls, shock shields and tube-station glass must stay separate.
    if (!pipe_glass_material(138.225006f,2.4583333f) || pipe_glass_material(4,1) ||
        pipe_glass_material(138.225006f,1) || pipe_glass_material(1,2.4583333f)) return 63;
    constexpr struct { uint64_t ps,vs; const char* kernel; } pipeCases[]={
        {0x2147a0eec71ddab7ull,0x45dbd68a0cb562caull,"worldPipe"},
        {0x02548b9ddbec86ccull,0xf171ff75f959a010ull,"worldPipe"},
        {0xc886509eddedede1ull,0x19e5c46aebaff81eull,"worldPipe"},
        {0xb853f3760c78a566ull,0x8b20886a86261138ull,"worldPipe"},
        {0x35a3e8114a918eaeull,0x45dbd68a0cb562caull,"worldPipeFade"},
        {0x86cefbe17d9d32eeull,0xf171ff75f959a010ull,"worldPipeFade0"},
        {0xf21cc2eeae12fd67ull,0x19e5c46aebaff81eull,"worldPipeFade1"},
        {0x973335108d0df669ull,0x8b20886a86261138ull,"worldPipeFade2"}
    };
    for (auto& p:pipeCases) {
        const auto* ball=ball_glass(p.ps,p.vs);
        if (!ball || !fragment_code(ball) || ball_glass(p.ps,p.vs^1) ||
            !electric_shell(235,157,20,.5f) || electric_shell(235,157,138.225f,2.45833f) ||
            electric_shell(235,156,20,.5f) || electric_shell(234,157,20,.5f)) return 63;
        auto* pipe=pipe_glass(p.ps,p.vs,112,75);
        if (!pipe || strcmp(pipe,p.kernel) || !pipe_glass_candidate(p.ps) ||
            !pipe_glass(p.ps,p.vs,144,145) || !fragment_code(pipe) || fragment_entry(p.ps) ||
            pipe_glass(p.ps,p.vs,112,90) || pipe_glass(p.ps,p.vs,35,32) ||
            pipe_glass(p.ps,p.vs,320,194) || pipe_glass(p.ps,p.vs,150,93) ||
            pipe_glass(p.ps,p.vs^1,112,75) || pipe_glass(p.ps^1,p.vs,112,75)) return 63;
        ComPtr<IDirect3DPixelShader9> compiled;
        OK(dev->CreatePixelShader(fragment_code(pipe),&compiled));
    }
    const bool native=GetEnvironmentVariableW(L"EM2DX_TEST_1440P",nullptr,0)>0;
    const int width=native?2560:96,height=native?1440:96;
    printf("Effect comparison %dx%d\n",width,height);
    std::vector<DWORD> reference(width*height);
    _setmode(_fileno(stdin),_O_BINARY);
    auto stage=[](std::vector<DWORD>& code) {
        DWORD bytes=0;
        if (fread(&bytes,4,1,stdin)!=1 || !bytes || bytes%4 || bytes>16384) return false;
        code.resize(bytes/4);
        return fread(code.data(),1,bytes,stdin)==bytes && code.back()==0xffff;
    };
    ComPtr<IDirect3DSurface9> target,read;
    OK(dev->SetDepthStencilSurface(nullptr));
    OK(dev->SetRenderState(D3DRS_ZENABLE,FALSE));
    OK(dev->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE));
    OK(dev->CreateRenderTarget(width,height,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&target,nullptr));
    OK(dev->SetRenderTarget(0,target.Get()));
    OK(dev->CreateOffscreenPlainSurface(width,height,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&read,nullptr));
    const D3DVERTEXELEMENT9 layout[]={
        {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},
        {0,16,D3DDECLTYPE_FLOAT2,0,D3DDECLUSAGE_TEXCOORD,0},
        {0,32,D3DDECLTYPE_UBYTE4N,0,D3DDECLUSAGE_COLOR,0},
        {0,48,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_NORMAL,0},
        {0,64,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_TEXCOORD,1},
        {0,80,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_TEXCOORD,2},
        {0,96,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_TEXCOORD,3},D3DDECL_END()};
    ComPtr<IDirect3DVertexDeclaration9> decl;
    OK(dev->CreateVertexDeclaration(layout,&decl));
    // Recorded pool layout (ways-thinner draw 836). Exercise the actual
    // indexed, three-stream path, including packed color and tangent sign.
    const D3DVERTEXELEMENT9 poolLayout[]={
        {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},
        {1,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_NORMAL,0},
        {1,12,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_TANGENT,0},
        {1,28,D3DDECLTYPE_FLOAT2,0,D3DDECLUSAGE_TEXCOORD,0},
        {2,0,D3DDECLTYPE_UBYTE4N,0,D3DDECLUSAGE_COLOR,0},D3DDECL_END()};
    ComPtr<IDirect3DVertexDeclaration9> poolDecl;
    OK(dev->CreateVertexDeclaration(poolLayout,&poolDecl));
    ComPtr<IDirect3DVertexBuffer9> streams[3];
    constexpr UINT stride[]={12,36,4};
    for (UINT i=0;i<3;++i)
        OK(dev->CreateVertexBuffer(4*stride[i],D3DUSAGE_WRITEONLY,0,D3DPOOL_MANAGED,&streams[i],nullptr));
    // The captured rigid brush stream uses four independent vertex buffers.
    // The particle shader additionally consumes three float4 attributes.
    D3DVERTEXELEMENT9 hoseLayout[]={
        {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},
        {1,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_NORMAL,0},
        {2,0,D3DDECLTYPE_FLOAT2,0,D3DDECLUSAGE_TEXCOORD,0},
        {3,0,D3DDECLTYPE_UBYTE4N,0,D3DDECLUSAGE_COLOR,0},
        {4,0,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_TEXCOORD,1},
        {4,16,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_TEXCOORD,2},
        {4,32,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_TEXCOORD,3},D3DDECL_END()};
    ComPtr<IDirect3DVertexDeclaration9> hoseDecl[2];
    OK(dev->CreateVertexDeclaration(hoseLayout,&hoseDecl[1]));
    hoseLayout[4]=hoseLayout[7];
    OK(dev->CreateVertexDeclaration(hoseLayout,&hoseDecl[0]));
    ComPtr<IDirect3DVertexBuffer9> hoseBuffers[5];
    constexpr UINT hoseStride[]={12,12,8,4,48};
    for (UINT i=0;i<5;++i)
        OK(dev->CreateVertexBuffer(4*hoseStride[i],D3DUSAGE_WRITEONLY,0,D3DPOOL_MANAGED,&hoseBuffers[i],nullptr));
    ComPtr<IDirect3DIndexBuffer9> index;
    constexpr WORD faces[]={0,1,2,2,1,3};
    OK(dev->CreateIndexBuffer(sizeof(faces),D3DUSAGE_WRITEONLY,D3DFMT_INDEX16,D3DPOOL_MANAGED,&index,nullptr));
    void* indices=nullptr;
    OK(index->Lock(0,0,&indices,0));
    memcpy(indices,faces,sizeof(faces));
    OK(index->Unlock());
    for (UINT s=0;s<6;++s) {
        ComPtr<IDirect3DTexture9> tex;
        OK(dev->CreateTexture(32,32,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&tex,nullptr));
        D3DLOCKED_RECT lock{};
        OK(tex->LockRect(0,&lock,nullptr,0));
        for (int y=0;y<32;++y) for (int x=0;x<32;++x) {
            auto row=reinterpret_cast<DWORD*>(static_cast<char*>(lock.pBits)+y*lock.Pitch);
            row[x]=D3DCOLOR_ARGB((s==0 && x<4)?0:80+4*x+y,(6*x+11*s)%256,
                                     (7*y+19*s)%256,(s==1 && y<7)?0:(x*3+y*2+31*s)%256);
        }
        OK(tex->UnlockRect(0));
        OK(dev->SetTexture(s,tex.Get()));
        OK(dev->SetSamplerState(s,D3DSAMP_MINFILTER,D3DTEXF_LINEAR));
        OK(dev->SetSamplerState(s,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR));
    }
    const bool bench=GetEnvironmentVariableW(L"EM2DX_TEST_VERTEX_CACHE",nullptr,0)>0;
    std::vector<ComPtr<IDirect3DVertexShader9>> shaders;
    BrushFixture brush;
    // A color readback alone cannot verify oDepth. Draw an opaque quad
    // through the written D24 surface and compare the surviving pixels.
    ComPtr<IDirect3DSurface9> d24;
    OK(dev->CreateDepthStencilSurface(width,height,D3DFMT_D24S8,D3DMULTISAMPLE_NONE,0,TRUE,&d24,nullptr));
    constexpr char probe[]=R"(
        float4 params:register(c0);
        float4 vs(float2 p:POSITION0):POSITION0 {
            return float4(p*float2(2,-2)+float2(-1,1)+params.xy,params.z,1);
        }
        float4 ps():COLOR0 { return float4(1,0,1,1); }
    )";
    ComPtr<ID3DBlob> pv,pp;
    ComPtr<IDirect3DVertexShader9> probeVS;
    ComPtr<IDirect3DPixelShader9> probePS;
    OK(D3DCompile(probe,sizeof(probe),nullptr,nullptr,nullptr,"vs","vs_3_0",0,0,&pv,nullptr));
    OK(D3DCompile(probe,sizeof(probe),nullptr,nullptr,nullptr,"ps","ps_3_0",0,0,&pp,nullptr));
    OK(dev->CreateVertexShader(static_cast<DWORD*>(pv->GetBufferPointer()),&probeVS));
    OK(dev->CreatePixelShader(static_cast<DWORD*>(pp->GetBufferPointer()),&probePS));
    for (int entry=0;entry<52;++entry) {
        std::vector<DWORD> vs,ps;
        if (!stage(vs) || !stage(ps)) return 21;
        auto id=[](const auto& data) {return instruction_id({reinterpret_cast<const char*>(data.data()),data.size()*4});};
        const auto pixel=id(ps),vertex=id(vs);
        const char* name=fragment_entry(pixel);
        const unsigned slot=paired_slot(pixel,vertex);
        if (!paired_pixel(pixel) || !slot || paired_slot(pixel,positionOnlyId)) return 22;
        const char* vsName=stagePairs[slot-1].entry;
        if (!name || !vsName || !fragment_code(name) || !fragment_code(vsName)) return 22;
        ComPtr<IDirect3DVertexShader9> vert[2];
        ComPtr<IDirect3DPixelShader9> frag[2];
        OK(dev->CreateVertexShader(vs.data(),&vert[0]));
        OK(dev->CreateVertexShader(fragment_code(vsName),&vert[1]));
        if (em2dx::scene::vertex_program(dev,vert[0].Get())!=vertex) return 50;
        if (bench) shaders.push_back(vert[0]);
        OK(dev->CreatePixelShader(ps.data(),&frag[0]));
        OK(dev->CreatePixelShader(fragment_code(name),&frag[1]));
        const bool hose=!strncmp(name,"hose",4);
        const bool pool=!strncmp(name,"pool",4);
        const bool refract=!strcmp(name,"poolRefract");
        const bool special=refract || !strcmp(name,"poolGuardian");
        const bool field=!strcmp(name,"accumulate");
        const bool resolve=!strcmp(name,"paintScreen");
        if (resolve || !strcmp(vsName,"inkVS") || !strcmp(vsName,"inkThinVS")) {
            int mode=resolve?2:!strcmp(vsName,"inkThinVS")?1:0;
            for (int v=0;v<2;++v) brush.programs[mode][v]={vert[v],frag[v]};
        }
        const bool grade=!strcmp(name,"postGrade");
        const bool fxaa=!strcmp(vsName,"postFxaaVS");
        ComPtr<IDirect3DPixelShader9> world;
        auto active=em2dx::scene::lighting_fragment(pixel,name,true);
        if (strcmp(em2dx::scene::lighting_fragment(pixel,name,false),name)) return 58;
        if (!strcmp(name,"postFxaa")) {
            if (strcmp(active,"worldFxaa") || !fragment_code(active)) return 58;
            OK(dev->CreatePixelShader(fragment_code(active),&world));
        } else if (!strcmp(name,"poolAlpha")) {
            using em2dx::scene::falls_fragment;
            constexpr auto vs=0x96fc4b6b52438563ull;
            auto* fall=falls_fragment(pixel,vs,93,68,true);
            if (!fall || strcmp(fall,"worldFalls") || !fragment_code(fall) ||
                falls_fragment(pixel,vs,93,68,false) || falls_fragment(pixel,vs+1,93,68,true) ||
                falls_fragment(pixel,vs,93,61,true) || falls_fragment(pixel+1,vs,93,68,true)) return 58;
            OK(dev->CreatePixelShader(fragment_code(fall),&world));
        } else if (pool) {
            if (strncmp(active,"worldPool",9) || !fragment_code(active)) return 58;
            OK(dev->CreatePixelShader(fragment_code(active),&world));
        } else if (!strcmp(name,"paintTubeTransition") || !strcmp(name,"sketch") ||
                   !strcmp(name,"paintEdge") || !strcmp(name,"outline")) {
            if (!strcmp(active,name) || !fragment_code(active)) return 58;
            OK(dev->CreatePixelShader(fragment_code(active),&world));
        } else if (strcmp(active,name)) return 58;
        const bool copy=!strncmp(name,"post",4) && !grade && !fxaa;
        ComPtr<IDirect3DBaseTexture9> saved;
        if (fxaa) {
            OK(dev->GetTexture(0,&saved));
            ComPtr<IDirect3DTexture9> edges;
            OK(dev->CreateTexture(32,32,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&edges,nullptr));
            D3DLOCKED_RECT data{};
            OK(edges->LockRect(0,&data,nullptr,0));
            for (int y=0;y<32;++y) for (int x=0;x<32;++x) {
                auto row=reinterpret_cast<DWORD*>(static_cast<char*>(data.pBits)+y*data.Pitch);
                bool light=(x>3+y/3 && y>5+x/5 && x<26 && y<27) != (x+y>36);
                row[x]=D3DCOLOR_ARGB(0,x*8,light?224:32,y*8);
                if (x<9) row[x]=D3DCOLOR_ARGB(0,y>9+x/2?245:8,100,y*4);
                if (x>23) row[x]=D3DCOLOR_ARGB(0,y*5,100,y>24-x/3?15:220);
            }
            OK(edges->UnlockRect(0));
            OK(dev->SetTexture(0,edges.Get()));
        }
        const bool writeZ=copy && strchr(name,'Z');
        const bool screen=copy || resolve || !strcmp(name,"screenDistortion");
        bool sprite=strstr(vsName,"Billboard"),depth=strstr(name,"Depth"),uv=strstr(name,"UV");
        const int start=sprite?6:0,clip=start+(depth?4:0),n=clip+4;
        int worst=0,marked=0,bad=0,partial=0;
        unsigned captures=0,worldChanges=0;
        if (!strcmp(name,"postFxaa") &&
            (fread(&captures,4,1,stdin)!=1 || captures>16 || (captures && !native))) return 55;
        for (int pass=0;pass<4+int(captures);++pass) {
            int startMarked=marked,startBad=bad;
            unsigned before=worldChanges;
            const bool replay=pass>=4;
            if (replay) {
                ComPtr<IDirect3DTexture9> frame;
                OK(dev->CreateTexture(width,height,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&frame,nullptr));
                D3DLOCKED_RECT data{};
                OK(frame->LockRect(0,&data,nullptr,0));
                for (int row=0;row<height;++row)
                    if (fread(static_cast<char*>(data.pBits)+row*data.Pitch,4,width,stdin)!=size_t(width)) return 56;
                OK(frame->UnlockRect(0));
                OK(dev->SetTexture(0,frame.Get()));
            }
            float vc[24][4]{},pc[37][4]{};
            if (sprite) {
                vc[0][2]=5; vc[3][2]=1; vc[4][0]=float(pass&1); vc[5][1]=1;
                vc[n+3+(uv?4:0)][0]=float(pass>>1);
                vc[n+4+(uv?4:0)][0]=1;
            }
            for (int i=0;i<4;++i) vc[start+i][i]=vc[clip+i][i]=1;
            for (int i=0;i<3;++i) vc[n+i][i]=1;
            if (uv) {
                vc[n+3][0]=vc[n+4][1]=1;
                vc[n+5][1]=.6f; vc[n+6][0]=-.5f;
                vc[n+6][2]=.7f;
            }
            for (int i=0;i<18;++i) for (int j=0;j<4;++j)
                pc[i][j]=.04f*float((i*7+j*3+pass)%14)-.09f;
            if (!uv) {
                int base=depth?(!strcmp(name,"envRedDepth")?7:4):0;
                for (int i=0;i<6;++i) pc[base+i][i%2]=.5f;
            } else pc[depth?8:1][3]=.78f;
            if (depth) {
                int sx=uv?4:!strcmp(name,"envRedDepth")?5:10;
                pc[sx][0]=pc[sx+1][0]=pc[sx+1][1]=.5f;
                pc[uv?6:sx==5?13:12][2]=1;
                for (int i=0;i<4;++i) pc[2][i]=pc[3][i]=0;
                pc[2][2]=1;pc[2][3]=pass*.8f;pc[3][3]=1;
            }
            if (!strncmp(vsName,"toon",4)) {
                for (auto& row:vc) for (float& x:row) x=0;
                for (auto& row:pc) for (float& x:row) x=0;
                for (int i=0;i<4;++i) vc[i][i]=1;
                for (int i=0;i<3;++i) vc[4+i][i]=vc[10+i][i]=1;
                vc[4][3]=.08f;
                vc[7][3]=.14f*pass;vc[8][3]=-.31f;vc[9][3]=2;
                vc[7][0]=pass*.23f;vc[8][1]=-.12f*pass;
                bool warp=!strcmp(name,"distort");
                int proj=warp?8:0,edge=warp?0:4;
                pc[proj][0]=.56f;pc[proj+1][1]=.61f;pc[proj+3][3]=1;
                pc[edge][0]=.21f+pass*.12f;pc[edge+1][0]=4;
                pc[edge+2][0]=float(pass&1);
                pc[6][1]=.48f;pc[6][2]=.89f;
                pc[7][0]=.86f;pc[7][1]=.32f;pc[8][0]=.91f;
                if (warp) pc[6][0]=.42f;
                if (!strcmp(name,"sketch")) {pc[0][0]=1.4f;pc[1][0]=.26f*pass;}
                if (!strcmp(name,"outline")) pc[8][0]=.3f*pass;
            }
            if (hose) {
                if (sprite) {
                    vc[10][0]=float(pass>>1);vc[11][0]=1;
                    vc[0][0]=.23f*pass;vc[0][1]=-.2f;
                }
                vc[start][3]=.04f*(pass-1);
                vc[start+1][3]=.02f*(pass-2);
                for (auto& row:pc) for (float& x:row) x=0;
                for (int i=0;i<3;++i) pc[i][i]=1;
                pc[3][0]=.15f+pass*.25f;
                pc[4][0]=.1f;pc[5][0]=4;
            }
            if (pool) {
                int osc=refract?8:4,base=special?17:10;
                for (auto& row:vc) for (auto& x:row) x=0;
                for (auto& row:pc) for (auto& x:row) x=0;
                for (int i=0;i<4;++i) vc[i][i]=vc[i+4][i]=1;
                vc[osc][0]=pass*.71f;vc[osc+1][0]=pass*.31f;
                vc[osc+2][0]=.24f;vc[osc+3][0]=4;vc[osc+3][1]=3;
                vc[osc+4][0]=.57f;vc[osc+5][2]=2;
                for (int i=0;i<6;++i) {
                    pc[i][0]=.024f*(i+pass);pc[i][1]=.03f*(i-pass);
                    int slot=base+i+(i>=2?2:0);
                    pc[slot][0]=.7f+i*.11f;pc[slot][1]=.92f-i*.09f;
                }
                pc[6][0]=pass*.93f;
                for (int i=0;i<3;++i) pc[base-3+i][i]=1;
                pc[base+2][0]=.08f;pc[base+3][0]=.13f;
                pc[base+8][0]=.78f;pc[base+9][0]=1.48f;
                pc[base+10][0]=.74f;pc[base+11][0]=1.7f;
                for (int i=special?35:22;i<(special?37:26);++i)
                    for (int j=0;j<4;++j) pc[i][j]=.94f-.11f*j;
                if (special) {
                    pc[7][0]=pass==3?1.6f:.55f;
                    pc[29][2]=1;pc[30][0]=.74f;
                    pc[refract?31:11][0]=.16f;
                    pc[refract?32:31][0]=.8f;
                    pc[refract?8:12][0]=.5f;
                    pc[refract?9:13][0]=pc[refract?9:13][1]=.5f;
                    pc[refract?33:32][0]=.6f;pc[refract?34:33][0]=.2f;
                    pc[refract?35:34][0]=.81f;
                    if (refract) {
                        pc[12][2]=1;pc[12][3]=.45f*(pass-1);
                        pc[13][3]=1;
                    }
                }
            }
            if (!strncmp(name,"skyFog",6)) {
                bool perPixel=!strcmp(name,"skyFogPixel");
                for (int i=0;i<6;++i) {
                    auto row=perPixel?pc[i]:vc[i+4];
                    row[0]=row[1]=0;
                    row[i%2]=1.f+.05f*i;
                    row[2]=.08f*(pass-i);
                }
                if (perPixel) {
                    pc[6][2]=1.3f;pc[6][3]=.85f;pc[7][3]=.8f;
                } else {
                    pc[2][0]=1.3f;pc[3][0]=.85f;pc[0][3]=.8f;pc[4][0]=.12f*pass;
                }
            }
            if (field) {
                for (int i=0;i<4;++i) vc[start+4+i][i]=vc[start+8+i][i]=1;
                vc[start+4][3]=.04f*(pass-1);
                vc[start+9][0]=.18f;
                vc[start+9][3]=-.07f;
                if (sprite) {
                    if (strstr(vsName,"Thin")) {
                        vc[10][0]=float(pass>>1);
                        vc[11][0]=1;
                    }
                    vc[18][0]=float(pass>>1);
                    vc[19][0]=1;
                }
                pc[0][0]=.86f;
                pc[1][0]=.25f*height;
            }
            if (resolve) {
                pc[0][0]=1.f/width;
                pc[1][0]=1.f/height;
            }
            if (screen) {
                vc[0][0]=-1.f/width;vc[0][1]=1.f/height;
                vc[2][0]=(pass+1.f)/width;vc[2][1]=(4.f-pass)/height;
            }
            if (fxaa) {
                float dx=(pass&1?1.5f:1.f)/32,dy=(pass&2?2.f:1.f)/32;
                if (replay) {
                    dx=1.f/width;dy=1.f/height;
                    vc[0][3]=-dx;vc[1][3]=dy;
                }
                vc[4][0]=dx*.5f;vc[4][1]=dy*.5f;
                pc[0][1]=pc[5][1]=pc[6][3]=dy;
                pc[1][0]=pc[4][0]=pc[6][2]=dx;
                pc[1][1]=pc[3][1]=0;
                pc[2][1]=pc[4][1]=-dy;
                pc[3][0]=pc[5][0]=-dx;
            }
            if (grade) {
                pc[0][0]=.75f+.17f*pass;
                pc[1][0]=.33f*pass;
                pc[2][0]=.05f*(pass-2);
                pc[3][0]=.78f+.25f*pass;
                pc[4][0]=.5f+.3f*pass;
            }
            if (!strcmp(name,"postMinZ")) {
                for (int j=0;j<4;++j) {
                    vc[j+1][0]=(j&2?1.f:-1.f)*(pass+1)/128;
                    vc[j+1][1]=(j&1?1.f:-1.f)*(pass+1)/128;
                }
            }
            if (!strncmp(name,"bloom",5)) {
                const bool blur=!strcmp(name,"bloomBlur");
                memset(vc,0,sizeof(vc));
                const int matrix=blur?6:0;
                for (int j=0;j<4;++j) vc[matrix+j][j]=1;
                vc[matrix][3]=-1.f/width;
                vc[matrix+1][3]=1.f/height;
                if (blur) {
                    constexpr float offsets[]={3,1,2,4,5,6};
                    for (int j=0;j<6;++j) vc[j][pass&1]=offsets[j]*(pass<2?1.f:1.75f)/32;
                }
                pc[0][0]=.1f+.19f*pass;
                pc[1][0]=.81f-.2f*pass;
                pc[2][0]=.13f+.15f*pass;
            }
            OK(dev->SetVertexShaderConstantF(0,vc[0],24));
            OK(dev->SetPixelShaderConstantF(0,pc[0],37));
            float v[4][8][4]{};
            for (int i=0;i<4;++i) {
                float x=(i&1)?1.f:-1.f,y=(i&2)?1.f:-1.f;
                auto& a=v[i];
                a[0][0]=sprite?0:x*.74f;a[0][1]=sprite?0:y*.68f;
                if (grade || fxaa || !strncmp(name,"bloom",5)) {a[0][0]=x;a[0][1]=y;}
                if (screen) {a[0][0]=(x+1)*.5f;a[0][1]=(y+1)*.5f;}
                a[0][2]=.45f;a[0][3]=1;
                a[1][0]=.5f+.45f*x;a[1][1]=.5f+.45f*y;
                if (replay) {a[1][0]=(1+x)*.5f;a[1][1]=(1-y)*.5f;}
                DWORD tint=D3DCOLOR_ARGB(UINT(255*(.62f+x*.24f+y*.1f)),64,96,128);
                memcpy(a[2],&tint,sizeof(tint));
                a[3][0]=sprite?.34f:x*.71f;a[3][1]=y*.5f;a[3][2]=1;
                a[4][0]=.96f;a[4][1]=.28f;a[4][2]=.83f;
                a[5][0]=x;a[5][1]=y;a[5][2]=.06f;a[5][3]=-.09f;
                if (hose) {
                    a[1][0]+=.31f*pass;
                    DWORD ink=(pass&1)?D3DCOLOR_ARGB(204,32,119,21):D3DCOLOR_ARGB(240,122,64,22);
                    memcpy(a[2],&ink,sizeof(ink));
                }
                a[7][0]=1;a[7][1]=.17f;a[7][2]=-.14f*x;a[7][3]=(pass&1)?1.f:-1.f;
                a[6][0]=.13f;a[6][1]=1;a[6][3]=.78f;
            }
            OK(dev->SetVertexDeclaration(hose?hoseDecl[sprite].Get():pool?poolDecl.Get():decl.Get()));
            if (hose) {
                constexpr UINT field[]={0,3,1,2,4};
                for (UINT i=0;i<(sprite?5u:4u);++i) {
                    void* mapped=nullptr;
                    OK(hoseBuffers[i]->Lock(0,0,&mapped,0));
                    for (int j=0;j<4;++j)
                        memcpy(static_cast<unsigned char*>(mapped)+j*hoseStride[i],v[j][field[i]],hoseStride[i]);
                    OK(hoseBuffers[i]->Unlock());
                    OK(dev->SetStreamSource(i,hoseBuffers[i].Get(),0,hoseStride[i]));
                }
                OK(dev->SetIndices(index.Get()));
            }
            if (pool) {
                for (UINT i=0;i<3;++i) {
                    void* mapped=nullptr;
                    OK(streams[i]->Lock(0,0,&mapped,0));
                    for (int j=0;j<4;++j) {
                        auto row=static_cast<unsigned char*>(mapped)+j*stride[i];
                        if (i==1) {
                            memcpy(row,v[j][3],12);
                            memcpy(row+12,v[j][7],16);
                            memcpy(row+28,v[j][1],8);
                        } else memcpy(row,v[j][i],stride[i]);
                    }
                    OK(streams[i]->Unlock());
                    OK(dev->SetStreamSource(i,streams[i].Get(),0,stride[i]));
                }
                OK(dev->SetIndices(index.Get()));
            }
            for (int depthProbe=0;depthProbe<=(writeZ?1:0);++depthProbe)
            for (int variant=0;variant<(world?3:2);++variant) {
                if (writeZ) {
                    OK(dev->SetDepthStencilSurface(d24.Get()));
                    OK(dev->SetRenderState(D3DRS_ZENABLE,TRUE));
                    OK(dev->SetRenderState(D3DRS_ZWRITEENABLE,TRUE));
                    OK(dev->SetRenderState(D3DRS_ZFUNC,D3DCMP_ALWAYS));
                    OK(dev->SetVertexShaderConstantF(0,vc[0],24));
                }
                OK(dev->SetVertexShader(vert[variant?1:0].Get()));
                OK(dev->SetPixelShader(variant==2?world.Get():frag[variant].Get()));
                OK(dev->Clear(0,nullptr,D3DCLEAR_TARGET|(writeZ?D3DCLEAR_ZBUFFER:0),0,1,0));
                OK(dev->BeginScene());
                if (pool || hose) {
                    OK(dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,4,0,2));
                } else {
                    OK(dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,v,sizeof(v[0])));
                }
                if (depthProbe) {
                    const float plane[]={-1.f/width,1.f/height,.12f+.14f*pass,1};
                    OK(dev->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESS));
                    OK(dev->SetVertexShader(probeVS.Get()));
                    OK(dev->SetVertexShaderConstantF(0,plane,1));
                    OK(dev->SetPixelShader(probePS.Get()));
                    OK(dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,v,sizeof(v[0])));
                }
                OK(dev->EndScene());
                if (writeZ) {
                    OK(dev->SetRenderState(D3DRS_ZENABLE,FALSE));
                    OK(dev->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESSEQUAL));
                    OK(dev->SetDepthStencilSurface(nullptr));
                }
                unsigned visible=0;
                OK(dev->GetRenderTargetData(target.Get(),read.Get()));
                D3DLOCKED_RECT pixels{};
                OK(read->LockRect(&pixels,nullptr,D3DLOCK_READONLY));
                wchar_t folder[MAX_PATH]{};
                if (replay && variant && GetEnvironmentVariableW(L"EM2DX_FXAA_OUTPUT",folder,MAX_PATH)) {
                    wchar_t file[MAX_PATH]{};
                    if (swprintf_s(file,L"%ls/%d-%ls.bgra",folder,pass-4,variant==2?L"world":L"classic")<0) return 61;
                    FILE* out=nullptr;
                    if (_wfopen_s(&out,file,L"wbx")) return 61;
                    bool complete=true;
                    for (int y=0;y<height;++y) {
                        const char* row=static_cast<const char*>(pixels.pBits)+y*pixels.Pitch;
                        if (fwrite(row,4,width,out)!=size_t(width)) complete=false;
                    }
                    if (fclose(out) || !complete) return 61;
                }
                for (int y=0;y<height;++y) {
                    auto row=reinterpret_cast<DWORD*>(static_cast<char*>(pixels.pBits)+y*pixels.Pitch);
                    for (int x=0;x<width;++x) {
                        if (depthProbe && row[x]==0xffff00ffu) ++visible;
                        auto& ref=reference[y*width+x];
                        if (!variant) {
                            ref=row[x];
                            const auto alpha=ref>>24;
                            marked+=alpha!=0;
                            partial+=alpha>0 && alpha<255;
                            continue;
                        }
                        if (variant==2 && !fxaa) {
                            // Paper fills the interior under the native silhouette.
                            // It must follow the authored fade, even at zero.
                            if (!strcmp(name,"sketch") || !strcmp(name,"outline")) {
                                bool sketch=!strcmp(name,"sketch");
                                int a=row[x]>>24, limit=int(255*pc[sketch?1:8][0]+.5f);
                                if (a>limit+1 || (!pass && a)) return 59;
                                if (sketch && a+1<int(ref>>24)) return 59;
                            } else if (!strcmp(name,"paintTubeTransition") || pool) {
                                if (abs(int(ref>>24)-int(row[x]>>24))>1) return 59;
                            } else if (!strcmp(name,"paintEdge") && !(ref>>24) && (row[x]>>24)>1) return 59;
                            worldChanges+=ref!=row[x];
                            continue;
                        }
                        if (variant==2) {
                            if ((ref>>24)!=(row[x]>>24)) return 59;
                            if (ref!=row[x]) {
                                if (ref>>24) return 60;
                                if (replay && (!x || !y || x==width-1 || y==height-1)) return 62;
                                ++worldChanges;
                            }
                            continue;
                        }
                        for (int bit=0;bit<32;bit+=8) {
                            int diff=abs(int((ref>>bit)&255)-int((row[x]>>bit)&255));
                            worst=(std::max)(worst,diff);
                            bad+=diff>1;
                        }
                    }
                }
                OK(read->UnlockRect());
                if (depthProbe && (!visible || visible>=unsigned(width*height))) return 53;
            }
            // Filtered pixels carry green in alpha, flat regions retain zero.
            if (replay) {
                printf("FXAA frame %d marked=%d over1=%d worldChanges=%u\n",pass-4,marked-startMarked,bad-startBad,worldChanges-before);
                if (marked==startMarked || marked-startMarked>=width*height) return 57;
            }
            if (fxaa && pass==3 && !strcmp(name,"postFxaa") &&
                (!partial || !worldChanges || marked>=4*width*height)) return 54;
        }
        printf("pair %s %s marked=%d max=%d over1=%d partial=%d worldChanges=%u\n",name,vsName,marked,worst,bad,partial,worldChanges);
        if ((pool || !strcmp(name,"sketch") || !strcmp(name,"outline")) && !worldChanges) return 68;
        if (fxaa) {
            OK(dev->SetTexture(0,saved.Get()));
        }
        if (marked<2000 || bad) return 23;
        if ((hose || !strncmp(name,"skyFog",6)) && partial<1000) return 24;
    }
    if (bench) {int rc=benchmark_vertex_cache(dev,shaders);if (rc) return rc;}
    return brush.run(dev,target.Get(),read.Get(),width,height);
}
