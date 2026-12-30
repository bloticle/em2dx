#pragma once
#include "memory_pools.hpp"
#include "settings.hpp"
#include <string>

namespace em2dx {

// Generates non-destructive runtime XML for expanded EM2DX memory pools.
std::string generate_memory_pools_xml(const MemoryPoolTargets& targets = memory_pool_targets());

// Generates keyed ConfigFiles.ini overrides derived from current EM2DX settings.
std::string generate_config_ini_overrides(const Settings& s = settings());

} // namespace em2dx
