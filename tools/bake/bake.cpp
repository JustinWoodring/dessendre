// bake.cpp — bakes a world's light natively. tools/bake.sh compiles the same engine and world sources the
// page uses, so the bake always matches the geometry the visitor walks through.
//   bake <assetRoot> <output probes.bin> <contentRoot>      (defaults: assets, assets/bake/probes.bin, content)
#include <dessendre/dessendre.h>
#include <cstdio>
#include <cstdlib>
#include <vector>

int main(int argc, char** argv){
    setvbuf(stdout, nullptr, _IONBF, 0);
    const char* assetRoot = argc > 1 ? argv[1] : "assets";
    const char* outPath = argc > 2 ? argv[2] : "assets/bake/probes.bin";
    const char* contentRoot = argc > 3 ? argv[3] : "content";
    setenv("DESSENDRE_CONTENT", contentRoot, 1);
    World& w = dessendreWorld();
    if (!w.init || !w.init(assetRoot)){ fprintf(stderr, "bake: the world's init failed\n"); return 1; }
    if (!matLoadAll(assetRoot)) fprintf(stderr, "bake: some textures are missing; the bake continues with what loaded\n");
    MeshBuilder mb;
    if (w.dynReserve) w.dynReserve();
    if (w.buildStatic) w.buildStatic(mb);
    if (w.buildDetails){
        std::vector<DetailGroup> details;
        w.buildDetails(details, DetailPass::Bake);
        for (const auto& d : details)
            mb.v.insert(mb.v.end(), d.shadow.v.begin(), d.shadow.v.end());
    }
    printf("bake: static mesh %zu vertices, %zu colliders, %zu interactables, %d lights\n", mb.v.size(), w.cols.size(), w.inters.size(), w.nlights);
    // the furniture, as the renderer places it
    std::vector<GCpuModel> models(w.models.size());
    std::vector<BakeInstance> inst;
    for (size_t i = 0; i < w.models.size(); i++) if (!gltfParse(std::string(assetRoot) + "/models/" + w.models[i].dir, w.models[i].dir, models[i])) models[i].ok = false;
    for (const Prop& p : w.props){
        if (p.model < 0 || p.model >= (int)w.models.size() || !models[p.model].ok) continue;
        BakeInstance b; b.model = &models[p.model]; b.place = gltfPlace(models[p.model], p.pos, p.yaw, p.h, p.roll, p.node); b.dye = p.dye; inst.push_back(b);
    }
    SkyImage sky;
    if (w.envHdr && *w.envHdr){
        std::string hdr = std::string(assetRoot) + "/" + w.envHdr;
        if (!sky.load(hdr.c_str())) fprintf(stderr, "bake: no sky (%s); the night will be lit by the moon alone\n", hdr.c_str());
    }
    float avg = (sky.avg[0] + sky.avg[1] + sky.avg[2]) / 3.f;
    float gain = avg > 1e-6f ? 0.030f / avg : 1.f;              // the night sky reads as a deep blue ambient
    printf("bake: sky average radiance %.5f, gain %.2f\n", avg, gain);
    BakeParams p;
    if (const char* r = std::getenv("BAKE_RAYS")) p.raysPerFace = atoi(r);
    if (const char* r = std::getenv("BAKE_ITER")) p.iterations = std::max(1, atoi(r));
    if (const char* r = std::getenv("BAKE_THREADS")) p.threads = std::max(1, atoi(r));
    p.isOccluder = [](int m){ return (size_t)m < matCount() && matDef(m).mode != MM_UNLIT &&
        matDef(m).mode != MM_SKY && matDef(m).wind == 0.f; };
    MatLookup lookup = [](int mat, V3 q, V3 n, float u, float v, float* rgb, float* rm){ matAlbedo(mat, q, n, u, v, rgb); matRoughMetal(mat, q, n, u, v, rm[0], rm[1]); };
    ProbeAtlas atlas;
    bakeProbes(mb, inst, w.lights, w.nlights, w.zones, w.nZones, sky, gain, lookup, p, atlas);
    if (!probesSave(outPath, atlas)){ fprintf(stderr, "bake: cannot write %s\n", outPath); return 1; }
    printf("bake: wrote %s (%dx%d)\n", outPath, atlas.w, atlas.h);
    return 0;
}
