#pragma once
#include <string>

// Synthetic Steam v22 checkpoint fields. No retail save needed.
static std::string sample(std::string marker,unsigned time=10) {
    std::string result,chunk;
    auto put=[](std::string& dst,unsigned n,unsigned bytes=4) {
        while (bytes--) {dst+=char(n);n>>=8;}
    };
    auto block=[&](const char* tag) {
        result+=tag;put(result,1);put(result,unsigned(chunk.size()));put(result,unsigned(chunk.size()));
        result+=chunk;chunk.clear();
    };
    auto field=[&](std::string name,std::string value) {
        unsigned offset=unsigned(name.size()+5);
        put(chunk,offset+unsigned(value.size()),2);put(chunk,unsigned(chunk.size()-2)+offset,2);
        chunk+=name;chunk+='\0';chunk+=value;
        while (chunk.size()%4) chunk+='\0';
    };
    put(result,0);result+="EMAG";put(result,22);put(result,0);
    field("NumPlaythroughs",std::string(4,'\0'));block("TSRF");
    field("LoadState","state"+std::string(1,0));field("LoadCallback",std::string(1,0));
    field("MapName","scene"+std::string(1,0));
    field("PlayTime",std::string(4,char(time)));
    field("playerOnePos",marker+'\0');field("playerTwoPos",std::string(1,0));
    block("SSML");block("TSAL");
    return result;
}
