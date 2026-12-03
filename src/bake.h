// bake.h — the light baker: a CPU path tracer that fills a ProbeAtlas for a static scene.
#pragma once
#include "scene.h"
#include "gltf.h"
#include <functional>

// an equirectangular HDR environment, sampled on the CPU for sky rays
struct SkyImage {
    int w = 0, h = 0; std::vector<float> rgb;   // linear, 3 channels
    float avg[3] = {0,0,0};
    bool load(const char* hdrPath);
    void sample(V3 dir, float* out) const;
};
// rayMax: how far a bounce ray reaches before it counts as sky; keepRadius: static triangles farther than this
// from the scene's centre are left out of the accelerator (far terrain, backdrops); isOccluder: which materials block light
struct BakeParams { int raysPerFace = 64; int aoRays = 16; float aoLength = 0.5f; int iterations = 2; int threads = 0;
                   float rayMax = 30.f; float keepRadius = 45.f; std::function<bool(int mat)> isOccluder; };
struct BakeInstance { const GCpuModel* model; M4 place; V3 dye; };
// a surface's albedo (linear) and roughness/metal at a point: the material registry provides it
using MatLookup = std::function<void(int mat, V3 p, V3 n, float u, float v, float* rgb, float* roughMetal)>;

// Traces the static mesh and the furniture instances, lights from every Light (static lights are also
// added analytically at each probe point, so their pools stay crisp), bounces with `iterations` passes of
// cosine-weighted hemisphere sampling, and writes one grid per zone. Returns the number of probes baked.
int bakeProbes(const MeshBuilder& staticMesh, const std::vector<BakeInstance>& furniture, const Light* lights, int nlights,
               const Zone* zones, int nzones, const SkyImage& sky, float skyGain, const MatLookup& mat, const BakeParams& p, ProbeAtlas& out);
