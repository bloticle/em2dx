#pragma once
#include "../src/fixes/actor_curve_probe.hpp"

#include "../src/fixes/actor_pair.hpp"
struct PosePass {
    virtual const float* ears() const=0;
    virtual int draw(const em2dx::scene::curves::Mesh& mesh)=0;
    virtual int finish(em2dx::scene::curves::ActorPair& pair,UINT frame,
                       const em2dx::scene::curves::Binding& color,
                       std::span<const em2dx::scene::curves::Vertex> v,
                       std::span<const UINT> ib,const float* clip)=0;
};
static int check_pose_bridge(IDirect3DDevice9* dev,bool synthetic=false,const char* tracePath="NUL",PosePass* pass=nullptr) {
    using namespace em2dx;
    using namespace em2dx::scene::curves;
    struct ScopedTrace {
        ScopedTrace(){skin::traceWrites.store(true);}
        ~ScopedTrace(){skin::traceWrites.store(false);skin::uninstall();}
    } trace;
    _setmode(_fileno(stdin),_O_BINARY);
    auto now=[] {LARGE_INTEGER t{};QueryPerformanceCounter(&t);return t.QuadPart;};
    ComPtr<IDirect3DVertexBuffer9> buffers[3];
    const UINT sizes[]={12,12,16};
    std::vector<Vertex> layout;
    PoseBridge bridge;
    LiveProbe probe;
    FILE* sink=nullptr;
    if (fopen_s(&sink,tracePath,"w")) return 84;
    probe.advance(true,sink);
    const D3DVERTEXELEMENT9 layout9[]={
        {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},
        {1,0,D3DDECLTYPE_UBYTE4N,0,D3DDECLUSAGE_COLOR,0},
        {1,4,D3DDECLTYPE_FLOAT2,0,D3DDECLUSAGE_TEXCOORD,0},
        {2,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_NORMAL,0},
        {3,0,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_TANGENT,0},D3DDECL_END()};
    D3DVERTEXELEMENT9 layoutZ[]={layout9[0],layout9[1],D3DDECL_END()};
    ComPtr<IDirect3DVertexDeclaration9> colorDecl,depthDecl;
    OK(dev->CreateVertexDeclaration(layout9,&colorDecl));
    OK(dev->CreateVertexDeclaration(layoutZ,&depthDecl));
    ComPtr<IDirect3DVertexBuffer9> attrib;
    ComPtr<IDirect3DIndexBuffer9> index;
    auto id=[](IDirect3DResource9* r){return uint32_t(reinterpret_cast<uintptr_t>(r));};
    ActorPair pair;
    Mesh warm;
    UINT frames=0;
    Binding color{};
    UINT nv,ni;
    while (synthetic ? frames<36 : fread(&nv,4,1,stdin)==1) {
        if (synthetic) {nv=4;ni=6;}
        else if (fread(&ni,4,1,stdin)!=1 || !nv || nv>65536 || !ni || ni>393216) return 70;
        float clip[16],gain=1;
        if (pass && fread(&gain,4,1,stdin)!=1) return 88;
        std::vector<Vertex> v(nv);
        std::vector<UINT> ib(ni);
        if (synthetic) {
            std::fill_n(clip,16,0.f);
            clip[0]=clip[5]=clip[10]=clip[15]=1;clip[8]=.6f;
            ib={0,1,2,1,0,3};
            for (UINT i=0;i<nv;++i) {
                auto& f=v[i].f;
                f[0]=(i==1?.04f:0.f)+.001f*frames;
                f[1]=i==2?.04f:i==3?-.04f:0;
                f[3]=(i==1?.18f:-.18f)+frames*.0001f;
                f[5]=1;f[6]=i*.25f;f[8]=1;f[10]=frames*.002f;f[12]=1;f[13]=2;
            }
        } else if (fread(clip,4,16,stdin)!=16 || fread(v.data(),56,nv,stdin)!=nv ||
            fread(ib.data(),4,ni,stdin)!=ni) return 71;
        if (frames && frames%32==0) {
            if (fopen_s(&sink,"NUL","w")) return 84;
            probe.advance(true,sink);
        }
        if (!frames) {
            OK(dev->CreateVertexBuffer(nv*12,D3DUSAGE_WRITEONLY,0,D3DPOOL_DEFAULT,&attrib,nullptr));
            OK(dev->CreateIndexBuffer(ni*4,D3DUSAGE_WRITEONLY,D3DFMT_INDEX32,D3DPOOL_DEFAULT,&index,nullptr));
            OK(dev->SetIndices(index.Get()));
            OK(dev->SetStreamSource(1,attrib.Get(),0,12));
            color.mesh=1;color.indices=2;color.attributes=3;color.vertices=nv;color.count=ni;
            Attribute* attrs[]={&color.positions,&color.normals,&color.tangents};
            for (int k=0;k<3;++k) {
                OK(dev->CreateVertexBuffer(sizes[k]*nv,D3DUSAGE_DYNAMIC|D3DUSAGE_WRITEONLY,0,
                    D3DPOOL_DEFAULT,&buffers[k],nullptr));
                *attrs[k]={skin::track(buffers[k].Get(),sizes[k]*nv),0,sizes[k]};
                if (!attrs[k]->pose) return 72;
            }
        }
        if (color.vertices!=nv || color.count!=ni) return 73;
        Binding depth=color;
        depth.normals={};depth.tangents={};
        auto upload=[&](int k) -> int {
            void* dst=nullptr;
            OK(buffers[k]->Lock(0,0,&dst,D3DLOCK_DISCARD));
            for (UINT i=0;i<nv;++i) {
                auto* out=static_cast<uint8_t*>(dst)+i*sizes[k];
                const auto& f=v[i].f;
                if (k==2) {
                    const float tangent[]={f[8],f[10],f[11],f[12]};
                    memcpy(out,tangent,16);
                } else memcpy(out,f+k*3,12);
            }
            OK(buffers[k]->Unlock());
            return 0;
        };
        const auto start=now();
        if (upload(0) || upload(2)) return 74;
        if (bridge.predict(depth,start,now())) return 75; // stale normals
        const bool stale=synthetic && frames==2,late=synthetic && frames==3;
        if (!stale && upload(1)) return 76;
        Binding different=depth;
        ++different.indices;
        if (bridge.predict(different,start,now())) return 77;
        OK(dev->SetStreamSource(0,buffers[0].Get(),0,12));
        OK(dev->SetStreamSource(2,nullptr,0,0));
        OK(dev->SetStreamSource(3,nullptr,0,0));
        OK(dev->SetVertexDeclaration(depthDecl.Get()));
        float rows[40]{};
        if (pass) memcpy(rows,pass->ears(),24*sizeof(float));
        else rows[5]=float(frames);
        for (int i=0;i<16;++i) rows[24+i]=clip[(i%4)*4+i/4];
        OK(dev->SetVertexShaderConstantF(0,rows,10));
        probe.observe(dev,id,1,nv,ni);
        const Mesh* early=pair.prepare(frames+1,depth,start,now(),clip,rows,2560,1440,gain);
        if (bool(early)!=(frames>0 && !stale)) return 89;
        if (pass && early) {
            if (int rc=pass->draw(*early)) return rc;
        }
        if ((stale && upload(1)) || (late && upload(2))) return 86;
        OK(dev->SetStreamSource(2,buffers[1].Get(),0,12));
        OK(dev->SetStreamSource(3,buffers[2].Get(),0,16));
        OK(dev->SetVertexDeclaration(colorDecl.Get()));
        render_ipc::MeshAssetEntry packed{};
        packed.ready=2;packed.vb_stride=56;packed.vb_bytes=nv*56;
        packed.ib_bytes=ni*4;packed.ib_is_32bit=1;
        if (synthetic && frames==7) ++rows[5];
        if (synthetic && frames==8) ++clip[8];
        probe.observe(dev,id,1,nv,ni,&packed,reinterpret_cast<const uint8_t*>(v.data()),clip,rows);
        if (synthetic && frames==8) clip[8]=.6f;
        const unsigned transforms=synthetic && frames>=7 && frames<32 ? (frames==7?1:2):0;
        const unsigned missed=synthetic && frames>=2 && frames<32;
        const unsigned delayed=synthetic && frames>=3 && frames<32;
        if (probe.exactCount()!=frames%32-missed-delayed-transforms || probe.missedCount()!=missed ||
            probe.lateCount()!=delayed) return 85;
        probe.advance(false);
        if (!frames) {
            if (!pair.learn(color,v,ib)) return 90;
        } else if (pass) {
            if (int rc=pass->finish(pair,frames+1,color,v,ib,clip)) return rc;
        } else {
            if (pair.confirm(frames,color,v,ib,clip,rows)) return 91;
            bool invalid=stale || late || (synthetic && frames==7);
            if (synthetic && frames==4) {std::swap(ib[0],ib[1]);invalid=true;}
            if (synthetic && frames==5) {v[0].f[6]+=.01f;invalid=true;}
            if (synthetic && frames==6) {clip[0]+=.01f;invalid=true;}
            if (pair.confirm(frames+1,color,v,ib,clip,rows)==invalid) return 92;
            if (synthetic && frames==4) std::swap(ib[0],ib[1]);
            if (synthetic && frames==5) v[0].f[6]=0;
            if (synthetic && frames==6) clip[0]=1;
            if (pair.confirm(frames+1,color,v,ib,clip,rows)) return 93;
        }
        bool ready=bridge.predict(depth,start,now());
        if (ready!=(frames>0)) return 78;
        if (ready) {
            auto predicted=bridge.assemble(layout);
            if (predicted.size()!=v.size() || memcmp(predicted.data(),v.data(),56*nv)) return 79;
            Mesh ref;
            if (!warm.build(predicted,ib,clip,2560,1440,1) || !ref.build(v,ib,clip,2560,1440,1) ||
                warm.indices!=ref.indices || warm.vertices.size()!=ref.vertices.size() ||
                memcmp(warm.vertices.data(),ref.vertices.data(),56*ref.vertices.size())) return 80;
            if (!bridge.unchanged(color)) return 81;
            if (upload(2) || bridge.unchanged(color) || !bridge.assemble(layout).empty()) return 82;
        }
        if (!frames) layout=v;
        bridge.learn(color);
        ++frames;
    }
    probe.close();
    if (frames<2) return 83;
    if (synthetic) {
        printf("Pose observer: 36 frames, stale normal, late tangent and trace restart passed\n");
        return 0;
    }
    printf("D3D9On12 %u vertices, %u exact pose and mesh predictions, stale and late writes rejected\n",
           color.vertices,frames-1);
    return 0;
}
