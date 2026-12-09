// tex.h — procedural textures for the engine: a CPU image, noise, and a few generic surfaces and
// sprites. The engine uploads them; the light baker samples the same pixels. World-specific patterns live
// with their world, which keeps its own set.
#pragma once
#include <cstdint>
#include <cmath>
#include <vector>
#include <algorithm>
#include <functional>

struct CpuTex {
    int w = 0, h = 0;
    std::vector<uint8_t> px;      // RGBA8
    bool wrap = true;
    void make(int fw, int fh, bool fwrap = true){ w = fw; h = fh; wrap = fwrap; px.assign((size_t)w*h*4, 255); }
    void alloc(int fw, int fh, bool fwrap = true){ w = fw; h = fh; wrap = fwrap; px.resize((size_t)w*h*4); }
    void put(int x, int y, float r, float g, float b, float a = 1.f){
        size_t i = ((size_t)y*w + x)*4;
        auto q = [](float v){ return (uint8_t)(v < 0.f ? 0 : (v > 1.f ? 255 : v*255.f + 0.5f)); };
        px[i] = q(r); px[i+1] = q(g); px[i+2] = q(b); px[i+3] = q(a);
    }
    // bilinear sample at tile coordinates (wraps or clamps); channel values 0..1 as stored (not linearised)
    void sample(float u, float v, float* out) const {
        if (!w || !h){ out[0] = out[1] = out[2] = 1.f; out[3] = 1.f; return; }
        u *= w; v *= h;
        float x0, y0;
        if (wrap){ x0 = std::floor(u); y0 = std::floor(v); } else { x0 = std::floor(ctl(u - 0.5f, 0.f, (float)w - 1.f)); y0 = std::floor(ctl(v - 0.5f, 0.f, (float)h - 1.f)); }
        float fx = u - x0, fy = v - y0;
        int xa = (int)x0, ya = (int)y0;
        auto px4 = [&](int x, int y, int c) -> float {
            if (wrap){ x = ((x % w) + w) % w; y = ((y % h) + h) % h; } else { x = (int)ctl((float)x, 0.f, (float)w - 1); y = (int)ctl((float)y, 0.f, (float)h - 1); }
            return px[((size_t)y*w + x)*4 + c] * (1.f/255.f);
        };
        for (int c = 0; c < 4; c++){
            float a = px4(xa, ya, c), b = px4(xa+1, ya, c), d = px4(xa, ya+1, c), e = px4(xa+1, ya+1, c);
            float top = a + (b - a)*fx;
            out[c] = top + ((d + (e - d)*fx) - top)*fy;
        }
    }
private:
    static float ctl(float v, float a, float b){ return v < a ? a : (v > b ? b : v); }
};

// a texture function at tile coordinates (u, v): out r, g, b, a in 0..1, display space for colour maps
using TexFn = void(*)(float u, float v, float* out);

inline CpuTex makeTex(TexFn fn, int w, int h, bool wrap = true){
    CpuTex t; t.alloc(w, h, wrap);
    float o[4];
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++){
        fn((float)x / w, (float)y / h, o);
        t.put(x, y, o[0], o[1], o[2], o[3]);
    }
    return t;
}
// a height field (0..1) → a tangent-space normal map (OpenGL convention, green up); strength in texture units
inline CpuTex makeNormal(const std::function<float(float,float)>& h, int w, int hh, float strength, bool wrap = true){
    CpuTex t; t.alloc(w, hh, wrap);
    std::vector<float> heights((size_t)w * hh);
    for (int y = 0; y < hh; y++) for (int x = 0; x < w; x++)
        heights[(size_t)y * w + x] = h((float)x / w, (float)y / hh);
    const float dx = 1.f / w, dy = 1.f / hh;
    for (int y = 0; y < hh; y++) for (int x = 0; x < w; x++){
        const float u = (float)x / w, v = (float)y / hh;
        const float hr = (x + 1 < w) ? heights[(size_t)y * w + x + 1] : (wrap ? heights[(size_t)y * w] : h(u + dx, v));
        const float hl = (x > 0) ? heights[(size_t)y * w + x - 1] : (wrap ? heights[(size_t)y * w + w - 1] : h(u - dx, v));
        const float hu = (y + 1 < hh) ? heights[(size_t)(y + 1) * w + x] : (wrap ? heights[x] : h(u, v + dy));
        const float hd = (y > 0) ? heights[(size_t)(y - 1) * w + x] : (wrap ? heights[(size_t)(hh - 1) * w + x] : h(u, v - dy));
        float nx = -(hr - hl) * strength, ny = -(hu - hd) * strength, nz = 1.f;
        float L = std::sqrt(nx*nx + ny*ny + nz*nz);
        t.put(x, y, nx/L*0.5f + 0.5f, ny/L*0.5f + 0.5f, nz/L*0.5f + 0.5f);
    }
    return t;
}
// a packed map: R occlusion, G roughness, B metal
inline CpuTex makeARM(const std::function<float(float,float)>& ao, const std::function<float(float,float)>& rough,
                      const std::function<float(float,float)>& metal, int w, int hh){
    CpuTex t; t.alloc(w, hh, true);
    for (int y = 0; y < hh; y++) for (int x = 0; x < w; x++){
        float u = (float)x / w, v = (float)y / hh;
        t.put(x, y, ao(u, v), rough(u, v), metal(u, v));
    }
    return t;
}
// a flat colour texture (for materials without a map)
inline CpuTex makeFlat(float r, float g, float b, float a = 1.f){ CpuTex t; t.make(2, 2, true); t.put(0,0,r,g,b,a); t.put(1,0,r,g,b,a); t.put(0,1,r,g,b,a); t.put(1,1,r,g,b,a); return t; }

