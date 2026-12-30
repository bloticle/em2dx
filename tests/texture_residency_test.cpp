#include "render64/texture_residency.hpp"
#include "core/texture_options.hpp"
#include <cstdio>
#include <map>

struct Resource {
    bool live=true;
    explicit operator bool() const {return live;}
    void Reset() {live=false;}
};
struct Map {
    uint64_t filteredMipUse{},filteredMipSize{};
    bool filteredMipReady=true;
    unsigned filteredMipRow=1,filteredMipLevel=2;
    Resource filteredMip{};
};
#define CHECK(x) do {if (!(x)) {std::printf("texture check failed at %d\n",__LINE__);return 1;}} while (0)
int main() {
    using em2dx::render64::reclaim_albedo;
    em2dx::TextureOptions opts;
    CHECK(opts.budget()==320ull*1024*1024 && opts.texels()==1048576u);
    for(auto m:opts.modes) {
        opts.mode=m;
        CHECK(opts.includes(true)==bool(m&1) && opts.includes(false)==bool(m&2));
    }
    // A 2048-square chain can fail below the old three-quarter watermark.
    // Both split cameras use maps 1 and 2 on consecutive views. Evict the
    // oldest unfinished map first, and only enough to admit the new one.
    std::map<unsigned,Map> maps{{1,{11,84}},{2,{12,84}},{3,{4,25}},{4,{2,43,false}}};
    CHECK(reclaim_albedo(maps,236,320,86,11)==236);
    CHECK(reclaim_albedo(maps,236,320,86,12)==193);
    CHECK(!maps[4].filteredMip && !maps[4].filteredMipLevel && !maps[4].filteredMipRow);
    CHECK(maps[3].filteredMip && maps[3].filteredMipReady && maps[1].filteredMip && maps[2].filteredMip);
    CHECK(reclaim_albedo(maps,193,320,86,16)==193);
    CHECK(reclaim_albedo(maps,193,320,UINT64_MAX,16)==193);
    CHECK(reclaim_albedo(maps,193,320,180,16)==168);
    CHECK(!maps[3].filteredMipReady && maps[1].filteredMip && maps[2].filteredMip);
    CHECK(reclaim_albedo(maps,168,320,0,240)==168);
    CHECK(reclaim_albedo(maps,168,200,0,239)==168);
    CHECK(reclaim_albedo(maps,168,200,0,240)==0);
    // Two alternating views at the smallest budget, plus an old room still
    // present in the same texture generation. New allocations must evict
    // the old room once and leave the visible pair resident under pressure.
    std::map<unsigned,Map> rooms{{1,{0,48}},{2,{0,60}},{3,{0,20}}};
    uint64_t used=128;
    for (unsigned view=1;view<=240;++view) {
        rooms[1+view%2].filteredMipUse=view;
        used=reclaim_albedo(rooms,used,128,21,view);
        CHECK(rooms[1].filteredMip && rooms[2].filteredMip);
        CHECK(used==(view<8?128:108));
    }
    CHECK(!rooms[3].filteredMip);
    std::puts("Actor and scenery selection, pressure, partial chains, two cameras and idle reclamation passed.");
}
