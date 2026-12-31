#include "../src/render64/vertex_packet.hpp"
#include "../src/fixes/actor_pack.hpp"
#include <vector>
#include <string>
#include "../src/render64/tex_arena.hpp"

int main() {
    using namespace em2dx;
    const auto name=L"Local\\EM2DX_PacketTest_"+std::to_wstring(GetCurrentProcessId());
    render_ipc::TexArenaHandle writer,reader;
    if(!writer.open_or_create(name.c_str(),true) || !reader.open_or_create(name.c_str(),true)) return 9;
    uint32_t offset=0;
    MEMORY_BASIC_INFORMATION region{};
    if(!VirtualQuery(reader.get()->data+(8u<<20),&region,sizeof(region)) || region.State!=MEM_RESERVE) return 10;
    if(!writer.alloc_slice((8u<<20)+1,offset) || offset || writer.alloc_slice(UINT32_MAX,offset)) return 11;
    writer.get()->data[8u<<20]=91;
    if(reader.get()->data[8u<<20]!=91 || !writer.alloc_slice(1,offset) || offset!=(8u<<20)+16) return 12;
    constexpr unsigned n=800;
    struct Stream { const uint8_t* ptr; unsigned off,stride,size; };
    std::vector<uint8_t> a(12*n+4),b(40*n);
    for(unsigned i=0;i<n;++i) {
        float v[10]={1,0,0,1,2,3,4,5,6,7};
        memcpy(a.data()+4+i*12,v+5,12);
        memcpy(b.data()+i*40,v,40);
        b[i*40+21]=uint8_t(i);
    }
    Stream src[8]={{a.data(),4,12,unsigned(a.size())},{b.data(),0,40,unsigned(b.size())}};
    std::array<vertex::Attribute,6> layout={{{0,0,2},{1,0,2},{1,12,1},{1,20,8},{1,24,3},{-1,0,0}}};
    std::vector<float> ref(14*n),dst(18*n);
    std::vector<uint8_t> wire(72*n);
    if(vertex::encode(wire.data(),1,true,src,layout) ||
       vertex::encode(nullptr,n,true,src,layout)) return 8;
    if(!skin::pack_actor(ref.data(),n,56,src,{0,0,2},{1,0,2},{1,12,1},{1,20,8},{1,24,3})) return 1;
    if(!vertex::encode(wire.data(),n,true,src,layout) ||
       !vertex::expand(wire.data(),56*n,56,dst.data()) || memcmp(ref.data(),dst.data(),56*n)) return 2;
    if(!vertex::encode(wire.data(),n,false,src,layout) ||
       !vertex::expand(wire.data(),72*n,72,dst.data())) return 3;
    for(unsigned i=0;i<n;++i) {
        auto p=dst.data()+18*i;
        if(memcmp(p,ref.data()+14*i,32) || p[9]!=ref[14*i+9] ||
           p[12]!=p[6] || p[13]!=p[7] || memcmp(p+14,b.data()+i*40+24,16)) return 4;
    }
    memset(wire.data(),255,4);
    if(vertex::expand(wire.data(),72*n,72,dst.data())) return 5;
    --src[1].size;
    if(vertex::encode(wire.data(),n,false,src,layout)) return 6;
    ++src[1].size;
    memset(b.data()+24,0,16);
    if(vertex::encode(wire.data(),n,false,src,layout)) return 7;
    return 0;
}
