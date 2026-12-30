#include "../fixes/fragment_shaders.hpp"
#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>

// Use the same source and flags as fragment_check.py. Only open the
// generated header when every compositor entry point compiled.
int main(int argc,char** argv) {
    if (argc!=3) return 1;
    std::ifstream file(argv[1]);
    std::set<std::string> entries;
    for (std::string line;std::getline(file,line);) {
        if (line.find("fragment_source[")!=std::string::npos) break;
        auto pos=line.find("return \"");
        if (pos==std::string::npos) continue;
        pos+=8;
        entries.insert(line.substr(pos,line.find('"',pos)-pos));
    }
    if (entries.empty()) return 1;
    entries.insert("positionOnlyVS");
    for (auto pair:em2dx::scene::stagePairs) entries.insert(pair.entry);
    std::ostringstream header;
    header<<"static const DWORD* fragment_code(std::string_view entry) {\n";
    using namespace em2dx::scene;
    for (const auto& entry:entries) {
        Microsoft::WRL::ComPtr<ID3DBlob> code,errors;
        if (FAILED(D3DCompile(fragment_source,sizeof(fragment_source)-1,nullptr,nullptr,nullptr,
                              entry.c_str(),(entry.size()>=2 && entry.substr(entry.size()-2)=="VS")?"vs_3_0":"ps_3_0",0,0,&code,&errors))) {
            std::cerr<<entry<<": "<<(errors?static_cast<const char*>(errors->GetBufferPointer()):"compile failed")<<"\n";
            return 1;
        }
        header<<"if(entry==\""<<entry<<"\") {\nstatic constexpr DWORD words[]={";
        auto words=static_cast<const DWORD*>(code->GetBufferPointer());
        for (size_t i=0;i<code->GetBufferSize()/sizeof(DWORD);++i) {
            if (i%12==0) header<<"\n";
            header<<words[i]<<"u,";
        }
        header<<"\n}; return words; }\n";
    }
    header<<"return nullptr; }\n";
    std::ofstream out(argv[2]);
    out<<header.str();
    out.close();
    if (!out) return 1;
    std::cout<<"Embedded "<<entries.size()<<" compositor shaders\n";
}
