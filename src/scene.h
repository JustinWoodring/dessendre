// scene.h — what a world hands to the renderer and to the light baker: lights, zones, probes, the grade. No GL.
#pragma once
#include "eng.h"
#include <string>
#include <vector>


struct Camera { V3 pos; V3 at; float fov = 1.05f; };   // where the eye is, what it looks at, and its vertical field of view
struct Light {
    V3 pos{};
    V3 col{};
    float radius = 0.f;
    float intensity = 0.f;
    bool flicker = false;         // waxes and wanes a little
    bool dynamic = false;         // evaluated live (optionally with a shadow map) instead of baked into the probes
    int shadow = -1;              // shadow map index when it casts
    bool directional = false;     // infinitely far: pos is ignored, dir points toward it
    V3 dir{0,-1,0};
    bool sideways = false;        // a wall fire: its shadow camera looks along the wall, not straight down
    const char* name = "";
};
// a room: probes are baked per zone so light never leaks through a wall from one room into another
// a zone's key names its ambient bed, its suggested questions and its enter line in the persona; probeSpacing in metres
struct Zone { V3 mn, mx; std::string label; std::string key; float probeSpacing; };

// ---------------- the irradiance volume ----------------
// One atlas for every zone. Per probe, six texel blocks hold the cosine-weighted incoming light for the
// six axis directions (R,G,B: sqrt-encoded with PROBE_EMAX; A: 0.5 + 0.5·local occlusion, 0 = the probe sits
// inside solid matter and only carries its neighbours' light). Layout per zone: x = face·nx + ix, y = iz·ny + iy.
inline constexpr float PROBE_EMAX = 4.f;
struct ProbeGrid { int zone = 0; V3 mn, mx; float spacing = 0.3f; int nx = 0, ny = 0, nz = 0; int x0 = 0, y0 = 0; };
struct ProbeAtlas {
    int w = 0, h = 0;
    std::vector<uint8_t> px;            // RGBA8
    std::vector<ProbeGrid> grids;
};
bool probesSave(const char* path, const ProbeAtlas& a);
bool probesLoad(const char* path, ProbeAtlas& a);

// ---------------- the look and the dynamic mesh's layout ----------------
struct Grade {
    float exposure = 1.0f;
    float probeGain = 1.15f;         // the baked light, as a whole (lets candles waver a little)
    float skyGain = 1.0f;
    float aurora = 0.f;             // optional slow curtain above the southern horizon
    float bloom = 0.35f;
    float shafts = 1.0f;
    float aoStrength = 0.85f;
    float kuwahara = 0.6f;           // the brush on the far field only
    float grain = 0.035f;
    V3 fogIndoor{0.012f, 0.009f, 0.007f};
    V3 fogOutdoor{0.020f, 0.026f, 0.040f};
    float fogIndoorK = 0.022f, fogOutdoorK = 0.011f;
    V3 moonDir{0, 1, 0};
    float moonDisc = 6.0f;
    bool reflections = true;       // opt-in materials may use screen-space reflections
};
// the dynamic mesh is drawn in ranges: [0, cast) opaque and shadow-casting; [cast, cards) opaque cards
// (alpha-tested); [cards, blend) alpha-blended; [blend, total) drawn last (smoke)
struct DynRanges { int cast, cards, blend, total; };

// Static scenery with two camera meshes and a separate light-space silhouette.
enum class DetailPass { Display, Bake };

// An empty far mesh fades out against the underlying surface. Proxies never change with camera LOD.
struct DetailGroup {
    V3 center;
    float switchDistance, fadeWidth;
    MeshBuilder near, far, shadow;
};
