#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cfloat>
#include <emmintrin.h>
#include <vector>

namespace em2dx::render64 {

// Only for rigid, indexed triangle lists in the solid field pass. Blocks
// never split a triangle and their indices stay in the original GPU buffer.
class FieldRanges {
    struct Box { float lo[3], hi[3]; };
    static constexpr unsigned block=256*3;
    std::vector<Box> boxes_;
    unsigned length_{};

    // Project an object-space interval onto each world axis. Include the
    // maximum half-cell shift of the snapped origin (0.375 and 0.75), plus
    // a guard for float rounding, especially when the transform cancels
    // large local coordinates. A non-finite input cannot prove separation.
    static int grids(const Box& box,const float* world,const float* eye) {
        float gap=0;
        for (int i=0;i<3;++i) {
            const float offset=world[12+i];
            float lo=offset,hi=offset,scale=std::abs(offset)+std::abs(eye[i]);
            for (int j=0;j<3;++j) {
                float a=world[4*j+i]*box.lo[j], b=world[4*j+i]*box.hi[j];
                lo+=(std::min)(a,b);
                hi+=(std::max)(a,b);
                scale+=(std::max)(std::abs(a),std::abs(b));
            }
            if (!std::isfinite(scale)) return 2;
            gap=(std::max)(gap,(std::max)(lo-eye[i],eye[i]-hi)-scale*.000002f);
        }
        return gap>24.76f?0:gap>12.38f?1:2;
    }
public:
    void build(const uint8_t* vb,unsigned vertices,unsigned stride,
               const uint8_t* ib,unsigned count,bool wide) {
        boxes_.clear();
        length_=0;
        if (!vb || !ib || stride<12 || count<2*block || count%3) return;
        boxes_.reserve((count-1)/block+1);
        // Build one box in registers per block. The fourth lane of a
        // padded vertex is an unrelated attribute, never a coordinate.
        auto scan=[&](auto tag) {
            using Index=decltype(tag);
            const auto exponent=_mm_set1_epi32(0x7f800000);
            for (unsigned first=0;first<count;) {
                const unsigned end=first+(std::min)(block,count-first);
                __m128 lo=_mm_set1_ps(FLT_MAX),hi=_mm_set1_ps(-FLT_MAX);
                __m128i invalid=_mm_setzero_si128();
                for (unsigned i=first;i<end;++i) {
                    Index index;
                    std::memcpy(&index,ib+size_t(i)*sizeof(Index),sizeof(Index));
                    if (index>=vertices) return false;
                    const auto* position=vb+size_t(index)*stride;
                    __m128 point=_mm_setzero_ps();
                    if (stride>=16) std::memcpy(&point,position,16);
                    else std::memcpy(&point,position,12);
                    auto bits=_mm_and_si128(_mm_castps_si128(point),exponent);
                    invalid=_mm_or_si128(invalid,_mm_cmpeq_epi32(bits,exponent));
                    lo=_mm_min_ps(lo,point);
                    hi=_mm_max_ps(hi,point);
                }
                if (_mm_movemask_ps(_mm_castsi128_ps(invalid))&7) return false;
                auto& box=boxes_.emplace_back();
                std::memcpy(box.lo,&lo,12);
                std::memcpy(box.hi,&hi,12);
                first=end;
            }
            return true;
        };
        if (!(wide?scan(uint32_t{}):scan(uint16_t{}))) {
            boxes_.clear();
            return;
        }
        length_=count;
    }

    template<class Issue>
    void emit(const float* world,const float* eye,unsigned first,unsigned count,int base,Issue issue) const {
        if (!count) return;
        if (first || base || count!=length_) {
            issue(first,count,false);
            return;
        }
        int active=0;
        unsigned start=0, at=0;
        for (const auto& box:boxes_) {
            const int next=grids(box,world,eye);
            if (next!=active) {
                if (active) issue(start,at-start,active==1);
                start=at;
                active=next;
            }
            at+=(std::min)(block,count-at);
        }
        if (active) issue(start,count-start,active==1);
    }
};
}
