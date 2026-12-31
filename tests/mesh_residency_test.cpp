#include "../src/fixes/mesh_residency.hpp"
#include <unordered_map>
#include <memory>

int main() {
    using namespace em2dx;
    scene::MeshResidency pool{};
    auto arena=std::make_unique<render_ipc::AssetArena>();
    std::unordered_map<uint64_t,unsigned> cache;
    arena->mesh_count=5;
    arena->data_write_cursor=render_ipc::kAssetDataBytes/2;
    for(unsigned i=0;i<5;++i) {
        auto& e=arena->meshes[i];
        e.ready=2;
        e.vb_data_offset=64*i;
        e.ib_data_offset=64*i+48;
        e.ib_bytes=6;
        pool.keys[i]=100+i;
        cache[100+i]=i+1;
        pool.touch(i+1,10);
    }
    pool.collect(*arena,cache,249);
    if(pool.count || cache.size()!=5) return 1;
    pool.touch(2,249);
    pool.touch(4,249);
    pool.collect(*arena,cache,250);
    if(pool.count!=3 || pool.available!=192 || cache.size()!=2 ||
       !cache.count(101) || !cache.count(103) || arena->meshes[0].ready) return 2;
    unsigned offset=999;
    if(pool.take(65,offset) || pool.take(0,offset)) return 3;
    pool.collect(*arena,cache,489);
    if(pool.count!=1 || pool.available!=320 || !cache.empty()) return 4;
    if(!pool.take(17,offset) || offset || !pool.take(288,offset) || offset!=32) return 5;
    if(pool.available || pool.count || pool.reused!=320) return 6;
    pool.reset();
    if(pool.reused || pool.take(1,offset)) return 7;
    return 0;
}
