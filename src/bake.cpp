// bake.cpp — the light baker: a small BVH path tracer over the static mesh and the furniture.
#include "bake.h"
#include <algorithm>
#include <atomic>
#include <thread>
#include <chrono>
#include <mutex>
static std::atomic<unsigned long long> g_rays{0};
#define CAMPS_B -0.5f
static thread_local unsigned long long t_rays = 0;
static thread_local unsigned long long t_visits = 0, t_leaves = 0, t_leaftests = 0;

extern "C" float* nx_stbi_loadf(const char* p, int* x, int* y, int* c, int rq);

// ---------------- file format ----------------
bool probesSave(const char* path, const ProbeAtlas& a){
    FILE* f = fopen(path, "wb"); if (!f) return false;
    const char magic[4] = {'P','B','K','1'}; fwrite(magic, 1, 4, f);
    uint32_t ng = (uint32_t)a.grids.size(); fwrite(&ng, 4, 1, f);
    for (auto& g : a.grids){
        uint32_t z = (uint32_t)g.zone; fwrite(&z, 4, 1, f);
        float v[12] = {g.mn.x, g.mn.y, g.mn.z, g.mx.x, g.mx.y, g.mx.z, g.spacing, (float)g.nx, (float)g.ny, (float)g.nz, (float)g.x0, (float)g.y0};
        fwrite(v, 4, 12, f);
    }
    uint32_t wh[2] = {(uint32_t)a.w, (uint32_t)a.h}; fwrite(wh, 4, 2, f);
    fwrite(a.px.data(), 1, a.px.size(), f);
    fclose(f); return true;
}
bool probesLoad(const char* path, ProbeAtlas& a){
    FILE* f = fopen(path, "rb"); if (!f) return false;
    char magic[4]; if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "PBK1", 4)){ fclose(f); return false; }
    uint32_t ng = 0; if (fread(&ng, 4, 1, f) != 1){ fclose(f); return false; }
    a.grids.clear();
    for (uint32_t i = 0; i < ng; i++){
        ProbeGrid g; uint32_t z = 0; float v[12];
        if (fread(&z, 4, 1, f) != 1 || fread(v, 4, 12, f) != 12){ fclose(f); return false; }
        g.zone = (int)z; g.mn = {v[0], v[1], v[2]}; g.mx = {v[3], v[4], v[5]}; g.spacing = v[6];
        g.nx = (int)v[7]; g.ny = (int)v[8]; g.nz = (int)v[9]; g.x0 = (int)v[10]; g.y0 = (int)v[11];
        a.grids.push_back(g);
    }
    uint32_t wh[2]; if (fread(wh, 4, 2, f) != 2){ fclose(f); return false; }
    a.w = (int)wh[0]; a.h = (int)wh[1]; a.px.resize((size_t)a.w * a.h * 4);
    size_t got = fread(a.px.data(), 1, a.px.size(), f);
    fclose(f); return got == a.px.size();
}

// ---------------- the sky ----------------
bool SkyImage::load(const char* hdrPath){
    int c = 0; float* px = nx_stbi_loadf(hdrPath, &w, &h, &c, 3);
    if (!px) return false;
    rgb.assign((size_t)w*h*3, 0.f);
    for (size_t i = 0; i < rgb.size(); i++) rgb[i] = std::fmin(px[i], 50000.f);          // the photograph's street lamp is at 10^7: clamp it as the page does
    free(px);
    double s[3] = {0,0,0}; size_t n = (size_t)w*h, step = std::max<size_t>(1, n/40000), cnt = 0;
    for (size_t i = 0; i < n; i += step){ for (int k = 0; k < 3; k++) s[k] += rgb[i*3+k]; cnt++; }
    for (int k = 0; k < 3; k++) avg[k] = (float)(s[k]/cnt);
    return true;
}
void SkyImage::sample(V3 dir, float* out) const {
    if (!w || !h){ out[0] = out[1] = out[2] = 0.f; return; }
    float u = std::atan2(dir.x, -dir.z) / 6.2831853f + 0.5f;       // 0 = north, 0.5 = south
    float v = std::acos(clampf(dir.y, -1.f, 1.f)) / 3.14159265f;     // 0 = zenith
    float x = u * w - 0.5f, y = v * h - 0.5f;
    int x0 = (int)std::floor(x), y0 = (int)std::floor(y); float fx = x - x0, fy = y - y0;
    auto px = [&](int xx, int yy, int k) -> float { xx = ((xx % w) + w) % w; yy = (int)clampf((float)yy, 0.f, (float)h - 1.f); return rgb[((size_t)yy*w + xx)*3 + k]; };
    for (int k = 0; k < 3; k++){
        float a = px(x0, y0, k), b = px(x0+1, y0, k), c = px(x0, y0+1, k), d = px(x0+1, y0+1, k);
        float top = a + (b - a)*fx; out[k] = top + ((c + (d - c)*fx) - top)*fy;
    }
}

