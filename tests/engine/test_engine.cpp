// test_engine.cpp — native unit & regression tests for Dessendre core engine modules.
#include <dessendre/dessendre.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

int g_failures = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (!cond) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
        ++g_failures;
    }
}

void check_near_impl(float a, float b, float eps, const char* label, int line) {
    if (!std::isfinite(a) || !std::isfinite(b) || std::fabs(a - b) > eps) {
        std::fprintf(stderr, "FAIL line %d (%s): got %.6f expected %.6f (eps %.6f)\n", line, label,
                     static_cast<double>(a), static_cast<double>(b), static_cast<double>(eps));
        ++g_failures;
    }
}

#define CHECK(expr) check_impl(static_cast<bool>(expr), #expr, __LINE__)
#define CHECK_NEAR(a, b, eps) check_near_impl((a), (b), (eps), #a " ~= " #b, __LINE__)

struct TempDir {
    fs::path path;
    explicit TempDir(const char* name) {
        path = fs::temp_directory_path() /
               (std::string("dessendre_test_") + name + "_" + std::to_string(std::rand()));
        std::error_code ec;
        fs::remove_all(path, ec);
        fs::create_directories(path, ec);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
};

void write_text_file(const fs::path& p, const std::string& content) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

void write_bin_file(const fs::path& p, const void* data, size_t bytes) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary);
    out.write(static_cast<const char*>(data), static_cast<std::streamsize>(bytes));
}

void test_math_and_mesh_builder() {
    const V3 a{1.f, 0.f, 0.f};
    const V3 b{0.f, 1.f, 0.f};
    const V3 c = cross(a, b);
    CHECK_NEAR(c.x, 0.f, 1e-5f);
    CHECK_NEAR(c.y, 0.f, 1e-5f);
    CHECK_NEAR(c.z, 1.f, 1e-5f);
    CHECK_NEAR(dot(a, b), 0.f, 1e-5f);

    const M4 t = M4::translate(V3{3.f, -2.f, 5.f});
    const M4 s = M4::scale(V3{2.f, 2.f, 2.f});
    const M4 ts = M4::mul(t, s);
    CHECK_NEAR(ts.m[0], 2.f, 1e-5f);
    CHECK_NEAR(ts.m[12], 3.f, 1e-5f);
    CHECK_NEAR(ts.m[13], -2.f, 1e-5f);
    CHECK_NEAR(ts.m[14], 5.f, 1e-5f);

    // Regression check: MeshBuilder::rect across all axes and winding signs
    // (recently optimized by hoisting the winding check outside the cell loop).
    for (int axis = 0; axis < 3; ++axis) {
        for (float sign : {-1.f, 1.f}) {
            MeshBuilder mb;
            mb.rect(axis, 2.f, 0.f, 2.f, 0.f, 3.f, sign, 7.f, 1.f);
            // 2x3 cells * 2 tris/cell * 3 verts/tri = 36 vertices.
            CHECK(mb.v.size() == 36);
            for (size_t i = 0; i + 2 < mb.v.size(); i += 3) {
                const Vert& v0 = mb.v[i];
                const Vert& v1 = mb.v[i + 1];
                const Vert& v2 = mb.v[i + 2];
                CHECK_NEAR(v0.mt, 7.f, 1e-5f);
                const float ncomp[3] = {v0.nx, v0.ny, v0.nz};
                const int normal_dim[3] = {0, 2, 1};
                CHECK_NEAR(ncomp[normal_dim[axis]], sign, 1e-5f);
                const V3 p0{v0.px, v0.py, v0.pz};
                const V3 p1{v1.px, v1.py, v1.pz};
                const V3 p2{v2.px, v2.py, v2.pz};
                const V3 geom_n = norm(cross(p1 - p0, p2 - p0));
                const V3 stored_n{v0.nx, v0.ny, v0.nz};
                CHECK(dot(geom_n, stored_n) > 0.99f);
            }
        }
    }

    MeshBuilder box_mesh;
    box_mesh.box(V3{-1.f, 0.f, -2.f}, V3{3.f, 4.f, 2.f}, 3.f);
    CHECK(box_mesh.v.size() == 36);
}

