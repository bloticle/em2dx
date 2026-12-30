#include "mod_manifest.hpp"
#include "flight_recorder.hpp"
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace em2dx {

namespace {

std::string read_text_file(const std::filesystem::path& p) {
    FILE* f = _wfopen(p.c_str(), L"rb");
    if (!f) return {};
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 4 * 1024 * 1024) {
        fclose(f);
        return {};
    }
    std::string out(static_cast<size_t>(sz), '\0');
    fread(out.data(), 1, out.size(), f);
    fclose(f);
    return out;
}

std::string json_str(const char* buf, const char* key, const std::string& fallback = {}) {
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

int32_t json_i32(const char* buf, const char* key, int32_t fallback = 0) {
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

std::vector<KeyedDelta> parse_patches_array(const std::string& buf, const std::string& mod_id) {
    std::vector<KeyedDelta> out;
    const char* p = strstr(buf.c_str(), "\"patches\"");
    if (!p) return out;
    p = strchr(p, '[');
    if (!p) return out;
    const char* arr_end = strchr(p, ']');
    if (!arr_end) return out;
    while (p < arr_end) {
        const char* obj_start = strchr(p, '{');
        if (!obj_start || obj_start >= arr_end) break;
        const char* obj_end = strchr(obj_start, '}');
        if (!obj_end || obj_end > arr_end) break;
        std::string obj(obj_start, static_cast<size_t>(obj_end - obj_start + 1));
        std::string key = json_str(obj.c_str(), "target_key");
        std::string val = json_str(obj.c_str(), "value");
        std::string kind_s = json_str(obj.c_str(), "kind", "IniKey");
        DeltaTargetKind kind = DeltaTargetKind::IniKey;
        if (kind_s == "DctString") kind = DeltaTargetKind::DctString;
        else if (kind_s == "NifProperty") kind = DeltaTargetKind::NifProperty;
        else if (kind_s == "BsqEvent") kind = DeltaTargetKind::BsqEvent;
        else if (kind_s == "LuaHook") kind = DeltaTargetKind::LuaHook;
        else if (kind_s == "EntityField") kind = DeltaTargetKind::EntityField;
        else if (kind_s == "BinaryBlob") kind = DeltaTargetKind::BinaryBlob;
        if (!key.empty()) {
            out.push_back(KeyedDelta{mod_id, kind, std::move(key), std::move(val), ""});
        }
        p = obj_end + 1;
    }
    return out;
}

} // namespace

ModDiscoveryStats discover_mods(const wchar_t* mods_root, DeltaVFS& vfs, CostumeRegistry& costumes) {
    ModDiscoveryStats stats{};
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path root(mods_root);
    if (!fs::exists(root, ec) || !fs::is_directory(root, ec)) return stats;

    for (const auto& entry : fs::directory_iterator(root, ec)) {
        if (!entry.is_directory(ec)) continue;
        fs::path mod_json = entry.path() / L"mod.json";
        if (fs::exists(mod_json, ec)) {
            std::string txt = read_text_file(mod_json);
            if (!txt.empty()) {
                ModManifest m;
                m.id = json_str(txt.c_str(), "id", entry.path().filename().string());
                m.name = json_str(txt.c_str(), "name", m.id);
                m.version = json_str(txt.c_str(), "version", "0.1.0");
                m.load_order = json_i32(txt.c_str(), "load_order", 0);
                m.patches = parse_patches_array(txt, m.id);
                stats.patches_loaded += m.patches.size();
                vfs.register_mod(m);
                ++stats.mods_loaded;
            }
        }
        fs::path costume_json = entry.path() / L"costume.json";
        if (fs::exists(costume_json, ec)) {
            std::string txt = read_text_file(costume_json);
            if (!txt.empty()) {
                CostumeEntry c;
                c.id = json_str(txt.c_str(), "id");
                c.display_name = json_str(txt.c_str(), "display_name", c.id);
                c.base_costume = json_str(txt.c_str(), "base_costume");
                c.pak_or_path = json_str(txt.c_str(), "pak_or_path");
                c.icon_path = json_str(txt.c_str(), "icon_path");
                c.character = static_cast<uint32_t>(json_i32(txt.c_str(), "character", 0));
                c.unlocked = true;
                if (costumes.register_costume(c)) {
                    ++stats.costumes_loaded;
                }
            }
        }
    }

    vfs.resolve();
    log_line("discover_mods: mods=%zu patches=%zu costumes=%zu",
             stats.mods_loaded, stats.patches_loaded, stats.costumes_loaded);
    return stats;
}

} // namespace em2dx
