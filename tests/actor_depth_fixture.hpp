#pragma once
#include "../src/fixes/static_paint_stream.hpp"
#include "../src/fixes/actor_depth_stream.hpp"
// Exercise the archive's character prepass. Keep RGB clear for the D24
// acceptance marker, using the original pixel shader's alpha for coverage.
struct ActorDepthFixture {
    ComPtr<IDirect3DVertexShader9> vs,rigid;
    ComPtr<IDirect3DVertexDeclaration9> position;
    ComPtr<IDirect3DPixelShader9> ps,rigidPS;
    em2dx::scene::curves::DepthStream stream;
    bool cutout=false,paint=false;
    ComPtr<IDirect3DVertexShader9> jtVS;
    ComPtr<IDirect3DPixelShader9> jtPS;
    IDirect3DPixelShader9* marker=nullptr;
    int enablePaintChain(IDirect3DDevice9* dev,bool embedded) {
        using namespace em2dx::scene;
        constexpr uint64_t pixel=0x52ecb887281b1529ull;
        unsigned slot=paired_slot(pixel,0x73a671e29e3c5b3eull);
        if (!slot || !paint) return 41;
        if (!embedded) return jtVS && jtPS?0:43;
        slot=paired_slot(0xd4e934f3f219753bull,0x60305c0ff383b1d4ull);
        if (!slot) return 44;
        rigid.Reset(); rigidPS.Reset();
        OK(dev->CreateVertexShader(fragment_code(stagePairs[slot-1].entry),&rigid));
        OK(dev->CreatePixelShader(fragment_code(fragment_entry(0xd4e934f3f219753bull)),&rigidPS));
        slot=paired_slot(pixel,0x73a671e29e3c5b3eull);
        OK(dev->CreateVertexShader(fragment_code(stagePairs[slot-1].entry),&jtVS));
        OK(dev->CreatePixelShader(fragment_code(fragment_entry(pixel)),&jtPS));
        return 0;
    }
    ComPtr<IDirect3DTexture9> pattern;
    int init(IDirect3DDevice9* dev,bool scenery=false,bool mask=false,bool projected=false,bool archivedJT=false) {
        _setmode(_fileno(stdin),_O_BINARY);
        using namespace em2dx::scene;
        auto read=[](std::vector<DWORD>& code,uint64_t expected) {
            DWORD bytes=0;
            if (fread(&bytes,4,1,stdin)!=1 || bytes%4 || bytes>16384 || bytes<8) return false;
            code.resize(bytes/4);
            return fread(code.data(),1,bytes,stdin)==bytes && code.back()==0xffff &&
                instruction_id({reinterpret_cast<const char*>(code.data()),bytes})==expected;
        };
        std::vector<DWORD> vert,frag;
        if (projected) {
            if (!read(vert,0x60305c0ff383b1d4ull) || !read(frag,0xd4e934f3f219753bull)) return 31;
            OK(dev->CreateVertexShader(vert.data(),&rigid));
            OK(dev->CreatePixelShader(frag.data(),&rigidPS));
            const D3DVERTEXELEMENT9 layout[]={
                {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},
                {0,24,D3DDECLTYPE_FLOAT2,0,D3DDECLUSAGE_TEXCOORD,0},D3DDECL_END()};
            OK(dev->CreateVertexDeclaration(layout,&position));
            OK(dev->CreateTexture(128,128,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&pattern,nullptr));
            D3DLOCKED_RECT lock{};
            OK(pattern->LockRect(0,&lock,nullptr,0));
            for (int y=0;y<128;++y) {
                auto* row=reinterpret_cast<DWORD*>(static_cast<char*>(lock.pBits)+y*lock.Pitch);
                for (int x=0;x<128;++x) row[x]=D3DCOLOR_ARGB((2*x+y/3)%256,0,0,0);
            }
            OK(pattern->UnlockRect(0));
            if (archivedJT) {
                if (!read(vert,0x73a671e29e3c5b3eull) || !read(frag,0x52ecb887281b1529ull)) return 31;
                OK(dev->CreateVertexShader(vert.data(),&jtVS));
                OK(dev->CreatePixelShader(frag.data(),&jtPS));
            }
            paint=true;
            return 0;
        }
        if (mask) {
            if (!read(vert,0xa42c151abe76650aull) || !read(frag,0x24a5b5cadc67347full)) return 31;
            OK(dev->CreateVertexShader(vert.data(),&rigid));
            OK(dev->CreatePixelShader(frag.data(),&rigidPS));
            const D3DVERTEXELEMENT9 layout[]={
                {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},
                {0,24,D3DDECLTYPE_FLOAT2,0,D3DDECLUSAGE_TEXCOORD,0},
                {0,32,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_COLOR,0},D3DDECL_END()};
            OK(dev->CreateVertexDeclaration(layout,&position));
            cutout=true;
            return 0;
        }
        if (!read(vert,0x5b295425ae623eb8ull) || !read(frag,0x22244c27919ae8e6ull)) return 31;
        OK(dev->CreateVertexShader(vert.data(),&vs));
        OK(dev->CreatePixelShader(frag.data(),&ps));
        if (scenery) {
            if (!read(vert,0xc37f5e957ee0fea6ull) || !read(frag,0x22244c27919ae8e6ull)) return 31;
            OK(dev->CreateVertexShader(vert.data(),&rigid));
            OK(dev->CreatePixelShader(frag.data(),&rigidPS));
            const D3DVERTEXELEMENT9 layout[]={
                {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},D3DDECL_END()};
            OK(dev->CreateVertexDeclaration(layout,&position));
        }
        return 0;
    }
    int drawRigid(IDirect3DDevice9* dev,const em2dx::render_ipc::SceneDrawCmd& cmd,
                  const uint8_t* data,UINT count,UINT stride,const std::vector<UINT>& indices) {
        // The archive writes depth to RGB and visibility to alpha. Keep only
        // the marker so the overlay test can independently count depth rejects.
        OK(dev->SetVertexDeclaration(position.Get()));
        OK(dev->SetVertexShader(rigid.Get()));
        OK(dev->SetPixelShader(rigidPS.Get()));
        float rows[16];
        for (int i=0;i<4;++i) for (int j=0;j<4;++j) rows[i*4+j]=cmd.object_clip[j*4+i];
        OK(dev->SetVertexShaderConstantF(0,rows,4));
        if (paint) {
            if (!((stride==72 && cmd.surface.shader_flags==0x1104) ||
                  (stride==56 && cmd.surface.shader_flags==0x1004 && cmd.surface.harmonics[7][2]==5))) return 39;
            for (int i=0;i<3;++i) for (int j=0;j<4;++j) rows[i*4+j]=cmd.world[j*4+i];
            OK(dev->SetVertexShaderConstantF(4,rows,3));
            OK(dev->SetPixelShaderConstantF(0,cmd.ear_rows[0],6));
            OK(dev->SetPixelShaderConstantF(6,cmd.surface.harmonics[8],1));
            OK(dev->SetTexture(0,pattern.Get()));
            const auto filter=cmd.surface.depth_source&256?D3DTEXF_POINT:D3DTEXF_LINEAR;
            OK(dev->SetSamplerState(0,D3DSAMP_MINFILTER,filter));
            OK(dev->SetSamplerState(0,D3DSAMP_MAGFILTER,filter));
            OK(dev->SetSamplerState(0,D3DSAMP_MIPFILTER,D3DTEXF_NONE));
            const auto state=cmd.surface.depth_source;
            OK(dev->SetSamplerState(0,D3DSAMP_ADDRESSU,state&7));
            DWORD border=0;
            memcpy(&border,&cmd.ear_rows[5][3],4);
            OK(dev->SetSamplerState(0,D3DSAMP_BORDERCOLOR,border));
            OK(dev->SetSamplerState(0,D3DSAMP_ADDRESSV,D3DTADDRESS_WRAP));
            OK(dev->SetRenderState(D3DRS_ALPHATESTENABLE,TRUE));
            OK(dev->SetRenderState(D3DRS_ALPHAFUNC,D3DCMP_GREATER));
            OK(dev->SetRenderState(D3DRS_ALPHAREF,127));
        }
        if (jtVS) {
            if (!marker) return 42;
            em2dx::scene::curves::StaticPaintStream mesh;
            OK(mesh.upload(dev,{data,size_t(count)*stride},stride,indices));
            auto draw=[&](){
                return mesh.draw(dev,[&](UINT n,UINT prim) {
                    return dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,n,0,prim);
                });
            };
            // The marker can only survive where JT wrote depth and the
            // independent sketch shader replaced stencil on the same pixel.
            OK(dev->Clear(0,nullptr,D3DCLEAR_STENCIL,0,1,0));
            OK(dev->SetRenderState(D3DRS_COLORWRITEENABLE,0));
            OK(dev->SetVertexShader(jtVS.Get()));
            OK(dev->SetPixelShader(jtPS.Get()));
            OK(draw());
            OK(dev->SetRenderState(D3DRS_ZWRITEENABLE,FALSE));
            OK(dev->SetRenderState(D3DRS_ZFUNC,D3DCMP_EQUAL));
            OK(dev->SetRenderState(D3DRS_STENCILENABLE,TRUE));
            OK(dev->SetRenderState(D3DRS_STENCILFUNC,D3DCMP_ALWAYS));
            OK(dev->SetRenderState(D3DRS_STENCILREF,255));
            OK(dev->SetRenderState(D3DRS_STENCILPASS,D3DSTENCILOP_REPLACE));
            OK(dev->SetVertexShader(rigid.Get()));
            OK(dev->SetPixelShader(rigidPS.Get()));
            OK(draw());
            OK(dev->SetRenderState(D3DRS_COLORWRITEENABLE,D3DCOLORWRITEENABLE_ALPHA));
            OK(dev->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE));
            OK(dev->SetRenderState(D3DRS_STENCILREF,0));
            OK(dev->SetRenderState(D3DRS_STENCILFUNC,D3DCMP_NOTEQUAL));
            OK(dev->SetRenderState(D3DRS_STENCILPASS,D3DSTENCILOP_KEEP));
            OK(dev->SetPixelShader(marker));
            OK(draw());
            OK(dev->SetRenderState(D3DRS_ZWRITEENABLE,TRUE));
            OK(dev->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESSEQUAL));
            OK(dev->SetRenderState(D3DRS_STENCILENABLE,FALSE));
            OK(dev->SetRenderState(D3DRS_COLORWRITEENABLE,15));
            return 0;
        }
        OK(dev->SetRenderState(D3DRS_COLORWRITEENABLE,D3DCOLORWRITEENABLE_ALPHA));
        OK(dev->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST,0,count,UINT(indices.size()/3),
             indices.data(),D3DFMT_INDEX32,data,stride));
        OK(dev->SetRenderState(D3DRS_COLORWRITEENABLE,15));
        return 0;
    }
    int draw(IDirect3DDevice9* dev,const em2dx::render_ipc::SceneDrawCmd& cmd,
             const uint8_t* data,UINT count,const std::vector<UINT>& indices) {
        if (count>65536 || indices.size()>393216) return 32;
        OK(dev->SetVertexShader(vs.Get()));
        OK(dev->SetPixelShader(ps.Get()));
        OK(dev->SetVertexShaderConstantF(0,cmd.ear_rows[0],6));
        float rows[16];
        for (int i=0;i<4;++i) for (int j=0;j<4;++j) rows[i*4+j]=cmd.object_clip[j*4+i];
        OK(dev->SetVertexShaderConstantF(6,rows,4));
        OK(dev->SetRenderState(D3DRS_COLORWRITEENABLE,D3DCOLORWRITEENABLE_ALPHA));
        auto result=stream.draw(dev,{data,count*56},indices,[dev](UINT n,UINT triangles) {
            return dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,n,0,triangles);
        });
        OK(dev->SetRenderState(D3DRS_COLORWRITEENABLE,15));
        OK(result.status);
        if (!result.submitted || !result.restored) return 35;
        return 0;
    }
};