void test_tex_alloc_and_normal_grid() {
    CpuTex t_make;
    t_make.make(8, 8, true);
    CHECK(t_make.px.size() == 8 * 8 * 4);
    CHECK(t_make.px[0] == 255 && t_make.px[3] == 255);

    CpuTex t_alloc;
    t_alloc.alloc(4, 6, false);
    CHECK(t_alloc.w == 4 && t_alloc.h == 6);
    CHECK(t_alloc.px.size() == 4 * 6 * 4);
    t_alloc.put(0, 0, 0.25f, 0.5f, 0.75f, 1.f);
    float s[4] = {};
    t_alloc.sample(0.f, 0.f, s);
    CHECK_NEAR(s[0], 0.25f, 0.02f);
    CHECK_NEAR(s[1], 0.50f, 0.02f);
    CHECK_NEAR(s[2], 0.75f, 0.02f);

    // Regression check for cached height grid inside makeNormal().
    CpuTex flat_n = makeNormal([](float /*u*/, float /*v*/) { return 0.5f; }, 32, 32, 2.f, true);
    CHECK(flat_n.w == 32 && flat_n.h == 32);
    for (size_t i = 0; i < flat_n.px.size(); i += 4) {
        CHECK(std::abs(static_cast<int>(flat_n.px[i]) - 128) <= 1);
        CHECK(std::abs(static_cast<int>(flat_n.px[i + 1]) - 128) <= 1);
        CHECK(flat_n.px[i + 2] >= 254);
        CHECK(flat_n.px[i + 3] == 255);
    }

    // Sloped X heightfield should tilt R consistently from center (128).
    CpuTex ramp_n = makeNormal([](float u, float /*v*/) { return u; }, 32, 32, 2.f, false);
    const uint8_t center_r = ramp_n.px[(16 * 32 + 16) * 4];
    CHECK(center_r < 120 || center_r > 136);

    // Periodic wave heightfield must remain smooth and normalized across seam u=0/1.
    CpuTex wave_n = makeNormal(
        [](float u, float v) {
            return 0.5f + 0.5f * std::sin(u * 2.f * TPI) * std::cos(v * 2.f * TPI);
        },
        32, 32, 1.5f, true);
    for (int y = 0; y < 32; ++y) {
        const size_t i0 = (static_cast<size_t>(y) * 32 + 0) * 4;
        const size_t i1 = (static_cast<size_t>(y) * 32 + 31) * 4;
        CHECK(std::abs(static_cast<int>(wave_n.px[i0]) - static_cast<int>(wave_n.px[i1])) <= 35);
    }
}

void test_json_parser() {
    const std::string doc =
        R"({"name":"dess\"test","count":42,"ratio":-0.25,"ok":true,"arr":[1,"two",false]})";
    JParser jp(doc);
    const J root = jp.val();
    CHECK(root.t == 4);
    CHECK(root.strOr("name", "") == "dess\"test");
    CHECK_NEAR(static_cast<float>(root.numOr("count", 0.0)), 42.f, 1e-4f);
    CHECK_NEAR(static_cast<float>(root.numOr("ratio", 0.0)), -0.25f, 1e-4f);
    const J* ok = root.find("ok");
    CHECK(ok != nullptr && ok->t == 5 && ok->b);
    const J* arr = root.find("arr");
    CHECK(arr != nullptr && arr->t == 3 && arr->size() == 3);
    CHECK(arr->at(1).s == "two");
    CHECK(arr->at(99).t == 0);
}

void test_content_and_persona() {
    const std::string md =
        "+++\ntitle = \"Engine Notes\"\ndate = \"2026-04-01\"\ntag = \"core\"\n+++\nBody text.";
    size_t body_start = 0;
    std::map<std::string, std::string> meta;
    CHECK(parseFrontMatter(md, body_start, meta));
    CHECK(meta["title"] == "Engine Notes");
    CHECK(meta["date"] == "2026-04-01");
    CHECK(md.substr(body_start) == "Body text.");
    CHECK(!dateLabel("2026-04-01").empty());

    TempDir tmp("content");
    write_text_file(tmp.path / "journal/hello.md",
                    "+++\ntitle = \"Hello Room\"\ndate = \"2026-05-02\"\n"
                    "description = \"A note\"\n+++\nRoom body.\n");
    write_text_file(tmp.path / "records/r1.md", "---\nlabel = \"First\"\n---\nRecord body.\n");

    std::vector<MdEntry> entries;
    const MdSource src[] = {{"journal", "note", true}};
    const size_t n_entries = loadMarkdown(tmp.path.string(), src, entries);
    CHECK(n_entries == 1);
    CHECK(entries.size() == 1 && entries[0].title == "Hello Room");

    std::vector<MdRecord> recs;
    const size_t n_recs = loadRecords((tmp.path / "records").string(), recs);
    CHECK(n_recs == 1 && recs[0].id == "r1" && recs[0].meta["label"] == "First");

    Persona p;
    std::string why;
    const std::string persona_md = "# The Curator\n\n"
                                   "## Character\nSteady voice.\n\n"
                                   "## Spoken lines\n"
                                   "greeting = \"Welcome.\"\n\n"
                                   "## Enter lines\n"
                                   "parlour = \"Step inside.\"\n\n"
                                   "## Suggestions\n"
                                   "parlour = \"What is here?\", \"Tell me more.\", \"Next?\"\n\n"
                                   "## The card tray\n"
                                   "- [Dessendre](https://dessendre.app)\n";
    CHECK(personaParse(persona_md, p, &why));
    CHECK(p.name == "The Curator");
    CHECK(p.lines["greeting"] == "Welcome.");
    CHECK(p.enterLine["parlour"] == "Step inside.");
    CHECK(p.suggestions["parlour"][1] == "Tell me more.");
    CHECK(p.cards.size() == 1 && p.cards[0].second == "https://dessendre.app");
    Persona bad_p;
    CHECK(!personaParse("## Spoken lines\n- malformed entry\n", bad_p, &why));
}

