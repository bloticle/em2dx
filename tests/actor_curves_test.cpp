#define EM2DX_CURVE_PROFILE
#include "../src/fixes/actor_page.hpp"
#include <chrono>
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include <array>

using namespace em2dx::scene::curves;
using Id=uint32_t;

static bool controls() {
    Mesh mesh;
    float clip[16]={1,0,0,0,0,1,0,0,.6f,0,1,0,0,0,0,1};
    Vertex v[6]{};
    for (auto& a:v) {a.f[5]=1;a.f[12]=1;a.f[13]=2;}
    v[0].f[3]=-.18f;
    v[1].f[0]=.04f;v[1].f[3]=.18f;
    v[2].f[1]=.04f;v[5].f[1]=-.04f;
    v[3]=v[1];v[4]=v[0];v[3].f[6]=v[4].f[6]=1;
    Id ib[]={0,1,2,3,4,5};
    auto check=[&](size_t n) {
        return mesh.build(v,ib,clip,2560,1440,1) && mesh.vertices.size()==n &&
            mesh.indices.size()==(n==8?12:6);
    };
    if (!check(8) || std::memcmp(mesh.vertices[6].f,mesh.vertices[7].f,12) ||
        mesh.vertices[6].f[6]==mesh.vertices[7].f[6]) return false;
    v[3].f[0]+=.01f;
    if (!check(6)) return false;
    v[3]=v[1];v[3].f[3]*=-1;
    if (!check(6)) return false;
    v[3]=v[1];v[3].f[9]=1;
    if (!check(6)) return false;
    v[3]=v[1];
    if (!check(8)) return false;
    const auto before=mesh.rebuilds;
    if (!check(8) || mesh.rebuilds!=before) return false;
    std::swap(ib[3],ib[4]);
    if (!check(6) || mesh.rebuilds!=before+1) return false;
    ib[2]=6;
    if (mesh.build(v,ib,clip,2560,1440,1)) return false;
    ib[2]=2;v[0].f[5]=v[0].f[3]=0;
    return !mesh.build(v,ib,clip,2560,1440,1);
}

