// Standalone x86 test. Pass packfiles/shaders.pak for installed bytecode checks.
#include "../src/fixes/retail_shaders.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

using namespace em2dx::scene;
using em2dx::render_ipc::SceneDrawCmd;
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr,"line %d failed %s\n",__LINE__,#expr); std::exit(1); } } while(false)

struct Variant {
    const char* name;
    int reg;
    uint64_t ps,vs;
    size_t pixelOffset,pixelSize,vertexOffset,vertexSize;
};
constexpr Variant variants[]={
    {"gen3_staticenv_mask_colorize_kon1.fxo",17,0xade1d609014b0748ull,0x6cad0eaa0b464c87ull,23916,7672,31612,5920},
    {"gen3_staticenv_mask_colorize_kon1_lod0.fxo",7,0x245dc1019264b249ull,0x4cbdbc8d786cdeb7ull,12584,4520,17128,2260},
    {"gen3_staticenv_mask_colorize_kon1_lodp1.fxo",8,0x7b0b1b1850920b45ull,0x4980c5784d593dbbull,14216,5416,19656,3260},
    {"gen3_staticenv_mask_colorize_kon1_lp1s1.fxo",11,0x04ee5c5f788a1fc0ull,0xdedf4a63c38f466dull,18400,6336,24760,4560},
};

static void archive(const char* path) {
    std::ifstream file(path,std::ios::binary);
    CHECK(file);
    std::string bytes((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
    auto word=[&](size_t off) {
        CHECK(off<=bytes.size() && bytes.size()-off>=4);
        uint32_t value;
        std::memcpy(&value,bytes.data()+off,4);
        return value;
    };
    unsigned count=word(32),found=0;
    size_t pos=32+word(16);
    CHECK(count<10000 && pos<=bytes.size());
    for (unsigned i=0;i<count;++i) {
        size_t entry=36+24*i, label=36+24*count+word(entry+20), size=word(entry+8);
        CHECK(label<pos && bytes.find('\0',label)<pos && size<=bytes.size()-pos);
        std::string_view name(bytes.data()+label), fx(bytes.data()+pos,size);
        pos+=size;
        for (const auto& v:variants) if (name==v.name) {
            auto ps=fx.substr(v.pixelOffset,v.pixelSize), vs=fx.substr(v.vertexOffset,v.vertexSize);
            CHECK(shader_name(ps)=="Gen3_StaticEnv_Mask_Colorize_Kon1.fx");
            CHECK(instruction_id(ps)==v.ps && instruction_id(vs)==v.vs);
            for (auto key:{"Constant_Color_1","diffuseMapSampler","normalMapSampler","maskMapSampler",
                           "screenShadowMapSampler","MinimumColourLevel","StaticLightingSpecularDirection",
                           "specPower","specStrength"})
                CHECK(ps.find(key)!=ps.npos);
            ++found;
        }
    }
    CHECK(found==4);
    std::puts("Verified four Kon1 pixel/vertex pairs in shaders.pak.");
}

int main(int argc,char** argv) {
    CHECK(!supports_opaque("Gen3_StaticEnv_Mask_Colorize_Kon1.fx"));
    for (const auto& v:variants) {
        CHECK(kon1Vertex(v.ps,v.reg)==v.vs);
        CHECK(!kon1Vertex(v.ps^1,v.reg));
        for (const auto& other:variants) if (v.reg!=other.reg)
            CHECK(!kon1Vertex(v.ps,other.reg));
        const float rgba[]={1.5f,0.f,.73f,.42f};
        for (int error=-1;error<=5;++error) {
            Kon1Bindings state;
            bool ok=state.capture(v.reg,[&](unsigned slot){
                CHECK(slot<3);
                if (error==int(slot)) return 0u;
                return error==5?0x10000u:0x303u+slot;
            },[&](unsigned reg,float* values){
                CHECK(reg==unsigned(v.reg));
                std::memcpy(values,rgba,sizeof rgba);
                if (error==4) values[0]=NAN;
                return error!=3;
            });
            CHECK(ok==(error==-1));
            if (!ok) continue;
            SceneDrawCmd cmd{};
            cmd.surface.shader_flags=0x104;
            cmd.surface.harmonics[1][0]=.123f;
            state.pack(cmd);
            CHECK(cmd.material_hash==0x030503040303ull && cmd.surface.shader_flags==0x104);
            CHECK(cmd.surface.harmonics[1][0]==.123f && cmd.surface.harmonics[7][2]==12);
            CHECK(!std::memcmp(cmd.surface.harmonics[6],rgba,sizeof rgba));
            em2dx::render_ipc::attach_projection(cmd,0x4422);
            CHECK(cmd.material_hash==0x4422030503040303ull && cmd.surface.shader_flags==0x1104);
        }
    }
    if (argc>1) archive(argv[1]);
    std::puts("Kon1 binding, rejection, tint and paint projection checks passed.");
}