void test_gltf_parser() {
    TempDir tmp("gltf");
    // Single triangle binary buffer: 3 verts * 3 floats pos + 3 verts * 3 floats norm + 3 u16 idx.
    struct BinData {
        float pos[9] = {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f};
        float nrm[9] = {0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f};
        uint16_t idx[3] = {0, 1, 2};
    } bin;
    write_bin_file(tmp.path / "tri.bin", &bin, sizeof(bin));

    const std::string gltf_json = R"({
  "asset": {"version": "2.0"},
  "buffers": [{"uri": "tri.bin", "byteLength": 78}],
  "bufferViews": [
    {"buffer": 0, "byteOffset": 0, "byteLength": 36},
    {"buffer": 0, "byteOffset": 36, "byteLength": 36},
    {"buffer": 0, "byteOffset": 72, "byteLength": 6}
  ],
  "accessors": [
    {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3"},
    {"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC3"},
    {"bufferView": 2, "componentType": 5123, "count": 3, "type": "SCALAR"}
  ],
  "meshes": [{
    "primitives": [{
      "attributes": {"POSITION": 0, "NORMAL": 1},
      "indices": 2
    }]
  }],
  "nodes": [{"mesh": 0}],
  "scene": 0,
  "scenes": [{"nodes": [0]}]
})";
    write_text_file(tmp.path / "tri_1k.gltf", gltf_json);

    GCpuModel m;
    CHECK(gltfParse(tmp.path.string(), "tri", m));
    CHECK(m.ok && m.prims.size() == 1);
    if (m.ok && m.prims.size() == 1) {
        CHECK(m.prims[0].v.size() == 3 * 12);
        CHECK(m.prims[0].idx.size() == 3);
        CHECK_NEAR(m.bmax.x, 1.f, 1e-4f);
        CHECK_NEAR(m.bmax.y, 1.f, 1e-4f);
    }

    GCpuModel missing;
    CHECK(!gltfParse(tmp.path.string(), "does_not_exist", missing));
    CHECK(!missing.ok);
}

