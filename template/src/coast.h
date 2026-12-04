#pragma once

#include <dessendre/dessendre.h>
#include <array>

struct CoastMaterials {
    int apron, sand, wet_sand, surf, ocean, rock, grass, tower, stripe, lantern;
};

namespace coast_detail {
inline constexpr float near_z = -2.76f;
inline constexpr float water_y = -.19f;
inline const V3 ocean_blue{.16f, .25f, .31f};

inline void rgba(V3 c, float* out) {
    out[0] = c.x;
    out[1] = c.y;
    out[2] = c.z;
    out[3] = 1.f;
}

inline void tex_ocean(float u, float v, float* out) {
    // Broad, broken ripples: the mesh stretches the tile along the wave crests.
    const float n = tfbm(u, v, 5, 3);
    const float phase = 4.f * v + .29f * n;
    const float ripple = tline(std::fabs(std::sin(2.f * PI * phase)), .24f) * smoothf(.38f, .74f, n);
    rgba(ocean_blue * (.90f + .20f * n) + V3{.054f, .095f, .106f} * ripple, out);
}

inline void tex_surf(float u, float v, float* out) {
    // Two crests follow the strand. Churn breaks the second line into patches of lace.
    const float n = tfbm(u, v, 7, 3);
    const float edge = .15f + .10f * (tfbm(u, .25f, 5, 3) - .5f);
    const float crest = tline(std::fabs(v - edge), .052f) * (.54f + .46f * n);
    const float broken = tline(std::fabs(v - (.57f + .22f * (n - .5f))), .064f) * smoothf(.32f, .70f, n);
    const float shallows = (1.f - smoothf(.12f, .95f, v)) * (.85f + .20f * n);
    const V3 blue = ocean_blue + V3{.037f, .091f, .073f} * shallows;
    rgba(blue + V3{.30f, .36f, .31f} * std::max(crest, broken * .76f), out);
}

inline void tex_lantern(float, float v, float* out) {
    const float core = 1.f - std::fabs(2.f * v - 1.f);
    rgba({1.f, .59f + .29f * core, .30f + .33f * core}, out);
}

// One cross-section from the house apron out to sea; the distant cove curves away
// toward the left, so the beach and first breakers clear the picture-window sill.
inline std::array<V3, 7> shore_section(float x) {
    const float bend = .13f * (x + 9.f);
    const float strand = -10.7f - 3.8f * std::exp(-bend * bend) + .42f * std::sin(.42f * x + .7f);
    return {{{x, -.02f, near_z},
             {x, -.02f, -3.92f},
             {x, -.097f + .019f * std::sin(.22f * x), strand + 4.2f},
             {x, -.118f + .011f * std::sin(.31f * x), strand + 1.58f},
             {x, water_y, strand},
             {x, water_y, strand - 3.25f},
             {3.f * x, water_y, -182.f}}};
}

inline void strip(MeshBuilder& mb, V3 a, V3 b, V3 c, V3 d, int material,
                  float ua, float va, float ub, float vb, float uc, float vc, float ud, float vd) {
    const V3 n = norm(cross(c - a, d - b));
    mb.quadN(a, n, b, n, c, n, d, n, ua, va, ub, vb, uc, vc, ud, vd, material);
}

inline void build_shore(MeshBuilder& mb, const CoastMaterials& m) {
    const int ground[] = {m.apron, m.apron, m.sand, m.wet_sand};
    constexpr int sections = 96;
    auto left = shore_section(-60.f);
    for (int i = 1; i <= sections; ++i) {
        const auto right = shore_section(-60.f + 120.f * i / sections);
        for (int j = 0; j < 4; ++j) {
            strip(mb, left[j], right[j], right[j + 1], left[j + 1], ground[j], 0, 0, 1, 0, 1, 1, 0, 1);
        }
        const float u0 = left[4].x / 11.f, u1 = right[4].x / 11.f;
        strip(mb, left[4], right[4], right[5], left[5], m.surf, u0, .005f, u1, .005f, u1, .995f, u0, .995f);
        const V3 a = left[5], b = right[5], c = right[6], d = left[6];
        strip(mb, a, b, c, d, m.ocean, a.x / 13.f, a.z / 5.8f, b.x / 13.f, b.z / 5.8f,
              c.x / 13.f, c.z / 5.8f, d.x / 13.f, d.z / 5.8f);
        left = right;
    }
}

inline void build_headland(MeshBuilder& mb, const CoastMaterials& m) {
    const V3 center{-.84f, .55f, -24.15f};
    constexpr int sides = 14;
    struct Rim { V3 base, lip, turf; };
    const auto rim = [&](int i) {
        const float theta = 2.f * PI * i / sides;
        const float r = .88f + .24f * thr(i, 23u);
        const V3 radial{4.8f * r * std::cos(theta), 0, 3.57f * r * std::sin(theta)};
        const auto at = [&](float radius, float y) { return V3{center.x, y, center.z} + radial * radius; };
        const float lip_y = .18f + .25f * thr(i, 61u);
        return Rim{at(1.f, water_y - .035f), at(.83f, lip_y), at(.62f, lip_y + .12f)};
    };
    auto a = rim(0);
    for (int i = 1; i <= sides; ++i) {
        const auto b = rim(i % sides);
        mb.tri(a.base, a.lip, b.lip, {}, m.rock);
        mb.tri(a.base, b.lip, b.base, {}, m.rock);
        mb.tri(a.lip, a.turf, b.turf, {}, m.grass);
        mb.tri(a.lip, b.turf, b.lip, {}, m.grass);
        mb.tri(a.turf, center, b.turf, {}, m.grass);
        a = b;
    }
}

inline void build_lighthouse(MeshBuilder& mb, const CoastMaterials& m) {
    const V3 foot{-1.82f, .27f, -22.65f};
    constexpr int facets = 12;
    const auto turn = [&](const auto& profile, int material) { mb.lathe(foot, profile, std::size(profile), facets, material); };
    const V2 base[] = {{.74f, 0}, {.74f, .24f}, {.65f, .32f}};
    const V2 lower[] = {{.65f, .32f}, {.55f, 1.46f}};
    const V2 stripe[] = {{.55f, 1.46f}, {.48f, 2.26f}};
    const V2 upper[] = {{.48f, 2.26f}, {.39f, 3.22f}};
    const V2 gallery[] = {{.39f, 3.22f}, {.59f, 3.32f}, {.59f, 3.45f}, {.40f, 3.45f}};
    const V2 glazing[] = {{.40f, 3.45f}, {.40f, 3.99f}};
    const V2 roof[] = {{.40f, 3.99f}, {.56f, 3.99f}, {.56f, 4.10f}, {.09f, 4.45f}, {0, 4.57f}};
    turn(base, m.rock);
    turn(lower, m.tower);
    turn(stripe, m.stripe);
    turn(upper, m.tower);
    turn(gallery, m.rock);
    mb.lathe(foot, glazing, std::size(glazing), facets, m.lantern, 1.f / .54f);
    turn(roof, m.rock);
    for (int i = 0; i < facets; i += 2) {
        const float theta = 2.f * PI * i / facets;
        const V3 p = foot + V3{.40f * std::cos(theta), 3.45f, .40f * std::sin(theta)};
        mb.cyl(p, .028f, .54f, 4, m.rock, false);
    }
}
} // namespace coast_detail

