// material.cpp — the registry, its textures, and the CPU sampling the light baker uses.
#include "material.h"
#include <algorithm>
#include <cstdlib>
#include <functional>
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

static std::vector<MatDef> g_defs;
extern "C" float* nx_stbi_loadf(const char* p, int* x, int* y, int* c, int rq){ return stbi_loadf(p, x, y, c, rq); }
extern "C" void nx_stbi_free(void* p){ stbi_image_free(p); }
extern "C" unsigned char* nx_stbi_load(const char* p, int* x, int* y, int* c, int rq){ return stbi_load(p, x, y, c, rq); }
static std::vector<MatTex> g_tex;
static std::string g_root;
static int g_decode_cap = 0;                     // longest side a loaded map may keep; 0 = uncapped

// the page's bundle flags a boot pack that deferred files into the house pack (pack_web.py), so a
// missing file here means "arrives with the house", not a broken world
static bool deferredAssets(){
    static const bool on = []{ const char* e = std::getenv("DESSENDRE_DEFERRED_ASSETS"); return e && *e == '1'; }();
    return on;
}

void matSetDecodeCap(int max_dim){ g_decode_cap = std::max(0, max_dim); }

int matRegister(const MatDef& d){ g_defs.push_back(d); return (int)g_defs.size() - 1; }
size_t matCount(){ return g_defs.size(); }
const MatDef& matDef(int id){ return g_defs[(size_t)id < g_defs.size() ? id : 0]; }
MatDef& matDefMut(int id){ return g_defs[(size_t)id < g_defs.size() ? id : 0]; }
void matSetTint(int id, V3 tint){ if (id >= 0 && (size_t)id < g_defs.size()) g_defs[id].tint = tint; }
MatTex& matTex(int id){
    if ((size_t)id >= g_tex.size()) return g_tex[0];
    const int source = g_defs[id].textureSource;
    return g_tex[source >= 0 && source < id ? source : id];
}
bool matHasTex(int id){ return (size_t)id < g_tex.size() && matTex(id).albedo.w > 0; }

static inline void toLinear(float* c){ for (int i = 0; i < 3; i++) c[i] = c[i] <= 0.04045f ? c[i]/12.92f : std::pow((c[i] + 0.055f)/1.055f, 2.4f); }

static bool loadCpu(CpuTex& t, const std::string& path, bool wrap, std::string& err){
    int w, h, c; unsigned char* px = stbi_load(path.c_str(), &w, &h, &c, 4);
    if (!px){ err += path + " "; return false; }
    t.alloc(w, h, wrap); std::memcpy(t.px.data(), px, (size_t)w*h*4); stbi_image_free(px);
    if (g_decode_cap > 0) texShrinkTo(t, g_decode_cap);
    return true;
}

// the inlay goes into the arm map's alpha, in texture space, so the shader and the baker agree
static void applyInlay(const MatDef& d, MatTex& t){
    if (!d.inlay || !t.albedo.w) return;
    if (!t.hasA){ t.arm.alloc(256, 256, true); for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) t.arm.put(x, y, 1.f, std::fmax(d.rough, 0.25f), 0.f, 1.f); t.hasA = true; }
    int aw = t.arm.w, ah = t.arm.h;
    V3 n = d.proj == PR_XZ ? V3{0,1,0} : V3{0,0,1};
    for (int y = 0; y < ah; y++) for (int x = 0; x < aw; x++){
        float u = (x + 0.5f)/aw, v = (y + 0.5f)/ah; V3 q = d.proj == PR_XZ ? V3{u, 0.f, v} : V3{u, v, 0.f};
        float c[4]; t.arm.sample(u, v, c); t.arm.put(x, y, c[0], c[1], c[2], d.inlay(q, n));
    }
}

bool matLoadAll(const char* assetRoot){
    g_root = assetRoot; if (g_root.empty() || g_root.back() != '/') g_root += '/';
    g_tex.assign(g_defs.size(), MatTex{});
    std::string missing, optionalMissing, deferredMissing;
    bool ok = true;
    for (size_t i = 0; i < g_defs.size(); i++){
        MatDef& d = g_defs[i]; MatTex& t = g_tex[i];
        std::string* err = d.optional ? &optionalMissing : &missing;
        if (d.textureSource >= 0){
            if ((size_t)d.textureSource >= i || g_defs[d.textureSource].textureSource >= 0){
                ok = false;
                missing += "(invalid texture source:" + d.name + ") ";
            }
            continue;
        }
        if (!d.albedoFile.empty()){
            std::string err;
            if (!loadCpu(t.albedo, g_root + d.albedoFile, d.proj != PR_UV && d.mode != MM_UNLIT, err)){
                if (d.optional) optionalMissing += err;
                else if (deferredAssets()) deferredMissing += err;      // the house pack carries it later
                else { missing += err; ok = false; }
                continue;
            }
            if (!d.normalFile.empty() && loadCpu(t.normal, g_root + d.normalFile, true, err)) t.hasN = true;
            if (!d.armFile.empty() && loadCpu(t.arm, g_root + d.armFile, true, err)) t.hasA = true;
            t.source = d.albedoFile;
        } else if (d.synth.albedo){
            t.albedo = makeTex(d.synth.albedo, d.synth.w, d.synth.h, d.synth.wrap);
            if (d.synth.height){ t.normal = makeNormal(d.synth.height, std::max(2, d.synth.w / 2), std::max(2, d.synth.h / 2), 6.f, d.synth.wrap); t.hasN = true; }
            if (d.synth.rough || d.synth.metal){
                float r0 = std::fmax(d.rough, 0.f), m0 = std::fmax(d.metal, 0.f);
                std::function<float(float,float)> rf = d.synth.rough ? std::function<float(float,float)>(d.synth.rough) : [r0](float,float){ return r0; };
                std::function<float(float,float)> mf = d.synth.metal ? std::function<float(float,float)>(d.synth.metal) : [m0](float,float){ return m0; };
                t.arm = makeARM([](float,float){ return 1.f; }, rf, mf, std::max(2, d.synth.w / 2), std::max(2, d.synth.h / 2));
                t.hasA = true;
            }
            t.source = "synth:" + d.name;
        } else if (d.mode == MM_SKY || d.mode == MM_GLASS){
            t.albedo = makeFlat(1.f, 1.f, 1.f, 1.f); t.source = "flat";
        }
        if (!t.albedo.w && !d.optional && !deferredAssets()){ ok = false; missing += "(no albedo:" + d.name + ") "; }
        applyInlay(d, t);
    }
    if (!missing.empty()) printf("materials: missing %s\n", missing.c_str());
    if (!optionalMissing.empty()) printf("materials: optional, absent %s\n", optionalMissing.c_str());
    if (!deferredMissing.empty()) printf("materials: deferred to the house pack, absent at boot %s\n", deferredMissing.c_str());
    return ok;
}

