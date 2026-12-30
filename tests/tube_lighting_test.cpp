#include "../src/fixes/shore_lighting.hpp"
#include <cstdio>
#include <fcntl.h>
#include <io.h>

using namespace em2dx::tube;
using namespace em2dx::tube::detail;
static bool near_value(float x,float y) { return std::abs(x-y)<.0001f; }

// Compile the full D3D9 path without creating a device.
static void compile_path(IDirect3DDevice9* dev,const float* world) {
    extract(dev,world,0,0,18,0,16,[](const Light&){});
}

int main(int argc,char** argv) {
    constexpr float world[16]={0,2,0,0, -2,0,0,0, 0,0,2,0, 1,2,3,1};
    compile_path(nullptr,world);
    {
        using namespace em2dx::shore;
        Boundary path{};
        // Shared diagonal duplicated for a UV seam, nonzero minVertexIndex.
        Point v[]={{0,0,0},{1,0,0},{1,0,2},{0,0,0},{1,0,2},{0,0,2}};
        uint16_t idx[]={7,8,9,10,11,12};
        if (!boundary(path,v,6,idx,7,2) || path.count!=4) return 30;
        float m[]={1,0,0,0,0,1,0,0,0,0,1,0,0,2,3,1};
        float eye[]={0,3,4};
        Nearby nearEdges{};
        nearEdges.add(path,m,eye,true);
        nearEdges.add(path,m,eye,true);
        if (nearEdges.count!=4 || nearEdges.candidates[0].distance!=1) return 31;
        for (int j=0;j<25;++j) { m[12]=float(j); nearEdges.add(path,m,eye,false); }
        if (nearEdges.count!=12 || !nearEdges.candidates[0].lava) return 32;
        for (unsigned i=1;i<12;++i) if (nearEdges.candidates[i-1].distance>nearEdges.candidates[i].distance) return 33;
        if (boundary(path,v,5,idx,7,2)) return 34;
    }
    Material mat{};
    mat.k[0][0]=.6f;
    mat.k[1][1]=.5f;
    mat.k[2][0]=mat.k[3][0]=mat.k[5][3]=mat.k[6][3]=1.f;
    uint8_t texels[8]={0,255,0,0,0,0,255,255};
    if (!distribution(mat.masks[0],texels,8,D3DFMT_A8R8G8B8,2,1)) return 1;
    if (!distribution(mat.masks[1],texels,4,D3DFMT_A8R8G8B8,1,1)) return 2;
    const float white[4]={1,1,1,1};
    Light l{};
    if (!mat.shade(l,white) || !near_value(l.gain,.6f) || !near_value(l.rgb[1],.25f/.6f)) return 3;
    mat.k[2][0]=0;
    if (!mat.shade(l,white) || !near_value(l.gain,.3f) || !near_value(l.rgb[1],.5f/.6f)) return 4;
    mat.k[6][3]=0;
    if (mat.shade(l,white)) return 5;
    mat.k[2][0]=mat.k[6][3]=1.f;
    mat.k[4][0]=1;
    if (mat.shade(l,white)) return 6;
    mat.k[4][0]=0;
    const Point p[]={{1,0,0},{1,0,2},{0,1,0},{0,1,2},{-1,0,0},{-1,0,2},
                     {0,-1,0},{0,-1,2},{1,0,0},{1,0,2}};
    uint8_t tint[10][4];
    std::memset(tint,255,sizeof(tint));
    uint16_t faces[24]={0,1,2,2,1,3,2,3,4,4,3,5,4,5,6,6,5,7,6,7,8,8,7,9};
    Curve path{};
    if (!curve(path,p,tint,10,faces,8) || path.count!=2) return 7;
    unsigned count=0;
    emit_curve(path,mat,world,[&](const Light& light){l=light; ++count;});
    if (count!=1 || !near_value(l.a[0],1) || !near_value(l.a[1],2) || !near_value(l.a[2],3) ||
        !near_value(l.b[2],7) || !near_value(l.radius,2) || !near_value(l.gain,.6f)) return 8;
    faces[23]=10;
    if (curve(path,p,tint,10,faces,8)) return 9;
    if (argc==1) return 0;
    const bool fixture=std::strcmp(argv[1],"--fluid")==0;
    if (!fixture && std::strcmp(argv[1],"--assets")) return 10;
    _setmode(_fileno(stdin),_O_BINARY);
    if (fixture) _setmode(_fileno(stdout),_O_BINARY);
    uint8_t mask[65536];
    for (unsigned i=0;i<2;++i) {
        const unsigned bytes=i?65536:16384;
        if (std::fread(mask,1,bytes,stdin)!=bytes ||
            !distribution(mat.masks[i],mask,512,i?D3DFMT_A8R8G8B8:D3DFMT_DXT5,128,128)) return 11;
        float mean=0;
        for (int j=0;j<8;++j) mean+=mat.masks[i].green[j]*mat.masks[i].probability[j];
        if (!near_value(mean,i?.4620663f:.3046138f)) return 12;
    }
    unsigned n,tris;
    while (std::fread(&n,sizeof(n),1,stdin)==1) {
        float placement[16];
        if (fixture) {
            if (std::fread(placement,sizeof(float),16,stdin)!=16 ||
                std::fread(mat.k[0],sizeof(float),3,stdin)!=3 ||
                std::fread(mat.k[1],sizeof(float),3,stdin)!=3) return 16;
            for (unsigned j=0;j<3;++j) mat.k[1][j]-=mat.k[0][j];
        }
        Point points[MaxVertices];
        uint8_t colors[MaxVertices][4];
        uint16_t indices[MaxTriangles*3];
        if (std::fread(&tris,sizeof(tris),1,stdin)!=1 || n>MaxVertices || tris>MaxTriangles ||
            std::fread(points,sizeof(Point),n,stdin)!=n ||
            std::fread(colors,4,n,stdin)!=n ||
            std::fread(indices,6,tris,stdin)!=tris) return 13;
        if (!curve(path,points,colors,n,indices,tris)) return 14;
        count=0;
        emit_curve(path,mat,fixture?placement:world,[&](const Light& light) {
            if (fixture) {
                float record[12]={light.a[0],light.a[1],light.a[2],light.radius,
                                  light.b[0],light.b[1],light.b[2],light.gain,
                                  light.rgb[0],light.rgb[1],light.rgb[2],0};
                if (std::fwrite(record,1,sizeof(record),stdout)!=sizeof(record)) return;
            }
            if (light.gain>0 && light.radius>0) ++count;
        });
        if (!count || count+1!=path.count) return 15;
        if (!fixture) std::printf("%u %u %u\n",n,tris,count);
    }
    return 0;
}
