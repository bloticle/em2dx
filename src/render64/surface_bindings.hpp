#pragma once
#include "render_ipc.hpp"
#include "scene_palette.hpp"
#include "ink_ribbons.hpp"
#include "crystal_lights.hpp"
#include "fluid_lights.hpp"
#include <d3d12.h>
#include <DirectXMath.h>
#include <cmath>
#include <cstring>

namespace em2dx::render64::bindings {
using DirectX::XMFLOAT4;
using DirectX::XMFLOAT4X4;
constexpr UINT textureCount=7;
// One list for the visible scene, independent of which mesh supplied a light.
// Keep the strongest directional source in slot zero for contact tracing.
struct WorldEmitter {
    XMFLOAT4 vector{},energy{},falloff{},cone{};

    // Keep identity separate from the cone, range and attenuation.
    uint32_t node{},reserved[3]{};
    bool packed_node() const { return node && (vector.w==5 || vector.w==6); }
    bool has_node() const { return node!=0; }
    bool same_node(const WorldEmitter& b) const {
        return node && node==b.node &&
            (vector.w==2 || vector.w==5)==(b.vector.w==2 || b.vector.w==5);
    }
    void clear_node() { node=0; }
    static WorldEmitter from_prop(const render_ipc::SceneDrawCmd& dc,unsigned index) {
        WorldEmitter e{};
        uint32_t id=0;
        if (index==0) {
            const auto& h=dc.surface.harmonics;
            const auto& c=dc.surface.lights[3];
            e={{h[0][3],h[1][3],h[2][3],5},
               {c.vector[3],c.color[3],c.attenuation[3],0},
               {h[3][3],h[4][3],h[5][3],h[6][3]}};
            id=dc.surface.prop_point_id();
        } else {
            const auto& p=dc.spot[index-1];
            e={{p.position[0],p.position[1],p.position[2],6},
               {p.color[0],p.color[1],p.color[2],p.position[3]},
               {p.attenuation[0],p.attenuation[1],p.attenuation[2],p.attenuation[3]},
               {p.direction[0],p.direction[1],p.direction[2],p.direction[3]}};
            id=p.node_id();
        }
        e.node=id;
        return e;
    }
    static WorldEmitter from_native(const render_ipc::SceneLight& l,render_ipc::NativeCone c={}) {
        WorldEmitter e{{l.vector[0],l.vector[1],l.vector[2],l.vector[3]},
                       {l.color[0],l.color[1],l.color[2],0},
                       {l.attenuation[0],l.attenuation[1],l.attenuation[2],0}};
        if (e.vector.w==2 || e.vector.w==4) e.node=l.node_id();
        if (e.vector.w==4) {
            const auto* d=c.direction;
            float n2=d[0]*d[0]+d[1]*d[1]+d[2]*d[2];
            if (n2>.000001f && std::isfinite(n2) && c.outer>=-1 && c.outer<=1 &&
                c.inner>=c.outer && c.inner<=1) {
                const float inv=1.f/std::sqrt(n2);
                const float width=c.inner-c.outer;
                e.cone={d[0]*inv,d[1]*inv,d[2]*inv,1.f/(width>.0001f?width:.0001f)};
                e.energy.w=c.outer;
                e.falloff.w=(c.exponent>0 && std::isfinite(c.exponent))?c.exponent:1.f;
            }
        }
        return e;
    }
};
enum class SceneryLights : unsigned { General, Key, Point, KeyCrystals, Day, PointOnly, Mixed, Window, Tubes, Count };
struct WorldLighting {
    XMFLOAT4X4 clip{},inverse{};
    // Key, seven selected sources and up to seven outgoing crossfade tails.
    WorldEmitter sources[15]{};
    XMFLOAT4 eye{}; // w = inverse projection valid
    XMFLOAT4 ambient{};
    XMFLOAT4X4 lightClip{};
    // Keep the existing register layout. Three upright glass planes, then
    // the optional annular furnace and one spare row. Extents are half sizes.
    struct Aperture { XMFLOAT4 center,normal; } windows[3]{};
    XMFLOAT4 furnace{},spare{};
    // HLSL scalar arrays use one register per element. A fixed component
    // avoids dynamic swizzling in the per-pixel light loop.
    struct Intensity { float value=1, pad[3]{}; } intensity[15]{};