// the CPU copies are for the baker; once everything is on the GPU they are let go
void matReleaseCpu(){
    for (auto& t : g_tex){ t.albedo.px.clear(); t.albedo.px.shrink_to_fit(); t.normal.px.clear(); t.normal.px.shrink_to_fit(); t.arm.px.clear(); t.arm.px.shrink_to_fit(); }
}

// retries the registered file textures that were absent at boot (a page that deferred them into its
// house pack); returns how many materials gained textures
int matLoadPending(const char* assetRoot){
    std::string root = assetRoot; if (root.empty() || root.back() != '/') root += '/';
    int loaded = 0;
    std::string never;
    for (size_t i = 0; i < g_defs.size(); i++){
        MatDef& d = g_defs[i];
        if (d.textureSource >= 0 || d.albedoFile.empty() || d.synth.albedo) continue;
        MatTex& t = g_tex[i];
        if (t.albedo.w) continue;                       // already loaded (its pixels may already be freed)
        std::string err;
        if (!loadCpu(t.albedo, root + d.albedoFile, d.proj != PR_UV && d.mode != MM_UNLIT, err)){
            if (!d.optional) never += err;
            continue;
        }
        if (!d.normalFile.empty() && loadCpu(t.normal, root + d.normalFile, true, err)) t.hasN = true;
        if (!d.armFile.empty() && loadCpu(t.arm, root + d.armFile, true, err)) t.hasA = true;
        t.source = d.albedoFile;
        applyInlay(d, t);
        loaded++;
    }
    if (!never.empty()) printf("materials: the house pack never delivered %s\n", never.c_str());
    return loaded;
}

void matAlbedo(int id, V3 p, V3 n, float u, float v, float* rgb){
    const MatDef& d = matDef(id); MatTex& t = matTex(id);
    float c[4] = {1,1,1,1};
    if (d.terrainGrass >= 0 && d.terrainRock >= 0){
        const V2 uv = matProject(d,p,n,u,v);
        if (t.albedo.w) t.albedo.sample(uv.x,uv.y,c);
        toLinear(c);
        float cover = clampf(u,0.f,1.f);
        cover = clampf(cover + (c[0]*.31f+c[1]*.41f+c[2]*.28f-.175f)*2.f*cover*(1.f-cover),0.f,1.f);
        const float rock=clampf(v,0.f,1.f), grass=cover*(1.f-rock), soil=1.f-grass-rock;
        const float weights[] = {grass,rock};
        const int ids[] = {d.terrainGrass,d.terrainRock};
        rgb[0] = c[0]*d.tint.x*soil; rgb[1] = c[1]*d.tint.y*soil; rgb[2] = c[2]*d.tint.z*soil;
        for (int i=0; i<2; ++i){
            if (weights[i] <= 0.f) continue;
            const auto& layer = matDef(ids[i]); const auto& map = matTex(ids[i]).albedo;
            c[0] = c[1] = c[2] = 1.f;
            if (map.w) map.sample(uv.x,uv.y,c);
            toLinear(c);
            rgb[0] += c[0]*layer.tint.x*weights[i];
            rgb[1] += c[1]*layer.tint.y*weights[i];
            rgb[2] += c[2]*layer.tint.z*weights[i];
        }
        return;
    }
    if (t.albedo.w){ V2 w = matProject(d, p, n, u, v); t.albedo.sample(w.x, w.y, c); }
    toLinear(c);
    c[0] *= d.tint.x; c[1] *= d.tint.y; c[2] *= d.tint.z;
    if (d.inlay){
        float s = d.inlay(p, n);
        c[0] += (d.inlayColor.x - c[0])*s; c[1] += (d.inlayColor.y - c[1])*s; c[2] += (d.inlayColor.z - c[2])*s;
    }
    rgb[0] = c[0]; rgb[1] = c[1]; rgb[2] = c[2];
}
void matRoughMetal(int id, V3 p, V3 n, float u, float v, float& rough, float& metal){
    const MatDef& d = matDef(id); MatTex& t = matTex(id);
    float a[4] = {1,1,1,1};
    if (t.hasA){ V2 w = matProject(d, p, n, u, v); t.arm.sample(w.x, w.y, a); }
    rough = d.rough < 0.f ? a[1] : d.rough; metal = d.metal < 0.f ? a[2] : d.metal;
    if (d.inlay){ float s = d.inlay(p, n); metal = metal + (1.f - metal)*s; rough += (d.inlayRough - rough)*s; }
    if (d.sheen > 0.f) metal = 0.f;
}