// ---------------- geometry ----------------
struct BTri { V3 a, b, c, n; int kind = 0, idx = 0, sub = 0; };   // kind 0 = static (idx = first vertex), 1 = furniture (idx = instance, sub = prim)
struct BNode { V3 mn, mx; int l = -1, r = -1, s = 0, n = 0; };
struct Hit { float t = 1e30f; V3 p, n; float u = 0.f, v = 0.f; const BTri* tri = nullptr; };
static std::vector<int> g_kept;      // kept triangle k came from static-mesh vertex g_kept[k]

struct BVH {
    std::vector<BTri> T; std::vector<BNode> N; std::vector<int> ord;
    void addStatic(const MeshBuilder& mb){
        for (size_t i = 0; i + 2 < mb.v.size(); i += 3){
            BTri t; t.kind = 0; t.idx = (int)i; (void)g_kept;
            t.a = {mb.v[i].px, mb.v[i].py, mb.v[i].pz}; t.b = {mb.v[i+1].px, mb.v[i+1].py, mb.v[i+1].pz}; t.c = {mb.v[i+2].px, mb.v[i+2].py, mb.v[i+2].pz};
            t.n = norm(cross(t.b - t.a, t.c - t.a));
            if (len(t.b - t.a) > 1e-5f && len(t.c - t.a) > 1e-5f) T.push_back(t);
        }
    }
    void build(){
        N.clear(); ord.resize(T.size()); for (size_t i = 0; i < T.size(); i++) ord[i] = (int)i;
        N.reserve(T.size() / 2 + 8);
        split(0, (int)T.size());
        std::vector<BTri> sorted(T.size());
        for (size_t i = 0; i < ord.size(); i++) sorted[i] = T[ord[i]];
        T.swap(sorted);
        std::vector<int>().swap(ord);
    }
    int split(int lo, int hi){
        BNode node; V3 mn{1e9f,1e9f,1e9f}, mx{-1e9f,-1e9f,-1e9f}, cmn{1e9f,1e9f,1e9f}, cmx{-1e9f,-1e9f,-1e9f};
        for (int i = lo; i < hi; i++){ const BTri& t = T[ord[i]];
            mn.x = std::fmin(mn.x, std::fmin(t.a.x, std::fmin(t.b.x, t.c.x))); mn.y = std::fmin(mn.y, std::fmin(t.a.y, std::fmin(t.b.y, t.c.y))); mn.z = std::fmin(mn.z, std::fmin(t.a.z, std::fmin(t.b.z, t.c.z)));
            mx.x = std::fmax(mx.x, std::fmax(t.a.x, std::fmax(t.b.x, t.c.x))); mx.y = std::fmax(mx.y, std::fmax(t.a.y, std::fmax(t.b.y, t.c.y))); mx.z = std::fmax(mx.z, std::fmax(t.a.z, std::fmax(t.b.z, t.c.z)));
            V3 c = (t.a + t.b + t.c) * 0.333f; cmn.x = std::fmin(cmn.x, c.x); cmn.y = std::fmin(cmn.y, c.y); cmn.z = std::fmin(cmn.z, c.z);
            cmx.x = std::fmax(cmx.x, c.x); cmx.y = std::fmax(cmx.y, c.y); cmx.z = std::fmax(cmx.z, c.z); }
        int id = (int)N.size(); node.mn = mn; node.mx = mx; node.s = lo; node.n = hi - lo; N.push_back(node);
        if (hi - lo <= 4) return id;
        V3 ext = cmx - cmn; int ax = ext.x > ext.y && ext.x > ext.z ? 0 : ext.y > ext.z ? 1 : 2;
        // the comparator sees triangle indices (elements of ord), never positions in the array being permuted
        auto key = [&](int ti){ const BTri& t = T[ti]; V3 c = (t.a + t.b + t.c) * 0.333f; return ax == 0 ? c.x : ax == 1 ? c.y : c.z; };
        int mid = (lo + hi) / 2;
        std::nth_element(ord.begin() + lo, ord.begin() + mid, ord.begin() + hi, [&](int x, int y){ return key(x) < key(y); });
        int l = split(lo, mid), r = split(mid, hi);
        N[id].l = l; N[id].r = r; return id;
    }
    static bool triHit(const BTri& t, V3 ro, V3 rd, float tmax, Hit& h){
        V3 e1 = t.b - t.a, e2 = t.c - t.a, pv = cross(rd, e2); float det = dot(e1, pv);
        if (std::fabs(det) < 1e-9f) return false;
        float inv = 1.f/det; V3 tv = ro - t.a; float u = dot(tv, pv)*inv; if (u < 0.f || u > 1.f) return false;
        V3 qv = cross(tv, e1); float v = dot(rd, qv)*inv; if (v < 0.f || u + v > 1.f) return false;
        float tt = dot(e2, qv)*inv; if (tt < 1e-4f || tt > tmax) return false;
        h.t = tt; h.tri = &t; h.u = u; h.v = v; h.p = ro + rd*tt; h.n = (dot(t.n, rd) < 0.f) ? t.n : -t.n; return true;
    }
    static bool triOccluded(const BTri& t, V3 ro, V3 rd, float tmax){
        V3 e1 = t.b - t.a, e2 = t.c - t.a, pv = cross(rd, e2); float det = dot(e1, pv);
        if (std::fabs(det) < 1e-9f) return false;
        float inv = 1.f/det; V3 tv = ro - t.a; float u = dot(tv, pv)*inv; if (u < 0.f || u > 1.f) return false;
        V3 qv = cross(tv, e1); float v = dot(rd, qv)*inv; if (v < 0.f || u + v > 1.f) return false;
        float tt = dot(e2, qv)*inv;
        return tt >= 1e-4f && tt <= tmax;
    }
    static float boxHit(const BNode& n, V3 ro, V3 inv, float tmax){
        V3 tn = (n.mn - ro)*inv, tf = (n.mx - ro)*inv;
        V3 tmn{std::fmin(tn.x, tf.x), std::fmin(tn.y, tf.y), std::fmin(tn.z, tf.z)};
        V3 tmx{std::fmax(tn.x, tf.x), std::fmax(tn.y, tf.y), std::fmax(tn.z, tf.z)};
        float t0 = std::fmax(0.f, std::fmax(tmn.x, std::fmax(tmn.y, tmn.z)));
        float t1 = std::fmin(tmax, std::fmin(tmx.x, std::fmin(tmx.y, tmx.z)));
        return t0 <= t1 ? t0 : 1e30f;
    }
    bool intersect(V3 ro, V3 rd, float tmax, Hit& h) const {
        t_rays++;
        if (N.empty()) return false;
        auto safe = [](float v){ return std::fabs(v) < 1e-9f ? std::copysign(1e-9f, v) : v; };
        V3 inv{1.f/safe(rd.x), 1.f/safe(rd.y), 1.f/safe(rd.z)};
        float tRoot = boxHit(N[0], ro, inv, tmax);
        if (tRoot > tmax) return false;
        struct Item { int node; float t0; };
        Item stack[64]; int sp = 0; stack[sp++] = {0, tRoot};
        bool any = false;
        while (sp){
            const Item cur = stack[--sp];
            if (cur.t0 > tmax) continue;
            t_visits++;
            const BNode& n = N[cur.node];
            if (n.l < 0){
                t_leaves++; t_leaftests += n.n;
                for (int i = 0; i < n.n; i++) if (triHit(T[n.s + i], ro, rd, tmax, h)){ tmax = h.t; any = true; }
                continue;
            }
            const float tl = boxHit(N[n.l], ro, inv, tmax), tr = boxHit(N[n.r], ro, inv, tmax);
            const bool hl = tl <= tmax, hr = tr <= tmax;
            if (hl && hr){
                // Push farther child first so the nearer child tightens tmax before the farther is visited.
                if (tl <= tr){
                    if (sp < 64) stack[sp++] = {n.r, tr};
                    if (sp < 64) stack[sp++] = {n.l, tl}; else stack[sp - 1] = {n.l, tl};
                } else {
                    if (sp < 64) stack[sp++] = {n.l, tl};
                    if (sp < 64) stack[sp++] = {n.r, tr}; else stack[sp - 1] = {n.r, tr};
                }
            } else if (hl){
                if (sp < 64) stack[sp++] = {n.l, tl}; else stack[sp - 1] = {n.l, tl};
            } else if (hr){
                if (sp < 64) stack[sp++] = {n.r, tr}; else stack[sp - 1] = {n.r, tr};
            }
        }
        return any;
    }
    bool occluded(V3 ro, V3 rd, float tmax) const {
        t_rays++;
        if (N.empty()) return false;
        auto safe = [](float v){ return std::fabs(v) < 1e-9f ? std::copysign(1e-9f, v) : v; };
        V3 inv{1.f/safe(rd.x), 1.f/safe(rd.y), 1.f/safe(rd.z)};
        if (boxHit(N[0], ro, inv, tmax) > tmax) return false;
        int stack[64]; int sp = 0; stack[sp++] = 0;
        while (sp){
            t_visits++;
            const BNode& n = N[stack[--sp]];
            if (n.l < 0){
                t_leaves++; t_leaftests += n.n;
                for (int i = 0; i < n.n; i++) if (triOccluded(T[n.s + i], ro, rd, tmax)) return true;
                continue;
            }
            if (boxHit(N[n.r], ro, inv, tmax) <= tmax){
                if (sp < 64) stack[sp++] = n.r; else stack[sp - 1] = n.r;
            }
            if (boxHit(N[n.l], ro, inv, tmax) <= tmax){
                if (sp < 64) stack[sp++] = n.l; else stack[sp - 1] = n.l;
            }
        }
        return false;
    }
};