inline CoastMaterials register_coast_materials() {
    using namespace coast_detail;
    const int apron = matRegister(matDefSynth("coastal stone", SynthSet{texPaper, nullptr, nullptr, nullptr, 64, 64},
                                             {.32f, .34f, .40f}, .92f, 0.f, .75f, PR_WORLD, MM_EMISSIVE, .13f));
    const auto terrain = [&](const char* name, V3 tint, float scale, float emission) {
        MatDef material = matDefSynth(name, {}, tint, .92f, 0.f, scale, PR_WORLD, MM_EMISSIVE, emission);
        material.textureSource = apron;
        return matRegister(material);
    };
    const auto water = [](const char* name, TexFn texture) {
        return matRegister(matDefSynth(name, SynthSet{texture, nullptr, nullptr, nullptr, 256, 256},
                                       {1.f, 1.f, 1.f}, .63f, 0.f, 1.f, PR_UV, MM_EMISSIVE, .71f));
    };
    return {
        .apron = apron,
        .sand = terrain("moonlit sand", {.48f, .42f, .31f}, .53f, .27f),
        .wet_sand = terrain("wet strand", {.30f, .31f, .30f}, .72f, .23f),
        .surf = water("sea foam", tex_surf),
        .ocean = water("night ocean", tex_ocean),
        .rock = terrain("headland slate", {.13f, .19f, .24f}, .81f, .23f),
        .grass = terrain("headland grass", {.16f, .30f, .18f}, .67f, .26f),
        .tower = terrain("lighthouse whitewash", {.64f, .67f, .70f}, 1.4f, .35f),
        .stripe = terrain("lighthouse red stripe", {.55f, .14f, .095f}, 1.4f, .29f),
        .lantern = matRegister(matDefSynth("lighthouse lantern", SynthSet{tex_lantern, nullptr, nullptr, nullptr, 4, 64, false},
                                          {1.f, .76f, .53f}, .65f, 0.f, 1.f, PR_UV, MM_EMISSIVE, 2.25f)),
    };
}

inline void build_coast(MeshBuilder& mb, const CoastMaterials& materials) {
    coast_detail::build_shore(mb, materials);
    coast_detail::build_headland(mb, materials);
    coast_detail::build_lighthouse(mb, materials);
}