// ---------------- noise: hash-based value noise; every lattice wraps so textures tile ----------------
inline constexpr float TPI = 3.14159265358979f;
inline float tclamp01(float x){ return x < 0.f ? 0.f : (x > 1.f ? 1.f : x); }
inline float tsmooth(float e0, float e1, float x){ float t = tclamp01((x - e0) / (e1 - e0)); return t*t*(3.f-2.f*t); }
inline float mixfT(float a, float b, float t){ return a + (b - a)*t; }
inline float stepT(float a, float e){ return a > e ? 1.f : 0.f; }
inline uint32_t thash(uint32_t x, uint32_t y){ uint32_t h = x*374761393u + y*668265263u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16); }
inline float thr(uint32_t x, uint32_t y){ return thash(x, y) * (1.f/4294967295.f); }
// value noise on a P×P wrapping lattice
inline float tnoise(float x, float y, int P){
    float xf = std::floor(x), yf = std::floor(y);
    float fx = x - xf, fy = y - yf; fx = fx*fx*(3.f-2.f*fx); fy = fy*fy*(3.f-2.f*fy);
    int x0 = ((int)xf % P + P) % P, y0 = ((int)yf % P + P) % P, x1 = (x0 + 1) % P, y1 = (y0 + 1) % P;
    float a = thr((uint32_t)x0,(uint32_t)y0), b = thr((uint32_t)x1,(uint32_t)y0);
    float c = thr((uint32_t)x0,(uint32_t)y1), d = thr((uint32_t)x1,(uint32_t)y1);
    return a + (b-a)*fx + (c-a)*fy + (a-b-c+d)*fx*fy;
}
// fbm at tile coordinates with base period P (a large P for non-wrapping noise)
inline float tfbm(float u, float v, int P, int oct = 4){
    float s = 0.f, a = 0.5f, n = 0.f; int p = P;
    for (int i = 0; i < oct; i++){ s += a*tnoise(u*p, v*p, p); n += a; a *= 0.5f; p *= 2; }
    return s / n;
}
// distance from a point to a segment, in tile units
inline float tseg(float px, float py, float ax, float ay, float bx, float by){
    float dx = bx-ax, dy = by-ay, l2 = dx*dx + dy*dy;
    float t = l2 > 0.f ? ((px-ax)*dx + (py-ay)*dy)/l2 : 0.f;
    t = tclamp01(t);
    float qx = ax + dx*t - px, qy = ay + dy*t - py;
    return std::sqrt(qx*qx + qy*qy);
}
// a line mask with soft edges from a distance
inline float tline(float d, float halfWidth){ return 1.f - tsmooth(halfWidth*0.55f, halfWidth*1.45f, d); }

