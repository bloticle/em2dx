// Build tool. The source is embedded too so a locally edited shader can
// still be used without rebuilding or trusting an external binary cache.
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>
#include <fstream>
#include <string>
#include <iterator>
#include <vector>
#include <atomic>
#include <thread>
using Microsoft::WRL::ComPtr;
int wmain(int argc,wchar_t** argv) {
    if (argc!=3) return 1;
    std::ifstream stream(argv[1],std::ios::binary);
    std::string source((std::istreambuf_iterator<char>(stream)),{});
    if (source.empty() || source.find("#include")!=std::string::npos) return 2;
    struct Stage { const char* entry; const char* profile; };
    const Stage stages[]={{"VSMain","vs_5_0"},{"PSMain","ps_5_0"},{"ShadowVS","vs_5_0"},{"ContactVS","vs_5_0"},
        {"CameraDepthVS","vs_5_0"},{"SolidShadowVS","vs_5_0"},{"FieldSolidVS","vs_5_0"},{"FieldOuterVS","vs_5_0"},
        {"FieldVS","vs_5_0"},{"FieldSolidPS","ps_5_0"},{"FieldCutoutPS","ps_5_0"},{"FilterFieldCS","cs_5_0"},{"TraceSkyCS","cs_5_0"},{"GatherSkyCS","cs_5_0"},
        {"WorldInkVS","vs_5_0"},{"WorldDropVS","vs_5_0"},{"WorldDropPS","ps_5_0"},
        {"ShadowPS","ps_5_0"},{"SkyVSMain","vs_5_0"},{"SkyPSMain","ps_5_0"},
        {"RepairAlbedoPS","ps_5_0"},{"FilterAlbedoPS","ps_5_0"},{"IntegrateHeightPS","ps_5_0"},{"BloomExtractPS","ps_5_0"},{"BloomTilesCS","cs_5_0"},
        {"BloomBlurPS","ps_5_0"},{"BloomCompositePS","ps_5_0"},{"WorldCompositePS","ps_5_0"},{"WorldResolvePS","ps_5_0"},
        {"WorldOpaquePS","ps_5_0"},{"WorldStaticPS","ps_5_0"},
        {"WorldKeyPS","ps_5_0"},{"WorldStaticKeyPS","ps_5_0"},
        {"WorldPointPS","ps_5_0"},{"WorldStaticPointPS","ps_5_0"},
        {"WorldKeyCrystalsPS","ps_5_0"},{"WorldStaticKeyCrystalsPS","ps_5_0"},
        {"WorldDayPS","ps_5_0"},{"WorldStaticDayPS","ps_5_0"},
        {"WorldPointOnlyPS","ps_5_0"},{"WorldStaticPointOnlyPS","ps_5_0"},
        {"WorldMixedPS","ps_5_0"},{"WorldStaticMixedPS","ps_5_0"},
        {"WorldWindowPS","ps_5_0"},{"WorldStaticWindowPS","ps_5_0"},
        {"WorldTubesPS","ps_5_0"},{"WorldStaticTubesPS","ps_5_0"},
        {"WorldLayeredPS","ps_5_0"},
        {"WorldLayeredKeyPS","ps_5_0"},
        {"WorldLayeredPointPS","ps_5_0"},
        {"WorldLayeredKeyCrystalsPS","ps_5_0"},
        {"WorldLayeredDayPS","ps_5_0"},
        {"WorldLayeredPointOnlyPS","ps_5_0"},
        {"WorldLayeredMixedPS","ps_5_0"},
        {"WorldLayeredWindowPS","ps_5_0"},
        {"WorldLayeredTubesPS","ps_5_0"},
        {"WorldActorPS","ps_5_0"},{"WorldInteriorPS","ps_5_0"},{"ScrollPS","ps_5_0"},{"ParticlePS","ps_5_0"}};
    // Compile independent entry points concurrently. Keep diagnostics and
    // bytecode in declaration order so the generated file is reproducible.
    std::vector<ComPtr<ID3DBlob>> blobs(std::size(stages)),errors(blobs.size());
    std::atomic<size_t> next{};
    auto compile=[&] {
        for (;;) {
            const size_t i=next.fetch_add(1,std::memory_order_relaxed);
            if (i>=blobs.size()) return;
            auto s=stages[i];
            if (FAILED(D3DCompile(source.data(),source.size(),nullptr,nullptr,nullptr,s.entry,s.profile,
                D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blobs[i],&errors[i]))) blobs[i].Reset();
        }
    };
    std::vector<std::thread> workers;
    const unsigned cores=std::thread::hardware_concurrency();
    for (unsigned i=1;i<cores && i<8;++i) workers.emplace_back(compile);
    compile();
    for (auto& worker:workers) worker.join();
    for (size_t i=0;i<blobs.size();++i) {
        if (!blobs[i]) {
            auto& error=errors[i];
            fprintf(stderr,"%s failed: %s\n",stages[i].entry,error?static_cast<char*>(error->GetBufferPointer()):"unknown");
            return 3;
        }
    }
    auto file=_wfopen(argv[2],L"wb");
    if (!file) return 4;
    auto bytes=[&](const char* name,const void* p,size_t n) {
        fprintf(file,"static const unsigned char blob_%s[]={\n",name);
        for (size_t i=0;i<n;i++)
            fprintf(file,"%u,%s",unsigned(static_cast<const unsigned char*>(p)[i]),i%32==31?"\n":"");
        fprintf(file,"};\n");
    };
    bytes("source",source.data(),source.size());
    for (size_t i=0;i<blobs.size();i++)
        bytes(stages[i].entry,blobs[i]->GetBufferPointer(),blobs[i]->GetBufferSize());
    fprintf(file,"static const Stage stages[]={\n");
    for (auto s:stages) fprintf(file,"{\"%s\",\"%s\",blob_%s,sizeof(blob_%s)},\n",s.entry,s.profile,s.entry,s.entry);
    fprintf(file,"};\n");
    bool ok=!ferror(file);
    return fclose(file)==0 && ok?0:5;
}