    // Specialize only after all per-view sources, including fade tails,
    // retained fixtures and surface effects, have been collected.
    SceneryLights specialize(SceneryLights mode, unsigned fluids, bool ordinaryTubes=false) const {
        const bool scenery=sources[0].reserved[1] || sources[0].reserved[2];
        if (windows[0].center.w>0) {
            if (!fluids && !scenery && !furnace.x) return SceneryLights::Window;
            return SceneryLights::General;
        }
        if (furnace.x>0)
            return mode==SceneryLights::Point ? mode : SceneryLights::General;
        if (fluids) {
            if (mode==SceneryLights::General && ordinaryTubes) return SceneryLights::Tubes;
            return mode;
        }
        if (mode==SceneryLights::General) return SceneryLights::Mixed;
        if (mode==SceneryLights::Key)
            return scenery ? SceneryLights::KeyCrystals : SceneryLights::Day;
        if (mode==SceneryLights::Point) return SceneryLights::PointOnly;
        return mode;
    }
    // The mask builder stops at the first empty slot. Include retiring lights.
    SceneryLights sceneryLights() const {
        const auto& key=sources[0];
        if (key.vector.w!=3 || !(key.cone.w>=0)) return SceneryLights::General;
        if (sources[1].vector.w==0 && !key.reserved[0]) return SceneryLights::Key;
        if (key.reserved[1] || key.reserved[2]) return SceneryLights::General;
        for (unsigned i=1;i<15 && sources[i].vector.w;++i)
            if (sources[i].vector.w!=5) return SceneryLights::General;
        return SceneryLights::Point;
    }
};
static_assert(sizeof(WorldLighting)==1792);

// Intersect three world-axis slabs and one radial shell in the material
// shader. Each component has 15 direct bits and 15 independent air bits.
// Keep these GPU lookup tables out of the temporal light history.
struct WorldClusters {
    uint32_t mask[64][4]{};