// ---------------- the baker ----------------
static const V3 FACED[6] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
static const V3 FACET[6] = {{0,1,0},{0,1,0},{1,0,0},{1,0,0},{1,0,0},{1,0,0}};     // a tangent per face
struct Rng { uint64_t s; explicit Rng(uint64_t seed) : s(seed ? seed : 0x9E3779B97F4A7C15ull) {}
    uint64_t next(){ s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; } float u(){ return (next() >> 40) * (1.f/16777216.f); } };
static V3 tangentBasis(V3 d, V3 t, V3& b){ b = norm(cross(d, t)); return norm(cross(b, d)); }

struct GridBuf { int nx, ny, nz; std::vector<float> e; std::vector<float> ao; std::vector<uint8_t> valid; };

int bakeProbes(const MeshBuilder& staticMesh, const std::vector<BakeInstance>& furniture, const Light* lights, int nlights,
               const Zone* zones, int nzones, const SkyImage& sky, float skyGain, const MatLookup& mat, const BakeParams& prm, ProbeAtlas& out){
    auto t0 = std::chrono::steady_clock::now();
    // the scene's centre: the middle of the zone boxes
    V3 centre{0,0,0}; for (int z = 0; z < nzones; z++) centre = centre + (zones[z].mn + zones[z].mx)*0.5f; centre = centre*(1.f/(float)std::max(nzones,1));
    printf("bake: setup %.1fs\n", std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count());
    BVH bvh;
    {
        const MeshBuilder& sm = staticMesh; MeshBuilder kept;
        for (size_t i = 0; i + 2 < sm.v.size(); i += 3){
            int m = sm.v[i].mt;
            if (prm.isOccluder && !prm.isOccluder(m)) continue;
            V3 c = V3{sm.v[i].px, sm.v[i].py, sm.v[i].pz};
            if (len(c - centre) > prm.keepRadius) continue;
            kept.v.push_back(sm.v[i]); kept.v.push_back(sm.v[i+1]); kept.v.push_back(sm.v[i+2]);
        }
        // albedoAt indexes the original mesh: remember where each kept triangle came from
        g_kept.clear(); for (size_t i = 0, k = 0; i + 2 < sm.v.size(); i += 3){
            int m = sm.v[i].mt; V3 c = V3{sm.v[i].px, sm.v[i].py, sm.v[i].pz};
            if (prm.isOccluder && !prm.isOccluder(m)) continue;
            if (len(c - centre) > prm.keepRadius) continue;
            g_kept.push_back((int)i); k++;
        }
        bvh.addStatic(kept);
    }
    // furniture: triangles in world space, with the material's average colour per (instance, prim)
    std::vector<std::vector<V3>> instColor(furniture.size());
    for (size_t fi = 0; fi < furniture.size(); fi++){
        const BakeInstance& I = furniture[fi]; const GCpuModel& m = *I.model;
        instColor[fi].resize(m.prims.size());
        for (size_t pi = 0; pi < m.prims.size(); pi++){
            const GCpuPrim& P = m.prims[pi];
            const GCpuMat& mat = m.mats[P.mat];
            if (mat.blend || mat.flame) continue;
            const M4 placement = M4::mul(I.place,P.nm);
            const size_t verts = P.v.size()/12, count = P.idx.empty() ? verts : P.idx.size();
            auto world = [&](size_t i){
                const size_t at = i*12;
                return placement.point({P.v[at], P.v[at+1], P.v[at+2]});
            };
            for (size_t i = 0; i+2 < count; i += 3){
                const size_t a = P.idx.empty() ? i : P.idx[i], b = P.idx.empty() ? i+1 : P.idx[i+1], c = P.idx.empty() ? i+2 : P.idx[i+2];
                if (a >= verts || b >= verts || c >= verts) continue;
                BTri t; t.kind = 1; t.idx = (int)fi; t.sub = (int)pi; t.a = world(a); t.b = world(b); t.c = world(c);
                const V3 area = cross(t.b-t.a,t.c-t.a);
                if (dot(area,area) <= 1e-16f) continue;
                t.n = norm(area);
                bvh.T.push_back(t);
            }
            float rgb[3] = {mat.baseFactor[0], mat.baseFactor[1], mat.baseFactor[2]};
            gltfAverageColor(m, P.mat, rgb);
            instColor[fi][pi] = V3{rgb[0]*I.dye.x, rgb[1]*I.dye.y, rgb[2]*I.dye.z};
        }
    }
    bvh.build();
    printf("bake: %zu triangles, %zu nodes (%.1fs)\n", bvh.T.size(), bvh.N.size(), std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count());
    { size_t nanTri = 0, nanNode = 0; for (auto& t : bvh.T){ if (!(std::isfinite(t.a.x) && std::isfinite(t.a.y) && std::isfinite(t.a.z) && std::isfinite(t.b.x) && std::isfinite(t.c.z))) nanTri++; }
      for (auto& n : bvh.N){ if (!(std::isfinite(n.mn.x) && std::isfinite(n.mx.x) && std::isfinite(n.mn.y) && std::isfinite(n.mx.y))) nanNode++; }
      printf("bake: nan triangles %zu, nan nodes %zu\n", nanTri, nanNode);
      size_t big = 0, leaves = 0; for (auto& n : bvh.N){ V3 e = n.mx - n.mn; if (e.x > 30.f && e.y > 10.f && e.z > 30.f) big++; if (n.l < 0) leaves++; } printf("bake: %zu leaves, %zu huge nodes\n", leaves, big); }

    if (std::getenv("BAKE_BENCH") && std::string(std::getenv("BAKE_BENCH")) == "synthetic"){
        BVH s; Rng rng(3); for (int k = 0; k < 100000; k++){ BTri t; V3 c{rng.u()*20.f-10.f, rng.u()*10.f, rng.u()*20.f-10.f}; t.a = c; t.b = c + V3{rng.u()*0.2f, rng.u()*0.2f, rng.u()*0.2f}; t.c = c + V3{rng.u()*0.2f, rng.u()*0.2f, rng.u()*0.2f}; t.n = norm(cross(t.b-t.a, t.c-t.a)); s.T.push_back(t); }
        s.build();
        { int bad = 0; for (size_t i = 0; i < s.N.size(); i++){ const BNode& n = s.N[i]; if (n.l < 0) continue;
            for (int c : {n.l, n.r}){ const BNode& k = s.N[c]; if (k.mn.x < n.mn.x - 1e-3f || k.mn.y < n.mn.y - 1e-3f || k.mn.z < n.mn.z - 1e-3f || k.mx.x > n.mx.x + 1e-3f || k.mx.y > n.mx.y + 1e-3f || k.mx.z > n.mx.z + 1e-3f) bad++; } }
          printf("synthetic build: %zu nodes, %d child boxes outside parent\n", s.N.size(), bad);
          for (int i = 0; i < 3; i++) printf("  node %d: l %d r %d s %d n %d  mn(%.1f %.1f %.1f) mx(%.1f %.1f %.1f)\n", i, s.N[i].l, s.N[i].r, s.N[i].s, s.N[i].n, s.N[i].mn.x, s.N[i].mn.y, s.N[i].mn.z, s.N[i].mx.x, s.N[i].mx.y, s.N[i].mx.z); }
        auto tb = std::chrono::steady_clock::now(); const int NR = 20000; int hits = 0; t_visits = 0;
        for (int k = 0; k < NR; k++){ V3 d = norm(V3{rng.u()*2.f-1.f, rng.u()*2.f-1.f, rng.u()*2.f-1.f}); Hit h; if (s.intersect(V3{0,5,0}, d, 30.f, h)) hits++; }
        float ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - tb).count();
        printf("synthetic: %.2f us/ray, %d%% hit, %.0f visits/ray\n", ms*1000.f/NR, hits*100/NR, (double)t_visits/NR);
    }
    if (std::getenv("BAKE_BENCH")){
        // a micro-benchmark: rays from the foyer, the camp and a corner, to tell traversal cost from shading cost
        auto bench = [&](const char* name, V3 o){
            Rng rng(7); auto tb = std::chrono::steady_clock::now(); int hits = 0; const int NR = 20000;
            for (int k = 0; k < NR; k++){ V3 d = norm(V3{rng.u()*2.f-1.f, rng.u()*2.f-1.f, rng.u()*2.f-1.f}); Hit h; if (bvh.intersect(o, d, prm.rayMax, h)) hits++; }
            float ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - tb).count();
            printf("bench %s: %.2f us/ray, %d%% hit, %.0f node visits/ray, leaf tris avg %.2f\n", name, ms*1000.f/NR, hits*100/NR, (double)t_visits/NR, t_leaftests/(double)std::max(t_leaves,1ull));
            t_visits = 0; t_leaves = t_leaftests = 0;
        };
        bench("foyer", V3{0,1.6f,0}); bench("salon", V3{-7.f,1.6f,0}); bench("camp", V3{0,CAMPS_B+1.6f,10.f}); bench("corner", V3{-3.8f,0.3f,-2.8f});
    }
    auto zoneOf = [&](V3 p, V3 n){ V3 q = p + n*0.1f; for (int z = 1; z < nzones; z++){ const Zone& Z = zones[z];
        if (q.x > Z.mn.x && q.x < Z.mx.x && q.y > Z.mn.y && q.y < Z.mx.y && q.z > Z.mn.z && q.z < Z.mx.z) return z; } return 0; };

    // the atlas: one block per zone, side by side
    out = ProbeAtlas{}; out.grids.clear();
    std::vector<GridBuf> bufs(nzones);
    int x = 0, hmax = 0;
    for (int z = 0; z < nzones; z++){
        const Zone& Z = zones[z]; ProbeGrid g; g.zone = z; g.spacing = std::fmax(Z.probeSpacing, 0.05f);
        g.nx = (int)std::ceil((Z.mx.x - Z.mn.x) / g.spacing - 1e-4f); g.ny = (int)std::ceil((Z.mx.y - Z.mn.y) / g.spacing - 1e-4f); g.nz = (int)std::ceil((Z.mx.z - Z.mn.z) / g.spacing - 1e-4f);
        if (g.nx < 1) g.nx = 1; if (g.ny < 1) g.ny = 1; if (g.nz < 1) g.nz = 1;
        V3 size{Z.mx.x - Z.mn.x, Z.mx.y - Z.mn.y, Z.mx.z - Z.mn.z};
        // cells centred in the box: the grid is inset by half a cell
        g.mn = Z.mn + V3{(size.x - g.nx*g.spacing)*0.5f, (size.y - g.ny*g.spacing)*0.5f, (size.z - g.nz*g.spacing)*0.5f};
        g.mx = Z.mx;
        g.x0 = x; g.y0 = 0; x += 6*g.nx; hmax = std::max(hmax, g.ny*g.nz);
        out.grids.push_back(g);
        GridBuf& b = bufs[z]; b.nx = g.nx; b.ny = g.ny; b.nz = g.nz;
        b.e.assign((size_t)g.nx*g.ny*g.nz*6*3, 0.f); b.ao.assign((size_t)g.nx*g.ny*g.nz, 1.f); b.valid.assign((size_t)g.nx*g.ny*g.nz, 1);
    }
    out.w = x; out.h = hmax;

    auto probePos = [&](int z, int ix, int iy, int iz){ const ProbeGrid& g = out.grids[z]; return V3{g.mn.x + (ix + 0.5f)*g.spacing, g.mn.y + (iy + 0.5f)*g.spacing, g.mn.z + (iz + 0.5f)*g.spacing}; };
    auto probeIdx = [&](int z, int ix, int iy, int iz){ const ProbeGrid& g = out.grids[z]; return ((size_t)iz*g.ny + iy)*g.nx + ix; };

    // light arriving directly at a point (includes 1/π)
    auto directAt = [&](V3 p, V3 n, bool staticOnly, float* E){
        for (int li = 0; li < nlights; li++){
            const Light& L = lights[li];
            if (staticOnly && L.dynamic) continue;
            V3 Ld; float att, ndl, dist = 1e9f;
            if (L.directional){ Ld = L.dir; att = 1.f; ndl = dot(n, Ld); }
            else { V3 d = L.pos - p; dist = len(d); if (dist > L.radius*2.5f) continue; Ld = d*(1.f/dist); float q = dist/L.radius; att = 1.f/((1.f + q*q)*(1.f + q*q)); ndl = dot(n, Ld); }
            if (ndl <= 0.f) continue;
            if (bvh.occluded(p + n*0.012f, Ld, L.directional ? 1e9f : dist - 0.02f)) continue;
            float k = att * ndl * L.intensity * 0.31830989f;
            E[0] += L.col.x*k; E[1] += L.col.y*k; E[2] += L.col.z*k;
        }
    };
    // the previous pass's value at a point (nearest probe, three-face blend)
    auto prevAt = [&](const std::vector<GridBuf>& prev, V3 p, V3 n, float* E){
        int z = zoneOf(p, n); const ProbeGrid& g = out.grids[z]; const GridBuf& b = prev[z];
        int ix = clampf((p.x - g.mn.x)/g.spacing - 0.5f, 0.f, (float)g.nx - 1.f), iy = clampf((p.y - g.mn.y)/g.spacing - 0.5f, 0.f, (float)g.ny - 1.f), iz = clampf((p.z - g.mn.z)/g.spacing - 0.5f, 0.f, (float)g.nz - 1.f);
        size_t pi = ((size_t)iz*g.ny + iy)*g.nx + ix;
        float w[3]; int f[3];
        f[0] = n.x >= 0.f ? 0 : 1; w[0] = n.x*n.x; f[1] = n.y >= 0.f ? 2 : 3; w[1] = n.y*n.y; f[2] = n.z >= 0.f ? 4 : 5; w[2] = n.z*n.z;
        float ws = w[0] + w[1] + w[2] + 1e-6f;
        for (int k = 0; k < 3; k++) E[k] = 0.f;
        for (int k = 0; k < 3; k++){ const float* e = &b.e[(pi*6 + f[k])*3]; for (int c = 0; c < 3; c++) E[c] += e[c] * w[k] / ws; }
    };
    auto albedoAt = [&](const Hit& h, V3& alb){
        if (h.tri->kind == 0){
            int vi = h.tri->idx < (int)g_kept.size() ? g_kept[h.tri->idx] : h.tri->idx;
            const Vert& v0 = staticMesh.v[vi], &v1 = staticMesh.v[vi + 1], &v2 = staticMesh.v[vi + 2];
            float w0 = 1.f - h.u - h.v;
            float rgb[3], rm[2];
            mat(v0.mt, h.p, h.n, v0.u*w0 + v1.u*h.u + v2.u*h.v, v0.v*w0 + v1.v*h.u + v2.v*h.v, rgb, rm);
            alb = V3{rgb[0], rgb[1], rgb[2]};
        } else alb = instColor[h.tri->idx][h.tri->sub];
    };

    std::vector<GridBuf> cur = bufs, prev = bufs;
    const float FOG[3] = {0.020f, 0.026f, 0.040f};
    int threads = prm.threads > 0 ? prm.threads : (int)std::thread::hardware_concurrency(); if (threads < 1) threads = 1;
    printf("bake: %d threads\n", threads);
    auto tSetup = std::chrono::steady_clock::now();
    std::vector<size_t> starts; { size_t total = 0; for (auto& g : out.grids){ starts.push_back(total); total += (size_t)g.nx*g.ny*g.nz; } }

    for (int it = 0; it < prm.iterations; it++){
        std::atomic<size_t> next(0);
        auto work = [&](){
            Rng rng(0x1234567ull + (uint64_t)(it*7919 + 13));
            size_t total = starts.back() + (size_t)out.grids.back().nx*out.grids.back().ny*out.grids.back().nz;
            constexpr size_t BATCH = 16;
            for (;;){
                size_t start = next.fetch_add(BATCH, std::memory_order_relaxed);
                if (start >= total) break;
                size_t end = std::min(start + BATCH, total);
                for (size_t i = start; i < end; i++){
                int z = 0; while (z + 1 < nzones && starts[z+1] <= i) z++;
                const ProbeGrid& g = out.grids[z]; GridBuf& b = cur[z];
                t_rays = 0;
                size_t li = i - starts[z]; int nxy = g.nx*g.ny;
                int iz = (int)(li / nxy), iy = (int)((li % nxy) / g.nx), ix = (int)(li % g.nx);
                V3 p = probePos(z, ix, iy, iz);
                // local occlusion: short rays; a probe mostly inside matter is marked invalid
                int hits = 0, near = 0;
                for (int k = 0; k < prm.aoRays; k++){
                    V3 d = norm(V3{rng.u()*2.f - 1.f, rng.u()*2.f - 1.f, rng.u()*2.f - 1.f});
                    Hit h; if (bvh.intersect(p, d, prm.aoLength, h)){ hits++; if (h.t < 0.03f) near++; }
                }
                b.valid[li] = near >= prm.aoRays*5/8 ? 0 : 1;
                b.ao[li] = (float)(prm.aoRays - hits) / prm.aoRays;
                if (!b.valid[li]) continue;
                for (int f = 0; f < 6; f++){
                    V3 d = FACED[f], bt; V3 t = tangentBasis(d, FACET[f], bt);
                    float E[3] = {0.f, 0.f, 0.f};
                    for (int k = 0; k < prm.raysPerFace; k++){
                        float r1 = rng.u(), r2 = rng.u(), rr = std::sqrt(r2), ph = 6.2831853f*r1;
                        V3 dir = norm(t*(rr*std::cos(ph)) + bt*(rr*std::sin(ph)) + d*std::sqrt(1.f - r2));
                        Hit h; float c[3];
                        if (!bvh.intersect(p + d*0.02f, dir, prm.rayMax, h)){
                            sky.sample(dir, c);
                            if (dir.y < -0.02f){ float k2 = clampf(-dir.y*8.f, 0.f, 1.f); for (int q = 0; q < 3; q++) c[q] = c[q]*(1.f - k2) + FOG[q]*k2; }
                            for (int q = 0; q < 3; q++) c[q] *= skyGain;
                        } else {
                            V3 alb; albedoAt(h, alb);
                            float Eh[3] = {0.f, 0.f, 0.f}, Ep[3];
                            directAt(h.p, h.n, false, Eh);
                            if (it > 0){ prevAt(prev, h.p, h.n, Ep); for (int q = 0; q < 3; q++) Eh[q] += Ep[q]; }
                            c[0] = alb.x * Eh[0]; c[1] = alb.y * Eh[1]; c[2] = alb.z * Eh[2];
                        }
                        for (int q = 0; q < 3; q++) E[q] += c[q];
                    }
                    for (int q = 0; q < 3; q++) E[q] /= (float)prm.raysPerFace;
                    directAt(p, d, true, E);                       // the static lights, exactly, at the probe point
                    float* e = &b.e[(li*6 + f)*3]; e[0] = E[0]; e[1] = E[1]; e[2] = E[2];
                }
                g_rays += t_rays; t_rays = 0;
                }
            }
        };
        std::vector<std::thread> pool; for (int t = 0; t < threads; t++) pool.emplace_back(work);
        for (auto& th : pool) th.join();
        prev = cur;
        unsigned long long total = g_rays.load();
        printf("bake: pass %d done (%.1fs)\n", it, std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count());
    }

    // invalid probes take their valid neighbours' light, twice over; then a light smoothing of the noise
    auto pass = [&](bool dilate){
        std::vector<GridBuf> src = cur;
        for (int z = 0; z < nzones; z++){
            const ProbeGrid& g = out.grids[z]; GridBuf& b = cur[z];
            for (int iz = 0; iz < g.nz; iz++) for (int iy = 0; iy < g.ny; iy++) for (int ix = 0; ix < g.nx; ix++){
                size_t li = ((size_t)iz*g.ny + iy)*g.nx + ix;
                if (dilate && src[z].valid[li]) continue;
                float acc[6][3] = {}; float wsum = 0.f;
                const int D[6][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
                for (int k = 0; k < 6; k++){
                    int jx = ix + D[k][0], jy = iy + D[k][1], jz = iz + D[k][2];
                    if (jx < 0 || jy < 0 || jz < 0 || jx >= g.nx || jy >= g.ny || jz >= g.nz) continue;
                    size_t lj = ((size_t)jz*g.ny + jy)*g.nx + jx;
                    if (dilate && !src[z].valid[lj]) continue;
                    float w = dilate ? 1.f : (src[z].valid[lj] ? 0.25f : 0.f);
                    if (w <= 0.f) continue;
                    for (int f = 0; f < 6; f++) for (int q = 0; q < 3; q++) acc[f][q] += src[z].e[(lj*6 + f)*3 + q]*w;
                    wsum += w;
                }
                if (wsum <= 0.f) continue;
                for (int f = 0; f < 6; f++) for (int q = 0; q < 3; q++){
                    float v = acc[f][q]/wsum;
                    float* e = &b.e[(li*6 + f)*3 + q];
                    *e = dilate ? v : *e*0.6f + v*0.4f;
                }
                if (!dilate && !src[z].valid[li]){ float a = 0.f, ws = 0.f; for (int k = 0; k < 6; k++){ int jx = ix + D[k][0], jy = iy + D[k][1], jz = iz + D[k][2];
                    if (jx < 0 || jy < 0 || jz < 0 || jx >= g.nx || jy >= g.ny || jz >= g.nz) continue; size_t lj = ((size_t)jz*g.ny + jy)*g.nx + jx; if (src[z].valid[lj]){ a += src[z].ao[lj]; ws += 1.f; } }
                    if (ws > 0.f) b.ao[li] = a/ws; }
            }
        }
    };
    pass(true); pass(true); pass(false);

    // encode
    out.px.assign((size_t)out.w*out.h*4, 0);
    auto enc = [](float e){ return (uint8_t)(std::sqrt(clampf(e / PROBE_EMAX, 0.f, 1.f))*255.f + 0.5f); };
    for (int z = 0; z < nzones; z++){
        const ProbeGrid& g = out.grids[z]; const GridBuf& b = cur[z];
        for (int iz = 0; iz < g.nz; iz++) for (int iy = 0; iy < g.ny; iy++) for (int ix = 0; ix < g.nx; ix++){
            size_t li = ((size_t)iz*g.ny + iy)*g.nx + ix;
            for (int f = 0; f < 6; f++){
                int x = g.x0 + f*g.nx + ix, y = g.y0 + iz*g.ny + iy;
                size_t o = ((size_t)y*out.w + x)*4;
                out.px[o] = enc(b.e[(li*6 + f)*3]); out.px[o+1] = enc(b.e[(li*6 + f)*3 + 1]); out.px[o+2] = enc(b.e[(li*6 + f)*3 + 2]);
                out.px[o+3] = b.valid[li] ? (uint8_t)(128 + 127*clampf(b.ao[li], 0.f, 1.f)) : 0;
            }
        }
    }
    size_t total = 0; for (auto& g : out.grids) total += (size_t)g.nx*g.ny*g.nz;
    printf("bake: %zu probes, atlas %dx%d, %.1fs\n", total, out.w, out.h, std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count());
    return (int)total;
}
