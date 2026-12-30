#include "../src/render64/crystal_geometry.hpp"
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

using namespace em2dx::render64;

static void check(bool ok) {
    if (!ok) std::abort();
}

// Optional stream of captured, indexed positions. Deliberately convert to
// 32-bit indices here to check the same data with both index formats.
static int replay() {
#ifdef _WIN32
    _setmode(_fileno(stdin),_O_BINARY);
#endif
    uint32_t header[2];
    while (std::fread(header,1,sizeof(header),stdin)==sizeof(header)) {
        const unsigned n=header[0],m=header[1];
        check(n>0 && n<65536 && m>0 && m<65536);
        std::vector<float> points(n*3);
        std::vector<uint16_t> indices(m);
        check(std::fread(points.data(),12,n,stdin)==n);
        check(std::fread(indices.data(),2,m,stdin)==m);
        auto a=crystal_centers(points.data(),n,12,indices.data(),m,false);
        std::vector<uint32_t> wide(indices.rbegin(),indices.rend());
        for (auto& j:wide) j+=300;
        auto b=crystal_centers(points.data(),n,12,wide.data(),m,true,-300);
        check(!a.empty() && a.size()==b.size());
        std::printf("%zu",a.size());
        for (unsigned k=0;k<a.size();++k) {
            const auto& p=a[k];
            const auto& q=b[k];
            check(p.x==q.x && p.y==q.y && p.z==q.z && p.radius==q.radius && p.radius>0);
            std::printf(" %.6f %.6f %.6f %.6f",p.x,p.y,p.z,p.radius);
        }
        std::puts("");
    }
    return std::ferror(stdin)?1:0;
}

int main(int argc,char** argv) {
    // Split faces at all shading seams. The unused vertex is between
    // clusters and must not influence either light or invalidate the mesh.
    float points[][4]={
        {-6,0,0,0},{-4,0,0,0},{-5,2,0,0},
        {-5,2,0,1},{-4,0,0,1},{-5,0,1,1},
        {6,0,0,0},{4,0,0,0},{5,2,0,0},
        {0,100,100,0}
    };
    uint16_t ids[]={0,1,2,3,4,5,6,7,8};
    auto run=[&](){return crystal_centers(points,10,16,ids,9,false);};
    auto pair=run();
    check(pair.size()==2 && pair[0].x==-5 && pair[1].x==5 && pair[0].radius==1);
    check(crystal_centers(points,10,16,ids+6,3,false).size()==1);
    check(crystal_centers(points,10,16,ids,9,false,-1).empty());
    check(crystal_centers(points,10,16,ids,8,false).empty());
    check(crystal_centers(points,10,8,ids,9,false).empty());
    check(crystal_centers(nullptr,10,16,ids,9,false).empty());
    points[9][1]=NAN;
    check(run().size()==2);
    points[1][1]=NAN;
    check(run().empty());
    if (argc==2 && !std::strcmp(argv[1],"--probe")) return replay();
    return argc==1?0:1;
}
