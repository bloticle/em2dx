#include "save_sidecar.hpp"
#include "flight_recorder.hpp"
#include <cstdio>
#include <cstring>

namespace em2dx {

namespace {

std::string extract_string_field(const char* buf, const char* key, const std::string& fallback) {
    char needle[64]{};
    snprintf(needle, sizeof(needle), "\"%s\"", key);
    const char* p = strstr(buf, needle);
    if (!p) return fallback;
    p = strchr(p, ':');
    if (!p) return fallback;
    p = strchr(p, '"');
    if (!p) return fallback;
    ++p;
    const char* end = strchr(p, '"');
    if (!end) return fallback;
    return std::string(p, static_cast<size_t>(end - p));
}

int32_t extract_i32_field(const char* buf, const char* key, int32_t fallback) {
    char needle[64]{};
    snprintf(needle, sizeof(needle), "\"%s\"", key);
    const char* p = strstr(buf, needle);
    if (!p) return fallback;
    p = strchr(p, ':');
    if (!p) return fallback;
    ++p;
    while (*p == ' ' || *p == '\t') ++p;
    return static_cast<int32_t>(strtol(p, nullptr, 10));
}

bool extract_bool_field(const char* buf, const char* key, bool fallback) {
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

std::vector<std::string> extract_string_array(const char* buf, const char* key) {
    std::vector<std::string> out;
    char needle[64]{};
    snprintf(needle, sizeof(needle), "\"%s\"", key);
    const char* p = strstr(buf, needle);
    if (!p) return out;
    p = strchr(p, '[');
    if (!p) return out;
    const char* close = strchr(p, ']');
    if (!close) return out;
    ++p;
    while (p < close) {
        const char* q1 = strchr(p, '"');
        if (!q1 || q1 >= close) break;
        const char* q2 = strchr(q1 + 1, '"');
        if (!q2 || q2 >= close) break;
        out.emplace_back(q1 + 1, static_cast<size_t>(q2 - (q1 + 1)));
        p = q2 + 1;
    }
    return out;
}

} // namespace

bool save_sidecar(const SidecarSave& save, const wchar_t* path) {
    FILE* f = _wfopen(path, L"w");
    if (!f) return false;
    fprintf(f, "{\n");
    fprintf(f, "  \"schema\": %u,\n", save.schema);
    fprintf(f, "  \"num_playthroughs\": %d,\n", save.num_playthroughs);
    fprintf(f, "  \"equipped_mickey_costume\": \"%s\",\n", save.equipped_mickey_costume.c_str());
    fprintf(f, "  \"equipped_oswald_costume\": \"%s\",\n", save.equipped_oswald_costume.c_str());
    fprintf(f, "  \"ngp_achievement_unlocked\": %s,\n", save.ngp_achievement_unlocked ? "true" : "false");
    fprintf(f, "  \"unlocked_costumes\": [");
    for (size_t i = 0; i < save.unlocked_costumes.size(); ++i) {
        if (i > 0) fputs(", ", f);
        fprintf(f, "\"%s\"", save.unlocked_costumes[i].c_str());
    }
    fprintf(f, "]\n}\n");
    fclose(f);
    return true;
}

bool load_sidecar(SidecarSave& out, const wchar_t* path) {
    FILE* f = _wfopen(path, L"rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 2 * 1024 * 1024) {
        fclose(f);
        return false;
    }
    std::string buf(static_cast<size_t>(sz), '\0');
    fread(buf.data(), 1, buf.size(), f);
    fclose(f);

    out.schema = static_cast<uint32_t>(extract_i32_field(buf.c_str(), "schema", 1));
    out.num_playthroughs = extract_i32_field(buf.c_str(), "num_playthroughs", 0);
    out.equipped_mickey_costume = extract_string_field(buf.c_str(), "equipped_mickey_costume", "default_mickey");
    out.equipped_oswald_costume = extract_string_field(buf.c_str(), "equipped_oswald_costume", "default_oswald");
    out.ngp_achievement_unlocked = extract_bool_field(buf.c_str(), "ngp_achievement_unlocked", false);
    out.unlocked_costumes = extract_string_array(buf.c_str(), "unlocked_costumes");
    log_line("SidecarSave loaded: playthroughs=%d costumes=%zu",
             out.num_playthroughs, out.unlocked_costumes.size());
    return true;
}

} // namespace em2dx
