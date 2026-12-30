#include "config_override.hpp"
#include <cstdio>

namespace em2dx {

std::string generate_memory_pools_xml(const MemoryPoolTargets& t) {
    char buf[1024]{};
    snprintf(buf, sizeof(buf),
        "<memory_pools>\n"
        "  <pool name=\"DEFAULT\"        sizeInKB=\"%u\" slot32=\"65536\" slot16=\"131072\" slot8=\"65536\" slot4=\"65536\" checkHeap=\"false\" trashOnDealloc=\"false\"/>\n"
        "  <pool name=\"BUCKET\"         sizeInKB=\"%u\" trashOnDealloc=\"false\"/>\n"
        "  <pool name=\"LEVEL\"          sizeInKB=\"%u\" trashOnDealloc=\"false\"/>\n"
        "  <pool name=\"PERSISTENT\"     sizeInKB=\"%u\" slot32=\"38136\" slot16=\"54000\" slot8=\"1600\" trashOnDealloc=\"false\"/>\n"
        "  <pool name=\"HAVOK\"          sizeInKB=\"%u\"/>\n"
        "  <pool name=\"BINK\"           sizeInKB=\"%u\"/>\n"
        "  <pool name=\"WWISE\"          sizeInKB=\"94208\"/>\n"
        "  <pool name=\"WWISE_GCLUSTER\" sizeInKB=\"565248\"/>\n"
        "  <pool name=\"LUA\"            sizeInKB=\"%u\"/>\n"
        "  <pool name=\"SCALEFORM\"      sizeInKB=\"%u\"/>\n"
        "  <decompressionBuffer        sizeInKB=\"%u\"/>\n"
        "</memory_pools>\n",
        t.default_kb, t.bucket_kb, t.level_kb, t.persistent_kb,
        t.havok_kb, t.bink_kb, t.lua_kb, t.scaleform_kb, t.decompression_kb);
    return std::string(buf);
}

std::string generate_config_ini_overrides(const Settings& s) {
    char buf[512]{};
    const float locked_fps = (s.fps_limit == 0) ? 1000.0f : static_cast<float>(s.fps_limit);
    const char* split_horiz = (s.split_screen == SplitScreenMode::Horizontal) ? "true" : "false";
    snprintf(buf, sizeof(buf),
        "LockedFrameRate=%.1f\n"
        "LockedFrameRatePAL=%.1f\n"
        "SplitScreenHorizontal=%s\n"
        "CameraSplitScreenFov=%.1f\n"
        "HudSize=2097152\n",
        locked_fps, locked_fps, split_horiz, s.fov);
    return std::string(buf);
}

} // namespace em2dx
