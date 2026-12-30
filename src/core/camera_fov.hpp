#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace em2dx::fov {
enum Profile : unsigned { Solo, Online, SplitP1, SplitP2, Count };
inline constexpr const wchar_t* keys[]={L"Solo",L"Online",L"SplitP1",L"SplitP2"};
inline constexpr const char* labels[]={"Solo","Online","Split P1","Split P2"};
inline constexpr unsigned stops[]={0,5,10,15,20,25,30};
inline constexpr unsigned checked(unsigned degrees) {
    return degrees<=30 && degrees%5==0 ? degrees : 0;
}
using Values=std::array<unsigned,Count>;
inline std::atomic<bool> available{};
inline std::atomic<unsigned> live{};
inline void publish(const Values& values) {
    unsigned word=0;
    for(unsigned i=0;i<Count;++i) word|=checked(values[i])<<(i*8);
    live.store(word,std::memory_order_relaxed);
}
inline unsigned extra(Profile p) {
    return (live.load(std::memory_order_relaxed)>>(unsigned(p)*8))&255u;
}

// Gamebryo stores the perspective bounds as slopes at unit distance.
// Scale about the optical axis so an offset principal point stays put.
// The caller excludes orthographic cameras and script-owned views.
inline bool project(float* f,bool split,bool horizontal,unsigned degrees) {
    const float w=f[1]-f[0], h=f[2]-f[3];
    if (!(w>0 && h>0) || !std::isfinite(w) || !std::isfinite(h)) return false;
    if(split) {
        // Preserve the exact existing lens at zero, including the wide-pane cap.
        const float aspect=w/h*(horizontal?2.f:.5f);
        if(!(aspect>0) || !std::isfinite(aspect)) return false;
        const float width=(std::min)(1.f,aspect*0.64278761f/1.2f);
        if(!(width>0)) return false;
        f[0]=-width; f[1]=width; f[2]=width/aspect; f[3]=-f[2];
    }
    if(!checked(degrees)) return split;
    const float half=(f[1]-f[0])*.5f;
    // Never widen either axis beyond 120 degrees. Leave unusually wide
    // authored lenses alone. Both axes share a factor to preserve aspect.
    constexpr float limit=1.73205081f;
    const float extent=(std::max)(half,(f[2]-f[3])*.5f);
    if(!(half>0 && extent<limit)) return split;
    const float requested=std::tan(std::atan(half)+degrees*0.00872664626f);
    const float scale=(std::min)(requested/half,limit/extent);
    if(!(scale>1) || !std::isfinite(scale)) return split;
    for(unsigned i=0;i<4;++i) f[i]*=scale;
    return true;
}
}