void test_bake_bvh_and_probes_roundtrip() {
    // Open room bounded to [-2,2]^3 with an opaque center divider wall at x = 0 (-1.2..1.2 in y,z),
    // a lamp on +X (+1.2, 0.5, 0), and probes on both sides of the divider wall.
    MeshBuilder mesh;
    // Floor at y = -0.5, +Y normal (axis 2)
    mesh.rect(2, -0.5f, -2.5f, 2.5f, -2.5f, 2.5f, 1.f, 0.f);
    // Opaque divider wall at x = 0 facing +X and -X
    mesh.rect(0, 0.0f, -0.5f, 2.5f, -2.5f, 2.5f, 1.f, 0.f);
    mesh.rect(0, 0.0f, -0.5f, 2.5f, -2.5f, 2.5f, -1.f, 0.f);

    Light light;
    light.pos = V3{1.2f, 0.8f, 0.0f};
    light.col = V3{1.0f, 0.9f, 0.8f};
    light.radius = 5.0f;
    light.intensity = 6.0f;
    light.dynamic = false;

    const Zone zones[1] = {{V3{-1.6f, 0.1f, -0.4f}, V3{1.6f, 0.9f, 0.4f}, "Room", "room", 0.8f}};

    SkyImage sky;
    BakeParams bp;
    bp.raysPerFace = 12;
    bp.aoRays = 6;
    bp.iterations = 2;
    bp.threads = 2;
    bp.isOccluder = [](int /*mat*/) { return true; };

    auto mat_lookup = [](int /*mat*/, V3 /*p*/, V3 /*n*/, float /*u*/, float /*v*/, float* rgb,
                         float* rm) {
        rgb[0] = 0.7f;
        rgb[1] = 0.7f;
        rgb[2] = 0.7f;
        rm[0] = 0.8f;
        rm[1] = 0.0f;
    };

    ProbeAtlas baked;
    const int n_probes = bakeProbes(mesh, {}, &light, 1, zones, 1, sky, 0.f, mat_lookup, bp, baked);
    CHECK(n_probes > 0);
    CHECK(baked.w > 0 && baked.h > 0);
    CHECK(baked.grids.size() == 1);
    CHECK(baked.px.size() == static_cast<size_t>(baked.w) * static_cast<size_t>(baked.h) * 4);

    // Sample radiance on the lit (+X) side vs shadowed (-X) side behind the divider wall.
    const ProbeGrid& g = baked.grids[0];
    CHECK(g.nx >= 2);
    auto face_sum = [&](int ix) {
        double sum = 0.0;
        const int iy = 0;
        const int iz = 0;
        for (int face = 0; face < 6; ++face) {
            const int px = g.x0 + face * g.nx + ix;
            const int py = g.y0 + iz * g.ny + iy;
            const size_t idx = (static_cast<size_t>(py) * baked.w + px) * 4;
            sum += baked.px[idx] + baked.px[idx + 1] + baked.px[idx + 2];
        }
        return sum;
    };
    const double shadowed_energy = face_sum(0);
    const double lit_energy = face_sum(g.nx - 1);
    CHECK(lit_energy > 20.0);
    CHECK(lit_energy > shadowed_energy * 2.0);

    TempDir tmp("probes");
    const std::string bin_path = (tmp.path / "probes.bin").string();
    CHECK(probesSave(bin_path.c_str(), baked));

    ProbeAtlas loaded;
    CHECK(probesLoad(bin_path.c_str(), loaded));
    CHECK(loaded.w == baked.w && loaded.h == baked.h);
    CHECK(loaded.grids.size() == baked.grids.size());
    CHECK(loaded.px == baked.px);
}

void test_material_synth_and_release() {
    TempDir tmp("mats");
    const int mat_id = matRegister(matDefSynth(
        "test-brass", SynthSet{texBrass, brassHeight, brassRough, nullptr, 32, 32, true},
        V3{1.f, 0.9f, 0.8f}, 0.3f, 1.f, 1.f, PR_WORLD, MM_SURF));
    CHECK(mat_id >= 0);
    CHECK(matLoadAll(tmp.path.string().c_str()));

    const MatTex& tex = matTex(mat_id);
    CHECK(tex.albedo.w == 32 && tex.albedo.h == 32);
    CHECK(tex.albedo.px.size() == 32 * 32 * 4);
    CHECK(tex.hasN && tex.normal.w == 16 && tex.normal.h == 16 &&
          tex.normal.px.size() == 16 * 16 * 4);
    CHECK(tex.hasA && tex.arm.w == 16 && tex.arm.h == 16 && tex.arm.px.size() == 16 * 16 * 4);

    float rgb[3] = {};
    matAlbedo(mat_id, V3{0.2f, 0.4f, 0.1f}, V3{0.f, 1.f, 0.f}, 0.5f, 0.5f, rgb);
    CHECK(std::isfinite(rgb[0]) && rgb[0] >= 0.f && rgb[0] <= 1.f);

    float r = 0.f, m = 0.f;
    matRoughMetal(mat_id, V3{0.2f, 0.4f, 0.1f}, V3{0.f, 1.f, 0.f}, 0.5f, 0.5f, r, m);
    CHECK(std::isfinite(r) && std::isfinite(m));

    matReleaseCpu();
    CHECK(tex.albedo.px.empty() && tex.normal.px.empty() && tex.arm.px.empty());
}

} // namespace

int main() {
    std::srand(1337);
    test_math_and_mesh_builder();
    test_tex_alloc_and_normal_grid();
    test_json_parser();
    test_content_and_persona();
    test_gltf_parser();
    test_bake_bvh_and_probes_roundtrip();
    test_material_synth_and_release();

    if (g_failures != 0) {
        std::fprintf(stderr, "dessendre engine tests: %d assertion(s) failed\n", g_failures);
        return 1;
    }
    std::printf("dessendre engine tests: all 7 suites passed\n");
    return 0;
}