// ---------------- generic surfaces ----------------
inline void marbleField(float su, float sv, float wv1, float wv2, float& v1, float& v2, float& n){
    float n1 = tfbm(su, sv, 4, 5), n2 = tfbm(su + 0.37f, sv + 0.61f, 8, 4);
    float w1 = su*4.f + sv*2.f + n1*3.4f, w2 = sv*5.f - su*2.f + n2*2.8f;
    v1 = 1.f - tsmooth(0.f, wv1, std::fabs(std::sin(w1*TPI)));
    v2 = 1.f - tsmooth(0.f, wv2, std::fabs(std::sin(w2*TPI)));
    n = n2;
}
inline void texMarbleWhite(float u, float v, float* o){
    float v1, v2, n; marbleField(u, v, 0.11f, 0.04f, v1, v2, n);
    float k = 0.82f + 0.20f*n;
    float r = 0.66f*k, g = 0.65f*k, b = 0.63f*k;
    r += (0.40f - r)*v1*0.8f; g += (0.44f - g)*v1*0.8f; b += (0.51f - b)*v1*0.8f;
    r += (0.64f - r)*v2*0.45f; g += (0.65f - g)*v2*0.45f; b += (0.67f - b)*v2*0.45f;
    o[0] = r; o[1] = g; o[2] = b; o[3] = 1.f;
}
inline void texMarbleBlack(float u, float v, float* o){
    float v1, v2, n; marbleField(u + 0.21f, v + 0.43f, 0.07f, 0.025f, v1, v2, n);
    float k = 0.85f + 0.3f*n;
    float r = 0.036f*k, g = 0.034f*k, b = 0.042f*k;
    r += (0.72f - r)*v1; g += (0.70f - g)*v1; b += (0.66f - b)*v1;
    r += (0.36f - r)*v2*0.6f; g += (0.35f - g)*v2*0.6f; b += (0.36f - b)*v2*0.6f;
    o[0] = r; o[1] = g; o[2] = b; o[3] = 1.f;
}
// brushed gold
inline float brassStreak(float u, float v){ return 0.5f + 0.5f*std::sin(u*96.f*TPI + tfbm(u, v, 8, 3)*5.f); }
inline void texBrass(float u, float v, float* o){
    float brushed = brassStreak(u, v), k = 0.93f + 0.07f*brushed - 0.08f*tsmooth(0.55f, 0.8f, tfbm(u, v, 4, 3));
    o[0] = 0.88f*k; o[1] = 0.70f*k; o[2] = 0.32f*k; o[3] = 1.f;
}
inline float brassHeight(float u, float v){ return brassStreak(u, v)*0.05f + 0.22f*tfbm(u, v, 16, 3); }   // a turned metal, nearly smooth: its streaks read as corduroy on rings
inline float brassRough(float u, float v){ return 0.26f + 0.12f*tfbm(u, v, 4, 3); }
// dark iron
inline void texIron(float u, float v, float* o){
    float k = (0.8f + 0.4f*tfbm(u, v, 8, 3)) * (0.9f + 0.2f*tfbm(u, v, 64, 2));
    o[0] = 0.105f*k; o[1] = 0.10f*k; o[2] = 0.10f*k; o[3] = 1.f;
}
inline float ironHeight(float u, float v){ return tfbm(u, v, 32, 3); }
// paper and wax
inline void texPaper(float u, float v, float* o){
    float n = 0.6f*tfbm(u, v, 6, 4) + 0.4f*tfbm(u, v, 90, 2);
    float k = 0.86f + 0.16f*n;
    o[0] = 0.90f*k; o[1] = 0.85f*k; o[2] = 0.72f*k; o[3] = 1.f;
}
inline float paperHeight(float u, float v){ return tfbm(u, v, 120, 2); }
inline void texWax(float u, float v, float* o){
    float k = 0.94f + 0.08f*tfbm(u, v, 6, 3);
    o[0] = 0.93f*k; o[1] = 0.89f*k; o[2] = 0.78f*k; o[3] = 1.f;
}
// cloth: wool, canvas, leather (the leather is neutral so a tint can colour it)
inline float woolWeave(float u, float v){ return 0.5f + 0.25f*std::sin(u*180.f*TPI)*std::sin(v*180.f*TPI) + 0.25f*tfbm(u, v, 8, 3); }
inline void texWool(float u, float v, float* o){
    float k = 0.8f + 0.3f*woolWeave(u, v);
    o[0] = 0.045f*k; o[1] = 0.042f*k; o[2] = 0.040f*k; o[3] = 1.f;
}
inline float woolHeight(float u, float v){ return woolWeave(u, v); }
inline float canvasWeave(float u, float v){ return 0.5f + 0.5f*std::sin(u*220.f*TPI)*std::sin(v*220.f*TPI); }
inline void texCanvas(float u, float v, float* o){
    float stain = tfbm(u, v, 3, 4), weave = canvasWeave(u, v);
    float k = (0.80f + 0.14f*weave) * (0.80f + 0.30f*stain);
    o[0] = 0.74f*k; o[1] = 0.67f*k; o[2] = 0.54f*k; o[3] = 1.f;
}
inline float canvasHeight(float u, float v){ return canvasWeave(u, v); }
inline void texLeather(float u, float v, float* o){
    float g = tfbm(u, v, 40, 4), k = 0.72f + 0.4f*g;
    o[0] = 0.62f*k; o[1] = 0.60f*k; o[2] = 0.60f*k; o[3] = 1.f;
}
inline float leatherHeight(float u, float v){ return tfbm(u, v, 40, 4); }

