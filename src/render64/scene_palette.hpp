#pragma once
#include <cstdint>
#include <string_view>

namespace em2dx::art {
// Relative light colors, in display RGB. Distance in game units.
// Order is part of the v36 view tag. Append new locations at the end.
struct Location {
    std::string_view name;
    uint32_t key, sky, bounce, haze;
    float depth;
    // Local reflected light at the set piece, in NiCamera world units.
    float x{},y{},z{},radius{};
    uint32_t accent{};
};
inline constexpr Location locations[] = {
    {"yensidslab", 0xffc374, 0x877de0, 0xed735c, 0xaeb3ff, 22.f, 55,-9,6,9,0xffb654},
    {"darkbeautycastle_v1", 0xffb062, 0x686cd5, 0xe85b45, 0x958be5, 28.f, -55,-3,110,14,0x9974ff},
    {"meanstreet_south", 0xffd797, 0x42a3ee, 0xfca66a, 0x93dcff, 46.f, 4,-1,13,12,0xffad47},
    {"meanstreet_north", 0xffdc9a, 0x5189ef, 0xeb9665, 0x93d9ff, 46.f, 0,0,0,0,0},
    {"meanstreetsutilidors", 0xfda75d, 0x55bacc, 0xb96648, 0x5faac3, 22.f, -62,-1,5,12,0x58ddff},
    {"ost_center", 0xffe39a, 0x53a2df, 0xff9363, 0x9fe8d7, 40.f, -1,51,11,10,0x60ffbd},
    {"rbc_falls", 0xffc578, 0x6864db, 0xf95b54, 0x77cfff, 25.f, -46,-9,-245,29,0x53cfff},
    {"ftl_gulch", 0xff9e50, 0x8e73d9, 0xff5e30, 0xf49588, 38.f, 26,13,32,15,0xff9548},
    {"ftl_blotworxdragon", 0xffb54d, 0x7188ef, 0xff4213, 0xc76555, 37.f, 0,0,0,18,0xff640d},
    {"nos_bogeasy", 0xffa64c, 0x429fbd, 0xb75363, 0x65d2bd, 25.f, -43,6,-39,11,0xff8c39},
    {"nos_blotalley_main", 0xffb85c, 0x6178cf, 0xac4c75, 0x69c7c5, 23.f, 0,0,0,0,0},
    {"trt_traintunnels", 0xffb467, 0x558df6, 0xc76559, 0x8fa4fb, 28.f, 3,3,54,12,0x46edda},
    {"ftl_floatgraveyard", 0xffa16e, 0x7571d5, 0xe6687a, 0xb8a1f0, 33.f, 0,0,0,0,0},
    {"ftl_fort01a", 0xffc16b, 0x5299d9, 0xe56346, 0x91cada, 38.f, 0,0,0,0,0},
    {"ftl_prescottsarena", 0xffbe71, 0x597aed, 0xfc4436, 0x717fc3, 36.f, 16,8,-12,16,0xff3919},
    {"vtl_oasis", 0xffe598, 0x43b3dc, 0xff9950, 0x88e2ce, 40.f, 6,13,24,12,0xff9e4b},
    {"tcy_autotopia_visit1", 0xffd169, 0x498ee5, 0xf97b45, 0x74d2ed, 42.f, -3,14,42,18,0x36dfff},
    {"tcy_autotopia_visit2", 0xffd169, 0x498ee5, 0xf97b45, 0x74d2ed, 42.f, 0,0,0,0,0},
    {"mst_newride", 0xffb45c, 0x8077ef, 0xef4746, 0x9372c3, 37.f, 0,0,-2,16,0x88fa45},
    {"lmr_maddoctorattic", 0xffa353, 0x6d8be3, 0xdf5156, 0x77bce3, 24.f, 16,13,14,12,0x5dd5ff},
    {"transition_01", 0xffc26a, 0x538ac8, 0xd06e49, 0x88bfd5, 24.f, 1,-1871,8,8,0xff681d},
    {"transition_02", 0xffb35e, 0x599fa5, 0xdc7750, 0x7fc4ad, 24.f, 244,10,0,9,0xff8d2a},
    {"transition_03", 0xffb462, 0x7768cb, 0xe6644c, 0xa48dd2, 24.f, 3,114,-36,9,0xff6321},
    {"transition_04", 0xffd278, 0x4389c2, 0xd87046, 0x8ecacc, 24.f, -2,11,461,9,0xff762b},
    {"transition_05", 0xffb063, 0x6583c6, 0xc74c67, 0x8faccb, 24.f, 571,62,40,8,0xff7324},
};
inline constexpr uint32_t count=sizeof(locations)/sizeof(Location);
static_assert(count<256);
constexpr uint32_t locationTag(std::string_view name) {
    for (uint32_t i=0;i<count;++i)
        if (name==locations[i].name) return 0xa7000000u | (i<<16);
    return 0;
}
constexpr const Location* location(uint32_t flags) {
    uint32_t index=(flags>>16)&255;
    return (flags>>24)==0xa7 && index<count ? &locations[index] : nullptr;
}
} // namespace em2dx::art
