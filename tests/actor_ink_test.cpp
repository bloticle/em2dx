// Win32 standalone. Run with packfiles/shaders.pak for the archive checks.
#include "../src/fixes/actor_ink.hpp"
#include "../src/fixes/retail_shaders.hpp"
#include <d3dcompiler.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#pragma comment(lib,"d3dcompiler.lib")

using namespace em2dx::scene;
using em2dx::render_ipc::SceneDrawCmd;
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr,"line %d failed %s\n",__LINE__,#expr); std::exit(1); } } while(false)

static void archive(const char* path) {
    std::ifstream file(path,std::ios::binary);
    CHECK(file);
    std::string bytes((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
    auto word=[&](size_t start){
        CHECK(start<=bytes.size() && bytes.size()-start>=4);
        uint32_t value;
        std::memcpy(&value,bytes.data()+start,4);
        return value;
    };
    unsigned count=word(32),pairs=0;
    size_t pos=32+word(16);
    CHECK(count<10000 && pos<=bytes.size());
    for (unsigned i=0;i<count;++i) {
        size_t entry=36+24*i;
        size_t label=36+24*count+word(entry+20);
        CHECK(label<pos && bytes.find('\0',label)<pos);
        auto name=std::string_view(bytes).substr(label,bytes.find('\0',label)-label);
        size_t size=word(entry+8);
        CHECK(size<=bytes.size()-pos);
        auto fx=std::string_view(bytes).substr(pos,size);
        pos+=size;
        bool metal=name=="gen3_char_mick_indelible.fxo";
        if (!metal && name!="gen3_char_mick_invisible.fxo") continue;
        // Offsets refer to the installed Steam SM3 archive. Checking each
        // pair detects a changed layout even with identical source names.
        for (bool ear:{false,true}) {
            auto ps=fx.substr(metal?(ear?48596:30260):(ear?48248:29484),metal?12684:13112);
            auto vs=fx.substr(metal?(ear?61304:42968):(ear?61384:42620),ear?9048:5604);
            auto pixel=instruction_id(ps),vertex=instruction_id(vs);
            CHECK(actor_ink(pixel,vertex)==(metal?ActorInk::Indelible:ActorInk::Invisible));
            CHECK(shader_name(ps).starts_with("Gen3_Char_Mick_"));
            CHECK(ear==(vs.find("MickeyEarSkinning.fxh")!=vs.npos));
            CHECK(ear==(vs.find("MickeyEarTransformLeftPlayer1")!=vs.npos));
            ID3DBlob* blob=nullptr;
            CHECK(SUCCEEDED(D3DDisassemble(ps.data(),ps.size(),0,nullptr,&blob)));
            std::string_view assembly(static_cast<const char*>(blob->GetBufferPointer()),blob->GetBufferSize());
            auto has=[&](std::string_view op){return assembly.find(op)!=assembly.npos;};
            CHECK(has("specularMapSampler") && has("normalMapSampler"));
            if (metal) {
                CHECK(has("texld_pp r1, r1, s3") && has("texld_pp r1, r1, s4"));
                CHECK(has("dp3_pp r3.x, r1, c8") && has("dp3 r3.y, r1, c12"));
                CHECK(has("add r0.w, r1.y, -c38.w") && has("cmp_pp oC0.xyz, r0.w, r0, r2"));
            } else {
                CHECK(has("cmp c8.x, r1.x, (0.015), (0.0075)") && has("add c9.x, r0.x, (1)"));
                CHECK(has("mad_pp r4.xy, r1, c8.x, r4") && has("texld_pp r4, r4, s3"));
                CHECK(has("mad_pp oC0.xyz, c9.x, r1, r0"));
            }
            blob->Release();
            ++pairs;
        }
    }
    CHECK(pairs==4);
    std::puts("Four installed ink shader pairs, sampler roles and transition registers verified.");
}

int main(int argc,char** argv) {
    CHECK(actor_ink(0x2b47d338c4391e2dull,inkEarVS)==ActorInk::None);
    CHECK(actor_ink(0xa63bb3518ffcda1eull,0x5b295425ae623eb8ull)==ActorInk::None);
    CHECK(actor_ink(0x8eb8d1510f55bc0aull,0)==ActorInk::None);
    for (unsigned ref=0;ref<256;++ref) for (unsigned func=1;func<=8;++func) {
        bool passes[]={false,false,255<ref,255==ref,255<=ref,255>ref,255!=ref,255>=ref,true};
        CHECK(ink_alpha_pass(true,func,ref)==passes[func]);
        CHECK(ink_alpha_pass(false,func,ref));
    }
    for (auto ink:{ActorInk::Invisible,ActorInk::Indelible}) {
        bool metal=ink==ActorInk::Indelible;
        for (int step=0;step<=32;++step) {
            float phase=step/32.f;
            for (int miss=-1;miss<(metal?7:5);++miss) {
                SceneDrawCmd cmd{};
                cmd.surface.shader_flags=65;
                cmd.ear_rows[2][1]=.624f;
                auto before=cmd;
                unsigned mask=0;
                auto read=[&](unsigned slot,float* p,unsigned n) {
                    CHECK((slot==8 && n==(metal?5u:2u)) || (metal && slot==38 && n==1));
                    for (unsigned i=0;i<n*4;++i) p[i]=float(4*slot+i);
                    if (metal && slot==38) p[3]=phase;
                    if (!metal) {p[0]=.0075f; p[4]=phase;}
                    if (miss==3) p[metal && slot==38?3:0]=NAN;
                    return miss!=4;
                };
                auto texture=[&](unsigned stage) {
                    CHECK(stage<(metal?5u:3u));
                    mask|=1u<<stage;
                    return int(stage)==(miss>=5?miss-2:miss)?0u:stage+1;
                };
                bool ok=capture_ink(cmd,ink,read,texture,102);
                CHECK(ok==(miss<0));
                if (!ok) {
                    CHECK(!std::memcmp(&before,&cmd,sizeof(cmd)));
                    continue;
                }
                auto& sh=cmd.surface.harmonics;
                CHECK(mask==(metal?31u:7u));
                CHECK(cmd.surface.shader_flags==65 && cmd.ear_rows[2][1]==.624f);
                CHECK(cmd.material_hash==(metal?0x0004000300020001ull:0x0000000300020001ull));
                CHECK(cmd.surface.emission_texture==(metal?5u:0u));
                CHECK(sh[0][3]==(metal?1.f:2.f) && sh[0][0]==phase);
                if (metal) {
                    CHECK(sh[1][0]==44 && sh[2][2]==50 && sh[3][0]==32 && sh[5][2]==42);
                    CHECK(sh[6][3]==102);
                } else CHECK(sh[0][1]==.0075f);
            }
        }
    }
    std::puts("Ink capture phases, failed reads, missing maps, palette and alpha-test checks passed.");
    if (argc==2) archive(argv[1]);
    return argc>2;
}