static bool staticControls() {
    StaticVertex v[6]{};
    for (auto& u:v) { u.f[5]=1;u.f[14]=1;u.f[17]=1; }
    v[0].f[3]=-.2f; v[1].f[3]=.2f; v[1].f[0]=1;
    v[2].f[1]=1; v[5].f[1]=-1;
    v[3]=v[1]; v[4]=v[0];
    for (int i:{3,4,5}) {v[i].f[17]=-1; v[i].f[12]=3;}
    v[1].f[9]=1;
    Id ib[]={0,1,2,3,4,5};
    StaticMesh mesh;
    float clip[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    auto run=[&](){return mesh.build(v,ib,clip,2560,1440,1);};
    if (!run() || mesh.indices.size()!=12 || mesh.vertices.size()!=8) return false;
    auto prior=mesh.vertices;
    const auto &a=prior[6],&b=prior[7];
    if (std::memcmp(a.f,b.f,12) || a.f[2]<=0 || a.f[17]!=1 || b.f[17]!=-1 ||
        a.f[9]!=.5f || a.f[12]!=0 || b.f[12]!=3) return false;
    clip[15]=-1;
    if (!run() || mesh.vertices.size()!=8 || std::memcmp(prior.data(),mesh.vertices.data(),sizeof(StaticVertex)*8)) return false;
    v[3].f[17]=1;
    if (!run() || mesh.indices.size()!=6) return false;
    v[3].f[17]=-1; v[3].f[3]=-.2f;
    if (!run() || mesh.indices.size()!=6) return false;
    // Both incident faces use a thin edge-on wedge. Its tip would invert.
    v[3].f[3]=.2f; v[2].f[0]=.5f; v[2].f[1]=0; v[2].f[2]=.001f;
    return !run() && mesh.indices.empty() && mesh.vertices.empty();
}

template<class V,class M>
static int streamMesh() {
    _setmode(_fileno(stdin),_O_BINARY);
    _setmode(_fileno(stdout),_O_BINARY);
    Id nv,ni;
    float clip[16];
    double gain;
    if (fread(&nv,4,1,stdin)!=1 || fread(&ni,4,1,stdin)!=1 ||
        !nv || nv>65536 || !ni || ni>393216 ||
        fread(&gain,8,1,stdin)!=1 || fread(clip,4,16,stdin)!=16) return 3;
    std::vector<V> v(nv);
    std::vector<Id> ib(ni);
    if (fread(v.data(),sizeof(V),nv,stdin)!=nv || fread(ib.data(),4,ni,stdin)!=ni) return 4;
    M mesh;
    using Clock=std::chrono::steady_clock;
    std::array<double,101> samples{};
    for (auto& ms:samples) {
        auto start=Clock::now();
        if (!mesh.build(v,ib,clip,2560,1440,gain)) return 5;
        ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
    }
    if (mesh.rebuilds!=1) return 6;
    std::sort(samples.begin()+1,samples.end());
    fprintf(stderr,"native curve %u cold=%.4f median=%.4f p95=%.4f ms\n",nv,samples[0],samples[50],samples[95]);
    fprintf(stderr,"mean prepare %.4f edges %.4f indices %.4f ms\n",mesh.prepareMs/100,mesh.edgeMs/100,mesh.indexMs/100);
    nv=Id(mesh.vertices.size());ni=Id(mesh.indices.size());
    if (fwrite(&nv,4,1,stdout)!=1 || fwrite(&ni,4,1,stdout)!=1 ||
        fwrite(mesh.vertices.data(),sizeof(V),nv,stdout)!=nv ||
        fwrite(mesh.indices.data(),4,ni,stdout)!=ni) return 7;
    return 0;
}

int main(int argc,char** argv) {
    if (!controls() || !staticControls()) return 1;
    if (argc==1) return 0;
    if (argc==2 && !std::strcmp(argv[1],"--publish-poses")) {
        _setmode(_fileno(stdin),_O_BINARY);
        em2dx::render_ipc::AssetArenaHandle arena;
        if (!arena.open_or_create(L"Local\\EM2DX_ReplayMesh") || arena.get()->mesh_count!=1 ||
            arena.get()->data_write_cursor || arena.get()->meshes[0].ready) return 12;
        ActorPage page;
        Mesh mesh;
        Id nv,ni;
        while (fread(&nv,4,1,stdin)==1) {
            if (fread(&ni,4,1,stdin)!=1 || !nv || nv>65536 || !ni || ni>393216) return 13;
            float clip[16],gain;
            if (fread(&gain,4,1,stdin)!=1) return 14;
            std::vector<Vertex> v(nv);
            std::vector<Id> ib(ni);
            if (fread(clip,4,16,stdin)!=16 || fread(v.data(),sizeof(Vertex),nv,stdin)!=nv ||
                fread(ib.data(),4,ni,stdin)!=ni) return 14;
            if (!mesh.build(v,ib,clip,2560,1440,gain) || !page.publish(arena,1,1,nv,ni,mesh)) return 15;
            printf("MESH %zu %zu %u\n",mesh.vertices.size(),mesh.indices.size(),arena.get()->data_write_cursor);
            fflush(stdout);
        }
        return 0;
    }
    if (argc==2 && !std::strcmp(argv[1],"--poses")) {
        _setmode(_fileno(stdin),_O_BINARY);
        Mesh warm;
        Id nv=0,ni=0;
        unsigned poses=0,different=0;
        while (fread(&nv,4,1,stdin)==1) {
            if (fread(&ni,4,1,stdin)!=1 || !nv || nv>65536 || !ni || ni>393216) return 7;
            float clip[16];
            std::vector<Vertex> v(nv);
            std::vector<Id> ib(ni);
            if (fread(clip,4,16,stdin)!=16 || fread(v.data(),sizeof(Vertex),nv,stdin)!=nv ||
                fread(ib.data(),4,ni,stdin)!=ni) return 8;
            Mesh cold;
            auto start=std::chrono::steady_clock::now();
            if (!warm.build(v,ib,clip,2560,1440,1)) return 9;
            auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
            if (!cold.build(v,ib,clip,2560,1440,1)) return 10;
            bool match=warm.indices==cold.indices && warm.vertices.size()==cold.vertices.size() &&
                !memcmp(warm.vertices.data(),cold.vertices.data(),cold.vertices.size()*sizeof(Vertex));
            printf("pose=%u vb=%u triangles=%zu vs %zu match=%d builds=%u ms=%.4f\n",
                   poses,nv,warm.indices.size()/3,cold.indices.size()/3,match,warm.rebuilds,elapsed);
            ++poses;
            different+=!match;
        }
        return different || poses<2 ? 11 : 0;
    }
    if (argc==2 && !std::strcmp(argv[1],"--static")) return streamMesh<StaticVertex,StaticMesh>();
    if (argc==2 && !std::strcmp(argv[1],"--stream")) return streamMesh<Vertex,Mesh>();
    return 2;
}