    explicit WorldClusters(const WorldLighting& scene,bool coherent) {
        for (unsigned i=0;i<15 && scene.sources[i].vector.w;++i) {
            const auto& e=scene.sources[i];
            const auto& p=e.vector;
            const bool baked=e.cone.w<0;
            const bool finite=baked || p.w>=5;
            const float range=baked?.60f*e.falloff.w:e.falloff.w+5.f;
            const float x=p.x-scene.eye.x,y=p.y-scene.eye.y,z=p.z-scene.eye.z;
            const float center[]={x,y,z,sqrtf(x*x+y*y+z*z)};
            const bool bound=finite && coherent && std::isfinite(center[3]) &&
                             std::isfinite(range) && range>=1;
            // Unbounded lights and mixed cameras retain the full light set.
            // Edge bins extend to infinity. Include a margin for rounding
            // at the radius cutoff and at slab boundaries.
            for (unsigned axis=0;axis<4;++axis) {
                const float c=center[axis];
                // Air scatter is a segment vs. a six-unit sphere. Its
                // direction lies inside the tangent cone from the eye.
                // Bound each component over that cone. If an axis itself
                // is inside, the extremum is the pole, not the rim.
                float low=-1,high=1;
                if (baked && bound && axis<3 && center[3]>6.01f) {
                    const float sine=6.01f/center[3];
                    const float cosine=sqrtf(1-sine*sine);
                    const float a=c/center[3];
                    const float extent=sine*sqrtf(std::max(0.f,1-a*a));
                    if (a>-cosine) low=a*cosine-extent-.001f;
                    if (a<cosine) high=a*cosine+extent+.001f;
                }
                for (unsigned j=0;j<64;++j) {
                    const float start=float(j*2)-(axis==3?0.f:64.f);
                    const float lo=j?start-.125f:-FLT_MAX;
                    const float hi=j<63?start+2.125f:FLT_MAX;
                    if (!bound || (lo<=c+range && hi>=c-range))
                        mask[j][axis]|=1u<<i;
                    // The upper bits use direction bins on XYZ, distance
                    // on W. Never clip the ray past the far side of a lamp.
                    const float dir=float(j)/32.f-1;
                    if (baked && (!bound || (axis==3 ? hi>=c-6 : dir<=high && dir+1.f/32>=low)))
                        mask[j][axis]|=1u<<(i+16);
                }
            }
        }
    }
};
static_assert(sizeof(WorldClusters)==1024);
struct WorldPalette {
    XMFLOAT4 key{},sky{},bounce{},haze{},pool{},accent{};
    static XMFLOAT4 color(uint32_t rgb,float w=0) {
        return {float(rgb>>16)/255.f,float((rgb>>8)&255)/255.f,float(rgb&255)/255.f,w};
    }
    explicit WorldPalette(uint32_t flags) {
        if (auto p=art::location(flags)) {
            key=color(p->key,1); sky=color(p->sky);
            bounce=color(p->bounce); haze=color(p->haze,1.f/p->depth);
            pool={p->x,p->y,p->z,p->radius}; accent=color(p->accent,p->name=="ftl_floatgraveyard"?1.f:0.f);
        }
    }
};
static_assert(sizeof(WorldPalette)==96);
// One bit per 32-light page. Collapse the same masks the shader reads,
// including saturated border bins. Keep the fine and radial masks unchanged.
struct LightPages {
    uint16_t mask[32][16][16]{};
    template<class Read>
    void add(unsigned bit, Read read) {
        uint32_t a[16]{}, b[16]{}, c[32]{};
        for(unsigned i=0;i<64;++i) {
            a[i/4]|=read(0,i); b[i/4]|=read(1,i); c[i/2]|=read(2,i);
        }
        for(unsigned z=0;z<32;++z) if(c[z]) {
            for(unsigned y=0;y<16;++y) {
                const auto col=b[y]&c[z];
                if(!col) continue;
                for(unsigned x=0;x<16;++x)
                    if(a[x]&col) mask[z][y][x]|=uint16_t(1u<<bit);
            }
        }
    }
    LightPages(const WorldFluids& lights,const WorldCrystals& gems,unsigned count) {
        for(unsigned p=0;p*32<lights.count;++p)
            add(p,[&](unsigned axis,unsigned i){return lights.bins[p][i][axis];});
        for(unsigned p=0;p<4 && p*32<count;++p)
            add(8+p,[&](unsigned axis,unsigned i){return gems.bins[axis][i][p];});
    }
};
constexpr UINT64 pageOffset=sizeof(WorldLighting)+sizeof(WorldClusters)+sizeof(WorldCrystals)+sizeof(WorldFluids)+sizeof(WorldPalette)+sizeof(ink::Strip);
constexpr UINT64 worldLightBytes=(pageOffset+sizeof(LightPages)+255ull)&~255ull;
static_assert(worldLightBytes<=65536);

struct alignas(256) FrameCBData {
    XMFLOAT4X4 view_proj;
    XMFLOAT4 camera_pos;
    XMFLOAT4 sun_dir;
    XMFLOAT4 sun_color;
    float time;
    UINT features;
    float _pad[2];
    float ear_rows[6][4];
    em2dx::render_ipc::PropSpot spot[3];
};

struct alignas(256) DrawCBData {
    XMFLOAT4X4 world;
    float toon_state;
    uint32_t material_kind;
    float _pad[2];
    em2dx::render_ipc::SceneSurface surface{};
};

// Stage 2 of AlphaStencil. The bridge stores D3D9 filter/address enums
// in a material-specific row, without changing the draw packet layout.
inline D3D12_SAMPLER_DESC cutout_sampler(const float* row) {
    D3D12_SAMPLER_DESC d{};
    d.AddressU=d.AddressV=d.AddressW=D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    d.MaxLOD=D3D12_FLOAT32_MAX;
    d.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
    d.Filter=D3D12_FILTER_ANISOTROPIC;
    d.MaxAnisotropy=16;
    if (!row || row[2]==0) return d;
    UINT minify=3,mag=2,mip=2;
    if (row[2]==6) {
        UINT bits=UINT(row[1]);
        auto address=[](UINT v) {
            return D3D12_TEXTURE_ADDRESS_MODE(v>=1 && v<=5?v:1);
        };
        d.AddressU=address(bits&7);
        d.AddressV=address((bits>>3)&7);
        minify=(bits>>6)&3;
        mag=(bits>>8)&3;
        mip=(bits>>10)&3;
        d.MinLOD=float((bits>>12)&15);
        d.MaxAnisotropy=1+((bits>>16)&15);
        d.MipLODBias=std::isfinite(row[3])?fminf(15.99f,fmaxf(-16.f,row[3])):0;
        UINT color=0;
        memcpy(&color,row,sizeof(color));
        for (UINT i=0;i<4;++i) d.BorderColor[i]=float((color>>(i==3?24:16-i*8))&255)/255;
    } else {
        // Older captures stored only clamp/mirror flags and filter family.
        UINT flags=UINT(row[0]), mode=UINT(row[2]);
        d.AddressU=(flags&32)?D3D12_TEXTURE_ADDRESS_MODE_MIRROR:(flags&1)?D3D12_TEXTURE_ADDRESS_MODE_CLAMP:d.AddressU;
        d.AddressV=(flags&64)?D3D12_TEXTURE_ADDRESS_MODE_MIRROR:(flags&2)?D3D12_TEXTURE_ADDRESS_MODE_CLAMP:d.AddressV;
        minify=(flags&4)||mode==3?1:mode==1?3:2;
        mag=(flags&8)||mode==3?1:2;
        mip=(flags&16)||mode==4?0:mode==3||mode==5?1:2;
    }
    // With D3DTEXF_NONE the D3D9 prepass stays at level zero even
    // when MAXMIPLEVEL from a previous draw is still set.
    if (!mip) d.MaxLOD=d.MinLOD=0;
    if (minify!=3 && mag!=3) {
        d.MaxAnisotropy=1;
        d.Filter=D3D12_FILTER((minify==2?16:0)|(mag==2?4:0)|(mip==2?1:0));
    }
    return d;
}

inline D3D12_SAMPLER_DESC projection_sampler(uint32_t pair,unsigned stage,render_ipc::MaskSampling extra={}) {
    const bool packed=(pair&0x80008000u)!=0;
    const unsigned s=(pair>>(stage?(packed?16:8):0))&0xffff;
    if (!(s&0x8000) && !(s&127)) return cutout_sampler(nullptr);
    unsigned bits;
    if (s&0x8000) {
        bits=(s&255)|((s&256?1u:2u)<<8)|(((s>>9)&3)<<10)|(((s>>11)&15)<<16);
    } else {
        const unsigned u=s&32?2:s&1?3:1,v=s&64?2:s&2?3:1;
        bits=u|(v<<3)|((s&4?1u:2u)<<6)|((s&8?1u:2u)<<8)|((s&16?0u:2u)<<10);
    }
    bits|=(extra.level&15u)<<12;
    float row[]={0,float(bits),6,extra.bias};
    memcpy(row,&extra.border,4);
    return cutout_sampler(row);
}

inline D3D12_STATIC_SAMPLER_DESC field_sampler(D3D12_STATIC_SAMPLER_DESC volume) {
    volume.ShaderRegister=11;
    volume.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    volume.AddressW=volume.AddressU=volume.AddressV=D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    volume.BorderColor=D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
    return volume;
}

inline void init_samplers(D3D12_STATIC_SAMPLER_DESC (&samplers)[8],UINT anisotropy=16) {
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = anisotropy==1?D3D12_FILTER_MIN_MAG_MIP_LINEAR:D3D12_FILTER_ANISOTROPIC;
    sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sampler.MaxAnisotropy = anisotropy;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    sampler.ShaderRegister = 0;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    // Keep s0 and s1 stable for the existing shaders. Reflections also
    // use independent U/V address modes and a point-filtered bank.
    for (UINT i=0;i<8;++i) {
        auto& s=samplers[i];
        s=sampler;
        s.ShaderRegister=i;
        if ((i&3)==1 || (i&3)==2) s.AddressU=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        if ((i&3)==1 || (i&3)==3) s.AddressV=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        if (i>=4) {
            s.MaxAnisotropy=1;
            s.Filter=D3D12_FILTER_MIN_MAG_MIP_POINT;
        }
    }
}
}
