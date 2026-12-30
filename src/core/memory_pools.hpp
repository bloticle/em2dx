#pragma once
#include <cstdint>

namespace em2dx {

struct MemoryPoolTargets {
    uint32_t default_kb = 512 * 1024;
    uint32_t bucket_kb = 512 * 1024;
    uint32_t level_kb = 256 * 1024;
    uint32_t persistent_kb = 64 * 1024;
    uint32_t havok_kb = 128 * 1024;
    uint32_t bink_kb = 64 * 1024;
    uint32_t lua_kb = 64 * 1024;
    uint32_t scaleform_kb = 128 * 1024;
    uint32_t decompression_kb = 32 * 1024;
};

const MemoryPoolTargets& memory_pool_targets();

} // namespace em2dx
