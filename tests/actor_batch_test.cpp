#include "../src/fixes/actor_batch.hpp"
#include <array>
#include <vector>

int main() {
    using namespace em2dx::skin;
    constexpr unsigned count=1500;
    std::vector<uint8_t> data(count*52+8);
    struct Source { const uint8_t* ptr; unsigned off,stride,size; };
    Source streams[8]={{data.data(),8,52,unsigned(data.size())}};
    const ActorAttribute p{0,0,D3DDECLTYPE_FLOAT3}, n{0,12,D3DDECLTYPE_FLOAT3},
        u{0,24,D3DDECLTYPE_FLOAT2}, c{0,32,D3DDECLTYPE_UBYTE4N}, t{0,36,D3DDECLTYPE_FLOAT4};
    ActorBatch batch;
    volatile LONG revisions[12]{};
    std::vector<float> expected(12*count*14),actual(expected.size());
    for(unsigned pass=0;pass<3;++pass) {
        for(unsigned i=0;i<12;++i) {
            for(unsigned j=0;j<data.size();++j) data[j]=uint8_t(j+pass*12+i);
            if(!pack_actor(expected.data()+i*count*14,count,56,streams,p,n,u,c,t)) return 1;
            if(!batch.submit(actual.data()+i*count*14,count,streams,&revisions[i],p,n,u,c,t)) return 2;
        }
        if(batch.submit(actual.data()+14,count,streams,revisions,p,n,u,c,t)) return 3;
        memset(data.data(),0,data.size());
        batch.drain();
        if(memcmp(expected.data(),actual.data(),actual.size()*sizeof(float))) return 4;
        for(auto& rev:revisions) if(rev!=LONG(pass+1)) return 5;
    }
    --streams[0].size;
    if(batch.submit(actual.data(),count,streams,revisions,p,n,u,c,t)) return 6;
    ++streams[0].size;
    if(!batch.submit(actual.data(),count,streams,revisions,p,n,u,c,t)) return 7;
    batch.beforeWrite(actual.data());
    if(revisions[0]!=4) return 8;
    actual[0]=42.f;
    batch.close();
    if(actual[0]!=42.f) return 9;
    return 0;
}
