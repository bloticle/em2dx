// Standalone C++20 test. Optional arguments are capture stems without .slot/.geo.
#include "render64/crystal_lights.hpp"
#include "render64/asset_arena.hpp"
#include "render64/render_ipc.hpp"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <string>

#ifdef NDEBUG
#error Run the standalone checks with assertions enabled.
#endif
namespace {
using namespace em2dx::render64::bindings;
using namespace em2dx::render_ipc;
using Gem=WorldCrystals::Gem;
constexpr XMFLOAT4 eye{0,0,0,1}, white{1,1,1,.6f};

uint32_t lookup(const WorldCrystals& c,float x,float y,float z,unsigned bank=0) {
    bank%=WorldCrystals::active/32;
    auto axis=[](float v){return unsigned(std::clamp(v*.5f+32.f,0.f,63.f));};
    auto radial=unsigned(std::clamp(.5f*std::sqrt(x*x+y*y+z*z),0.f,63.f));
    return c.bins[0][axis(x)][bank]&c.bins[1][axis(y)][bank]&
           c.bins[2][axis(z)][bank]&c.bins[3][radial][bank];
}
void coverage(const WorldCrystals& c,unsigned count,XMFLOAT4 camera) {
    std::mt19937 gen(4);
    std::uniform_real_distribution<float> offset(-1.f,1.f);
    for (unsigned i=0;i<count;++i) {
        const auto p=c.gems[i].center;
        for (unsigned j=0;j<500;++j) {
            float x=offset(gen),y=offset(gen),z=offset(gen);
            float scale=p.w/std::sqrt((std::max)(1.e-8f,x*x+y*y+z*z));
            if (j%2) scale*=.5f;
            assert(lookup(c,p.x-camera.x+scale*x,p.y-camera.y+scale*y,p.z-camera.z+scale*z,i/32)&(1u<<(i%32)));
        }
    }
}
constexpr unsigned limit=WorldCrystals::active;
void history() {
    CrystalHistory h;
    WorldCrystals c{},first{};
    auto block=[&](float base,double ms,bool live=true) {
        h.begin(eye,ms,live);
        for (unsigned i=0;i<limit;++i) {
            XMFLOAT4 p{base+.005f*i,0,0,4};
            h.add(p,white);
            h.add(p,white);
        }
        return h.finish(c);
    };
    assert(block(10,0)==limit);
    first=c;
    assert(lookup(c,10,0,0)==0xffffffffu && !lookup(c,-10,0,0));
    h.begin(eye,30,true);
    for (unsigned i=0;i<limit;++i) h.add({10.f+(.005f*i),0,0,4},white);
    h.add({9.9f,0,0,4},white);
    assert(h.finish(c)==limit && !std::memcmp(&c,&first,sizeof(c)));
    assert(block(-2,130)==2*limit);
    assert(lookup(c,-2,0,0,4)==0xffffffffu && lookup(c,-2,0,0,7)==0xffffffffu);
    for (auto& g:c.gems) assert(g.energy.x==.5f && g.energy.w==.6f && g.center.w==4);
    coverage(c,2*limit,eye);
    assert(block(-2,230)==limit);
    for (unsigned i=limit;i<2*limit;++i) assert(c.gems[i].center.w==0);
    assert(!lookup(c,10,0,0));
    for (unsigned i=0;i<limit;++i) assert(c.gems[i].energy.x==1 && c.gems[i].center.x<0);
    h.begin(eye,490,true);
    assert(h.finish(c)==limit && c.gems[0].energy.x==1);
    h.begin(eye,590,true);
    assert(h.finish(c)==limit && c.gems[0].energy.x==.5f);
    assert(block(-2,640)==limit && c.gems[0].energy.x>.5f && c.gems[0].energy.x<1);
    h.begin(eye,1110,true);
    assert(h.finish(c)==0);
    assert(block(10,1800)==limit && !std::memcmp(&c,&first,sizeof(c)));
    h.begin({21,0,0,1},1810,true);
    assert(h.finish(c)==0);
    assert(block(10,1811,false)==limit && !std::memcmp(&c,&first,sizeof(c)));
    h.begin(eye,1812,false);
    h.add({NAN,0,0,1},white);
    h.add({1,1,1,0},white);
    h.add({0,0,1,2},{1,1,-1,1});
    h.add({0,0,1,2},{0,0,0,1});
    assert(h.finish(c)==0 && !lookup(c,0,0,0));
    h.begin({},1813,false);
    h.add({200,-200,500,1},white);
    assert(h.finish(c)==1 && lookup(c,0,0,0)==1);
    h.begin(eye,1814,false);
    for (float p:{-145.f,-64.f,-62.f,-1.f,0.f,1.f,62.f,64.f,145.f})
        h.add({p,p,0,1},white);
    assert(h.finish(c)==9);
    coverage(c,9,eye);

    // A single transient glint must expire, while a steady vein on the
    // same distant wall should survive loss of its high-detail mesh.
    for (int frame=0;frame<=12;++frame) {
        h.begin(eye,100.*frame,true);
        if (frame<=4) h.add({21,0,0,5},white);
        if (frame==4) h.add({22,0,0,5},white);
        h.finish(c);
    }
    assert(c.gems[0].center.x==21 && c.gems[0].energy.x==1 && !c.gems[1].center.w);
    h.begin({9,0,0,1},1300,true);
    assert(h.finish(c)==1 && c.gems[0].energy.x==.5f);
    h.begin({9,0,0,1},1400,true);
    assert(h.finish(c)==0);
}

void cadence(unsigned hz) {
    CrystalHistory h;
    WorldCrystals c{};
    for (unsigned frame=0;frame<2*hz;++frame) {
        double time=1000.*frame/hz;
        h.begin(eye,time,true);
        // Three locations, a quick reversal and an interrupted handoff.
        unsigned side=time<350?0:time<440?1:time<485?2:time<560?1:2;
        for (unsigned i=0;i<limit;++i) h.add({float(i)*.05f,0,10.f*side,6},white);
        const unsigned n=h.finish(c);
        assert(n>=limit && n<=2*limit);
        float power=0;
        for (unsigned i=0;i<n;++i) {
            auto& g=c.gems[i];
            assert(g.energy.x>=0 && g.energy.x<=1 && g.energy.w==white.w);
            assert(g.center.z==0 || g.center.z==10 || g.center.z==20);
            if (frame>hz) assert(g.center.z==20);
            power+=g.energy.x;
        }
        if (std::abs(power-float(limit))>=.001f)
            std::fprintf(stderr,"%u Hz: at %.2f ms, count %u, power %.5f\n",hz,time,n,power);
        assert(std::abs(power-float(limit))<.001f);
    }
}

// Reconstruct instance centers from recorded bounds, transforms and camera.
// RGB and radius here are controlled inputs, independent of material tuning.
void fixture(const std::string& stem) {
    std::ifstream slot(stem+".slot",std::ios::binary),geo(stem+".geo",std::ios::binary);
    SceneSnapshotHeader header{};
    assert(slot.seekg(16).read(reinterpret_cast<char*>(&header),sizeof(header)) && header.version==kVersion);
    std::vector<Gem> gems;
    XMFLOAT4 camera{};
    for (unsigned i=0;i<header.draw_count;++i) {
        SceneDrawCmd draw{};
        assert(slot.read(reinterpret_cast<char*>(&draw),sizeof(draw)));
        if (!(draw.surface.shader_flags&4) || draw.surface.harmonics[7][2]!=7.f) continue;
        MeshAssetEntry e{};
        assert(draw.mesh_hash && draw.mesh_hash<=kMaxMeshAssets);
        geo.seekg(offsetof(AssetArena,meshes)+(draw.mesh_hash-1)*sizeof(e));
        assert(geo.read(reinterpret_cast<char*>(&e),sizeof(e)) && e.mesh_id==draw.mesh_hash);
        std::vector<char> bytes(e.vb_bytes);
        geo.seekg(offsetof(AssetArena,data)+e.vb_data_offset);
        assert(geo.read(bytes.data(),e.vb_bytes));
        assert(e.vb_stride>=12 && e.vb_bytes && e.vb_bytes%e.vb_stride==0 && e.pos_offset==0);
        float lo[3]{},hi[3]{};
        for (unsigned j=0;j<e.vb_bytes;j+=e.vb_stride) {
            float xyz[3];
            std::memcpy(xyz,bytes.data()+j,12);
            for (int k=0;k<3;++k) {
                if (!j || lo[k]>xyz[k]) lo[k]=xyz[k];
                if (!j || hi[k]<xyz[k]) hi[k]=xyz[k];
            }
        }
        float p[3]{};
        for (int k=0;k<3;++k) {
            p[k]=draw.world[12+k];
            for (int j=0;j<3;++j) p[k]+=.5f*(lo[j]+hi[j])*draw.world[4*j+k];
        }
        auto a=draw.camera.camera_pos;
        camera={a[0],a[1],a[2],1};
        gems.push_back({{p[0],p[1],p[2],6},white});
    }
    CrystalHistory h;
    WorldCrystals original{},out{};
    auto replay=[&](WorldCrystals& dst,double ms) {
        h.begin(camera,ms,true);
        for (auto& g:gems) h.add(g.center,g.energy);
        return h.finish(dst);
    };
    const unsigned count=replay(original,0);
    assert(count>=16 && count<=limit && count<=gems.size());
    coverage(original,count,camera);
    std::reverse(gems.begin(),gems.end());
    h={};
    assert(replay(out,0)==count && !std::memcmp(&original,&out,sizeof(out)));
    h.begin(camera,32,true);
    assert(h.finish(out)==count && !std::memcmp(&original,&out,sizeof(out)));
    assert(replay(out,48)==count && !std::memcmp(&original,&out,sizeof(out)));
    auto start=std::chrono::steady_clock::now();
    for (int i=1;i<=5000;++i) assert(replay(out,48.+i*16.)==count);
    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/5000;
    assert(!std::memcmp(&original,&out,sizeof(out)));
    std::printf("%s: %zu candidate draws, stable across reversal and dropout, %.5f ms/frame\n",
                stem.c_str(),gems.size(),ms);
}
}

int main(int argc,char** argv) {
    history();
    for (unsigned hz:{30u,60u,120u,144u,240u}) cadence(hz);
    for (int i=1;i<argc;++i) fixture(argv[i]);
    std::puts("Crystal light history and cluster tests passed");
}
