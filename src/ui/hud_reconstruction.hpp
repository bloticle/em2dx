#pragma once
#include <algorithm>
#include <xmmintrin.h>
#include <cstdint>
#include <cstring>

namespace em2dx::hud {
constexpr int extent=64, scale=4, target=extent*scale;
enum class Icon { Unknown, Portrait, Fairy, Blueprint };

// UIhud.pak, level zero of the three NiPersistentSrcTextureRendererData
// blocks. Hash only the BC3 blocks. A driver can pad each row independently.
inline Icon identify(const uint8_t* src,int pitch) {
    if (!src || pitch<256) return Icon::Unknown;
    uint64_t hash=14695981039346656037ull;
    for (int row=0;row<16;++row)
        for (int i=0;i<256;++i)
            hash=(hash^src[row*pitch+i])*1099511628211ull;
    switch (hash) {
        case 0xabf4b854282e384full: return Icon::Portrait;
        case 0x93b2edee665d8c85ull: return Icon::Fairy;
        case 0xc82573cfd6f23706ull: return Icon::Blueprint;
        default: return Icon::Unknown;
    }
}

struct Pixel {
    float b,g,r,a;
    Pixel operator*(float t) const { return {b*t,g*t,r*t,a*t}; }
    Pixel operator+(Pixel p) const { return {b+p.b,g+p.g,r+p.r,a+p.a}; }
    float luma() const { return .114f*b+.587f*g+.299f*r; }
};
struct Tile {
    Pixel pixels[extent][extent];
    // The two alpha endpoints and all six interpolants are independent of
    // the always-four-color BC3 palette. Keep coverage premultiplied while
    // filtering to avoid pulling transparent RGB into a thin bright stroke.
    void decode(const uint8_t* src,int pitch,int width=extent,int height=extent) {
        for (int y=0;y<height;y+=4) for (int x=0;x<width;x+=4) {
            const auto* block=src+y/4*pitch+x*4;
            int alpha[8]={block[0],block[1],0,0,0,0,0,255};
            int count=alpha[0]>alpha[1]?7:5;
            for (int i=1;i<count;++i)
                alpha[i+1]=((count-i)*alpha[0]+i*alpha[1])/count;
            int color[4][3]{};
            for (int i=0;i<2;++i) {
                const int v=block[8+i*2]+256*block[9+i*2];
                const int b=v&31,g=(v>>5)&63,r=v>>11;
                color[i][0]=b*8+(b>>2);
                color[i][1]=g*4+(g>>4);
                color[i][2]=r*8+(r>>2);
            }
            for (int k=0;k<3;++k) {
                color[2][k]=(2*color[0][k]+color[1][k])/3;
                color[3][k]=(color[0][k]+2*color[1][k])/3;
            }
            uint64_t bits;
            std::memcpy(&bits,block,sizeof(bits));
            bits>>=16;
            for (int i=0;i<16;++i,bits>>=3) {
                const int* c=color[(block[12+i/4]>>(2*(i%4)))&3];
                float a=float(alpha[bits&7]);
                pixels[y+i/4][x+i%4]={c[0]*a/255,c[1]*a/255,c[2]*a/255,a};
            }
        }
    }
    struct Axis {
        float cubic[4],linear[4],first[4],second[4];
        explicit constexpr Axis(float t):
            cubic{-.5f*t*(1-t)*(1-t),1+t*t*(1.5f*t-2.5f),
                  t*(.5f+t*(2-1.5f*t)),.5f*t*t*(t-1)},
            linear{0,1-t,t,0},first{t-1,-t,1-t,t},second{1-t,3*t-2,1-3*t,t} {}
    };
    static uint8_t byte(float value) {
        return uint8_t(std::clamp(value+.5f,0.f,255.f));
    }
    static void encode(Pixel p,uint8_t* out) {
        const float unpremultiply=255.f/std::max(1.f,p.a);
        out[0]=byte(p.b*unpremultiply);
        out[1]=byte(p.g*unpremultiply);
        out[2]=byte(p.r*unpremultiply);
        out[3]=byte(p.a);
    }
    void reconstruct(uint8_t* dst,int pitch) const {
        // Four adjacent output samples share the same source neighborhood.
        // Tabulate the fixed phases once. Keep both mixed-derivative
        // factors separate so the multiplication order stays unchanged.
        struct alignas(16) Weights { float cubic[4],axial[4],dx[4],dy[4]; };
        struct Kernel {
            Weights tap[scale][4][4]{};
            constexpr Kernel() {
                constexpr Axis phases[scale]={Axis(.125f),Axis(.375f),Axis(.625f),Axis(.875f)};
                for (int v=0;v<scale;++v) for (int u=0;u<scale;++u)
                    for (int j=0;j<4;++j) for (int i=0;i<4;++i) {
                        const auto& a=phases[u];
                        const auto& b=phases[v];
                        auto& k=tap[v][j][i];
                        k.cubic[u]=a.cubic[i]*b.cubic[j];
                        k.axial[u]=a.second[i]*b.linear[j]-a.linear[i]*b.second[j];
                        k.dx[u]=a.first[i];
                        k.dy[u]=b.first[j];
                    }
            }
        };
        static constexpr Kernel kernel{};
        for (int y=-1;y<extent;++y) for (int x=-1;x<extent;++x) {
            Pixel p[4][4];
            for (int j=0;j<4;++j) for (int i=0;i<4;++i)
                p[j][i]=pixels[std::clamp(y+j-1,0,extent-1)][std::clamp(x+i-1,0,extent-1)];

            // A local structure tensor follows both painted detail and
            // silhouettes. Opposing edges reinforce the orientation even
            // on very narrow strokes. Corners and low contrast areas fall
            // back continuously to the cubic kernel.
            float xx=0,yy=0,xy=0;
            for (int j=0;j<3;++j) for (int i=0;i<3;++i) {
                const Pixel d=p[j+1][i+1]+p[j][i]*-1;
                const Pixel e=p[j][i+1]+p[j+1][i]*-1;
                const float dx=d.luma()+e.luma(),dy=d.luma()-e.luma();
                const float ax=d.a+e.a,ay=d.a-e.a;
                const float w=float((i==1?2:1)*(j==1?2:1));
                xx+=w*(dx*dx+ax*ax);
                yy+=w*(dy*dy+ay*ay);
                xy+=w*(dx*dy+ax*ay);
            }
            const float gain=.18f/(xx+yy+16384.f);
            const float axial=(xx-yy)*gain,diagonal=xy*gain;
            Pixel low=p[1][1],high=p[1][1];
            for (int j=1;j<=2;++j) for (int i=1;i<=2;++i) {
                const Pixel q=p[j][i];
                low={std::min(low.b,q.b),std::min(low.g,q.g),std::min(low.r,q.r),std::min(low.a,q.a)};
                high={std::max(high.b,q.b),std::max(high.g,q.g),std::max(high.r,q.r),std::max(high.a,q.a)};
            }
            const __m128 ax=_mm_set1_ps(axial),diag=_mm_set1_ps(diagonal);
            const __m128 lo=_mm_set_ps(low.a,low.r,low.g,low.b);
            const __m128 hi=_mm_set_ps(high.a,high.r,high.g,high.b);
            const int ox=x*scale+scale/2;
            // A uniform cell clamps every phase to exactly the same pixel.
            if (_mm_movemask_ps(_mm_cmpeq_ps(lo,hi))==15) {
                uint8_t flat[4];
                encode(low,flat);
                for (int v=0;v<scale;++v) {
                    const int oy=y*scale+scale/2+v;
                    if (unsigned(oy)>=target) continue;
                    for (int u=0;u<scale;++u) if (unsigned(ox+u)<target)
                        std::memcpy(dst+oy*pitch+(ox+u)*4,flat,4);
                }
                continue;
            }
            for (int v=0;v<scale;++v) {
                const int oy=y*scale+scale/2+v;
                if (unsigned(oy)>=target) continue;
                __m128 b{},g{},r{},a{};
                for (int j=0;j<4;++j) for (int i=0;i<4;++i) {
                    const auto& k=kernel.tap[v][j][i];
                    const auto mixed=_mm_mul_ps(_mm_mul_ps(diag,_mm_load_ps(k.dx)),_mm_load_ps(k.dy));
                    const auto w=_mm_sub_ps(_mm_sub_ps(_mm_load_ps(k.cubic),_mm_mul_ps(ax,_mm_load_ps(k.axial))),mixed);
                    b=_mm_add_ps(b,_mm_mul_ps(_mm_set1_ps(p[j][i].b),w));
                    g=_mm_add_ps(g,_mm_mul_ps(_mm_set1_ps(p[j][i].g),w));
                    r=_mm_add_ps(r,_mm_mul_ps(_mm_set1_ps(p[j][i].r),w));
                    a=_mm_add_ps(a,_mm_mul_ps(_mm_set1_ps(p[j][i].a),w));
                }
                _MM_TRANSPOSE4_PS(b,g,r,a);
                const __m128 samples[]={b,g,r,a};
                for (int u=0;u<scale;++u) {
                    if (unsigned(ox+u)>=target) continue;
                    const auto clipped=_mm_min_ps(hi,_mm_max_ps(lo,samples[u]));
                    Pixel q;
                    std::memcpy(&q,&clipped,sizeof(q));
                    encode(q,dst+oy*pitch+(ox+u)*4);
                }
            }
        }
    }
};
} // namespace em2dx::hud
