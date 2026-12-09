// inspect.cpp — terminal scene tree, asset budget, lighting audit, and headless profiler.
#include <dessendre/dessendre.h>
#include "stb_image.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <numeric>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

struct Options {
    bool show_all = true;
    bool show_tree = false;
    bool show_assets = false;
    bool show_lights = false;
    bool show_profile = false;
    bool show_inspect = false;
    bool json = false;
    bool use_color = false;
    int profile_frames = 120;
    std::string tree_zone;
    std::string inspect_query;
};

struct Color {
    bool on = false;
    const char* reset() const { return on ? "\033[0m" : ""; }
    const char* bold() const { return on ? "\033[1m" : ""; }
    const char* dim() const { return on ? "\033[2m" : ""; }
    const char* cyan() const { return on ? "\033[36m" : ""; }
    const char* green() const { return on ? "\033[32m" : ""; }
    const char* yellow() const { return on ? "\033[33m" : ""; }
    const char* red() const { return on ? "\033[31m" : ""; }
    const char* magenta() const { return on ? "\033[35m" : ""; }
};

struct NullHost final : Host {
    bool lite_mode = false;
    std::vector<std::pair<int, float>> light_overrides;

    void say(const std::string& /*text*/, bool /*speak*/) override {}
    void toast(const std::string& /*text*/) override {}
    void bell() override {}
    void pageTurn() override {}
    void pianoNote(int /*midi*/) override {}
    void musicToggle() override {}
    void sit(int /*seatId*/) override {}
    void stand() override {}
    void openJournal(int /*entry*/) override {}
    void openIndex() override {}
    void openExhibit(int /*exhibit*/) override {}
    void openCurator() override {}
    void openPanel(const char* /*id*/) override {}
    void endCard() override {}
    const char* line(const char* /*key*/, const char* fallback) override { return fallback; }
    void refreshPrompt() override {}
    bool lite() const override { return lite_mode; }
    void setLite(bool on) override { lite_mode = on; }
    void setLightBase(int index, float intensity) override {
        light_overrides.emplace_back(index, intensity);
    }
};

struct WorldYamlConfig {
    bool found = false;
    std::string id;
    std::string title;
    std::vector<std::string> boot_models;
    std::vector<std::string> direct_prefixes;
};

struct AssetGroupStats {
    uint64_t boot_bytes = 0;
    uint64_t deferred_model_bytes = 0;
    uint64_t direct_bytes = 0;
    uint64_t other_asset_bytes = 0;
    uint64_t content_bytes = 0;
    uint64_t total_disk_bytes = 0;
    int boot_files = 0;
    int deferred_model_files = 0;
    int direct_files = 0;
    int other_asset_files = 0;
    int content_files = 0;
};

struct ModelTextureInfo {
    std::string rel_path;
    uint64_t disk_bytes = 0;
    int w = 0;
    int h = 0;
    int comp = 0;
    uint64_t gpu_bytes = 0;
};

struct ModelReport {
    int index = -1;
    std::string dir;
    bool cast_shadow = true;
    bool is_boot = false;
    bool parsed = false;
    size_t prims = 0;
    size_t verts = 0;
    size_t tris = 0;
    size_t blend_prims = 0;
    size_t flame_prims = 0;
    size_t glow_prims = 0;
    int prop_instances = 0;
    uint64_t disk_bytes = 0;
    uint64_t gpu_tex_bytes = 0;
    std::vector<ModelTextureInfo> textures;
};

struct MaterialReport {
    int id = -1;
    std::string name;
    int proj = 0;
    int mode = 0;
    bool alpha_coverage = false;
    bool additive = false;
    bool has_inlay = false;
    float wind = 0.f;
    float reflection = 0.f;
    float emis = 0.f;
    std::string source;
    int alb_w = 0, alb_h = 0;
    int norm_w = 0, norm_h = 0;
    int arm_w = 0, arm_h = 0;
    uint64_t cpu_bytes = 0;
    uint64_t gpu_bytes = 0;
    size_t static_tris = 0;
    int static_zone_hits = 0;
};

struct ZoneReport {
    int index = -1;
    std::string key;
    std::string label;
    V3 mn{};
    V3 mx{};
    float probe_spacing = 0.f;
    int total_lights = 0;
    int dynamic_lights = 0;
    int shadow_lights = 0;
    size_t static_tris = 0;
    int static_mat_batches = 0;
    int detail_groups = 0;
    size_t detail_near_tris = 0;
    size_t detail_far_tris = 0;
    size_t detail_shadow_tris = 0;
    int props = 0;
    int interactables = 0;
    int seats = 0;
    int colliders = 0;
    std::vector<int> light_indices;
    std::vector<std::pair<int, size_t>> material_tris;
    std::vector<int> detail_indices;
    std::vector<int> prop_indices;
    std::vector<int> interact_indices;
    std::vector<int> seat_indices;
};

struct DetailGroupReport {
    int index = -1;
    int zone = -1;
    V3 center{};
    float switch_distance = 0.f;
    float fade_width = 0.f;
    size_t near_tris = 0;
    size_t far_tris = 0;
    size_t shadow_tris = 0;
};

struct ProbeReport {
    bool present = false;
    uint64_t disk_bytes = 0;
    int w = 0;
    int h = 0;
    size_t grids = 0;
    size_t total_probes = 0;
    uint64_t rgba_bytes = 0;
};

struct StartupTimings {
    double world_init_ms = 0.0;
    double mat_load_ms = 0.0;
    double build_static_ms = 0.0;
    double build_details_display_ms = 0.0;
    double build_details_bake_ms = 0.0;
    double prepare_actors_ms = 0.0;
    double gltf_parse_ms = 0.0;
    double total_ms = 0.0;
};

struct FrameProfile {
    int frames = 0;
    double avg_ms = 0.0;
    double min_ms = 0.0;
    double p95_ms = 0.0;
    double max_ms = 0.0;
    double avg_tick_ms = 0.0;
    double avg_actors_ms = 0.0;
    double avg_dyn_ms = 0.0;
    int max_dyn_verts = 0;
    int max_cast_verts = 0;
    int max_cards_verts = 0;
    int max_blend_verts = 0;
    int cast_mutations = 0;
    int total_dyn_tris_last = 0;
};

struct Diagnostic {
    std::string severity; // "warn", "note", "ok"
    std::string category;
    std::string message;
};

struct Report {
    World* world = nullptr;
    WorldYamlConfig yaml;
    AssetGroupStats assets;
    ProbeReport probes;
    StartupTimings startup;
    FrameProfile profile;
    std::vector<ModelReport> models;
    std::vector<MaterialReport> materials;
    std::vector<ZoneReport> zones;
    ZoneReport unzoned;
    std::vector<DetailGroupReport> detail_groups;
    std::vector<Diagnostic> diagnostics;
    size_t static_total_tris = 0;
    size_t static_active_mats = 0;
    size_t detail_bake_tris = 0;
};

double elapsed_ms(Clock::time_point t0, Clock::time_point t1) {
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
}