static int depth_stream_controls(IDirect3DDevice9* dev) {
    using namespace em2dx::scene::curves;
    DepthStream stream;
    ComPtr<IDirect3DVertexBuffer9> old[2];
    ComPtr<IDirect3DIndexBuffer9> ib;
    OK(dev->CreateIndexBuffer(64,D3DUSAGE_WRITEONLY,D3DFMT_INDEX16,D3DPOOL_DEFAULT,&ib,nullptr));
    OK(dev->SetIndices(ib.Get()));
    for (UINT i=0;i<2;++i) {
        OK(dev->CreateVertexBuffer(512,D3DUSAGE_WRITEONLY,0,D3DPOOL_DEFAULT,&old[i],nullptr));
        OK(dev->SetStreamSource(i,old[i].Get(),16+i*8,24+i*4));
    }
    const D3DVERTEXELEMENT9 layout[]={
        {0,4,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},D3DDECL_END()};
    ComPtr<IDirect3DVertexDeclaration9> original;
    OK(dev->CreateVertexDeclaration(layout,&original));
    OK(dev->SetVertexDeclaration(original.Get()));
    auto intact=[&] {
        ComPtr<IDirect3DVertexDeclaration9> decl;
        if (FAILED(dev->GetVertexDeclaration(&decl)) || decl.Get()!=original.Get()) return false;
        ComPtr<IDirect3DIndexBuffer9> got;
        if (FAILED(dev->GetIndices(&got)) || got.Get()!=ib.Get()) return false;
        for (UINT i=0;i<2;++i) {
            ComPtr<IDirect3DVertexBuffer9> v;
            UINT offset=0,stride=0;
            if (FAILED(dev->GetStreamSource(i,&v,&offset,&stride)) ||
                v.Get()!=old[i].Get() || offset!=16+i*8 || stride!=24+i*4) return false;
        }
        return true;
    };
    uint8_t packed[56*3]{};
    UINT tri[]={0,1,2};
    unsigned calls=0;
    auto submit=[&](UINT n,UINT faces)->HRESULT {
        ++calls;
        ComPtr<IDirect3DVertexDeclaration9> decl;
        if (FAILED(dev->GetVertexDeclaration(&decl)) || !decl || decl.Get()==original.Get()) return E_UNEXPECTED;
        if (intact() || n!=3 || faces!=1) return E_UNEXPECTED;
        return calls==1?D3DERR_INVALIDCALL:S_OK;
    };
    auto failed=stream.draw(dev,packed,tri,submit);
    if (!failed.submitted || failed.status!=D3DERR_INVALIDCALL || !failed.restored || !intact()) return 41;
    tri[2]=3;
    auto bad=stream.draw(dev,packed,tri,submit);
    if (bad.submitted || bad.status!=E_INVALIDARG || !intact()) return 42;
    tri[2]=2;
    memset(packed+36,0xff,4);
    bad=stream.draw(dev,packed,tri,submit);
    if (bad.submitted || bad.status!=E_INVALIDARG || !intact()) return 43;
    memset(packed+36,0,4);
    for (int i=0;i<2;++i) {
        auto ok=stream.draw(dev,packed,tri,submit);
        if (!ok.submitted || FAILED(ok.status) || !ok.restored || !intact()) return 44;
        stream.reset();
    }
    if (calls!=3) return 45;
    em2dx::scene::curves::StaticPaintStream paintStream;
    uint8_t full[72*3]{};
    for (UINT stride:{56u,72u}) {
        calls=0;
        OK(paintStream.upload(dev,{full,3*stride},stride,tri));
        if (paintStream.draw(dev,submit)!=D3DERR_INVALIDCALL || !intact()) return 46;
        for (int i=0;i<3;++i) {
            if (FAILED(paintStream.draw(dev,submit)) || !intact()) return 47;
        }
        tri[2]=3;
        if (paintStream.upload(dev,{full,3*stride},stride,tri)!=E_INVALIDARG ||
            paintStream.draw(dev,submit)!=E_INVALIDARG || calls!=4 || !intact()) return 48;
        tri[2]=2;
    }
    return 0;
}
