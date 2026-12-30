#include "../fixes/retail_shaders.hpp"
#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

// Offline inventory. No device, game, input or window is created. Distinguish
// disassembly and recognition from live rendering and visual parity.
int audit_shaders(const char* path,const char* csv) {
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    auto bytes=file.tellg();
    if (!file || bytes<36 || bytes>128*1024*1024) return 60;
    std::vector<char> content(static_cast<size_t>(bytes));
    file.seekg(0);
    if (!file.read(content.data(),bytes)) return 61;
    std::string_view pak(content.data(),content.size());
    auto word=[](std::string_view data,size_t at) {
        uint32_t result=0;
        if (at<=data.size() && data.size()-at>=4) memcpy(&result,data.data()+at,4);
        return result;
    };
    if (!pak.starts_with("PAK ") || word(pak,4)!=2) return 62;
    size_t offset=32ull+word(pak,16),count=word(pak,32);
    if (!count || offset>pak.size() || 36+24*count>offset) return 63;
    auto names=pak.substr(36+24*count,offset-(36+24*count));
    std::ofstream report(csv);
    if (!report) return 64;
    report<<"effect,offset,stage,version,bytes,disassembly,bridge_match,pixel_parity\n";
    unsigned vs=0,ps=0,failed=0,recognized=0;
    for(size_t i=0;i<count;++i) {
        const size_t row=36+24*i,len=word(pak,row+4),stride=word(pak,row+8),name=word(pak,row+20);
        if (len>stride || stride>pak.size()-offset || name>=names.size()) return 65;
        auto label=names.substr(name);
        label=label.substr(0,label.find('\0'));
        auto fx=pak.substr(offset,len);
        offset+=stride;
        unsigned found=0,pairedProgram=0;
        if (word(fx,0)!=0xfeff0901) return 66;
        for(size_t j=4;j+8<=len;j+=4) {
            unsigned version=word(fx,j),stage=version>>16,major=(version>>8)&255;
            if ((stage!=65534 && stage!=65535) || (major!=2 && major!=3)) continue;
            // SM2/3 constant tables also contain version tokens. A program
            // starts with a byte length and ends with the END instruction.
            const size_t size=word(fx,j-4);
            if (size<8 || size%4 || size>len-j || word(fx,j+size-4)!=65535) continue;
            auto code=fx.substr(j,size);
            Microsoft::WRL::ComPtr<ID3DBlob> listing;
            bool valid=SUCCEEDED(D3DDisassemble(code.data(),code.size(),0,nullptr,&listing)) && listing;
            const bool pixel=stage==65535;
            if (valid) {
                std::string_view text(static_cast<char*>(listing->GetBufferPointer()),listing->GetBufferSize());
                valid=text.find(pixel?"ps_":"vs_")!=text.npos && text.find("???")==text.npos;
            }
            if (!valid) ++failed;
            std::string match="unmapped";
            if (pixel) {
                ++ps;
                auto program=em2dx::scene::transition_program(code);
                pairedProgram=program;
                if (const int prop=em2dx::scene::prop_variant(code); prop>=0) {
                    match="effect-"+std::to_string(91000+prop);
                    pairedProgram=em2dx::render_ipc::kProp+em2dx::scene::prop_bank(prop);
                }
                else if (em2dx::scene::instruction_id(code)==em2dx::scene::vertexColorPS &&
                         em2dx::scene::shader_name(code)=="Gen3_VertexColor.fx") {
                    pairedProgram=em2dx::render_ipc::kVertexColor;
                    match="effect-256";
                }
                else if (em2dx::scene::instruction_id(code)==em2dx::scene::projectorScreenPS &&
                         em2dx::scene::shader_name(code)=="Gen3_FX_ProjectorScreen.fx") {
                    pairedProgram=em2dx::render_ipc::kProjectorScreen;
                    match="effect-258";
                }
                else if (program) match="effect-"+std::to_string(program);
                else if (em2dx::scene::emission_program(code)) match="emission";
                else if (em2dx::scene::static_color(em2dx::scene::instruction_id(code))!=em2dx::scene::ExtraSurface::None) match="opaque";
                else if (!em2dx::scene::metal_fade(code) && em2dx::scene::supports_opaque(em2dx::scene::shader_name(code))) match="opaque";
                if (match!="unmapped") ++recognized;
            } else {
                ++vs;
                const int glow=em2dx::scene::glow_vertex_id(code);
                // The rigid thinner layout is shared with emissive geometry.
                // Resolve overlapping signatures from the preceding pass PS.
                const auto layout=em2dx::scene::particle_layout(code);
                if (pairedProgram==em2dx::render_ipc::kVertexColor &&
                    em2dx::scene::instruction_id(code)==em2dx::scene::vertexColorVS)
                    match="vertex-color-vs";
                else if (pairedProgram==em2dx::render_ipc::kProjectorScreen &&
                         em2dx::scene::instruction_id(code)==em2dx::scene::projectorScreenVS)
                    match="projector-screen-vs";
                else if ((pairedProgram>=em2dx::render_ipc::kProp && pairedProgram<=em2dx::render_ipc::kProp+11) &&
                    em2dx::scene::prop_vertex(code)==int(pairedProgram-em2dx::render_ipc::kProp))
                    match="prop-vertex";
                else if (pairedProgram==em2dx::render_ipc::scroll_program(19) && em2dx::scene::depth_layout(code)>=0)
                    match="depth-vertex-"+std::to_string(em2dx::scene::depth_layout(code));
                else if (em2dx::render_ipc::scroll_surface(pairedProgram) &&
                    em2dx::scene::scroll_vertex(code,pairedProgram>>27)) match="scroll-vertex";
                else if (em2dx::render_ipc::masked_particle(pairedProgram) &&
                    (em2dx::scene::mask_layout(code).modes&(1ull<<em2dx::render_ipc::mask_mode(pairedProgram)))) match="masked-vertex";
                else if (glow>=0 && !(pairedProgram&em2dx::render_ipc::kParticle))
                    match="glow-vertex-"+std::to_string(glow);
                else if (layout.uv!=-1) match="particle-vertex";
                else if (glow>=0) match="glow-vertex-"+std::to_string(glow);
                else if (int base=em2dx::scene::alpha_vertex(code); base!=-1)
                    match="alpha-vertex-"+std::to_string(base);
                else if (em2dx::scene::paint_screen_vertex(code)) match="paint-screen-vertex";
                else match=em2dx::scene::hose_vertex(code)?"hose-vertex":"not individually mapped";
            }
            if (!pixel) pairedProgram=0;
            report<<label<<','<<j<<','<<(pixel?"PS":"VS")<<','<<major<<'.'<<(version&255)<<','
                  <<size<<','<<(valid?"PASS":"FAIL")<<','<<match<<",unverified\n";
            ++found;
            j+=size-4;
        }
        if (!found) { ++failed; report<<label<<",,,,,MISSING,,unverified\n"; }
    }
    report.flush();
    printf("Retail archive: %zu effects, %u VS, %u PS, %u PS recognized, %u disassembly failures\n",
           count,vs,ps,recognized,failed);
    return (!report || failed || offset!=pak.size())?67:0;
}