// ---------------- sprites (uv 0..1, alpha carries coverage) ----------------
inline void texFlame(float u, float v, float* o){
    float x = u*2.f - 1.f;
    float w = std::pow(1.f - v, 0.55f) * (0.55f + 0.45f*tsmooth(0.f, 0.18f, v));    // wide at the foot, a point at the tip
    float sway = 0.12f*std::sin(v*6.f) * v*v;
    float ragged = 1.f + 0.45f*tfbm(u*5.f + 3.f, v*9.f, 4096, 3) - 0.22f;          // tongues, not a paper cut-out
    float ex = std::fabs(x - sway) * ragged;
    float a = w < 0.001f ? 0.f : (1.f - tsmooth(w*0.05f, w*1.35f, ex)) * (0.72f + 0.28f*tfbm(u*7.f, v*13.f + 11.f, 4096, 2));
    float core = 1.f - ex / std::fmax(w, 0.001f);
    o[0] = 1.0f; o[1] = mixfT(0.52f, 0.86f, core*core) - 0.1f*v; o[2] = mixfT(0.10f, 0.60f, core*core*core);
    o[3] = a * a * (0.5f + 0.5f*core);
}
inline void texGlow(float u, float v, float* o){
    float r = std::sqrt((u-0.5f)*(u-0.5f) + (v-0.5f)*(v-0.5f))*2.f;
    o[0] = o[1] = o[2] = 1.f; o[3] = std::pow(tclamp01(1.f - r), 2.2f);
}
inline void texSmoke(float u, float v, float* o){
    float r = std::sqrt((u-0.5f)*(u-0.5f) + (v-0.5f)*(v-0.5f))*2.f;
    float n = tfbm(u, v, 6, 5);                                            // wisps, not a disc
    float a = tclamp01((1.f - r)*1.6f) * tclamp01((n - 0.32f)*2.6f);
    o[0] = o[1] = o[2] = 1.f; o[3] = a * a * 0.8f;
}
inline void texLeaf(float u, float v, float* o){
    float x = u*2.f - 1.f, y = v*2.f - 1.f;
    float a = tsmooth(0.0f, -0.08f, std::fabs(x)*1.6f + y*y - 0.9f);
    o[0] = 0.55f; o[1] = 0.40f; o[2] = 0.16f; o[3] = tclamp01(a);
}
inline void texWhite(float u, float v, float* o){ o[0] = o[1] = o[2] = 1.f; o[3] = 1.f; }

// one box-filter halving pass: 2×2 blocks averaged; an odd trailing row or column samples its nearest kept texel
inline void texHalve(CpuTex& t){
    if (t.w < 2 && t.h < 2) return;
    CpuTex out; out.wrap = t.wrap; out.make(std::max(1, t.w / 2), std::max(1, t.h / 2), t.wrap);
    for (int y = 0; y < out.h; y++)
        for (int x = 0; x < out.w; x++){
            const int x0 = std::min(2*x, t.w - 1), x1 = std::min(2*x + 1, t.w - 1);
            const int y0 = std::min(2*y, t.h - 1), y1 = std::min(2*y + 1, t.h - 1);
            for (int c = 0; c < 4; c++){
                const float sum = t.px[((size_t)y0*t.w + x0)*4 + c] + t.px[((size_t)y0*t.w + x1)*4 + c]
                                + t.px[((size_t)y1*t.w + x0)*4 + c] + t.px[((size_t)y1*t.w + x1)*4 + c];
                out.px[((size_t)y*out.w + x)*4 + c] = (uint8_t)(sum*0.25f + 0.5f);
            }
        }
    t = std::move(out);
}
// the mobile profile: halve until the longest side fits max_dim (0 or negative: uncapped)
inline void texShrinkTo(CpuTex& t, int max_dim){
    while (max_dim > 0 && (t.w > 1 || t.h > 1) && std::max(t.w, t.h) > max_dim) texHalve(t);
}
