// material.h — a registry of surfaces. Each material names an albedo (a file or a procedural
// function) and optionally a normal map and a packed occlusion/roughness/metal map; the renderer batches by
// it, the light baker samples it on the CPU. Worlds register their own lists (a world registers its own list).
#pragma once
#include "eng.h"
#include "tex.h"
#include "json.h"
#include <string>
#include <vector>

enum Proj : int { PR_UV = 0, PR_WORLD = 1, PR_XZ = 2 };     // mesh uv · dominant-axis world projection · floor projection
enum MatMode : int {
    MM_SURF = 0,       // lit: albedo × normal × (roughness, metal)
    MM_UNLIT = 1,      // albedo × emis is the final colour: sprites, backdrops
    MM_GLASS = 2,      // transparent: fresnel reflection over a faint tint
    MM_CARD = 3,       // alpha-tested, lit (foliage cards)
    MM_EMISSIVE = 4,   // lit, plus albedo × emis (glass that glows, embers)
    MM_SKY = 5,        // the environment by direction, times emis
};
struct SynthSet {
    TexFn albedo = nullptr;
    float (*height)(float,float) = nullptr;     // → a normal map
    float (*rough)(float,float) = nullptr;      // → the arm map's green; null = the material's rough
    float (*metal)(float,float) = nullptr;      // → the arm map's blue; null = the material's metal
    int w = 256, h = 256; bool wrap = true;
};
using InlayMask = float(*)(V3 p, V3 n);        // 0..1: where an inlay (a metal set into the surface) shows
struct MatDef {
    std::string name;
    std::string albedoFile, normalFile, armFile;  // relative to the asset root; empty = none
    SynthSet synth;
    V3 tint{1.f, 1.f, 1.f};
    float rough = -1.f, metal = -1.f;             // below zero: read from the arm map; else an override
    float scale = 1.f;                            // tiles per metre (world projection) or uv multiplier
    unsigned char proj = PR_WORLD, mode = MM_SURF;
    float emis = 0.f;                             // for the unlit, emissive and sky modes
    bool alphaCoverage = false;                   // the albedo's alpha is coverage (cards, glass, sprites)
    bool optional = false;                        // a missing albedo file is allowed (it is then never drawn)
    float sheen = 0.f;                            // velvet: a rim of light in the tint's colour, 0..1
    bool additive = false;                       // unlit sprites that add light: flames, glows, embers, smoke
    float wind = 0.f;                             // maximum grass tip displacement in metres; UV.y anchors the root
    int terrainGrass = -1, terrainRock = -1;       // optional painted terrain; vertices hold grass and rock coverage
    InlayMask inlay = nullptr;                    // a decorative metal inlay
    V3 inlayColor{0.78f, 0.56f, 0.22f}; float inlayRough = 0.22f;
    float reflection = 0.f;                      // opt-in screen-space reflection strength for opaque static surfaces
    int textureSource = -1;                      // share maps and wrap mode from an earlier, non-alias material
};
struct MatTex { CpuTex albedo, normal, arm; bool hasN = false, hasA = false; std::string source; };

// the two shorthands a world writes its list with
inline MatDef matDefFiles(const char* name, const char* albedo, const char* normal, const char* arm, V3 tint, float rough, float metal,
                          float scale, int proj, int mode, float emis = 0.f, bool alpha = false){
    MatDef d; d.name = name; d.albedoFile = albedo ? albedo : ""; d.normalFile = normal ? normal : ""; d.armFile = arm ? arm : "";
    d.tint = tint; d.rough = rough; d.metal = metal; d.scale = scale; d.proj = (unsigned char)proj; d.mode = (unsigned char)mode;
    d.emis = emis; d.alphaCoverage = alpha; return d;
}
inline MatDef matDefSynth(const char* name, SynthSet s, V3 tint, float rough, float metal, float scale, int proj, int mode, float emis = 0.f, bool alpha = false){
    MatDef d; d.name = name; d.synth = s; d.tint = tint; d.rough = rough; d.metal = metal; d.scale = scale; d.proj = (unsigned char)proj; d.mode = (unsigned char)mode;
    d.emis = emis; d.alphaCoverage = alpha; return d;
}
int matRegister(const MatDef& d);                 // returns the material's id
size_t matCount();
const MatDef& matDef(int id);
MatDef& matDefMut(int id);
void matSetTint(int id, V3 tint);
MatTex& matTex(int id);
bool matHasTex(int id);
// loads every registered texture under assetRoot ("/assets/" in the browser, "assets/" for a native tool).
// Missing non-optional files are printed and reported in the return value — unless the page declared
// deferred packing (DESSENDRE_DEFERRED_ASSETS), in which case they wait for matLoadPending.
bool matLoadAll(const char* assetRoot);
void matReleaseCpu();
// the mobile profile: cap the longest side of every loaded map (0 = uncapped). Set before matLoadAll.
void matSetDecodeCap(int max_dim);
// retries registered file textures that were absent at boot (deferred packing); returns how many
// materials gained textures
int matLoadPending(const char* assetRoot);
// CPU albedo in linear 0..1 for the baker: the projection, the tint and the inlay applied
void matAlbedo(int id, V3 p, V3 n, float u, float v, float* rgb);
void matRoughMetal(int id, V3 p, V3 n, float u, float v, float& rough, float& metal);
// the projection the shaders repeat: uv for a point with a normal
inline V2 matProject(const MatDef& d, V3 p, V3 n, float u, float v){
    if (d.proj == PR_UV) return V2{u * d.scale, v * d.scale};
    if (d.proj == PR_XZ) return V2{p.x * d.scale, p.z * d.scale};
    V3 a{std::fabs(n.x), std::fabs(n.y), std::fabs(n.z)};
    V2 w = (a.x > a.y && a.x > a.z) ? V2{p.z, p.y} : (a.y > a.z ? V2{p.x, p.z} : V2{p.x, p.y});
    return V2{w.x * d.scale, w.y * d.scale};
}
