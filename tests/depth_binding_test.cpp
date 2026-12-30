// Standalone Win32 regression. See check_depth_binding.py for inputs.
#include "../src/fixes/depth_binding.hpp"
#include "../src/fixes/retail_shaders.hpp"
#include "../src/fixes/fragment_shaders.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <fcntl.h>
#include <io.h>

using namespace em2dx::scene;

static unsigned readCount() {
    unsigned count;
    if (fread(&count,4,1,stdin)!=1 || count>1024*1024) std::exit(2);
    return count;
}
static std::string readCode() {
    std::string code(readCount(),0);
    if (code.empty() || fread(code.data(),1,code.size(),stdin)!=code.size()) std::exit(2);
    return code;
}

int main() {
    _setmode(_fileno(stdin),_O_BINARY);
    const unsigned count=readCount();
    const auto generated=readCode();
    unsigned accepted=0,mutations=0;
    for (unsigned i=0;i<count;++i) {
        const bool expected=readCount()!=0;
        auto code=readCode();
        const uint64_t id=instruction_id(code);
        const auto file=shader_name(code);
        const char* kernel=fragment_entry(id);
        const bool reuse=kernel && depthCandidate(id,file,kernel,paired_pixel(id)) &&
            sameDepthProgram(code,generated);
        if (reuse!=expected) {
            fprintf(stderr,"Unexpected routing at PS %u, id %llx\n",i,id);
            return 3;
        }
        if (!reuse) continue;
        if (depthCandidate(id,file,kernel,true) || depthCandidate(id,file,"maskedDepth",false)) return 4;
        ++accepted;
        // Mutate every executable bit separately, including declarations and alpha.
        const auto first=code.size()-depthInstructions(code).size();
        for (size_t j=first;j<code.size();++j) for (int bit=1;bit<=128;bit*=2) {
            code[j]^=char(bit);
            if (sameDepthProgram(code,generated)) return 5;
            code[j]^=char(bit);
            ++mutations;
        }
        for (size_t j=0;j<code.size();++j)
            if (sameDepthProgram(std::string_view(code).substr(0,j),generated)) return 6;
        for (unsigned j:{0u,4u,6u,8u}) {
            code[j]^=1;
            if (sameDepthProgram(code,generated)) return 7;
            code[j]^=1;
        }
    }
    if (accepted!=1 || depthControlBlock(0,true,false)) return 8;
    for (unsigned i=1;i<=1200;++i) {
        const unsigned phase=(i-1)%120;
        if (depthControlBlock(i,true,false)!=(phase>=30 && phase<90) ||
            depthControlBlock(i,false,false) || !depthControlBlock(i,true,true)) return 9;
    }
    printf("%u PS programs, %u eligible, %u modified instruction bits rejected, 1200 ABBA frames passed\n",
        count,accepted,mutations);
    return 0;
}
