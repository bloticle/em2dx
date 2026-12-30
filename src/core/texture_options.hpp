#pragma once
#include <cstdint>
#include <windows.h>

namespace em2dx {
struct TextureOptions {
    static constexpr unsigned modes[]={0,1,2,3};
    static constexpr unsigned caches[]={128,256,320,512,768,1024};
    static constexpr unsigned rates[]={256,512,1024,2048};
    unsigned mode=3,cacheMiB=320,workKi=1024;
    bool operator==(const TextureOptions&) const =default;
    bool includes(bool actor) const {return (mode&(actor?1u:2u))!=0;}
    uint64_t budget() const {return uint64_t(cacheMiB)<<20;}
    unsigned texels() const {return workKi<<10;}
    static TextureOptions read(const wchar_t* path) {
        TextureOptions t;
        auto read=[&](const wchar_t* key,unsigned& dest,const auto& choices) {
            const unsigned n=GetPrivateProfileIntW(L"Textures",key,dest,path);
            for(auto choice:choices) if(choice==n) dest=n;
        };
        read(L"Upscale",t.mode,modes);
        read(L"CacheMiB",t.cacheMiB,caches);
        read(L"WorkKi",t.workKi,rates);
        return t;
    }
};
}
