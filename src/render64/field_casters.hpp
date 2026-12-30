#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace em2dx::render64 {

// Only the solid, rigid shadow shader is eligible. Its coverage depends on
// the exact indexed geometry, the world transform and the snapped grids.
// Sorted keys make the result independent of Gamebryo's submission order.
// No approximated matrix comparisons or hash-only equality here.
class FieldCasters {
    using Key=std::array<uint32_t,22>;
    struct Draw { Key key; unsigned source; };
    std::vector<Draw> current_;
    std::vector<Key> previous_,resident_;
    std::array<float,8> centers_{};
    bool valid_=false;
public:
    void invalidate() { valid_=false; }
    void reset() {
        valid_=false;
        previous_.clear();
        resident_.clear();
        current_.clear();
    }
    void add(unsigned source,uint32_t mesh,uint32_t revision,uint32_t start,
             uint32_t count,int32_t base,const float* transform,uint32_t pigment=0) {
        Draw d{{mesh,revision,start,count,uint32_t(base)},source};
        std::memcpy(d.key.data()+5,transform,16*sizeof(float));
        d.key[21]=pigment; // A swapped material changes the color returned by the same wall.
        current_.push_back(d);
    }

    // A missing resident caster invalidates its baked bits immediately.
    // A new caster contributes this frame even while it is moving. Only
    // promote unchanged geometry, so rotating props never dirty the grid.
    template<class Clear,class Bind,class DrawOne>
    void rasterize(const std::array<float,8>& centers,Clear clear,Bind bind,DrawOne issue) {
        std::sort(current_.begin(),current_.end(),[](const Draw& a,const Draw& b) {
            return a.key<b.key;
        });
        size_t found=0;
        unsigned additions=0,indices=0;
        auto prior=previous_.begin();
        for (auto& d:current_) {
            if (found<resident_.size() && d.key==resident_[found]) { ++found; continue; }
            while (prior!=previous_.end() && *prior<d.key) ++prior;
            if (prior!=previous_.end() && *prior==d.key) {
                ++additions;
                indices+=d.key[3];
                ++prior;
            }
        }
        const bool rebuild=!valid_ || centers!=centers_ || found!=resident_.size() ||
            additions>=8 || indices>=3000 || (resident_.empty() && additions);
        if (rebuild) {
            clear();
            centers_=centers;
            valid_=true;
            resident_.clear();
            prior=previous_.begin();
            for (const auto& d:current_) {
                while (prior!=previous_.end() && *prior<d.key) ++prior;
                if (prior!=previous_.end() && *prior==d.key) {
                    resident_.push_back(d.key);
                    ++prior;
                }
            }
        }
        size_t pos=0;
        previous_.clear();
        bool fixed=false;
        for (const auto& d:current_) {
            previous_.push_back(d.key);
            const bool cached=pos<resident_.size() && resident_[pos]==d.key;
            if (cached) {
                ++pos;
                if (!rebuild) continue;
            }
            if (cached!=fixed) {
                fixed=cached;
                bind(fixed);
            }
            issue(d.source);
        }
        current_.clear();
    }
};

} // namespace em2dx::render64
