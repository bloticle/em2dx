#include "settings.hpp"
#include "flight_recorder.hpp"
#include <cstdio>
#include <cstring>

namespace em2dx {

namespace {

Settings g_settings{};

bool parse_bool(const char* buf, const char* key, bool fallback) {
    char needle[64]{};
    snprintf(needle, sizeof(needle), "\"%s\"", key);
    const char* p = strstr(buf, needle);
    if (!p) return fallback;
    p = strchr(p, ':');
    if (!p) return fallback;
    ++p;
    while (*p == ' ' || *p == '\t') ++p;
    if (strncmp(p, "true", 4) == 0) return true;
    if (strncmp(p, "false", 5) == 0) return false;
    return fallback;
}

uint32_t parse_u32(const char* buf, const char* key, uint32_t fallback) {
    char needle[64]{};
    snprintf(needle, sizeof(needle), "\"%s\"", key);
    const char* p = strstr(buf, needle);
    if (!p) return fallback;
    p = strchr(p, ':');
    if (!p) return fallback;
    ++p;
    while (*p == ' ' || *p == '\t') ++p;
    unsigned long v = strtoul(p, nullptr, 10);
    return static_cast<uint32_t>(v);
}

float parse_f32(const char* buf, const char* key, float fallback) {
    char needle[64]{};
    snprintf(needle, sizeof(needle), "\"%s\"", key);
    const char* p = strstr(buf, needle);
    if (!p) return fallback;
    p = strchr(p, ':');
    if (!p) return fallback;
    ++p;
    while (*p == ' ' || *p == '\t') ++p;
    return static_cast<float>(strtod(p, nullptr));
}

} // namespace

Settings& settings() {
    return g_settings;
}

bool load_settings(const wchar_t* path) {
    FILE* f = _wfopen(path, L"rb");
    if (!f) {
        save_settings(path);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 256 * 1024) {
        fclose(f);
        return false;
    }
    std::string buf(static_cast<size_t>(sz), '\0');
    fread(buf.data(), 1, buf.size(), f);
    fclose(f);

    g_settings.fps_limit = parse_u32(buf.c_str(), "fps_limit", g_settings.fps_limit);
    g_settings.vsync = parse_bool(buf.c_str(), "vsync", g_settings.vsync);
    g_settings.hdr = parse_bool(buf.c_str(), "hdr", g_settings.hdr);
    g_settings.fov = parse_f32(buf.c_str(), "fov", g_settings.fov);
    g_settings.render_backend = static_cast<RenderBackend>(
        parse_u32(buf.c_str(), "render_backend", static_cast<uint32_t>(g_settings.render_backend)));
    g_settings.original_gremlin_names = parse_bool(buf.c_str(), "original_gremlin_names", g_settings.original_gremlin_names);
    g_settings.split_screen = static_cast<SplitScreenMode>(
        parse_u32(buf.c_str(), "split_screen", static_cast<uint32_t>(g_settings.split_screen)));
    g_settings.raw_mouse = parse_bool(buf.c_str(), "raw_mouse", g_settings.raw_mouse);
    g_settings.enhanced_oswald_ai = parse_bool(buf.c_str(), "enhanced_oswald_ai", g_settings.enhanced_oswald_ai);
    g_settings.online_sync_hz = parse_u32(buf.c_str(), "online_sync_hz", g_settings.online_sync_hz);
    log_line("Settings loaded: fps_limit=%u original_gremlin_names=%d split_screen=%u backend=%u",
             g_settings.fps_limit, g_settings.original_gremlin_names ? 1 : 0,
             static_cast<unsigned>(g_settings.split_screen),
             static_cast<unsigned>(g_settings.render_backend));
    return true;
}

bool save_settings(const wchar_t* path) {
    FILE* f = _wfopen(path, L"w");
    if (!f) return false;
    fprintf(f,
        "{\n"
        "  \"schema\": 1,\n"
        "  \"fps_limit\": %u,\n"
        "  \"vsync\": %s,\n"
        "  \"hdr\": %s,\n"
        "  \"fov\": %.2f,\n"
        "  \"render_backend\": %u,\n"
        "  \"original_gremlin_names\": %s,\n"
        "  \"split_screen\": %u,\n"
        "  \"raw_mouse\": %s,\n"
        "  \"enhanced_oswald_ai\": %s,\n"
        "  \"online_sync_hz\": %u\n"
        "}\n",
        g_settings.fps_limit,
        g_settings.vsync ? "true" : "false",
        g_settings.hdr ? "true" : "false",
        g_settings.fov,
        static_cast<unsigned>(g_settings.render_backend),
        g_settings.original_gremlin_names ? "true" : "false",
        static_cast<unsigned>(g_settings.split_screen),
        g_settings.raw_mouse ? "true" : "false",
        g_settings.enhanced_oswald_ai ? "true" : "false",
        g_settings.online_sync_hz);
    fclose(f);
    return true;
}

} // namespace em2dx
