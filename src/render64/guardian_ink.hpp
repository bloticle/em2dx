#pragma once
#include <cstdint>

namespace em2dx::guardian {
// DEM2's guardian component has one shared play style for the entire group.
// The tag distinguishes this field from old v36 SceneView alignment padding.
constexpr uint32_t guardianTag=0x494e4b00u;
constexpr uint32_t encodeGuardians(unsigned count,unsigned style) {
    if (count>3) return 0;
    return guardianTag | (style==0x31 ? 3+count : style==0x33 ? 3-count : 3);
}
constexpr int guardianLevel(uint32_t word) {
    return word>=guardianTag && word<=guardianTag+6 ? int(word-guardianTag)-3 : 0;
}
}
