#include "memory_pools.hpp"

namespace em2dx {

const MemoryPoolTargets& memory_pool_targets() {
    static MemoryPoolTargets targets{};
    return targets;
}

} // namespace em2dx
