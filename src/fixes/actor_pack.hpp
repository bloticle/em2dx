#pragma once
#include <d3d9.h>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace em2dx::skin {
struct ActorAttribute {
    int slot, offset;
    unsigned type;
};

// The color pass stores only COLOR.g alongside the signed tangent. Check
// every source range before writing anything so other declarations and
// partial streams can still use the generic decoder, including its defaults.
template<class Stream, std::size_t N>
inline bool pack_actor(float* dst, unsigned count, unsigned stride, const Stream (&streams)[N],
                       ActorAttribute pos, ActorAttribute normal, ActorAttribute uv,
                       ActorAttribute color, ActorAttribute tangent, bool validateOnly=false) {
    if (!dst || !count || stride!=14*sizeof(float) ||
        pos.type!=D3DDECLTYPE_FLOAT3 || normal.type!=D3DDECLTYPE_FLOAT3 ||
        uv.type!=D3DDECLTYPE_FLOAT2 || color.type!=D3DDECLTYPE_UBYTE4N ||
        tangent.type!=D3DDECLTYPE_FLOAT4) return false;
    auto source=[&](ActorAttribute a, unsigned bytes)->const uint8_t* {
        if (a.slot<0 || std::size_t(a.slot)>=N || a.offset<0) return nullptr;
        const auto& s=streams[a.slot];
        if (!s.ptr || !s.stride || uint64_t(s.off)+a.offset+uint64_t(count-1)*s.stride+bytes>s.size)
            return nullptr;
        return s.ptr+s.off+a.offset;
    };
    const auto* p=source(pos,12);
    const auto* n=source(normal,12);
    const auto* u=source(uv,8);
    const auto* c=source(color,4);
    const auto* t=source(tangent,16);
    if (!p || !n || !u || !c || !t) return false;
    if (validateOnly) return true;
    const unsigned ps=streams[pos.slot].stride, ns=streams[normal.slot].stride;
    const unsigned us=streams[uv.slot].stride, cs=streams[color.slot].stride;
    const unsigned ts=streams[tangent.slot].stride;
    for (unsigned i=0;i<count;++i,dst+=14) {
        std::memcpy(dst,p+i*ps,12);
        std::memcpy(dst+3,n+i*ns,12);
        std::memcpy(dst+6,u+i*us,8);
        std::memcpy(dst+8,t+i*ts,4);
        dst[9]=float(c[i*cs+1])/255.f;
        std::memcpy(dst+10,t+i*ts+4,12);
        dst[13]=2.f;
    }
    return true;
}
}