std::string to_lower(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

bool contains_icase(std::string_view hay, std::string_view needle) {
    if (needle.empty()) {
        return true;
    }
    return to_lower(hay).find(to_lower(needle)) != std::string::npos;
}

std::string trim(std::string_view sv) {
    size_t a = 0;
    while (a < sv.size() && std::isspace(static_cast<unsigned char>(sv[a])) != 0) {
        ++a;
    }
    size_t b = sv.size();
    while (b > a && std::isspace(static_cast<unsigned char>(sv[b - 1])) != 0) {
        --b;
    }
    return std::string(sv.substr(a, b - a));
}

std::string strip_quotes(std::string s) {
    s = trim(s);
    if (s.size() >= 2 &&
        ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

std::string strip_inline_comment(std::string_view line) {
    bool in_single = false;
    bool in_double = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (ch == '\'' && !in_double) {
            in_single = !in_single;
        } else if (ch == '"' && !in_single) {
            in_double = !in_double;
        } else if (ch == '#' && !in_single && !in_double) {
            return std::string(line.substr(0, i));
        }
    }
    return std::string(line);
}

void parse_inline_list(std::string_view raw, std::vector<std::string>& out) {
    std::string body = trim(raw);
    if (body.size() >= 2 && body.front() == '[' && body.back() == ']') {
        body = body.substr(1, body.size() - 2);
    }
    std::stringstream ss(body);
    std::string item;
    while (std::getline(ss, item, ',')) {
        std::string cleaned = strip_quotes(item);
        if (!cleaned.empty()) {
            out.push_back(cleaned);
        }
    }
}

WorldYamlConfig parse_world_yaml(const fs::path& path) {
    WorldYamlConfig cfg;
    std::ifstream in(path);
    if (!in) {
        return cfg;
    }
    cfg.found = true;

    bool in_loading = false;
    std::string current_list;
    std::string line;
    while (std::getline(in, line)) {
        std::string clean = strip_inline_comment(line);
        std::string trimmed = trim(clean);
        if (trimmed.empty()) {
            continue;
        }
        size_t indent = 0;
        while (indent < clean.size() && clean[indent] == ' ') {
            ++indent;
        }

        if (indent == 0) {
            in_loading = (trimmed == "loading:");
            current_list.clear();
            auto colon = trimmed.find(':');
            if (colon != std::string::npos) {
                std::string key = trim(trimmed.substr(0, colon));
                std::string val = strip_quotes(trimmed.substr(colon + 1));
                if (key == "id" && !val.empty()) {
                    cfg.id = val;
                } else if (key == "title" && !val.empty()) {
                    cfg.title = val;
                }
            }
            continue;
        }

        if (!in_loading) {
            continue;
        }

        if (trimmed.starts_with("- ")) {
            std::string val = strip_quotes(trimmed.substr(2));
            if (current_list == "bootModels" && !val.empty()) {
                cfg.boot_models.push_back(val);
            } else if (current_list == "direct" && !val.empty()) {
                cfg.direct_prefixes.push_back(val);
            }
            continue;
        }

        auto colon = trimmed.find(':');
        if (colon != std::string::npos) {
            std::string key = trim(trimmed.substr(0, colon));
            std::string val = trim(trimmed.substr(colon + 1));
            if (key == "bootModels" || key == "direct") {
                current_list = key;
                if (!val.empty() && val.front() == '[') {
                    if (key == "bootModels") {
                        parse_inline_list(val, cfg.boot_models);
                    } else {
                        parse_inline_list(val, cfg.direct_prefixes);
                    }
                    current_list.clear();
                }
            } else {
                current_list.clear();
            }
        }
    }
    return cfg;
}

std::string fmt_bytes(uint64_t bytes) {
    char buf[64];
    if (bytes >= 1024ULL * 1024ULL * 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.2f GiB",
                      static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    } else if (bytes >= 1024ULL * 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.2f MiB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else if (bytes >= 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f KiB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    }
    return std::string(buf);
}

std::string fmt_num(uint64_t v) {
    std::string raw = std::to_string(v);
    std::string out;
    out.reserve(raw.size() + raw.size() / 3);
    for (size_t i = 0; i < raw.size(); ++i) {
        if (i > 0 && ((raw.size() - i) % 3 == 0)) {
            out.push_back(',');
        }
        out.push_back(raw[i]);
    }
    return out;
}

const char* mat_mode_name(int mode) {
    switch (mode) {
    case MM_SURF:
        return "SURF";
    case MM_UNLIT:
        return "UNLIT";
    case MM_GLASS:
        return "GLASS";
    case MM_CARD:
        return "CARD";
    case MM_EMISSIVE:
        return "EMISSIVE";
    case MM_SKY:
        return "SKY";
    default:
        return "UNKNOWN";
    }
}

const char* mat_proj_name(int proj) {
    switch (proj) {
    case PR_UV:
        return "UV";
    case PR_WORLD:
        return "WORLD";
    case PR_XZ:
        return "XZ";
    default:
        return "?";
    }
}

bool point_in_zone(V3 p, const Zone& z) {
    return p.x >= z.mn.x && p.x <= z.mx.x && p.y >= z.mn.y && p.y <= z.mx.y && p.z >= z.mn.z &&
           p.z <= z.mx.z;
}

bool point_in_zone_xz(float x, float z, const Zone& zone) {
    return x >= zone.mn.x && x <= zone.mx.x && z >= zone.mn.z && z <= zone.mx.z;
}

int find_zone_for_point(const World& world, V3 p) {
    if (world.zoneAt) {
        int best = world.zoneAt(p);
        if (best >= 0 && best < world.nZones) {
            return best;
        }
    }
    for (int i = 0; i < world.nZones; ++i) {
        if (point_in_zone(p, world.zones[i])) {
            return i;
        }
    }
    return -1;
}

float box_dist_sq(V3 p, V3 mn, V3 mx) {
    float d2 = 0.f;
    if (p.x < mn.x) {
        float dx = mn.x - p.x;
        d2 += dx * dx;
    } else if (p.x > mx.x) {
        float dx = p.x - mx.x;
        d2 += dx * dx;
    }
    if (p.y < mn.y) {
        float dy = mn.y - p.y;
        d2 += dy * dy;
    } else if (p.y > mx.y) {
        float dy = p.y - mx.y;
        d2 += dy * dy;
    }
    if (p.z < mn.z) {
        float dz = mn.z - p.z;
        d2 += dz * dz;
    } else if (p.z > mx.z) {
        float dz = p.z - mx.z;
        d2 += dz * dz;
    }
    return d2;
}

bool light_affects_zone(const Light& light, const Zone& zone) {
    if (light.directional) {
        return true;
    }
    const float r = std::max(0.f, light.radius);
    return box_dist_sq(light.pos, zone.mn, zone.mx) <= r * r;
}

uint64_t gpu_rgba8_with_mips(int w, int h) {
    if (w <= 0 || h <= 0) {
        return 0;
    }
    uint64_t base = static_cast<uint64_t>(w) * static_cast<uint64_t>(h) * 4ULL;
    return base + base / 3ULL;
}

bool starts_with_prefix(std::string_view rel, const std::vector<std::string>& prefixes) {
    for (const std::string& p : prefixes) {
        if (!p.empty() && rel.starts_with(p)) {
            return true;
        }
    }
    return false;
}

AssetGroupStats scan_asset_disk(const WorldYamlConfig& yaml) {
    AssetGroupStats stats;
    std::set<std::string> boot_set(yaml.boot_models.begin(), yaml.boot_models.end());

    std::error_code ec;
    if (fs::exists("assets", ec)) {
        for (const auto& entry : fs::recursive_directory_iterator("assets", ec)) {
            if (!entry.is_regular_file(ec)) {
                continue;
            }
            const uint64_t sz = entry.file_size(ec);
            stats.total_disk_bytes += sz;
            std::string rel = fs::relative(entry.path(), "assets", ec).generic_string();
            if (rel.starts_with("bake/")) {
                stats.other_asset_bytes += sz;
                ++stats.other_asset_files;
                continue;
            }
            if (starts_with_prefix(rel, yaml.direct_prefixes)) {
                stats.direct_bytes += sz;
                ++stats.direct_files;
                continue;
            }
            if (rel.starts_with("models/")) {
                std::string rest = rel.substr(7);
                auto slash = rest.find('/');
                std::string model_dir = (slash == std::string::npos) ? rest : rest.substr(0, slash);
                if (boot_set.contains(model_dir)) {
                    stats.boot_bytes += sz;
                    ++stats.boot_files;
                } else {
                    stats.deferred_model_bytes += sz;
                    ++stats.deferred_model_files;
                }
                continue;
            }
            stats.boot_bytes += sz;
            ++stats.boot_files;
        }
    }

    if (fs::exists("content", ec)) {
        for (const auto& entry : fs::recursive_directory_iterator("content", ec)) {
            if (!entry.is_regular_file(ec)) {
                continue;
            }
            const uint64_t sz = entry.file_size(ec);
            stats.content_bytes += sz;
            stats.total_disk_bytes += sz;
            ++stats.content_files;
        }
    }
    return stats;
}

uint64_t dir_size_bytes(const fs::path& dir) {
    uint64_t total = 0;
    std::error_code ec;
    if (!fs::exists(dir, ec)) {
        return 0;
    }
    for (const auto& entry : fs::recursive_directory_iterator(dir, ec)) {
        if (entry.is_regular_file(ec)) {
            total += entry.file_size(ec);
        }
    }
    return total;
}

void inspect_model_textures(const std::string& model_dir_path, const GCpuModel& cpu,
                            ModelReport& out) {
    std::set<std::string> seen;
    auto push_tex = [&](const std::string& file) {
        if (file.empty() || !seen.insert(file).second) {
            return;
        }
        ModelTextureInfo info;
        info.rel_path = file;
        fs::path full = fs::path(model_dir_path) / file;
        std::error_code ec;
        if (fs::exists(full, ec)) {
            info.disk_bytes = fs::file_size(full, ec);
            int w = 0, h = 0, comp = 0;
            if (stbi_info(full.c_str(), &w, &h, &comp) != 0) {
                info.w = w;
                info.h = h;
                info.comp = comp;
                info.gpu_bytes = gpu_rgba8_with_mips(w, h);
                out.gpu_tex_bytes += info.gpu_bytes;
            }
        }
        out.textures.push_back(std::move(info));
    };

    for (const auto& mat : cpu.mats) {
        push_tex(mat.baseFile);
        push_tex(mat.nmFile);
        push_tex(mat.armFile);
    }
}

uint64_t hash_verts(const std::vector<Vert>& verts, int count) {
    uint64_t h = 14695981039346656037ULL;
    const int n = std::min(count, static_cast<int>(verts.size()));
    const auto* raw = reinterpret_cast<const uint8_t*>(verts.data());
    const size_t nbytes = static_cast<size_t>(n) * sizeof(Vert);
    for (size_t i = 0; i < nbytes; ++i) {
        h ^= raw[i];
        h *= 1099511628211ULL;
    }
    return h;
}

std::string json_escape(std::string_view sv) {
    std::string out;
    out.reserve(sv.size() + 8);
    for (char ch : sv) {
        switch (ch) {
        case '\\':
            out += "\\\\";
            break;
        case '"':
            out += "\\\"";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(ch) < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(ch));
                out += buf;
            } else {
                out.push_back(ch);
            }
            break;
        }
    }
    return out;
}

Report collect_report(const Options& opt) {
    Report r;
    World& world = dessendreWorld();
    r.world = &world;
    r.yaml = parse_world_yaml("world.yaml");

    const auto t_start = Clock::now();

    const auto t0 = Clock::now();
    if (world.init) {
        world.init("assets");
    }
    const auto t1 = Clock::now();
    r.startup.world_init_ms = elapsed_ms(t0, t1);

    const auto t2 = Clock::now();
    matLoadAll("assets");
    const auto t3 = Clock::now();
    r.startup.mat_load_ms = elapsed_ms(t2, t3);

    MeshBuilder static_mesh;
    const auto t4 = Clock::now();
    if (world.buildStatic) {
        world.buildStatic(static_mesh);
    }
    const auto t5 = Clock::now();
    r.startup.build_static_ms = elapsed_ms(t4, t5);

    std::vector<DetailGroup> display_details;
    const auto t6 = Clock::now();
    if (world.buildDetails) {
        world.buildDetails(display_details, DetailPass::Display);
    }
    const auto t7 = Clock::now();
    r.startup.build_details_display_ms = elapsed_ms(t6, t7);

    std::vector<DetailGroup> bake_details;
    const auto t8 = Clock::now();
    if (world.buildDetails) {
        world.buildDetails(bake_details, DetailPass::Bake);
    }
    const auto t9 = Clock::now();
    r.startup.build_details_bake_ms = elapsed_ms(t8, t9);

    const auto t10 = Clock::now();
    if (world.prepareActors) {
        world.prepareActors(static_mesh);
    }
    const auto t11 = Clock::now();
    r.startup.prepare_actors_ms = elapsed_ms(t10, t11);

    r.assets = scan_asset_disk(r.yaml);

    std::error_code ec;
    if (fs::exists("assets/bake/probes.bin", ec)) {
        r.probes.present = true;
        r.probes.disk_bytes = fs::file_size("assets/bake/probes.bin", ec);
        ProbeAtlas atlas;
        if (probesLoad("assets/bake/probes.bin", atlas)) {
            r.probes.w = atlas.w;
            r.probes.h = atlas.h;
            r.probes.grids = atlas.grids.size();
            r.probes.rgba_bytes = atlas.px.size();
            for (const auto& g : atlas.grids) {
                r.probes.total_probes += static_cast<size_t>(g.nx) * static_cast<size_t>(g.ny) *
                                         static_cast<size_t>(g.nz);
            }
        }
    }

    std::set<std::string> boot_set(r.yaml.boot_models.begin(), r.yaml.boot_models.end());
    const auto tm0 = Clock::now();
    r.models.reserve(world.models.size());
    for (size_t i = 0; i < world.models.size(); ++i) {
        ModelReport mr;
        mr.index = static_cast<int>(i);
        mr.dir = world.models[i].dir ? world.models[i].dir : "";
        mr.cast_shadow = world.models[i].castShadow;
        mr.is_boot = boot_set.contains(mr.dir);
        std::string model_path = "assets/models/" + mr.dir;
        mr.disk_bytes = dir_size_bytes(model_path);

        GCpuModel cpu;
        if (gltfParse(model_path, mr.dir, cpu)) {
            mr.parsed = true;
            mr.prims = cpu.prims.size();
            for (const auto& p : cpu.prims) {
                const size_t nv = p.v.size() / 12;
                mr.verts += nv;
                mr.tris += p.idx.empty() ? nv / 3 : p.idx.size() / 3;
                if (p.mat >= 0 && static_cast<size_t>(p.mat) < cpu.mats.size()) {
                    const auto& gm = cpu.mats[p.mat];
                    if (gm.blend) {
                        ++mr.blend_prims;
                    }
                    if (gm.flame) {
                        ++mr.flame_prims;
                    }
                    if (gm.glow) {
                        ++mr.glow_prims;
                    }
                }
            }
            inspect_model_textures(model_path, cpu, mr);
        }
        r.models.push_back(std::move(mr));
    }
    const auto tm1 = Clock::now();
    r.startup.gltf_parse_ms = elapsed_ms(tm0, tm1);
    r.startup.total_ms = elapsed_ms(t_start, tm1);

    for (const auto& prop : world.props) {
        if (prop.model >= 0 && static_cast<size_t>(prop.model) < r.models.size()) {
            ++r.models[prop.model].prop_instances;
        }
    }

    const size_t n_mats = matCount();
    r.materials.reserve(n_mats);
    for (size_t i = 0; i < n_mats; ++i) {
        const MatDef& def = matDef(static_cast<int>(i));
        const MatTex& tex = matTex(static_cast<int>(i));
        MaterialReport mr;
        mr.id = static_cast<int>(i);
        mr.name = def.name;
        mr.proj = def.proj;
        mr.mode = def.mode;
        mr.alpha_coverage = def.alphaCoverage;
        mr.additive = def.additive;
        mr.has_inlay = (def.inlay != nullptr);
        mr.wind = def.wind;
        mr.reflection = def.reflection;
        mr.emis = def.emis;
        mr.source = tex.source;
        mr.alb_w = tex.albedo.w;
        mr.alb_h = tex.albedo.h;
        mr.norm_w = tex.hasN ? tex.normal.w : 0;
        mr.norm_h = tex.hasN ? tex.normal.h : 0;
        mr.arm_w = tex.hasA ? tex.arm.w : 0;
        mr.arm_h = tex.hasA ? tex.arm.h : 0;
        mr.cpu_bytes = tex.albedo.px.size() + (tex.hasN ? tex.normal.px.size() : 0) +
                       (tex.hasA ? tex.arm.px.size() : 0);
        mr.gpu_bytes = gpu_rgba8_with_mips(mr.alb_w, mr.alb_h) +
                       gpu_rgba8_with_mips(mr.norm_w, mr.norm_h) +
                       gpu_rgba8_with_mips(mr.arm_w, mr.arm_h);
        r.materials.push_back(std::move(mr));
    }

    r.zones.resize(std::max(0, world.nZones));
    for (int zi = 0; zi < world.nZones; ++zi) {
        const Zone& z = world.zones[zi];
        ZoneReport zr;
        zr.index = zi;
        zr.key = z.key;
        zr.label = z.label;
        zr.mn = z.mn;
        zr.mx = z.mx;
        zr.probe_spacing = z.probeSpacing;
        r.zones[zi] = std::move(zr);
    }
    r.unzoned.index = -1;
    r.unzoned.key = "shared";
    r.unzoned.label = "Unzoned / Shared";

    std::vector<std::map<int, size_t>> zone_mat_tris(r.zones.size());
    std::map<int, size_t> unzoned_mat_tris;
    std::vector<std::set<int>> mat_zones(n_mats);

    for (size_t vi = 0; vi + 2 < static_mesh.v.size(); vi += 3) {
        const Vert& v0 = static_mesh.v[vi];
        const Vert& v1 = static_mesh.v[vi + 1];
        const Vert& v2 = static_mesh.v[vi + 2];
        const int mat_id = static_cast<int>(std::lround(v0.mt));
        ++r.static_total_tris;
        if (mat_id >= 0 && static_cast<size_t>(mat_id) < n_mats) {
            ++r.materials[mat_id].static_tris;
        }
        const V3 center{(v0.px + v1.px + v2.px) / 3.f, (v0.py + v1.py + v2.py) / 3.f,
                        (v0.pz + v1.pz + v2.pz) / 3.f};
        const int zi = find_zone_for_point(world, center);
        if (zi >= 0 && static_cast<size_t>(zi) < r.zones.size()) {
            ++r.zones[zi].static_tris;
            ++zone_mat_tris[zi][mat_id];
            if (mat_id >= 0 && static_cast<size_t>(mat_id) < n_mats) {
                mat_zones[mat_id].insert(zi);
            }
        } else {
            ++r.unzoned.static_tris;
            ++unzoned_mat_tris[mat_id];
        }
    }

    for (size_t m = 0; m < n_mats; ++m) {
        r.materials[m].static_zone_hits = static_cast<int>(mat_zones[m].size());
        if (r.materials[m].static_tris > 0) {
            ++r.static_active_mats;
        }
    }

    for (size_t zi = 0; zi < r.zones.size(); ++zi) {
        for (const auto& [mat_id, cnt] : zone_mat_tris[zi]) {
            r.zones[zi].material_tris.emplace_back(mat_id, cnt);
        }
        std::sort(r.zones[zi].material_tris.begin(), r.zones[zi].material_tris.end(),
                  [](const auto& a, const auto& b) { return a.second > b.second; });
        r.zones[zi].static_mat_batches = static_cast<int>(r.zones[zi].material_tris.size());
    }
    for (const auto& [mat_id, cnt] : unzoned_mat_tris) {
        r.unzoned.material_tris.emplace_back(mat_id, cnt);
    }
    std::sort(r.unzoned.material_tris.begin(), r.unzoned.material_tris.end(),
              [](const auto& a, const auto& b) { return a.second > b.second; });
    r.unzoned.static_mat_batches = static_cast<int>(r.unzoned.material_tris.size());

    for (int li = 0; li < world.nlights; ++li) {
        const Light& light = world.lights[li];
        bool matched = false;
        for (size_t zi = 0; zi < r.zones.size(); ++zi) {
            if (light_affects_zone(light, world.zones[zi])) {
                matched = true;
                r.zones[zi].light_indices.push_back(li);
                ++r.zones[zi].total_lights;
                if (light.dynamic) {
                    ++r.zones[zi].dynamic_lights;
                }
                if (light.shadow >= 0) {
                    ++r.zones[zi].shadow_lights;
                }
            }
        }
        if (!matched) {
            r.unzoned.light_indices.push_back(li);
            ++r.unzoned.total_lights;
        }
    }

    for (size_t di = 0; di < display_details.size(); ++di) {
        const DetailGroup& dg = display_details[di];
        DetailGroupReport dgr;
        dgr.index = static_cast<int>(di);
        dgr.center = dg.center;
        dgr.switch_distance = dg.switchDistance;
        dgr.fade_width = dg.fadeWidth;
        dgr.near_tris = dg.near.v.size() / 3;
        dgr.far_tris = dg.far.v.size() / 3;
        dgr.shadow_tris = dg.shadow.v.size() / 3;
        dgr.zone = find_zone_for_point(world, dg.center);
        ZoneReport& target = (dgr.zone >= 0 && static_cast<size_t>(dgr.zone) < r.zones.size())
                                 ? r.zones[dgr.zone]
                                 : r.unzoned;
        ++target.detail_groups;
        target.detail_near_tris += dgr.near_tris;
        target.detail_far_tris += dgr.far_tris;
        target.detail_shadow_tris += dgr.shadow_tris;
        target.detail_indices.push_back(dgr.index);
        r.detail_groups.push_back(dgr);
    }

    for (const auto& dg : bake_details) {
        r.detail_bake_tris += dg.near.v.size() / 3 + dg.far.v.size() / 3;
    }

    for (size_t pi = 0; pi < world.props.size(); ++pi) {
        const int zi = find_zone_for_point(world, world.props[pi].pos);
        ZoneReport& target =
            (zi >= 0 && static_cast<size_t>(zi) < r.zones.size()) ? r.zones[zi] : r.unzoned;
        ++target.props;
        target.prop_indices.push_back(static_cast<int>(pi));
    }

    for (size_t ii = 0; ii < world.inters.size(); ++ii) {
        const auto& in = world.inters[ii];
        V3 mid{0.5f * (in.x0 + in.x1), 0.5f * (in.y0 + in.y1), 0.5f * (in.z0 + in.z1)};
        const int zi = find_zone_for_point(world, mid);
        ZoneReport& target =
            (zi >= 0 && static_cast<size_t>(zi) < r.zones.size()) ? r.zones[zi] : r.unzoned;
        ++target.interactables;
        target.interact_indices.push_back(static_cast<int>(ii));
    }

    for (size_t si = 0; si < world.seats.size(); ++si) {
        const int zi = find_zone_for_point(world, world.seats[si].eye);
        ZoneReport& target =
            (zi >= 0 && static_cast<size_t>(zi) < r.zones.size()) ? r.zones[zi] : r.unzoned;
        ++target.seats;
        target.seat_indices.push_back(static_cast<int>(si));
    }

    for (const auto& col : world.cols) {
        float cx = 0.5f * (col.x0 + col.x1);
        float cz = 0.5f * (col.z0 + col.z1);
        bool hit = false;
        for (size_t zi = 0; zi < r.zones.size(); ++zi) {
            if (point_in_zone_xz(cx, cz, world.zones[zi])) {
                ++r.zones[zi].colliders;
                hit = true;
                break;
            }
        }
        if (!hit) {
            ++r.unzoned.colliders;
        }
    }

    // Headless per-frame simulation profile.
    NullHost host;
    const int n_frames = std::clamp(opt.profile_frames, 1, 5000);
    std::vector<double> frame_times;
    frame_times.reserve(n_frames);
    MeshBuilder dyn_mesh;
    if (world.dynReserve) {
        world.dynReserve();
    }

    double sum_tick = 0.0;
    double sum_actors = 0.0;
    double sum_dyn = 0.0;
    uint64_t prev_cast_hash = 0;
    bool have_prev_cast = false;
    int prev_cast_count = -1;

    for (int f = 0; f < n_frames; ++f) {
        constexpr float dt = 1.0f / 60.0f;
        const float t = static_cast<float>(f) * dt;
        const float yaw = world.spawnYaw + 0.35f * std::sin(t * 0.8f);
        DynState ds;
        ds.player = world.spawn;
        ds.eye = V3{world.spawn.x, world.spawn.y + 1.6f, world.spawn.z};
        ds.look = V3{std::sin(yaw), 0.f, std::cos(yaw)};
        ds.zone = world.zoneAt ? world.zoneAt(ds.player) : 0;
        if (world.groundY) {
            (void)world.groundY(ds.player.x, ds.player.z);
        }

        const auto ft0 = Clock::now();
        if (world.tick) {
            world.tick(dt, host);
        }
        const auto ft1 = Clock::now();
        if (world.stepActors) {
            world.stepActors(dt, ds);
        }
        const auto ft2 = Clock::now();

        dyn_mesh.clear();
        DynRanges ranges{0, 0, 0, 0};
        if (world.buildDynamic) {
            world.buildDynamic(dyn_mesh, t, yaw, ds, ranges);
        }
        const auto ft3 = Clock::now();

        const double ms_tick = elapsed_ms(ft0, ft1);
        const double ms_actors = elapsed_ms(ft1, ft2);
        const double ms_dyn = elapsed_ms(ft2, ft3);
        sum_tick += ms_tick;
        sum_actors += ms_actors;
        sum_dyn += ms_dyn;
        frame_times.push_back(ms_tick + ms_actors + ms_dyn);

        const int total_v = ranges.total > 0 ? ranges.total : static_cast<int>(dyn_mesh.v.size());
        r.profile.max_dyn_verts = std::max(r.profile.max_dyn_verts, total_v);
        r.profile.max_cast_verts = std::max(r.profile.max_cast_verts, ranges.cast);
        r.profile.max_cards_verts = std::max(r.profile.max_cards_verts, ranges.cards);
        r.profile.max_blend_verts = std::max(r.profile.max_blend_verts, ranges.blend);
        r.profile.total_dyn_tris_last = total_v / 3;

        if (ranges.cast > 0) {
            const uint64_t h = hash_verts(dyn_mesh.v, ranges.cast);
            if (have_prev_cast && (h != prev_cast_hash || ranges.cast != prev_cast_count)) {
                ++r.profile.cast_mutations;
            }
            prev_cast_hash = h;
            prev_cast_count = ranges.cast;
            have_prev_cast = true;
        }
    }

    r.profile.frames = n_frames;
    r.profile.avg_tick_ms = sum_tick / n_frames;
    r.profile.avg_actors_ms = sum_actors / n_frames;
    r.profile.avg_dyn_ms = sum_dyn / n_frames;
    std::sort(frame_times.begin(), frame_times.end());
    r.profile.min_ms = frame_times.front();
    r.profile.max_ms = frame_times.back();
    const size_t p95_idx = std::min(frame_times.size() - 1, (frame_times.size() * 95) / 100);
    r.profile.p95_ms = frame_times[p95_idx];
    r.profile.avg_ms =
        std::accumulate(frame_times.begin(), frame_times.end(), 0.0) / frame_times.size();

    // Diagnostics & recommendations.
    if (!r.probes.present) {
        r.diagnostics.push_back(
            {"warn", "bake",
             "assets/bake/probes.bin missing (scene falls back to analytic lamps)."});
    }
    if (r.assets.boot_bytes > 12ULL * 1024ULL * 1024ULL) {
        r.diagnostics.push_back({"warn", "assets",
                                 "Boot pack on disk is " + fmt_bytes(r.assets.boot_bytes) +
                                     "; move heavy non-entry models out of loading.bootModels or "
                                     "mark runtime paths direct."});
    }
    for (const auto& mr : r.models) {
        if (mr.tris > 20000) {
            r.diagnostics.push_back(
                {"warn", "geometry",
                 "Model '" + mr.dir + "' has " + fmt_num(mr.tris) +
                     " triangles (consider decimating or merging static parts)."});
        }
        for (const auto& tex : mr.textures) {
            if (tex.w > 1024 || tex.h > 1024) {
                r.diagnostics.push_back({"warn", "textures",
                                         "Model texture '" + mr.dir + "/" + tex.rel_path + "' is " +
                                             std::to_string(tex.w) + "x" + std::to_string(tex.h) +
                                             " (" + fmt_bytes(tex.gpu_bytes) + " GPU est.)."});
            }
        }
    }
    for (const auto& mat : r.materials) {
        if (mat.alb_w > 1024 || mat.alb_h > 1024) {
            r.diagnostics.push_back({"warn", "textures",
                                     "Material #" + std::to_string(mat.id) + " '" + mat.name +
                                         "' albedo is " + std::to_string(mat.alb_w) + "x" +
                                         std::to_string(mat.alb_h) + "."});
        }
        if (mat.static_tris > 40000) {
            r.diagnostics.push_back({"note", "geometry",
                                     "Static material #" + std::to_string(mat.id) + " '" +
                                         mat.name + "' emits " + fmt_num(mat.static_tris) +
                                         " triangles across " +
                                         std::to_string(mat.static_zone_hits) + " zones."});
        }
    }
    int total_shadow_slots = 0;
    int dyn_lights = 0;
    for (int li = 0; li < world.nlights; ++li) {
        if (world.lights[li].dynamic) {
            ++dyn_lights;
        }
        if (world.lights[li].shadow >= 0) {
            ++total_shadow_slots;
        }
    }
    if (total_shadow_slots > 4) {
        r.diagnostics.push_back(
            {"warn", "lights",
             std::to_string(total_shadow_slots) +
                 " shadow-casting lights active (renderer allocates 4 shadow map slots)."});
    }
    for (const auto& zr : r.zones) {
        if (zr.dynamic_lights > 4) {
            r.diagnostics.push_back({"warn", "lights",
                                     "Zone '" + zr.key + "' overlaps " +
                                         std::to_string(zr.dynamic_lights) + " dynamic lights (" +
                                         std::to_string(zr.shadow_lights) + " shadow-casting)."});
        }
    }
    if (r.profile.max_cast_verts > 0 && r.profile.cast_mutations > 0) {
        r.diagnostics.push_back(
            {"note", "shadows",
             "Dynamic shadow range [0, cast=" + std::to_string(r.profile.max_cast_verts) +
                 ") mutated on " + std::to_string(r.profile.cast_mutations) + "/" +
                 std::to_string(r.profile.frames) +
                 " idle frames (forces dynamic shadow redraw every mutated frame)."});
    }
    for (const auto& dg : r.detail_groups) {
        if (dg.switch_distance <= 0.f) {
            r.diagnostics.push_back(
                {"warn", "details",
                 "DetailGroup #" + std::to_string(dg.index) +
                     " has switchDistance <= 0 (near/far LOD never switches)."});
        }
        if (dg.far_tris > 0 && dg.near_tris > 0 && dg.far_tris * 2 > dg.near_tris) {
            r.diagnostics.push_back({"note", "details",
                                     "DetailGroup #" + std::to_string(dg.index) + " far mesh (" +
                                         fmt_num(dg.far_tris) + " tris) is >50% of near mesh (" +
                                         fmt_num(dg.near_tris) + " tris)."});
        }
    }
    if (r.diagnostics.empty()) {
        r.diagnostics.push_back(
            {"ok", "health",
             "No obvious static geometry, texture, lighting, or LOD hotspots found."});
    }
    (void)dyn_lights;
    return r;
}

void print_header(const Report& r, const Color& c) {
    const World& w = *r.world;
    std::printf("%s%sDESSENDRE INSPECT%s  %s%s%s (%sid=%s%s)\n", c.bold(), c.cyan(), c.reset(),
                c.bold(), w.title ? w.title : "(untitled)", c.reset(), c.dim(),
                w.id ? w.id : "world", c.reset());
    std::printf(
        "  spawn=(%.2f, %.2f, %.2f) yaw=%.1f deg | zones=%d | lights=%d | static=%s tris (%zu "
        "mats)\n",
        w.spawn.x, w.spawn.y, w.spawn.z, w.spawnYaw, w.nZones, w.nlights,
        fmt_num(r.static_total_tris).c_str(), r.static_active_mats);
    std::printf(
        "  models=%zu (%zu props) | details=%zu groups | interact=%zu | seats=%zu | entries=%zu | "
        "exhibits=%zu\n",
        w.models.size(), w.props.size(), r.detail_groups.size(), w.inters.size(), w.seats.size(),
        w.entries.size(), w.exhibits.size());
    std::printf("  grade: exp=%.2f probe=%.2f sky=%.2f bloom=%.2f shafts=%.2f ao=%.2f refl=%s "
                "kuwahara=%s\n",
                w.grade.exposure, w.grade.probeGain, w.grade.skyGain, w.grade.bloom, w.grade.shafts,
                w.grade.aoStrength, w.grade.reflections ? "on" : "off",
                w.grade.kuwahara ? "on" : "off");
}

void print_zone_subtree(const ZoneReport& zr, const Report& r, const Color& c, bool is_last) {
    const World& w = *r.world;
    const char* branch = is_last ? "└─" : "├─";
    const char* rail = is_last ? "   " : "│  ";

    std::printf("%s%s %sZone[%d]%s %s\"%s\"%s (%s)  %s[%.1f..%.1f, %.1f..%.1f, %.1f..%.1f]%s\n",
                c.dim(), branch, c.cyan(), zr.index, c.reset(), c.bold(), zr.key.c_str(), c.reset(),
                zr.label.c_str(), c.dim(), zr.mn.x, zr.mx.x, zr.mn.y, zr.mx.y, zr.mn.z, zr.mx.z,
                c.reset());

    std::printf(
        "%s   static=%s tris (%d mats) | lights=%d (%d dyn, %d shadow) | details=%d (%s near / %s "
        "far) | props=%d | interact=%d | seats=%d | cols=%d\n",
        rail, fmt_num(zr.static_tris).c_str(), zr.static_mat_batches, zr.total_lights,
        zr.dynamic_lights, zr.shadow_lights, zr.detail_groups, fmt_num(zr.detail_near_tris).c_str(),
        fmt_num(zr.detail_far_tris).c_str(), zr.props, zr.interactables, zr.seats, zr.colliders);

    if (!zr.light_indices.empty()) {
        std::printf("%s   ├─ %sLights (%zu)%s\n", rail, c.yellow(), zr.light_indices.size(),
                    c.reset());
        for (size_t i = 0; i < zr.light_indices.size(); ++i) {
            const int li = zr.light_indices[i];
            const Light& l = w.lights[li];
            const bool last_l = (i + 1 == zr.light_indices.size());
            std::printf("%s   │  %s #%d %-16s %s %s r=%.1f int=%.2f%s\n", rail,
                        last_l ? "└─" : "├─", li, l.name ? l.name : "(unnamed)",
                        l.dynamic ? "dyn" : "static",
                        l.shadow >= 0 ? ("shadow=" + std::to_string(l.shadow)).c_str() : "noshadow",
                        l.radius, l.intensity, l.flicker ? " flicker" : "");
        }
    }

    if (!zr.material_tris.empty()) {
        const size_t show_n = std::min<size_t>(5, zr.material_tris.size());
        std::printf("%s   ├─ %sStaticBatches (top %zu of %zu)%s\n", rail, c.green(), show_n,
                    zr.material_tris.size(), c.reset());
        for (size_t i = 0; i < show_n; ++i) {
            const int mat_id = zr.material_tris[i].first;
            const size_t tris = zr.material_tris[i].second;
            const char* mname = (mat_id >= 0 && static_cast<size_t>(mat_id) < r.materials.size())
                                    ? r.materials[mat_id].name.c_str()
                                    : "?";
            const bool last_m = (i + 1 == show_n);
            std::printf("%s   │  %s mat#%d %-22s %s tris\n", rail, last_m ? "└─" : "├─", mat_id,
                        mname, fmt_num(tris).c_str());
        }
    }

    if (!zr.detail_indices.empty()) {
        std::printf("%s   ├─ %sDetailGroups (%zu)%s\n", rail, c.magenta(), zr.detail_indices.size(),
                    c.reset());
        for (size_t i = 0; i < zr.detail_indices.size(); ++i) {
            const auto& dg = r.detail_groups[zr.detail_indices[i]];
            const bool last_d = (i + 1 == zr.detail_indices.size());
            std::printf(
                "%s   │  %s group#%d switch=%.1fm fade=%.1fm near=%s far=%s shadow=%s tris\n", rail,
                last_d ? "└─" : "├─", dg.index, dg.switch_distance, dg.fade_width,
                fmt_num(dg.near_tris).c_str(), fmt_num(dg.far_tris).c_str(),
                fmt_num(dg.shadow_tris).c_str());
        }
    }

    if (!zr.prop_indices.empty()) {
        std::map<int, int> counts;
        for (int pi : zr.prop_indices) {
            counts[w.props[pi].model]++;
        }
        std::printf("%s   └─ %sProps (%zu instances, %zu models)%s\n", rail, c.cyan(),
                    zr.prop_indices.size(), counts.size(), c.reset());
        size_t idx = 0;
        for (const auto& [mid, cnt] : counts) {
            ++idx;
            const char* mdir = (mid >= 0 && static_cast<size_t>(mid) < r.models.size())
                                   ? r.models[mid].dir.c_str()
                                   : "?";
            std::printf("%s      %s model#%d %-24s x%d\n", rail,
                        (idx == counts.size()) ? "└─" : "├─", mid, mdir, cnt);
        }
    }
}

void print_tree(const Report& r, const Options& opt, const Color& c) {
    std::printf("\n%s%sSCENE TREE%s", c.bold(), c.cyan(), c.reset());
    if (!opt.tree_zone.empty()) {
        std::printf(" (filter=%s)", opt.tree_zone.c_str());
    }
    std::printf("\n");
    std::printf("%sWorldRoot%s (%s)\n", c.bold(), c.reset(), r.world->id ? r.world->id : "world");

    std::vector<const ZoneReport*> filtered;
    for (const auto& zr : r.zones) {
        if (opt.tree_zone.empty() || contains_icase(zr.key, opt.tree_zone) ||
            contains_icase(zr.label, opt.tree_zone)) {
            filtered.push_back(&zr);
        }
    }
    const bool include_unzoned =
        opt.tree_zone.empty() && (r.unzoned.static_tris > 0 || r.unzoned.total_lights > 0 ||
                                  r.unzoned.props > 0 || r.unzoned.detail_groups > 0);
    if (include_unzoned) {
        filtered.push_back(&r.unzoned);
    }

    for (size_t i = 0; i < filtered.size(); ++i) {
        print_zone_subtree(*filtered[i], r, c, i + 1 == filtered.size());
    }
}

void print_assets(const Report& r, const Color& c) {
    std::printf("\n%s%sASSET & MEMORY BUDGET%s\n", c.bold(), c.cyan(), c.reset());
    std::printf("  disk layout (world.yaml: %s, bootModels=%zu, direct=%zu):\n",
                r.yaml.found ? "found" : "missing", r.yaml.boot_models.size(),
                r.yaml.direct_prefixes.size());
    std::printf("    boot           %10s  (%d files)\n", fmt_bytes(r.assets.boot_bytes).c_str(),
                r.assets.boot_files);
    std::printf("    deferred       %10s  (%d files)\n",
                fmt_bytes(r.assets.deferred_model_bytes).c_str(), r.assets.deferred_model_files);
    std::printf("    direct         %10s  (%d files)\n", fmt_bytes(r.assets.direct_bytes).c_str(),
                r.assets.direct_files);
    std::printf("    bake/other     %10s  (%d files)\n",
                fmt_bytes(r.assets.other_asset_bytes).c_str(), r.assets.other_asset_files);
    std::printf("    content        %10s  (%d files)\n", fmt_bytes(r.assets.content_bytes).c_str(),
                r.assets.content_files);
    std::printf("    total disk     %10s\n", fmt_bytes(r.assets.total_disk_bytes).c_str());

    if (r.probes.present) {
        std::printf("  probes: %dx%d atlas, %zu grids, %s probes | disk=%s gpu_rgba8=%s\n",
                    r.probes.w, r.probes.h, r.probes.grids, fmt_num(r.probes.total_probes).c_str(),
                    fmt_bytes(r.probes.disk_bytes).c_str(), fmt_bytes(r.probes.rgba_bytes).c_str());
    } else {
        std::printf("  probes: none (assets/bake/probes.bin not found)\n");
    }

    uint64_t total_mat_cpu = 0;
    uint64_t total_mat_gpu = 0;
    for (const auto& m : r.materials) {
        total_mat_cpu += m.cpu_bytes;
        total_mat_gpu += m.gpu_bytes;
    }
    uint64_t total_model_gpu = 0;
    for (const auto& m : r.models) {
        total_model_gpu += m.gpu_tex_bytes;
    }
    std::printf("  decoded textures: static_mats=%s CPU (%s GPU w/ mips) | models=%s GPU w/ mips\n",
                fmt_bytes(total_mat_cpu).c_str(), fmt_bytes(total_mat_gpu).c_str(),
                fmt_bytes(total_model_gpu).c_str());

    if (!r.models.empty()) {
        std::printf("\n  Models:\n");
        for (const auto& m : r.models) {
            std::printf("    [%2d] %-24s pack=%-8s inst=%2d tris=%7s tex=%9s disk=%9s%s\n", m.index,
                        m.dir.c_str(), m.is_boot ? "boot" : "deferred", m.prop_instances,
                        fmt_num(m.tris).c_str(), fmt_bytes(m.gpu_tex_bytes).c_str(),
                        fmt_bytes(m.disk_bytes).c_str(), m.cast_shadow ? "" : " (noshadow)");
        }
    }

    std::vector<const MaterialReport*> top_mats;
    top_mats.reserve(r.materials.size());
    for (const auto& m : r.materials) {
        if (m.static_tris > 0 || m.gpu_bytes > 0) {
            top_mats.push_back(&m);
        }
    }
    std::sort(top_mats.begin(), top_mats.end(), [](const auto* a, const auto* b) {
        if (a->gpu_bytes != b->gpu_bytes) {
            return a->gpu_bytes > b->gpu_bytes;
        }
        return a->static_tris > b->static_tris;
    });
    const size_t show_m = std::min<size_t>(12, top_mats.size());
    if (show_m > 0) {
        std::printf("\n  Top Materials (by GPU texture size / static tris):\n");
        for (size_t i = 0; i < show_m; ++i) {
            const auto* m = top_mats[i];
            std::printf("    [%2d] %-20s %-8s %-5s alb=%4dx%-4d gpu=%9s tris=%7s (%s)\n", m->id,
                        m->name.c_str(), mat_mode_name(m->mode), mat_proj_name(m->proj), m->alb_w,
                        m->alb_h, fmt_bytes(m->gpu_bytes).c_str(), fmt_num(m->static_tris).c_str(),
                        m->source.c_str());
        }
    }
}

void print_lights(const Report& r, const Color& c) {
    const World& w = *r.world;
    std::printf("\n%s%sLIGHTING AUDIT%s (%d lights)\n", c.bold(), c.cyan(), c.reset(), w.nlights);
    for (int i = 0; i < w.nlights; ++i) {
        const Light& l = w.lights[i];
        int overlap = 0;
        for (int zi = 0; zi < w.nZones; ++zi) {
            if (light_affects_zone(l, w.zones[zi])) {
                ++overlap;
            }
        }
        std::printf("  [%2d] %-20s %-6s shadow=%2d r=%5.1f int=%5.2f pos=(%6.2f,%5.2f,%6.2f) "
                    "zones=%d%s%s\n",
                    i, l.name ? l.name : "(unnamed)", l.dynamic ? "dyn" : "static", l.shadow,
                    l.radius, l.intensity, l.pos.x, l.pos.y, l.pos.z, overlap,
                    l.directional ? " dir" : "", l.flicker ? " flicker" : "");
    }
}

void print_profile(const Report& r, const Color& c) {
    std::printf("\n%s%sSTARTUP & FRAME PROFILE%s (%d simulated frames @ 60 Hz)\n", c.bold(),
                c.cyan(), c.reset(), r.profile.frames);
    std::printf("  startup: init=%.2fms | matLoad=%.2fms | static=%.2fms | details=%.2fms | "
                "actors=%.2fms | gltf=%.2fms | total=%.2fms\n",
                r.startup.world_init_ms, r.startup.mat_load_ms, r.startup.build_static_ms,
                r.startup.build_details_display_ms + r.startup.build_details_bake_ms,
                r.startup.prepare_actors_ms, r.startup.gltf_parse_ms, r.startup.total_ms);
    std::printf(
        "  cpu frame: avg=%.3fms (tick=%.3f, actors=%.3f, dyn=%.3f) | min=%.3fms p95=%.3fms "
        "max=%.3fms\n",
        r.profile.avg_ms, r.profile.avg_tick_ms, r.profile.avg_actors_ms, r.profile.avg_dyn_ms,
        r.profile.min_ms, r.profile.p95_ms, r.profile.max_ms);
    std::printf(
        "  dyn ranges (max verts): total=%d (%d tris last) | cast=%d | cards=%d | blend=%d | "
        "cast_mutations=%d/%d\n",
        r.profile.max_dyn_verts, r.profile.total_dyn_tris_last, r.profile.max_cast_verts,
        r.profile.max_cards_verts, r.profile.max_blend_verts, r.profile.cast_mutations,
        r.profile.frames);
    std::printf("  browser runtime probe: call window.__dessendre.profile() in DevTools console\n");
}

void print_diagnostics(const Report& r, const Color& c) {
    std::printf("\n%s%sDIAGNOSTICS%s\n", c.bold(), c.cyan(), c.reset());
    for (const auto& d : r.diagnostics) {
        const char* tag = c.green();
        const char* label = "OK";
        if (d.severity == "warn") {
            tag = c.red();
            label = "WARN";
        } else if (d.severity == "note") {
            tag = c.yellow();
            label = "NOTE";
        }
        std::printf("  %s[%-4s]%s %-9s %s\n", tag, label, c.reset(), d.category.c_str(),
                    d.message.c_str());
    }
}

void print_inspect_query(const Report& r, std::string_view query, const Color& c) {
    const World& w = *r.world;
    std::printf("\n%s%sINSPECT%s query=\"%.*s\"\n", c.bold(), c.cyan(), c.reset(),
                static_cast<int>(query.size()), query.data());
    int hits = 0;

    for (const auto& z : r.zones) {
        if (contains_icase(z.key, query) || contains_icase(z.label, query)) {
            ++hits;
            print_zone_subtree(z, r, c, true);
        }
    }
    for (const auto& m : r.materials) {
        if (contains_icase(m.name, query) || contains_icase(m.source, query)) {
            ++hits;
            std::printf(
                "  Material #%d \"%s\" mode=%s proj=%s alb=%dx%d norm=%dx%d arm=%dx%d gpu=%s "
                "tris=%s refl=%.2f wind=%.2f inlay=%s source=%s\n",
                m.id, m.name.c_str(), mat_mode_name(m.mode), mat_proj_name(m.proj), m.alb_w,
                m.alb_h, m.norm_w, m.norm_h, m.arm_w, m.arm_h, fmt_bytes(m.gpu_bytes).c_str(),
                fmt_num(m.static_tris).c_str(), m.reflection, m.wind, m.has_inlay ? "yes" : "no",
                m.source.c_str());
        }
    }
    for (const auto& m : r.models) {
        if (contains_icase(m.dir, query)) {
            ++hits;
            std::printf("  Model #%d \"%s\" pack=%s inst=%d prims=%zu verts=%zu tris=%zu blend=%zu "
                        "disk=%s gpu_tex=%s\n",
                        m.index, m.dir.c_str(), m.is_boot ? "boot" : "deferred", m.prop_instances,
                        m.prims, m.verts, m.tris, m.blend_prims, fmt_bytes(m.disk_bytes).c_str(),
                        fmt_bytes(m.gpu_tex_bytes).c_str());
            for (const auto& t : m.textures) {
                std::printf("    tex %-30s %dx%d (%dch) disk=%s gpu=%s\n", t.rel_path.c_str(), t.w,
                            t.h, t.comp, fmt_bytes(t.disk_bytes).c_str(),
                            fmt_bytes(t.gpu_bytes).c_str());
            }
        }
    }
    for (int i = 0; i < w.nlights; ++i) {
        const Light& l = w.lights[i];
        const char* name = l.name ? l.name : "(unnamed)";
        if (contains_icase(name, query)) {
            ++hits;
            std::printf(
                "  Light #%d \"%s\" dyn=%s shadow=%d pos=(%.2f,%.2f,%.2f) col=(%.2f,%.2f,%.2f) "
                "r=%.2f int=%.2f\n",
                i, name, l.dynamic ? "yes" : "no", l.shadow, l.pos.x, l.pos.y, l.pos.z, l.col.x,
                l.col.y, l.col.z, l.radius, l.intensity);
        }
    }
    for (size_t i = 0; i < w.inters.size(); ++i) {
        const auto& in = w.inters[i];
        if (contains_icase(in.label, query)) {
            ++hits;
            std::printf(
                "  Interact #%zu \"%s\" type=%d arg=%d enabled=%s box=[%.1f..%.1f,%.1f..%.1f]\n", i,
                in.label.c_str(), in.type, in.arg, in.enabled ? "yes" : "no", in.x0, in.x1, in.z0,
                in.z1);
        }
    }
    for (size_t i = 0; i < w.exhibits.size(); ++i) {
        const auto& ex = w.exhibits[i];
        if (contains_icase(ex.id, query) || contains_icase(ex.title, query)) {
            ++hits;
            std::printf("  Exhibit #%zu \"%s\" (%s) image=%s\n", i, ex.id.c_str(), ex.title.c_str(),
                        ex.image.c_str());
        }
    }
    if (hits == 0) {
        std::printf("  No matching zone, material, model, light, interactable, or exhibit.\n");
    }
}

void print_json(const Report& r) {
    const World& w = *r.world;
    std::printf("{\n");
    std::printf("  \"world\": {\n");
    std::printf("    \"id\": \"%s\",\n", json_escape(w.id ? w.id : "world").c_str());
    std::printf("    \"title\": \"%s\",\n", json_escape(w.title ? w.title : "").c_str());
    std::printf("    \"zones\": %d,\n", w.nZones);
    std::printf("    \"lights\": %d,\n", w.nlights);
    std::printf("    \"static_tris\": %zu,\n", r.static_total_tris);
    std::printf("    \"models\": %zu,\n", w.models.size());
    std::printf("    \"props\": %zu,\n", w.props.size());
    std::printf("    \"detail_groups\": %zu,\n", r.detail_groups.size());
    std::printf("    \"interactables\": %zu,\n", w.inters.size());
    std::printf("    \"seats\": %zu\n", w.seats.size());
    std::printf("  },\n");

    std::printf("  \"assets\": {\n");
    std::printf("    \"boot_bytes\": %llu,\n",
                static_cast<unsigned long long>(r.assets.boot_bytes));
    std::printf("    \"deferred_model_bytes\": %llu,\n",
                static_cast<unsigned long long>(r.assets.deferred_model_bytes));
    std::printf("    \"direct_bytes\": %llu,\n",
                static_cast<unsigned long long>(r.assets.direct_bytes));
    std::printf("    \"other_asset_bytes\": %llu,\n",
                static_cast<unsigned long long>(r.assets.other_asset_bytes));
    std::printf("    \"content_bytes\": %llu,\n",
                static_cast<unsigned long long>(r.assets.content_bytes));
    std::printf("    \"total_disk_bytes\": %llu,\n",
                static_cast<unsigned long long>(r.assets.total_disk_bytes));
    std::printf("    \"probes_present\": %s,\n", r.probes.present ? "true" : "false");
    std::printf("    \"probes_count\": %zu\n", r.probes.total_probes);
    std::printf("  },\n");

    std::printf("  \"startup_ms\": {\n");
    std::printf("    \"world_init\": %.3f,\n", r.startup.world_init_ms);
    std::printf("    \"mat_load\": %.3f,\n", r.startup.mat_load_ms);
    std::printf("    \"build_static\": %.3f,\n", r.startup.build_static_ms);
    std::printf("    \"build_details\": %.3f,\n",
                r.startup.build_details_display_ms + r.startup.build_details_bake_ms);
    std::printf("    \"prepare_actors\": %.3f,\n", r.startup.prepare_actors_ms);
    std::printf("    \"gltf_parse\": %.3f,\n", r.startup.gltf_parse_ms);
    std::printf("    \"total\": %.3f\n", r.startup.total_ms);
    std::printf("  },\n");

    std::printf("  \"profile\": {\n");
    std::printf("    \"frames\": %d,\n", r.profile.frames);
    std::printf("    \"avg_ms\": %.4f,\n", r.profile.avg_ms);
    std::printf("    \"min_ms\": %.4f,\n", r.profile.min_ms);
    std::printf("    \"p95_ms\": %.4f,\n", r.profile.p95_ms);
    std::printf("    \"max_ms\": %.4f,\n", r.profile.max_ms);
    std::printf("    \"max_dyn_verts\": %d,\n", r.profile.max_dyn_verts);
    std::printf("    \"max_cast_verts\": %d,\n", r.profile.max_cast_verts);
    std::printf("    \"cast_mutations\": %d\n", r.profile.cast_mutations);
    std::printf("  },\n");

    std::printf("  \"zones\": [\n");
    for (size_t i = 0; i < r.zones.size(); ++i) {
        const auto& z = r.zones[i];
        std::printf(
            "    {\"index\": %d, \"key\": \"%s\", \"label\": \"%s\", \"static_tris\": %zu, "
            "\"lights\": %d, \"dynamic_lights\": %d, \"shadow_lights\": %d, \"details\": %d, "
            "\"props\": %d}%s\n",
            z.index, json_escape(z.key).c_str(), json_escape(z.label).c_str(), z.static_tris,
            z.total_lights, z.dynamic_lights, z.shadow_lights, z.detail_groups, z.props,
            (i + 1 < r.zones.size()) ? "," : "");
    }
    std::printf("  ],\n");

    std::printf("  \"models\": [\n");
    for (size_t i = 0; i < r.models.size(); ++i) {
        const auto& m = r.models[i];
        std::printf("    {\"index\": %d, \"dir\": \"%s\", \"pack\": \"%s\", \"instances\": %d, "
                    "\"tris\": %zu, \"disk_bytes\": %llu, \"gpu_tex_bytes\": %llu}%s\n",
                    m.index, json_escape(m.dir).c_str(), m.is_boot ? "boot" : "deferred",
                    m.prop_instances, m.tris, static_cast<unsigned long long>(m.disk_bytes),
                    static_cast<unsigned long long>(m.gpu_tex_bytes),
                    (i + 1 < r.models.size()) ? "," : "");
    }
    std::printf("  ],\n");

    std::printf("  \"diagnostics\": [\n");
    for (size_t i = 0; i < r.diagnostics.size(); ++i) {
        const auto& d = r.diagnostics[i];
        std::printf("    {\"severity\": \"%s\", \"category\": \"%s\", \"message\": \"%s\"}%s\n",
                    json_escape(d.severity).c_str(), json_escape(d.category).c_str(),
                    json_escape(d.message).c_str(), (i + 1 < r.diagnostics.size()) ? "," : "");
    }
    std::printf("  ]\n");
    std::printf("}\n");
}

void print_usage() {
    std::printf(
        "Usage: tools/inspect.sh <world-dir> [options]\n"
        "  --tree[=<zone>]    Print hierarchical world scene tree (optionally filter by zone)\n"
        "  --assets           Print boot/deferred/direct package sizes, models, materials, probes\n"
        "  --lights           Print light list, dynamic/shadow counts, and zone overlap\n"
        "  --profile [N]      Run N-frame headless CPU/dynamic-mesh profile (default: 120)\n"
        "  --inspect <query>  Drill into matching zone, material, model, light, or exhibit\n"
        "  --json             Emit structured JSON output\n"
        "  --no-color         Disable ANSI terminal colors\n");
}

enum class ParseStatus { Ok, Help, Error };

ParseStatus parse_args(int argc, char** argv, Options& opt) {
    bool any_section = false;
    const char* no_color_env = std::getenv("NO_COLOR");
    opt.use_color = (isatty(STDOUT_FILENO) != 0) && (!no_color_env || no_color_env[0] == '\0');

    for (int i = 1; i < argc; ++i) {
        std::string_view arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            print_usage();
            return ParseStatus::Help;
        }
        if (arg == "--json") {
            opt.json = true;
            opt.use_color = false;
        } else if (arg == "--no-color") {
            opt.use_color = false;
        } else if (arg == "--tree") {
            opt.show_tree = true;
            any_section = true;
        } else if (arg.starts_with("--tree=")) {
            opt.show_tree = true;
            opt.tree_zone = std::string(arg.substr(7));
            any_section = true;
        } else if (arg == "--assets") {
            opt.show_assets = true;
            any_section = true;
        } else if (arg == "--lights") {
            opt.show_lights = true;
            any_section = true;
        } else if (arg == "--profile") {
            opt.show_profile = true;
            any_section = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                opt.profile_frames = std::max(1, std::atoi(argv[++i]));
            }
        } else if (arg == "--inspect") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "dessendre-inspect: --inspect requires a query\n");
                return ParseStatus::Error;
            }
            opt.show_inspect = true;
            opt.inspect_query = argv[++i];
            any_section = true;
        } else {
            std::fprintf(stderr, "dessendre-inspect: unknown option '%s'\n", argv[i]);
            print_usage();
            return ParseStatus::Error;
        }
    }
    opt.show_all = !any_section;
    return ParseStatus::Ok;
}

} // namespace

int main(int argc, char** argv) {
    Options opt;
    const ParseStatus status = parse_args(argc, argv, opt);
    if (status == ParseStatus::Help) {
        return 0;
    }
    if (status == ParseStatus::Error) {
        return 1;
    }

    Report report = collect_report(opt);
    if (opt.json) {
        print_json(report);
        return 0;
    }

    Color c{opt.use_color};
    print_header(report, c);

    if (opt.show_inspect) {
        print_inspect_query(report, opt.inspect_query, c);
        return 0;
    }

    if (opt.show_all || opt.show_profile) {
        print_profile(report, c);
    }
    if (opt.show_all || opt.show_assets) {
        print_assets(report, c);
    }
    if (opt.show_all || opt.show_lights) {
        print_lights(report, c);
    }
    if (opt.show_all || opt.show_tree) {
        print_tree(report, opt, c);
    }
    if (opt.show_all || opt.show_profile || opt.show_assets || opt.show_lights) {
        print_diagnostics(report, c);
    }
    return 0;
}
