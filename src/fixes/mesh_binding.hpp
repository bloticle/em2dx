#pragma once
#include <cstdint>

namespace em2dx::scene {
// D3D9 A4R4G4B4 stores B in the low nibble. Duplicate each nibble
// to preserve the normalized endpoints and every intermediate value.
inline void unpack_argb4444(uint8_t* dst,const uint8_t* src,unsigned width) {
    for (unsigned x=0;x<width;++x) {
        const unsigned lo=src[2*x],hi=src[2*x+1];
        dst[4*x]=uint8_t((lo&15)*17);
        dst[4*x+1]=uint8_t((lo>>4)*17);
        dst[4*x+2]=uint8_t((hi&15)*17);
        dst[4*x+3]=uint8_t((hi>>4)*17);
    }
}

// A declaration describes the attributes, never the buffer currently supplying
// them. Include the resource lifetime tag and byte layout of each used stream.
struct MeshBinding {
    uint64_t key;
    bool dynamicVertex;
    bool dynamicIndex;

    void mix(uint32_t value) {
        key=(key^value)*1099511628211ull;
    }
    void stream(uint32_t slot,uint32_t resource,uint32_t offset,uint32_t stride,bool dynamic) {
        mix(slot);
        mix(resource);
        mix(offset);
        mix(stride);
        dynamicVertex|=dynamic;
    }
    bool reusable(bool streamed) const {
        return !streamed && !dynamicVertex && !dynamicIndex;
    }
};
}
