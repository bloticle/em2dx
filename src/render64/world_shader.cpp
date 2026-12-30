#include "world_shader.hpp"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
namespace {
struct Stage { const char* entry; const char* profile; const unsigned char* data; size_t size; };
#include "world_bytecode.inc"
}
HRESULT world_shader(const wchar_t* path,const char* entry,const char* profile,ID3DBlob** out,ID3DBlob** error) {
    std::ifstream stream(path,std::ios::binary);
    std::string source((std::istreambuf_iterator<char>(stream)),{});
    if (source.size()==sizeof(blob_source) && !memcmp(source.data(),blob_source,source.size())) {
        for (auto& stage:stages) if (!strcmp(entry,stage.entry) && !strcmp(profile,stage.profile)) {
            HRESULT hr=D3DCreateBlob(stage.size,out);
            if (SUCCEEDED(hr)) {
                memcpy((*out)->GetBufferPointer(),stage.data,stage.size);
                printf("NI_BYTECODE: %s embedded\n",entry);
            }
            return hr;
        }
    }
    return D3DCompileFromFile(path,nullptr,D3D_COMPILE_STANDARD_FILE_INCLUDE,
        entry,profile,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,out,error);
}
