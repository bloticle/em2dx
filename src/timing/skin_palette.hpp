#pragma once

// Gamebryo's PC NiCalculateBoneMatricesKernel. A NiTransform occupies 13
// packed floats: a row-major rotation, a translation and a uniform scale.
// Keep the two NiTransform products separate. Folding either scale into the
// rotation early changes the rounding on the character's skinning palette.
#include <cstdint>
#include <cstring>
#include <emmintrin.h>

namespace em2dx::palette {

struct Transform {
    float r[9], t[3], scale;
};
static_assert(sizeof(Transform)==52);

inline bool overlap(const void* a, size_t na, const void* b, size_t nb) {
    const auto x=reinterpret_cast<uintptr_t>(a);
    const auto y=reinterpret_cast<uintptr_t>(b);
    return x<=y ? y-x<na : x-y<nb;
}

// Do not reorder any reads when the engine aliases buffers. In particular,
// bone world transforms can be individually allocated and only 4-byte aligned.
inline bool separate(const Transform* root, const Transform* const* worlds,
                     const Transform* binds, const float* output, unsigned count) {
    if (!count || count>1024 || !root || !worlds || !binds || !output) return false;
    size_t bytes=count*12*sizeof(float);
    if (overlap(root,sizeof(*root),output,bytes) ||
        overlap(worlds,count*sizeof(*worlds),output,bytes) ||
        overlap(binds,count*sizeof(*binds),output,bytes)) return false;
    for (unsigned i=0;i<count;++i)
        if (!worlds[i] || overlap(worlds[i],sizeof(Transform),output,bytes)) return false;
    return true;
}

enum class Precision { Native, Single, Double };

inline Precision precision() {
#if defined(_M_IX86)
    unsigned short control;
    __asm fnstcw control
    // Only match round-to-nearest with masked exceptions in both units.
    if ((control&0xc3f)!=0x3f || (_mm_getcsr()&0x7f80)!=0x1f80) return Precision::Native;
    if ((control&0x300)==0) return Precision::Single;
    if ((control&0x300)==0x200) return Precision::Double;
#endif
    return Precision::Native;
}

inline __m128 pack(const Transform& x, unsigned i) {
    const auto* row=x.r+3*i;
    return _mm_set_ps(x.t[i],row[2],row[1],row[0]);
}

template<int Lane>
inline __m128 splat(__m128 x) {
    return _mm_shuffle_ps(x,x,_MM_SHUFFLE(Lane,Lane,Lane,Lane));
}

inline __m128d pairdot(__m128 left,__m128 x,__m128 y,__m128 z) {
    auto u=_mm_mul_pd(_mm_cvtps_pd(splat<0>(left)),_mm_cvtps_pd(x));
    auto v=_mm_mul_pd(_mm_cvtps_pd(splat<1>(left)),_mm_cvtps_pd(y));
    auto w=_mm_mul_pd(_mm_cvtps_pd(splat<2>(left)),_mm_cvtps_pd(z));
    return _mm_add_pd(_mm_add_pd(u,v),w);
}

template<bool Wide>
inline __m128 product(__m128 left,__m128 x,__m128 y,__m128 z) {
    if constexpr (Wide) {
        // x87 PC=53 retains all three products and both sums in double
        // precision until the matrix element is stored to a float.
        auto low=pairdot(left,x,y,z);
        auto high=pairdot(left,_mm_movehl_ps(x,x),_mm_movehl_ps(y,y),_mm_movehl_ps(z,z));
        return _mm_movelh_ps(_mm_cvtpd_ps(low),_mm_cvtpd_ps(high));
    } else {
        auto u=_mm_mul_ps(splat<0>(left),x);
        auto v=_mm_mul_ps(splat<1>(left),y);
        auto w=_mm_mul_ps(splat<2>(left),z);
        return _mm_add_ps(_mm_add_ps(u,v),w);
    }
}

inline __m128 translation(__m128 rotation,__m128 value) {
    const auto mask=_mm_castsi128_ps(_mm_set_epi32(-1,0,0,0));
    return _mm_or_ps(_mm_andnot_ps(mask,rotation),_mm_and_ps(mask,value));
}

template<bool Wide>
inline __m128 compose(__m128 left,const Transform& right,float scale) {
    const auto row=product<Wide>(left,pack(right,0),pack(right,1),pack(right,2));
    // Multiplication and addition round separately, just as 00414930
    // stores and reloads the scaled translation before adding the origin.
    auto moved=_mm_add_ps(_mm_mul_ps(row,_mm_set1_ps(scale)),left);
    return translation(row,moved);
}

inline bool finiteRows(__m128 a,__m128 b,__m128 c) {
    auto mask=_mm_set1_epi32(0x7f800000);
    auto bad=[&](const __m128 v) {
        return _mm_cmpeq_epi32(_mm_and_si128(_mm_castps_si128(v),mask),mask);
    };
    return !_mm_movemask_epi8(_mm_or_si128(_mm_or_si128(bad(a),bad(b)),bad(c)));
}
inline bool finiteMatrix(const float* p) {
    return finiteRows(_mm_loadu_ps(p),_mm_loadu_ps(p+4),_mm_loadu_ps(p+8));
}

template<bool Wide>
__declspec(noinline) bool compute(const Transform* root,const Transform* const* worlds,
                                   const Transform* binds,float* output,unsigned count) {
    const auto x=pack(*root,0),y=pack(*root,1),z=pack(*root,2);
    for (unsigned i=0;i<count;++i) {
        const auto& w=*worlds[i];
        const auto& b=binds[i];
        float scale=root->scale*w.scale;
        const auto finalScale=_mm_set1_ps(scale*b.scale);
        auto row=[&](__m128 r) {
            auto first=compose<Wide>(r,w,root->scale);
            auto second=compose<Wide>(first,b,scale);
            return translation(_mm_mul_ps(second,finalScale),second);
        };
        auto a=row(x), e=row(y), c=row(z);
        if (!finiteRows(a,e,c)) return false;
        _mm_storeu_ps(output+12*i,a);
        _mm_storeu_ps(output+12*i+4,e);
        _mm_storeu_ps(output+12*i+8,c);
    }
    return true;
}

// Each worker proves its active precision mode against actual game calls.
// The original always produces the visible output on comparison frames.
// Only nonoverlapping, finite palettes may bypass it on subsequent calls.
struct Audit {
    static constexpr unsigned startup=128;
    unsigned calls{}, samples{}, matrices{};
    int64_t nativeTicks{}, fastTicks{};
    bool mismatch{};
    bool sample() {
        return samples<startup || (++calls%2048)==0;
    }
    bool report() const { return samples==startup || samples==startup+32 || mismatch; }
};
inline bool calculate(Precision mode,const Transform* root,const Transform* const* worlds,
                      const Transform* binds,float* output,unsigned count) {
    // Worker threads may flush denormals even though x87 preserves them.
    // Restore the thread's control word after this call.
    const unsigned csr=_mm_getcsr();
    if (csr&0x8040) _mm_setcsr(csr&~0x8040u);
    bool ok=mode==Precision::Double ? compute<true>(root,worlds,binds,output,count) :
                                     compute<false>(root,worlds,binds,output,count);
    if (csr&0x8040) _mm_setcsr(csr);
    return ok;
}

template<class Native,class Clock>
__declspec(noinline) bool compare(Audit& audit, Precision mode,const Transform* root,
                                 const Transform* const* worlds,const Transform* binds,
                                 float* output,unsigned count,Native native,Clock clock) {
    // 12 KiB only on comparison frames. Larger blocks stay native.
    alignas(16) float scratch[256*12];
    if (count>256) { native(); return false; }
    const auto start=clock();
    native();
    const auto middle=clock();
    const bool valid=calculate(mode,root,worlds,binds,scratch,count);
    const auto end=clock();
    if (!valid) return false;
    ++audit.samples;
    audit.matrices+=count;
    audit.nativeTicks+=middle-start;
    audit.fastTicks+=end-middle;
    audit.mismatch=std::memcmp(output,scratch,count*12*sizeof(float))!=0;
    return true;
}
} // namespace em2dx::palette
