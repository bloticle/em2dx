#pragma once
#include "asset_arena.hpp"
#include "vertex_decode.hpp"
#include <array>

namespace em2dx::vertex {
// Offsets are relative to the start of this VB. Nothing in the wire format
// refers to a mapped D3D resource or a pointer from the producer.
constexpr uint32_t streamTag=0x31534256;
struct Attribute { int slot,offset; unsigned type; };
struct Field { uint32_t offset,stride,type; };
struct Packet {
    Field fields[6]{}; // position, normal, uv, color, tangent, uv2
    bool valid(unsigned count,unsigned bytes,bool actor) const {
        if (!count || uint64_t(count)*(actor?56:72)!=bytes) return false;
        for (unsigned i=0;i<6;++i) {
            auto f=fields[i];
            if (!f.stride && (i==3 || i==5)) continue;
            const auto n=attr_bytes(f.type);
            if (!n || f.offset<sizeof(Packet) ||
                uint64_t(f.offset)+uint64_t(count-1)*f.stride+n>bytes || f.stride<n) return false;
        }
        return !actor || fields[4].type==D3DDECLTYPE_FLOAT4;
    }
};
static_assert(sizeof(Packet)==72);

template<class Stream>
bool encode(uint8_t* dst,unsigned count,bool actor,const Stream (&src)[8],
            const std::array<Attribute,6>& layout) {
    if (!count || count>render_ipc::kAssetDataBytes/72) return false;
    const unsigned bytes=count*(actor?56:72);
    if (!dst || bytes<sizeof(Packet)) return false;
    unsigned start[8]{},length[8]{},cursor=sizeof(Packet);
    Packet packet;
    for (unsigned i=0;i<6;++i) {
        const auto a=layout[i];
        if(a.slot<0 && (i==3 || i==5)) continue;
        if(unsigned(a.slot)>=8 || a.offset<0) return false;
        const auto& s=src[a.slot];
        if(!s.ptr || !s.stride || s.off>=s.size || unsigned(a.offset)>=s.stride ||
           attr_bytes(a.type)>s.stride-unsigned(a.offset)) return false;
        if(!start[a.slot]) {
            const auto total=uint64_t(count)*s.stride;
            const auto size=total<s.size-s.off?unsigned(total):s.size-s.off;
            if(size>bytes-cursor) return false;
            start[a.slot]=cursor;
            length[a.slot]=size;
            cursor+=size;
        }
        if(uint64_t(count-1)*s.stride+a.offset+attr_bytes(a.type)>length[a.slot]) return false;
        packet.fields[i]={start[a.slot]+unsigned(a.offset),s.stride,a.type};
    }
    if(!packet.valid(count,bytes,actor)) return false;
    // Absent tangents require a triangle-range-specific key on the producer.
    if(!actor) {
        auto a=layout[4];
        auto& s=src[a.slot];
        for(unsigned i=0;i<count;++i) {
            float t[3];
            decode_attr_f(s.ptr+s.off+a.offset+i*s.stride,a.type,false,3,t);
            if(!(t[0]*t[0]+t[1]*t[1]+t[2]*t[2]>.001f)) return false;
        }
    }
    memcpy(dst,&packet,sizeof(packet));
    for(unsigned i=0;i<8;++i) if(start[i]) memcpy(dst+start[i],src[i].ptr+src[i].off,length[i]);
    return true;
}

inline bool expand(const uint8_t* src,unsigned bytes,unsigned stride,float* dst) {
    if(!src || !dst || bytes<sizeof(Packet) || (stride!=56 && stride!=72)) return false;
    const bool actor=stride==56;
    const unsigned count=bytes/stride;
    Packet packet;
    memcpy(&packet,src,sizeof(packet));
    if(!packet.valid(count,bytes,actor)) return false;
    const auto* f=packet.fields;
    // The common actor layout has no per-vertex type decisions. Read only
    // the green channel used for ear selection, leaving tangent bits intact.
    if(actor && f[0].type==D3DDECLTYPE_FLOAT3 && f[1].type==D3DDECLTYPE_FLOAT3 &&
       f[2].type==D3DDECLTYPE_FLOAT2 && f[3].stride && f[3].type==D3DDECLTYPE_UBYTE4N) {
        for(unsigned i=0;i<count;++i,dst+=14) {
            memcpy(dst,src+f[0].offset+i*f[0].stride,12);
            memcpy(dst+3,src+f[1].offset+i*f[1].stride,12);
            memcpy(dst+6,src+f[2].offset+i*f[2].stride,8);
            const auto* t=src+f[4].offset+i*f[4].stride;
            memcpy(dst+8,t,4);
            dst[9]=float(src[f[3].offset+i*f[3].stride+1])/255.f;
            memcpy(dst+10,t+4,12);
            dst[13]=2.f;
        }
        return true;
    }
    for(unsigned i=0;i<count;++i,dst+=stride/4) {
        auto read=[&](unsigned k,int n,float* out) {
            decode_attr_f(src+f[k].offset+i*f[k].stride,f[k].type,k==1,n,out);
        };
        read(0,3,dst);
        read(1,3,dst+3);
        read(2,2,dst+6);
        dst[8]=dst[9]=dst[10]=dst[11]=1.f;
        if(f[3].stride) {
            read(3,4,dst+8);
            const auto c=f[3].type;
            if(c<=D3DDECLTYPE_FLOAT3 || c==D3DDECLTYPE_FLOAT16_2 ||
               c==D3DDECLTYPE_SHORT2 || c==D3DDECLTYPE_SHORT2N) dst[11]=1;
        }
        if(actor) {
            const auto* t=src+f[4].offset+i*f[4].stride;
            memcpy(dst+8,t,4);
            memcpy(dst+10,t+4,12);
            dst[13]=2.f;
        } else {
            dst[12]=dst[6]; dst[13]=dst[7];
            if(f[5].stride) read(5,2,dst+12);
            read(4,4,dst+14);
        }
    }
    return true;
}
}
